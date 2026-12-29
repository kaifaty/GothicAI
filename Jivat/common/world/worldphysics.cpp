#include "world.h"
#include "benchhooks.h"
#include "graphics/worldview.h"
#include "physics/terrainwindow.h"
#include "physics/terrainobjects.h"
#include "physics/itemwakepath.h"
#include "graphics/mesh/protomesh.h"
#include "game/gamerules.h"
#include "game/rpgvocabulary.h"
#include "objects/item.h"
#include "objects/npc.h"

#include <algorithm>
#include <cmath>
#include <stdexcept>
#include <utility>
#include <vector>

TerrainDemand World::terrainDemand(const Tempest::Vec3& position,float reachCm,float speedCmSec,
                                   float leadSeconds,float maxStepCm) {
  if(!(reachCm>=0 && speedCmSec>=0 && leadSeconds>=0 && maxStepCm>=0))
    throw std::invalid_argument("invalid terrain demand");
  const auto cell=[](double value) {
    const auto index=std::floor(value/ChunkId::Size);
    if(!(index>=INT32_MIN && index<=INT32_MAX))
      throw std::invalid_argument("terrain demand out of bounds");
    return int32_t(index);
    };
  const auto corner=[&](double radius) {
    return ChunkId{cell(position.x+radius),cell(position.z+radius)};
    };
  // Keep one neighbouring cell for small windows. At player scale the
  // leading 16 m gives the readers 800 ms at 20 m/s, in either direction.
  const double reserve=std::max({double(ChunkId::Size)-reachCm,1600.,double(speedCmSec)*leadSeconds+maxStepCm});
  const auto objects=[&](double radius) {
    return ChunkId{TerrainObjects::cell(position.x+radius),TerrainObjects::cell(position.z+radius)};
    };
  constexpr int32_t objectReserve=2;
  const double extent=double(reachCm)+objectReserve*TerrainObjects::CellSize;
  return {corner(-reachCm),corner(reachCm),corner(-reachCm-reserve),corner(reachCm+reserve),
          objects(-extent),objects(extent),objectReserve};
  }

void World::setOriginalClothVisible(bool visible) {
  if(view()!=nullptr)
    view()->setOriginalClothVisible(visible);
  }

PhysicsHost::PhysicalSpell World::physicalSpell(int32_t spellId) const {
  switch(rules().physicalSpell(spellId)) {
    case ::PhysicalSpell::Fireball: return PhysicsHost::PhysicalSpell::Fireball;
    case ::PhysicalSpell::WindFist: return PhysicsHost::PhysicalSpell::WindFist;
    default: return PhysicsHost::PhysicalSpell::None;
    }
  }

std::weak_ptr<void> World::npcHandle(Npc& npc) const { return npc.handlePtr(); }

Npc* World::resolveNpc(const std::shared_ptr<void>& handle) const {
  return rules().findNpc(static_cast<NpcRecord*>(handle.get()));
  }

std::string World::npcTraceName(const Npc& npc) const {
  if(npc.isPlayer())
    return "PLAYER";
  return std::string(npc.world().rules().symbolName(size_t(npc.instanceSymbol())));
  }

Tempest::Vec3 World::npcPosition(const Npc& npc) const { return npc.position(); }
uint64_t World::npcTickCount(const Npc& npc) const { return npc.world().tickCount(); }
bool World::npcUsesSimplifiedMovement(const Npc& npc) const { return npc.usesSimplifiedMovement(); }
uint32_t World::npcCreationSeq(const Npc& npc) const { return npc.creationSeq(); }
void World::finishNpcSupport(Npc& npc, uint64_t dt) { npc.finishCharacterVirtualSupport(dt); }

bool World::npcBodySinks(const Npc& npc) const {
  const auto guild=npc.trueGuild();
  return guildTraits().has(guild,GuildTraits::SinkingBody);
  }

ItemMaterial World::itemMaterial(const Item& item) const { return ItemMaterial(item.handle().material); }
std::string_view World::itemVisual(const Item& item) const { return item.handle().visual; }

bool World::isPlacedItem(const Item& item) const { return item.isPlacedItem(); }
uint32_t World::placedItemZenId(const Item& item) const { return item.placedItemZenId(); }
void World::setPhysicsMatrix(Item& item, const Tempest::Matrix4x4& matrix) { item.setPhysicsMatrix(matrix); }
void World::setPhysicsDisable(Item& item) { item.setPhysicsDisable(); }

size_t World::wakeItems(const Tempest::Vec3& min, const Tempest::Vec3& max, std::span<const ItemWakeStroke> way, size_t budget) {
  const auto center=(min+max)*.5f;
  const float radius=(max-min).length()*.5f;
  size_t created=0;
  std::vector<std::pair<ItemWakeTurn,Item*>> turns;
  std::vector<const Item*>                   given; // for the test bench only
  const auto wake=[&](Item& item) {
    if(!item.wakePhysics())
      return;
    ++created;
    if(Bench::isActive())
      given.push_back(&item);
    };
  detectItem(center,radius,[&](Item& item) {
    const auto p=item.position();
    if(p.x<min.x || p.x>max.x || p.y<min.y || p.y>max.y || p.z<min.z || p.z>max.z)
      return;
    if(way.empty() || item.isDynamic()) {
      if(item.isDynamic() || created<budget)
        wake(item);
      return;
      }
    if(const auto* mesh=item.physicsProto())
      if(const auto turn=ItemWakeTurn::of(way,item.transform(),mesh->bboxMesh); turn.met)
        turns.emplace_back(turn,&item);
    });
  std::stable_sort(turns.begin(),turns.end(),[](const auto& a,const auto& b) { return a.first<b.first; });
  for(auto& [turn,item]:turns) {
    if(created>=budget)
      break;
    wake(*item);
    }
  if(Bench::isActive())
    Bench::itemsWoken(*this,budget,!way.empty(),given);
  return created;
  }

void World::itemHit(Item& item, asset::MaterialGroup material, float impulse, float mass) {
  auto  snd = addLandHitEffect(ItemMaterial(item.handle().material),material,item.transform());
  float v   = impulse/mass;
  float vol = snd.volume()*std::min(v/10.f,1.f);
  snd.setVolume(vol);
  snd.play();
  }
