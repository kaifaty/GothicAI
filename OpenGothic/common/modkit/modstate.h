#pragma once

#include "itemprops.h"
#include "modnarrative.h"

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
// Serialized into v58 saves under `mods/state/<mod_id>.json` and `mods/once.json`.
class ModStateStore final {
  public:
    struct ModBucket final {
      uint32_t                                          schema = 1;
      std::map<std::string, ItemPropValue, std::less<>> values;
      };

    std::optional<ItemPropValue> get(std::string_view modId, std::string_view key) const;
    void                         set(const std::string& modId, const std::string& key, ItemPropValue value);
    void                         erase(const std::string& modId, std::string_view key);

    uint32_t                     schemaOf(std::string_view modId) const;
    void                         setSchema(const std::string& modId, uint32_t schema);

    const ModBucket*             bucket(std::string_view modId) const;
    ModBucket&                   mutableBucket(const std::string& modId);
    const std::map<std::string, ModBucket, std::less<>>& buckets() const noexcept { return stateByMod; }

    bool                         hasOnceKey(std::string_view modId, std::string_view key) const;
    void                         markOnceKey(const std::string& modId, const std::string& key);

    // Phase 3: persistent quests, faction reputation, and structured AI facts.
    const QuestRuntimeState*     questState(std::string_view questId) const;
    QuestStatus                  questStatus(std::string_view questId) const;
    QuestRuntimeState&           startQuest(const std::string& questId, const std::string& title,
                                            QuestSection section, const std::string& ownerMod, uint64_t timeMs);
    bool                         addQuestEntry(std::string_view questId, const std::string& entry, uint64_t timeMs);
    bool                         setQuestStatus(std::string_view questId, QuestStatus status, uint64_t timeMs);
    const std::map<std::string, QuestRuntimeState, std::less<>>& quests() const noexcept { return questsById; }

    static std::string           normalizeFactionKey(std::string_view factionId);

    int32_t                      reputation(std::string_view factionId) const;
    int32_t                      modifyReputation(const std::string& factionId, int32_t delta);
    const std::map<std::string, int32_t, std::less<>>& reputations() const noexcept { return reputationByFaction; }

    void                         recordFact(ModFact fact);
    bool                         hasFact(std::string_view factId) const;
    const std::vector<ModFact>&  facts() const noexcept { return factLog; }

    void                         clear();

    // JSON serialization per mod (`mods/state/<mod_id>.json`), once-keys, quests, reputation, facts.
    std::string                  serializeModJson(std::string_view modId) const;
    bool                         deserializeModJson(const std::string& modId, std::string_view jsonText, std::string& error);

    std::string                  serializeOnceJson() const;
    bool                         deserializeOnceJson(std::string_view jsonText, std::string& error);

    std::string                  serializeQuestsJson() const;
    bool                         deserializeQuestsJson(std::string_view jsonText, std::string& error);

    std::string                  serializeReputationJson() const;
    bool                         deserializeReputationJson(std::string_view jsonText, std::string& error);

    std::string                  serializeFactsJson() const;
    bool                         deserializeFactsJson(std::string_view jsonText, std::string& error);

    void                         save(SaveArchive& fout) const;
    bool                         load(SaveArchive& fin, const std::vector<std::string>& modIds, std::string& error);

  private:
    std::map<std::string, ModBucket, std::less<>>          stateByMod;
    std::map<std::string, std::set<std::string>>           onceByMod;
    std::map<std::string, QuestRuntimeState, std::less<>>  questsById;
    std::map<std::string, int32_t, std::less<>>            reputationByFaction;
    std::vector<ModFact>                                   factLog;
  };

} // namespace modkit
