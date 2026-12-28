#pragma once

#include "sceneinstance.h"
#include "resourcetypes.h"

#include <Tempest/Matrix4x4>
#include "asset/worldtypes.h"
#include <memory>
#include <string>
#include <string_view>
#include <vector>

class ClothWorld;
class Cloth;
class MeshObjects;

#include "graphics/meshobjects.h"

// Owns a cloth mesh-vob or a surface extracted from the level mesh. Nearby
// cloth uses one subdivided surface for simulation and rendering; the native
// mesh and its uninterrupted morph/wind animation remain the distant fallback.
class ClothVisual final {
  public:
    struct Rule final {
      std::string visual;
      std::string pins;
      float       stiffness = 0.85f;
      std::string material  = "*";
      std::string capsule;
      };

    static void setRuntimeRules(const std::vector<Rule>& rules, bool appendToBuiltins = true);
    static void clearRuntimeRules();
    static bool supports(std::string_view visual);
    static std::unique_ptr<ClothVisual> create(MeshObjects::Mesh& view, ClothWorld& world,
                                               const WorldEntities::SceneEntry& vob, bool enableCollision,
                                               ResourceTypes::TextureCategory textureCategory);
    static std::unique_ptr<ClothVisual> createSurface(ClothWorld& world, const asset::WorldMesh& source,
                                                     const std::vector<uint32_t>& pinnedSourcePositionIds,
                                                     std::string visual, uint32_t id, float stiffness, float linearDamping);
    ~ClothVisual();
    void setView(MeshObjects::Mesh& view);
    void setMatrix(const Tempest::Matrix4x4& matrix);

  private:
    struct State;
    ClothVisual();
    std::shared_ptr<State> state;
  };
