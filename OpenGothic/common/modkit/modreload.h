#pragma once

#include "modv2schemas.h"

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace modkit {

// The entities a running session refers to, so 'mod reload --data' cannot add or remove all of them freely.
enum class ReloadDomain : uint8_t { World, Item, Npc, Spell };

// Equip effects are applied once, when the item is put on: an edit would leave the old ones on the wearer.
bool sameEquipEffects(const ItemEffectsDef& a, const ItemEffectsDef& b);

// One entity a data file declares, with what the reload compares about it.
struct ReloadDefinition final {
  ReloadDomain                          domain = ReloadDomain::Item;
  std::string                           id;
  std::string                           place;   // world: its file and content directory
  std::shared_ptr<const ItemEffectsDef> effects; // item: only when it has equip effects

  bool sameStructure(const ReloadDefinition& other) const;
  };

// A file as the loader read it.
struct ReloadSource final {
  std::string                   modId;
  std::string                   file;      // relative to the package, with '/'
  std::filesystem::path         path;
  size_t                        hash = 0;
  std::vector<ReloadDefinition> defines;
  std::vector<ReloadDefinition> patches;   // entities whose compared fields this patch file changes
  };

struct ReloadRecord final {
  std::vector<ReloadSource> sources;
  bool                      read = false;  // every file was accepted: a later error belongs to their combination
  };

// A difference that cannot be applied to a running session.
struct ReloadIssue final {
  ReloadDomain domain = ReloadDomain::Item;
  std::string  id;
  std::string  reason;
  };

enum class ReloadDecision : uint8_t {
  Data,      // 'mod reload --data' applies it
  Full,      // needs 'mod reload --full'
  Migrate,   // saved state needs a migration
  Fix,       // the loader rejects the file
  Unchecked, // the loader stopped before this file
  Unused,    // the reload does not read it
  };

struct ReloadFile final {
  std::string           modId;
  std::string           file;
  std::filesystem::path path;
  std::string           change;            // added, changed, removed, unlisted, missing or unchanged
  ReloadDecision        decision = ReloadDecision::Data;
  bool                  blocks   = false;  // 'mod reload --data' is rejected because of this file
  std::string           reason;
  };

// What 'mod reload --data' would do with the files on disk.
struct ReloadPreview final {
  bool                    accepted           = false;
  bool                    requiresFullReload = false;
  std::string             loaderReport;    // the message of the rejected reload, empty when it is accepted
  std::vector<ReloadFile> files;           // blocking files first

  std::string text() const;
  };

std::string_view reloadDecisionName(ReloadDecision decision) noexcept;

} // namespace modkit
