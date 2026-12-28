#pragma once

#include "sceneinstance.h"

#include "physics/dynamicworldtypes.h"
#include "physics/physicmeshshape.h"

#include <map>

namespace WorldEntities {
class ComponentStream;

// Registration data survives both windows. The view and Jolt each own their
// instances, so a camera move cannot revoke the player's collision coverage.
class StaticObjects final {
  public:
    struct Parts {
      Model model;
      Collision collision;
      bool modelOverridden=false, collisionOverridden=false;
      };
    using Registration=std::pair<const Key,Parts>;

    StaticObjects(const Catalogue& catalogue, bool graphics, bool streamSounds);
    ~StaticObjects();
    void addCatalogue(const Catalogue& catalogue, bool graphics, bool streamSounds);
    const Registration* resolve(const WorldEntities::SceneEntry& source);
    std::optional<Component> takeScene(const Key& key,const asset::Visual* visual);
    const Pickup* pickup(const Key& key) const;
    const Registration& at(const Key& key) const;
    DynamicWorldTypes::Item place(const Registration& entry, DynamicWorld& physics, const Tempest::Matrix4x4& transform,
                             ComponentStream* runtime);
    size_t releaseIdleShapes();
    void report() const;

  private:
    std::map<Key,Parts> objects;
    struct ScenePart { Component value; bool overridden=false; };
    std::map<Key,ScenePart> scene;
    std::map<Key,Pickup> pickups;
    std::map<std::string,StaticShape> shapes;
    size_t evicted=0;
    size_t models=0, decals=0, vegetation=0, placements=0;
  };
}
