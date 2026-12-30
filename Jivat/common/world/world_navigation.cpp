#include "world.h"
#include "worldobjects.h"
#include "world/waymatrix.h"

#include "game/gamerules.h"
#include "game/movealgo.h"
#include "game/rpgvocabulary.h"
#include "utils/ascii.h"
#include "world/objects/npc.h"

#include <Tempest/Log>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

void World::BspTreeState::init(WorldData::Data& data) {
  windRooms.reset(data.bsp.mode,std::move(data.rooms));
  nodes=std::move(data.bsp.nodes);
  sectors=std::move(data.bsp.sectors);
  leaf_node_indices=std::move(data.bsp.leaf_node_indices);
  sectorsData.resize(sectors.size());
  buildBspSectorLookup();
  }

bool World::inAddon(const Tempest::Vec3& pos) const {
  if(!joinedAddon)
    return false;
  const auto global=WorldRegions::find(wname)->toGlobal(pos);
  return layout->sourceAt(layout->addonFrame(),global)!=nullptr;
  }

bool World::inNeighbour(const Tempest::Vec3& pos) const {
  return hasJoinedPass() && WorldRegions::find(storyWorldAt(pos))!=WorldRegions::find(wname);
  }

std::string_view World::roomAt(const Tempest::Vec3& p) {
  if(!inNeighbour(p))
    return bsp.roomAt(p);
  const auto& home=*WorldRegions::find(wname);
  if(inAddon(p))
    return addonBsp.roomAt(layout->addonFrame().toLocal(home.toGlobal(p)));
  return neighbourBsp.roomAt(WorldRegions::neighbour(home).toLocal(home.toGlobal(p)));
  }

std::string_view World::BspTreeState::roomAt(const Tempest::Vec3& p) const {
  if(nodes.empty())
    return "";

  const auto* node=&nodes[0];

  while(true) {
    const auto v    = node->plane;
    float        sgn  = v.x*p.x + v.y*p.y + v.z*p.z - v.w;
    uint32_t     next = (sgn>0) ? uint32_t(node->front_index) : uint32_t(node->back_index);
    if(next>=nodes.size())
      break;

    node = &nodes[next];
    }

  if(node->bbox.min.x <= p.x && p.x <node->bbox.max.x &&
     node->bbox.min.y <= p.y && p.y <node->bbox.max.y &&
     node->bbox.min.z <= p.z && p.z <node->bbox.max.z) {
    return roomAt(*node);
    }

  return "";
  }

void World::BspTreeState::buildBspSectorLookup() {
  leafNodeToSector.assign(nodes.size(), BspTreeState::InvalidSector);
  if(sectors.size() >= size_t(BspTreeState::AmbiguousSector))
    throw std::runtime_error("BSP sector count exceeds lookup sentinel capacity");
  for(size_t s = 0; s < sectors.size(); ++s) {
    for(const uint32_t r : sectors[s].node_indices) {
      if(r >= leaf_node_indices.size())
        continue;
      const uint64_t idx = leaf_node_indices[r];
      if(idx >= nodes.size())
        continue;
      uint32_t& slot = leafNodeToSector[size_t(idx)];
      slot = (slot == BspTreeState::InvalidSector) ? uint32_t(s) : BspTreeState::AmbiguousSector;
      }
    }
  }

std::string_view World::BspTreeState::roomAt(const asset::BspNode& node) const {
  if(nodes.empty() || leafNodeToSector.size() != nodes.size())
    return "";
  const uintptr_t base = reinterpret_cast<uintptr_t>(nodes.data());
  const uintptr_t end  = reinterpret_cast<uintptr_t>(nodes.data() + nodes.size());
  const uintptr_t ptr  = reinterpret_cast<uintptr_t>(&node);
  if(ptr < base || ptr >= end || (ptr - base) % sizeof(asset::BspNode) != 0)
    return "";
  const size_t   id        = size_t(ptr - base) / sizeof(asset::BspNode);
  const uint32_t sectorIdx = leafNodeToSector[id];
  return sectorIdx < sectors.size() ? std::string_view(sectors[sectorIdx].name) : std::string_view("");
  }

bool World::isIndoor(const Tempest::Vec3& point) const {
  if(!inNeighbour(point))
    return bsp.windRooms.isIndoor(point);
  const auto& home=*WorldRegions::find(wname);
  if(inAddon(point))
    return addonBsp.windRooms.isIndoor(layout->addonFrame().toLocal(home.toGlobal(point)));
  return neighbourBsp.windRooms.isIndoor(WorldRegions::neighbour(home).toLocal(home.toGlobal(point)));
  }

auto World::bspBounds() const -> std::pair<Tempest::Vec3,Tempest::Vec3> {
  if(bsp.nodes.empty())
    return {};
  const auto& b=bsp.nodes[0].bbox;
  return {Tempest::Vec3(b.min.x,b.min.y,b.min.z),Tempest::Vec3(b.max.x,b.max.y,b.max.z)};
  }

World::BspSector* World::BspTreeState::portalAt(std::string_view tag) {
  if(tag.empty())
    return nullptr;

  for(size_t i=0;i<sectors.size();++i)
    if(sectors[i].name==tag)
      return &sectorsData[i];
  return nullptr;
  }

void World::addStartPoint(const Tempest::Vec3& pos, const Tempest::Vec3& dir, std::string_view name) {
  wmatrix->addStartPoint(pos,dir,name);
  }

void World::addFreePoint(const Tempest::Vec3& pos, const Tempest::Vec3& dir, std::string_view name) {
  wmatrix->addFreePoint(pos,dir,name);
  }

const WayPoint *World::findPoint(std::string_view name, bool inexact) const {
  return wmatrix->findPoint(name,inexact);
  }

const WayPoint* World::findWayPoint(std::string_view name) const {
  return wmatrix->findWayPoint(name);
  }

int World::freePointOrdinal(const WayPoint& point) const {
  return wmatrix ? wmatrix->freePointOrdinal(point) : 0;
  }

const WayPoint* World::findFreePointByOrdinal(std::string_view name, int ordinal) const {
  return wmatrix ? wmatrix->findFreePointByOrdinal(name,ordinal) : nullptr;
  }

void World::forEachWayPoint(const std::function<void(const WayPoint&)>& f) const {
  wmatrix->forEachPoint(f);
  }

const WayPoint* World::findWayPoint(const Tempest::Vec3& pos) const {
  return wmatrix->findWayPoint(pos,[](const WayPoint&){ return true; });
  }

const WayPoint* World::findWayPoint(const Tempest::Vec3& pos, const std::function<bool(const WayPoint&)>& f) const {
  return wmatrix->findWayPoint(pos,f);
  }

const WayPoint* World::findWayPoint(const Tempest::Vec3& pos, std::string_view name) const {
  return wmatrix->findWayPoint(pos,[name](const WayPoint& wp) -> bool {
    if(wp.isLocked())
      return false;
    if(!wp.checkName(name,false))
      return false;
    return true;
    });
  }

size_t World::findNearestWayPoints(const Tempest::Vec3& pos, float maxRadius,
                                   NearestWayPoint* out, size_t maxCount) const {
  if(wmatrix==nullptr)
    return 0;
  return wmatrix->findNearestWayPoints(pos,maxRadius,out,maxCount);
  }

const WayPoint* World::findFreePoint(const Npc &npc, std::string_view name, std::vector<const WayPoint*>* occupied) const {
  if(auto p = npc.currentWayPoint()){
    if(p->isFreePoint() && p->checkName(name)) {
      return p;
      }
    }

  const auto pos = npc.centerPosition();
  return wmatrix->findFreePoint(pos,name,[&](const WayPoint& wp) {
    if(wp.isLocked()) {
      if(occupied)
        occupied->push_back(&wp);
      return false;
      }
    return npc.canReachFreePoint(wp);
    });
  }

const WayPoint* World::findFreePoint(const Tempest::Vec3& pos, std::string_view name) const {
  return wmatrix->findFreePoint(pos,name,[](const WayPoint& wp) -> bool {
    if(wp.isLocked())
      return false;
    return true;
    });
  }

const WayPoint* World::findNextFreePoint(const Npc &npc, std::string_view name) const {
  auto pos = npc.centerPosition();
  auto cur = npc.currentWayPoint();
  if(cur!=nullptr && !cur->checkName(name)) {
    cur = nullptr;
    }
  auto filter = [&](const WayPoint& wp) {
    return !wp.isLocked() && &wp!=cur && npc.canReachFreePoint(wp);
    };
  auto wp  = wmatrix->findFreePoint(pos, name, filter);
  return wp;
  }

const WayPoint* World::findNextWayPoint(const Npc &npc) const {
  auto pos     = npc.centerPosition();
  auto nearest = npc.currentWayPoint();
  if(nearest==nullptr || nearest->isFreePoint()) {
    nearest = findWayPoint(pos);
    }
  auto filter  = [&](const WayPoint& wp) {
    if(!npc.canRayHitPoint(Tempest::Vec3(wp.pos.x,wp.pos.y+10,wp.pos.z)))
      return false;
    return nearest != &wp;
    };
  return nearest ? findWayPoint(pos, filter) : nullptr;
  }

const WayPoint *World::findNextPoint(const WayPoint &pos) const {
  return wmatrix->findNextPoint(pos.position());
  }

const WayPoint& World::startPoint() const {
  return wmatrix->startPoint();
  }

const WayPoint& World::deadPoint() const {
  return wmatrix->deadPoint();
  }

void World::detectNpcNear(std::function<void (Npc &)> f) {
  wobj().detectNpcNear(f);
  }

void World::detectNpc(const Tempest::Vec3& p, const float r, const std::function<void(Npc&)>& f) {
  wobj().detectNpc(p.x,p.y,p.z,r,f);
  }

void World::detectItem(const Tempest::Vec3& p, const float r, const std::function<void(Item&)>& f) {
  wobj().detectItem(p.x,p.y,p.z,r,f);
  }

void World::enableCharacterItems(const Tempest::Vec3& p, float r, bool skipPlaced) {
  wobj().enableCharacterItems(p,r,skipPlaced);
  }

WayPath World::wayTo(const WayPoint& begin, const WayPoint& end) const {
  const auto* first = &begin;
  return wmatrix->wayTo(&first,1,begin.position(),end);
  }

const WayHeights::Profile* World::tryGroundProfile(const Tempest::Vec3& from,const Tempest::Vec3& to,
                                                   uint32_t guild,std::string* error,bool cachedOnly) const {
  const auto& values=rules().guildVal();
  if(guild>=GuildRecord::count)
    throw std::out_of_range("invalid ground profile guild");
  const float step=values.step_height[guild]>0 ? float(values.step_height[guild]) : 50.f;
  const float slope=std::clamp(std::sin((90.f-float(values.slide_angle[guild]))*(float(M_PI)/180.f)),0.f,1.f);
  return wmatrix->tryGroundProfile(from,to,step,slope,error,cachedOnly);
  }

const WayHeights::Profile& World::groundProfile(const Tempest::Vec3& from,const Tempest::Vec3& to,
                                               uint32_t guild) const {
  std::string error;
  if(const auto* found=tryGroundProfile(from,to,guild,&error))
    return *found;
  throw std::runtime_error(error);
  }

WayPath World::wayTo(const Npc &npc, const WayPoint &end) const {
  const auto npcPos = npc.centerPosition();

  auto begin = npc.currentWayPoint();
  if(begin==&end && MoveAlgo::isClose(npc,end)) {
    return WayPath();
    }
  if(begin==&end && !end.isConnected() && npc.canRayHitPoint(end.position()+Tempest::Vec3(0,10,0))) {
    WayPath ret;
    ret.add(end);
    return ret;
    }
  if(begin && begin->isConnected() && MoveAlgo::isClose(npc,*begin)) {
    return wmatrix->wayTo(&begin,1,npcPos,end);
    }
  // The Valley intro has isolated cutscene marks in the middle of the
  // playable pass. They cannot be approaches to a connected route.
  const bool connected=hasJoinedPass() && end.isConnected();
  auto near = wmatrix->findWayPoint(npcPos, [&npc,connected](const WayPoint &wp) {
    if(connected && !wp.isConnected())
      return false;
    if(!npc.canRayHitPoint(wp.pos))
      return false;
    return true;
    });

  if(near==nullptr) {
    // fallback to any closest point
    near = wmatrix->findWayPoint(npcPos, [connected](const WayPoint &wp) { return !connected || wp.isConnected(); });
    }
  if(near==nullptr)
    return WayPath();

  if(MoveAlgo::isClose(npc,*near) && near==&end)
    return WayPath();

  std::vector<const WayPoint*> wpoint;
  wpoint.push_back(near);
  for(auto& i:near->connections()) {
    auto p = i.point->position();
    if(npc.canRayHitPoint(Tempest::Vec3(p.x,p.y+10,p.z)))
      wpoint.push_back(i.point);
    }

  return wmatrix->wayTo(wpoint.data(),wpoint.size(),npcPos,end);
  }

void World::assignRoomToGuild(std::string_view r, int32_t guildId) {
  assignRoomToGuild(r,guildId,inNeighbour(),inAddon());
  }

void World::assignRoomToGuild(std::string_view r,int32_t guildId,bool neighbour,bool addon) {
  auto room = std::string(r);
  for(auto& i:room)
    i = GothicText::asciiUpper(i);

  if(auto rx=(addon ? addonBsp : neighbour ? neighbourBsp : bsp).portalAt(room)){
    rx->guild=guildId;
    return;
    }

  Tempest::Log::d("room not found: ",room);
  }

int32_t World::guildOfRoom(const Tempest::Vec3& pos) {
  std::string_view tg = roomAt(pos);
  if(auto room=(inAddon(pos) ? addonBsp : inNeighbour(pos) ? neighbourBsp : bsp).portalAt(tg)) {
    if(room->guild==int32_t(guildTraits().publicGuild)) //FIXME: proper portal implementation
      return room->guild;
    }
  return int32_t(guildTraits().none);
  }

int32_t World::guildOfRoom(std::string_view portalName) {
  return portalGuild(portalName,inNeighbour(),inAddon());
  }

int32_t World::guildOfRoom(std::string_view portalName,const Tempest::Vec3& pos) {
  return portalGuild(portalName,inNeighbour(pos),inAddon(pos));
  }

int32_t World::portalGuild(std::string_view portalName,bool neighbour,bool addon) {
  size_t b = portalName.find(':');
  if(b==std::string::npos) {
    // BSP fallback returns the bare sector instead of a material name.
    if(auto* sector=(addon ? addonBsp : neighbour ? neighbourBsp : bsp).portalAt(portalName))
      return sector->guild;
    return -1;
    }
  b++;

  size_t e=portalName.find('_');
  if(e==std::string::npos || b>e)
    return -1;

  auto name = portalName.substr(b,e-b);

  if(auto* sector=(addon ? addonBsp : neighbour ? neighbourBsp : bsp).portalAt(name))
    return sector->guild;
  return int32_t(guildTraits().none);
  }
