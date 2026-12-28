#include "staticobjects.h"

#include "graphics/clothvisual.h"
#include "graphics/mesh/submesh/packedmesh.h"
#include "physics/dynamicworld.h"
#include "physics/physicmeshshape.h"
#include "resources.h"
#include "world/voblayer.h"
#include "world/componentstream.h"

#include <Tempest/Log>
#include <stdexcept>

namespace WorldEntities {
StaticObjects::StaticObjects(const Catalogue& catalogue,bool graphics,bool streamSounds) {
  addCatalogue(catalogue,graphics,streamSounds);
  }

void StaticObjects::addCatalogue(const Catalogue& catalogue,bool graphics,bool streamSounds) {
  const auto rows=catalogue.identities();
  std::vector<Parts*> registrations(rows.size());
  for(size_t i=0;i<rows.size();++i)
    if(rows[i].has(Kind::Model) || rows[i].has(Kind::Collision))
      registrations[i]=&objects.try_emplace(rows[i].key).first->second;
  // Only immutable descriptors here. In particular navigation needs to know
  // about colliders even when neither the camera nor the player is present.
  for(const auto& block:catalogue.blocks()) {
    if(streamSounds && block.kind==Kind::Sound) continue;
    if(block.kind==Kind::Start || block.kind==Kind::Light || block.kind==Kind::Music ||
       block.kind==Kind::Sound || block.kind==Kind::SceneCamera || block.kind==Kind::Damage || block.kind==Kind::Particle) {
      for(auto& row:catalogue.read(block.kind,block.cell)) {
        const auto& key=catalogue.identities()[row.entity].key;
        if(!scene.emplace(key,ScenePart{std::move(row.value),catalogue.overridden(block.kind,row.entity)}).second)
          throw std::runtime_error(key.path+": conflicting scene roles");
        }
      continue;
      }
    if(block.kind==Kind::Pickup) {
      for(auto& row:catalogue.read(block.kind,block.cell))
        pickups.emplace(catalogue.identities()[row.entity].key,std::get<Pickup>(std::move(row.value)));
      continue;
      }
    if(block.kind!=Kind::Collision && !(graphics && block.kind==Kind::Model)) continue;
    for(auto& row:catalogue.read(block.kind,block.cell)) {
      auto& parts=*registrations[row.entity];
      if(block.kind==Kind::Model) {
        parts.model=&*modelData.insert(std::get<Model>(std::move(row.value))).first;
        parts.modelOverridden=catalogue.overridden(block.kind,row.entity);
        }
      else {
        parts.collision=&*collisionData.insert(std::get<Collision>(std::move(row.value))).first;
        parts.collisionOverridden=catalogue.overridden(block.kind,row.entity);
        }
      }
    }
  }

StaticObjects::~StaticObjects() {
  if(evicted) Tempest::Log::i("[component-stream] collision_evictions=",evicted);
  }

size_t StaticObjects::releaseIdleShapes() {
  size_t released=0;
  for(auto& [name,asset]:shapes) {
    if(asset.resident.use_count()!=1) continue;
    asset.resident.reset();
    ++released;
    }
  evicted+=released;
  return released;
  }

std::optional<Component> StaticObjects::takeScene(const Key& key,const asset::Visual* visual) {
  auto record=scene.extract(key);
  if(record.empty()) return std::nullopt;
  auto& part=record.mapped();
  if(auto* fx=std::get_if<Particle>(&part.value);fx && visual && !part.overridden)
    fx->visual=visual->name;
  return std::move(part.value);
  }

const Pickup* StaticObjects::pickup(const Key& key) const {
  auto it=pickups.find(key);
  return it==pickups.end() ? nullptr : &it->second;
  }

const StaticObjects::Registration& StaticObjects::at(const Key& key) const {
  auto it=objects.find(key);
  if(it==objects.end()) throw std::runtime_error(key.path+": missing static components");
  return *it;
  }

const StaticObjects::Registration* StaticObjects::resolve(const WorldEntities::SceneEntry& source) {
  using Type=asset::VisualType;
  const auto& visual=*source.visual;
  const bool mesh=visual.type==Type::MESH || visual.type==Type::MULTI_RESOLUTION_MESH;
  const bool decal=visual.type==Type::DECAL && source.facing==asset::SpriteAlignment::NONE;
  if(visual.name.empty() || !(decal || (mesh && source.visible && !ClothVisual::supports(visual.name))))
    return nullptr;
  const auto& key=source.placement;
  // A full scene override may add models beyond the compiled catalogue.
  auto [entry,inserted]=objects.try_emplace(key);
  auto& parts=entry->second;
  if(inserted) {
    parts.model=&*modelData.insert(Model{visual.name}).first;
    if(source.solid) parts.collision=&*collisionData.insert(Collision{visual.name}).first;
    }
  else if(VobLayer::isAdded(source))
    throw std::runtime_error(key.path+": duplicate layer object");
  else if(mesh && (parts.modelOverridden || parts.model->asset!=visual.name)) {
    // Scene swaps affect only components without an explicit layer replacement.
    // Headless registration skips models but still owns the collision descriptor.
    if(!parts.modelOverridden && !parts.model->asset.empty()) {
      auto replacement=*parts.model;
      replacement.asset=visual.name;
      parts.model=&*modelData.insert(std::move(replacement)).first;
      }
    if(!parts.collisionOverridden && !parts.collision->asset.empty()) {
      auto replacement=*parts.collision;
      replacement.asset=visual.name;
      parts.collision=&*collisionData.insert(std::move(replacement)).first;
      }
    }
  if(decal) ++decals;
  else if(parts.model->wind) ++vegetation;
  else ++models;
  return &*entry;
  }

DynamicWorld::Item StaticObjects::place(const Registration& entry, DynamicWorld& physics,
                                        const Tempest::Matrix4x4& transform, ComponentStream* runtime) {
  const auto& name=entry.second.collision->asset;
  if(name.empty()) return {};
  auto found=shapes.find(name);
  if(found==shapes.end()) {
    asset::StaticMeshSource source;
    auto packed=Resources::prepareStaticMesh(name,source,"collision");
    StaticShape shape;
    const bool shared=runtime && !entry.second.model->decal && entry.second.model->asset==name;
    shape.resident.reset(shared ? PhysicMeshShape::load(*packed) : PhysicMeshShape::load(std::move(*packed)));
    shape.collides=bool(shape.resident);
    found=shapes.emplace(name,std::move(shape)).first;
    if(shared)
      runtime->retainMesh(name,std::move(source),std::move(packed));
    }
  auto& shape=found->second;
  if(!shape.collides) return {}; // all faces explicitly excluded by their materials
  auto body=physics.addStaticObj(&shape.get(name),transform,name,physics.movingTerrain() ? &shape : nullptr);
  if(body.isEmpty()) throw std::runtime_error(entry.first.path+": failed to register collision "+name);
  ++placements;
  return body;
  }

void StaticObjects::report() const {
  Tempest::Log::i("Static components: models=",models," decals=",decals," wind=",vegetation,
                  " collision placements=",placements," shape assets=",shapes.size());
  }
}
