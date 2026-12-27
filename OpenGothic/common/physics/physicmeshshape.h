#pragma once

#include <memory>

#include "physics/physics.h"
#include "physicvbo.h"

class PhysicMeshShape final {
  public:
    PhysicMeshShape(const PhysicMeshShape&)=delete;

    float friction() const;

    static PhysicMeshShape* load(PackedMesh&& packed);
    static PhysicMeshShape* load(const PackedMesh& packed);

  private:
    static PhysicMeshShape* load(const PackedMesh& packed, std::vector<uint32_t>&& indices);
    PhysicMeshShape(const PackedMesh& packed, std::vector<uint32_t>&& indices);

    PhysicVbo                      mesh;
    float                          frict = 0;
    asset::MaterialGroup           material = asset::MaterialGroup::UNDEFINED;

  friend class DynamicWorld;
  friend struct StaticShape;
  friend class TerrainObjects;
  };

// Registration keeps the asset identity. Active bodies pin the exact ray
// triangles and the cooked shape together until removal from Jolt.
struct StaticShape {
  std::shared_ptr<PhysicMeshShape> resident;
  bool split = false;
  bool collides = false;
  const PhysicMeshShape& get(std::string_view name);
  };
