#include "modreload.h"

#include <sstream>

namespace modkit {

bool sameEquipEffects(const ItemEffectsDef& a, const ItemEffectsDef& b) {
  return a.equipEffects == b.equipEffects &&
         a.unequipEffects == b.unequipEffects &&
         a.armorSet == b.armorSet &&
         a.onEquipScript == b.onEquipScript &&
         a.onUnequipScript == b.onUnequipScript;
  }

bool ReloadDefinition::sameStructure(const ReloadDefinition& other) const {
  static const ItemEffectsDef none;
  return place == other.place && sameEquipEffects(effects ? *effects : none, other.effects ? *other.effects : none);
  }

std::string_view reloadDecisionName(ReloadDecision decision) noexcept {
  switch(decision) {
    case ReloadDecision::Data:      return "data";
    case ReloadDecision::Full:      return "full";
    case ReloadDecision::Migrate:   return "migrate";
    case ReloadDecision::Fix:       return "fix";
    case ReloadDecision::Unchecked: return "unchecked";
    case ReloadDecision::Unused:    return "unused";
    }
  return "";
  }

std::string ReloadPreview::text() const {
  std::ostringstream out;
  size_t assets = 0;
  for(const auto& f : files)
    assets += (f.decision == ReloadDecision::Full && !f.blocks) ? 1u : 0u;

  if(!accepted) {
    out << "Preview: 'mod reload --data' would be rejected. Nothing was changed.";
    bool broken = !requiresFullReload;
    for(const auto& f : files)
      broken = broken || (f.blocks && f.decision == ReloadDecision::Fix);
    out << (broken ? " Fix the errors first." : " Use 'mod reload --full' or undo the blocking edits.");
    }
  else if(files.empty())
    out << "Preview: no changed files.";
  else {
    out << "Preview: 'mod reload --data' would be accepted. Nothing was changed.";
    if(assets > 0)
      out << " " << assets << " file(s) also need 'mod reload --full'.";
    }

  // An asset folder can hold thousands of edits. Blocking files come first, so the cut never hides them all.
  constexpr size_t MaxRows = 60;
  for(size_t i = 0; i < files.size() && i < MaxRows; ++i) {
    const auto& f = files[i];
    out << "\n" << (f.blocks ? "[blocks] " : "") << reloadDecisionName(f.decision) << ": "
        << f.modId << "/" << f.file << " (" << f.change << ") - " << f.reason;
    }
  if(files.size() > MaxRows)
    out << "\n... and " << files.size() - MaxRows << " more file(s)";
  if(!loaderReport.empty())
    out << "\nLoader: " << loaderReport;
  return out.str();
  }

} // namespace modkit
