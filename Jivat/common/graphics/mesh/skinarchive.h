#pragma once

#include "morphblock.h"
#include "skinblock.h"
#include "skinrig.h"

#include <atomic>
#include <filesystem>
#include <fstream>
#include <map>
#include <memory>
#include <mutex>

// Keep a single generation open. Only rig tables are cached here. Resources owns
// published meshes, and each animated visual owns its pose and equipment.
class SkinArchive final {
  public:
    static constexpr std::string_view Magic="JSA2";
    static constexpr size_t MaxIndex=16u<<20, MaxBlock=512u<<20;
    SkinArchive(const std::filesystem::path& file,std::string_view fingerprint);
    bool contains(const std::string& id) const { return index.contains(id); }
    std::shared_ptr<const SkinRig::Rig> rig(const std::string& id);
    SkinBlock::Mesh mesh(const std::string& id,const SkinRig::Rig* target);
    struct Cancelled {};
    MorphBlock::Data morph(const std::string& id);
    void verify();
    void reset();
    static std::string binding(const std::string& id);

  private:
    struct Entry {
      uint64_t offset;
      uint32_t size;
      std::string digest;
      };
    std::vector<uint8_t> read(const std::string& id);
    std::ifstream stream;
    std::map<std::string,Entry> index;
    std::map<std::string,std::shared_ptr<const SkinRig::Rig>> rigs;
    std::atomic_uint64_t generation{0};
    std::mutex sync;
  };
