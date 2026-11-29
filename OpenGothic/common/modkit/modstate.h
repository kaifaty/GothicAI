#pragma once

#include "itemprops.h"

#include <cstdint>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <string_view>

class SaveArchive;

namespace modkit {

// Persistent per-mod key-value state + idempotent `tx:once` registry.
// Serialized into v58 saves under `mods/state/<mod_id>.json` and `mods/once.json`.
class ModStateStore final {
  public:
    struct ModBucket final {
      uint32_t                                schema = 1;
      std::map<std::string, ItemPropValue>    values;
      };

    std::optional<ItemPropValue> get(std::string_view modId, std::string_view key) const;
    void                         set(const std::string& modId, const std::string& key, ItemPropValue value);
    void                         erase(const std::string& modId, std::string_view key);

    uint32_t                     schemaOf(std::string_view modId) const;
    void                         setSchema(const std::string& modId, uint32_t schema);

    const ModBucket*             bucket(std::string_view modId) const;
    ModBucket&                   mutableBucket(const std::string& modId);
    const std::map<std::string, ModBucket>& buckets() const noexcept { return stateByMod; }

    bool                         hasOnceKey(std::string_view modId, std::string_view key) const;
    void                         markOnceKey(const std::string& modId, const std::string& key);

    void                         clear();

    // JSON serialization per mod (`mods/state/<mod_id>.json`) and once-keys (`mods/once.json`).
    std::string                  serializeModJson(std::string_view modId) const;
    bool                         deserializeModJson(const std::string& modId, std::string_view jsonText, std::string& error);

    std::string                  serializeOnceJson() const;
    bool                         deserializeOnceJson(std::string_view jsonText, std::string& error);

    void                         save(SaveArchive& fout) const;
    bool                         load(SaveArchive& fin, const std::vector<std::string>& modIds, std::string& error);

  private:
    std::map<std::string, ModBucket>             stateByMod;
    std::map<std::string, std::set<std::string>> onceByMod;
  };

} // namespace modkit
