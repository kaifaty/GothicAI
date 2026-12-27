#pragma once

#include "packagestate.h"
#include "modnarrative.h"

#include <cstdint>
#include <functional>
#include <map>
#include <string>
#include <string_view>
#include <vector>

class SaveArchive;

namespace modkit {

class ModStateStore final : public PackageState {
  public:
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

    std::string                  serializeQuestsJson() const;
    bool                         deserializeQuestsJson(std::string_view jsonText, std::string& error);

    std::string                  serializeReputationJson() const;
    bool                         deserializeReputationJson(std::string_view jsonText, std::string& error);

    std::string                  serializeFactsJson() const;
    bool                         deserializeFactsJson(std::string_view jsonText, std::string& error);

    void                         save(SaveArchive& fout) const;
    bool                         load(SaveArchive& fin, const std::vector<std::string>& modIds, std::string& error);

  private:
    std::map<std::string, QuestRuntimeState, std::less<>>  questsById;
    std::map<std::string, int32_t, std::less<>>            reputationByFaction;
    std::vector<ModFact>                                   factLog;
  };

} // namespace modkit
