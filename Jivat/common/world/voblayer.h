#pragma once

#include "worlddata.h"
#include "game/gamehost.h"
#include "graphics/voblight.h"
#include <map>

namespace VobLayer {

struct Result {
  size_t added = 0, removed = 0, moved = 0;
  size_t lit = 0; // base lamps edited in place ("light")
  size_t swapped = 0; // base mesh vobs given another visual in place ("visual")
  std::vector<std::string> errors;
  };

// Runtime-only own records identify additions without changing the base schema.
Tempest::Vec2 rootSlope(const WorldEntities::SceneEntry& vob);
bool isAdded(const WorldEntities::SceneEntry& vob);
const std::string& key(const WorldEntities::SceneEntry& vob);
// Sorted *.json files commit individually; a rejected file leaves the world untouched.
Result apply(WorldData::Data& data, const std::filesystem::path& baseWorldDir,
             const std::filesystem::path& worldContentDir, GameHost::ParticleNameCheck particleNames,
             const std::map<std::string,std::filesystem::path>* ownMeshes = nullptr);
// Includes the whole replacement and earlier valid files; ignores runtime flags.
Result check(const std::filesystem::path& baseWorldDir, const std::filesystem::path& file,
             GameHost::ParticleNameCheck particleNames,
             const std::filesystem::path& contentRoot = {});

// Slot-local bundles accept only add entries, using the same validation as a world layer.
// Ignores runtime flags and replaces the group only when the whole file is valid.
Result readGroup(WorldData::AttachmentGroup& group,
                const std::filesystem::path& baseRoot, const std::filesystem::path& file,
                GameHost::ParticleNameCheck particleNames,
                const std::filesystem::path& contentRoot = {},
                const std::map<std::string,std::filesystem::path>* ownMeshes = nullptr);

} // namespace VobLayer
