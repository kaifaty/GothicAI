#pragma once

#include "sceneinstance.h"

#include "physics/dynamicworldtypes.h"
#include "physics/physicmeshshape.h"

#include <map>
#include <unordered_set>

namespace WorldEntities {
class ComponentStream;

// Registration data survives both windows. The view and Jolt each own their
// instances, so a camera move cannot revoke the player's collision coverage.
class StaticObjects final {
  public:
    struct Parts {
      inline static const Model emptyModel{};
      inline static const Collision emptyCollision{};
      const Model* model=&emptyModel;
      const Collision* collision=&emptyCollision;
      bool modelOverridden=false, collisionOverridden=false;
      };
    using Registration=std::pair<const Key,Parts>;

    StaticObjects(const Catalogue& catalogue, bool graphics, bool streamSounds);
    StaticObjects(const StaticObjects&)=delete;
    StaticObjects& operator=(const StaticObjects&)=delete;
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
    // A view can retain a descriptor across neighbouring catalogue installs.
    // Rehashing preserves references. Equality includes every authored field.
    struct AssetHash {
      size_t operator()(const Model& v) const noexcept {
        return std::hash<std::string>{}(v.asset) ^ std::hash<float>{}(v.strength) ^
               (std::hash<float>{}(v.width)<<1) ^ (std::hash<float>{}(v.height)<<2);
        }
      size_t operator()(const Collision& v) const noexcept {
        return std::hash<std::string>{}(v.asset) ^ std::hash<float>{}(v.massKg);
        }
      };
    std::unordered_set<Model,AssetHash> modelData;
    std::unordered_set<Collision,AssetHash> collisionData;
    std::map<Key,Parts> objects;
    struct ScenePart { Component value; bool overridden=false; };
    std::map<Key,ScenePart> scene;
    std::map<Key,Pickup> pickups;
    std::map<std::string,StaticShape> shapes;
    size_t evicted=0;
    size_t models=0, decals=0, vegetation=0, placements=0;
  };
}
