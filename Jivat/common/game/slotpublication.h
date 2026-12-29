#pragma once

#include <filesystem>
#include <set>
#include <memory>
#include <cstdint>
#include <string>
#include <vector>

namespace BaseStore { class Lock; }

// The slot file is the only commit point. Its sibling directory belongs to
// this slot alone. Keep the staging lock through post-commit reclamation.
class SlotPublication final {
  public:
    explicit SlotPublication(const std::filesystem::path& slot);
    SlotPublication(const SlotPublication&)=delete;
    SlotPublication& operator=(const SlotPublication&)=delete;
    ~SlotPublication();

    static std::filesystem::path regions(std::filesystem::path slot);
    static std::filesystem::path block(const std::filesystem::path& slot,const std::string& hash);
    static std::string digest(const std::vector<uint8_t>& bytes);
    std::string put(const std::vector<uint8_t>& bytes);
    bool reuse(const std::string& hash);
    std::filesystem::path temporary() const { return stage/"slot"; }
    void commit();
    void commit(const std::vector<uint8_t>& bytes);

  private:
    void write(const std::filesystem::path& path,const std::vector<uint8_t>& bytes) const;
    void collect() const noexcept;
    std::filesystem::path slot,stage,directory;
    std::set<std::string> live;
    std::shared_ptr<BaseStore::Lock> lock;
  };
