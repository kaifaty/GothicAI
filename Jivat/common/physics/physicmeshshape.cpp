#include "physicmeshshape.h"
#include "resources.h"
#include "loadprobe.h"

#include "graphics/mesh/submesh/packedmesh.h"
#include "dynamicworld.h"

const PhysicMeshShape& StaticShape::get(std::string_view name) {
  if(!resident) {
    asset::StaticMeshSource source;
    auto packed=Resources::prepareStaticMesh(name,source,"restore");
    resident.reset(PhysicMeshShape::load(std::move(*packed)));
    if(!resident)
      throw std::runtime_error("cannot restore collision mesh "+std::string(name));
    }
  return *resident;
  }

float PhysicMeshShape::friction() const {
  return frict;
  }

PhysicMeshShape* PhysicMeshShape::load(PackedMesh&& packed) {
  return load(packed,std::move(packed.indices));
  }

PhysicMeshShape* PhysicMeshShape::load(const PackedMesh& packed) {
  // Physics reverses winding. Only the indices need a private copy.
  return load(packed,std::vector<uint32_t>(packed.indices));
  }

PhysicMeshShape* PhysicMeshShape::load(const PackedMesh& packed, std::vector<uint32_t>&& indices) {
  LoadProbe::Vobs::Scope probe("mesh_shape");
  uint32_t count = 0;
  for(auto& i : packed.subMeshes)
    if(!i.material.disable_collision && i.iboLength > 0) {
      count++;
      }
  if(count == 0)
    return nullptr;
  return new PhysicMeshShape(packed,std::move(indices));
  }

PhysicMeshShape::PhysicMeshShape(const PackedMesh& sPacked, std::vector<uint32_t>&& indices)
  :mesh(sPacked,std::move(indices)) {
  size_t largest = 0, colliding = 0;
  for(auto& i:sPacked.subMeshes) {
    if(i.material.disable_collision || i.iboLength==0)
      continue;  // the water in a pot takes no part in the pot's friction
    frict += DynamicWorld::materialFriction(i.material.group);
    colliding++;
    if(i.iboLength>largest) {
      material = i.material.group;
      largest = i.iboLength;
      }
    }
  frict = frict/float(colliding);
  }
