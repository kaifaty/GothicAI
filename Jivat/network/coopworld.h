#pragma once

#include <cstdint>
#include <memory>
#include <string>

namespace Jivat::Network {

// One headless game per host process. Keep all calls on the simulation thread.
class CoopWorld final {
  public:
    explicit CoopWorld(const std::string& packageDir,const std::string& resume = {});
    ~CoopWorld();
    uint8_t known() const;
    uint64_t bodyId(uint32_t id) const;
    bool join(uint32_t id);
    void leave(uint32_t id);
    void tick(uint64_t ms);
    uint32_t elapsed() const;
    void save(const std::string& path);

  private:
    struct Impl;
    std::unique_ptr<Impl> impl;
  };

}
