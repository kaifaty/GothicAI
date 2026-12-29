#pragma once

#include "scalarvalue.h"

#include <cstdint>
#include <functional>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <vector>

class SaveArchive;

namespace modkit {

// Persistent per-mod key-value state + idempotent `tx:once` registry.
class PackageState {
  public:
    struct ModBucket final {
      using Values = std::map<std::string, ItemPropValue, std::less<>>;
      uint32_t schema = 1;
      Values values;
      std::map<std::string, Values, std::less<>> scoped;
      };

    std::optional<ItemPropValue> get(std::string_view modId, std::string_view key) const;
    void                         set(const std::string& modId, const std::string& key, ItemPropValue value);
    void                         erase(const std::string& modId, std::string_view key);
    std::optional<ItemPropValue> getScoped(std::string_view modId, std::string_view scope, std::string_view key) const;
    void                         setScoped(const std::string& modId, const std::string& scope, const std::string& key, ItemPropValue value);

    uint32_t                     schemaOf(std::string_view modId) const;
    void                         setSchema(const std::string& modId, uint32_t schema);

    const ModBucket*             bucket(std::string_view modId) const;
    ModBucket&                   mutableBucket(const std::string& modId);
    const std::map<std::string, ModBucket, std::less<>>& buckets() const noexcept { return stateByMod; }

    bool                         hasOnceKey(std::string_view modId, std::string_view key) const;
    void                         markOnceKey(const std::string& modId, const std::string& key);

    void                         clear();

    std::string                  serializeModJson(std::string_view modId) const;
    bool                         deserializeModJson(const std::string& modId, std::string_view jsonText, std::string& error);

    std::string                  serializeOnceJson() const;
    bool                         deserializeOnceJson(std::string_view jsonText, std::string& error);

    void                         save(SaveArchive& fout) const;
    bool                         load(SaveArchive& fin, const std::vector<std::string>& modIds, std::string& error);

  protected:
    // Allow existing archives to keep other entries between once keys and package values.
    void                         saveOnce(SaveArchive& fout) const;
    void                         saveBuckets(SaveArchive& fout) const;
    bool                         loadOnce(SaveArchive& fin, std::string& error);
    bool                         loadBucket(SaveArchive& fin, const std::string& modId, std::string& error);

  private:
    std::map<std::string, ModBucket, std::less<>>          stateByMod;
    std::map<std::string, std::set<std::string>>           onceByMod;
  };

} // namespace modkit
