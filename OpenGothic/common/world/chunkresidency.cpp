#include "chunkresidency.h"
#include "worldchunkcookedsource.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <stdexcept>

namespace {

int64_t cellDistance(ChunkId a, ChunkId b) {
  return std::max(std::abs(int64_t(a.x)-b.x),std::abs(int64_t(a.z)-b.z));
  }

float distanceSquared(const ChunkTable::Entry& chunk, const Tempest::Vec3& point) {
  const float x=std::max({chunk.min.x-point.x,0.f,point.x-chunk.max.x});
  const float y=std::max({chunk.min.y-point.y,0.f,point.y-chunk.max.y});
  const float z=std::max({chunk.min.z-point.z,0.f,point.z-chunk.max.z});
  return x*x+y*y+z*z;
  }

}

ChunkResidency::ChunkResidency(const ChunkTable& table):chunks(table),states(table.entries.size(),State::Outside) {
  for(size_t i=0;i<table.entries.size();++i) {
    const auto id=table.entries[i].id;
    indices.emplace(std::pair{id.x,id.z},i);
    }
  counters.outside=states.size();
  }

bool ChunkResidency::enabled() {
  const auto* enabled=std::getenv("OPENGOTHIC_STREAMING");
  return enabled==nullptr || std::strcmp(enabled,"0")!=0;
  }

std::unique_ptr<ChunkResidency> ChunkResidency::create(const ChunkTable& table) {
  if(!enabled())
    return nullptr;
  return std::make_unique<ChunkResidency>(table);
  }

void ChunkResidency::update(const Tempest::Vec3& hero, const Tempest::Vec3& camera, float zFar) {
  update(hero,camera,zFar,Clock::now());
  }

void ChunkResidency::update(const Tempest::Vec3& hero, const Tempest::Vec3& camera, float zFar, Clock::time_point now) {
  const auto started=Clock::now();
  counters.publicationTimesMs.clear();
  counters.farPublicationTimesMs.clear();
  const auto nextHeroCell=ChunkId::fromPosition(hero.x,hero.z);
  const auto nextCameraCell=ChunkId::fromPosition(camera.x,camera.z);
  const bool focusChanged=!focused || heroCell!=nextHeroCell || cameraCell!=nextCameraCell;
  if(focused) {
    const auto moved=[](const Tempest::Vec3& a, const Tempest::Vec3& b) {
      const double x=double(a.x)-b.x, y=double(a.y)-b.y, z=double(a.z)-b.z;
      return std::sqrt(x*x+y*y+z*z);
      };
    lastMove=std::max(moved(hero,heroPosition),moved(camera,cameraPosition))*0.01;
    // The look-ahead: a jump is no velocity; the paths' ends move with the points and with the velocities.
    if(lastMove>JumpDistance) {
      heroVelocity.reset();
      cameraVelocity.reset();
      }
    const double seconds=std::chrono::duration<double>(now.time_since_epoch()).count();
    heroVelocity.add(hero,seconds);
    cameraVelocity.add(camera,seconds);
    const auto nextHero=lookAhead>0 ? heroVelocity.velocity()*float(lookAhead) : Tempest::Vec3();
    const auto nextCamera=lookAhead>0 ? cameraVelocity.velocity()*float(lookAhead) : Tempest::Vec3();
    odometer+=std::max(moved(hero,heroPosition)+moved(nextHero,heroAhead),
                       moved(camera,cameraPosition)+moved(nextCamera,cameraAhead))*0.01;
    heroAhead=nextHero;
    cameraAhead=nextCamera;
    } else {
    const double seconds=std::chrono::duration<double>(now.time_since_epoch()).count();
    heroVelocity.reset();
    cameraVelocity.reset();
    heroVelocity.add(hero,seconds);
    cameraVelocity.add(camera,seconds);
    }
  heroCell=nextHeroCell;
  cameraCell=nextCameraCell;
  heroPosition=hero;
  cameraPosition=camera;
  farDistance=zFar;
  focused=true;
  counters.near=0;
  counters.far=0;
  counters.outside=0;
  size_t transitions=0;
  std::vector<std::pair<uint64_t,std::shared_ptr<Listener>>> listenerSnapshot;
  bool listenerSnapshotBuilt=false;
  for(size_t i=0;i<states.size();++i) {
    const auto& chunk=chunks.entries[i];
    const auto previous=states[i];
    const auto radius=previous==State::Near ? NearExitRadius : NearRadius;
    State next=State::Outside;
    if(cellDistance(chunk.id,heroCell)<=radius || cellDistance(chunk.id,cameraCell)<=radius) {
      next=State::Near;
      } else {
      const float far=zFar+(previous==State::Far ? FarExitMargin : 0.f);
      // An empty override still has a cell identity, but no Far geometry bounds.
      if(chunk.triangleCount!=0 && distanceSquared(chunk,camera)<=far*far)
        next=State::Far;
      }
    switch(next) {
      case State::Near:    ++counters.near; break;
      case State::Far:     ++counters.far; break;
      case State::Outside: ++counters.outside; break;
      }
    if(next==previous)
      continue;
    states[i]=next;
    if(chunks.source && (previous==State::Outside || next==State::Outside))
      chunks.source->cooked().setResident(i,next!=State::Outside);
    ++transitions;
    ++counters.totalTransitions;
    if(next==State::Near || previous==State::Near)
      ++counters.transitionsNear;
    if(next==State::Far || previous==State::Far)
      ++counters.transitionsFar;
    // Snapshot ownership once per update without copying std::map on every transition.
    if(!listeners.empty()) {
      if(!listenerSnapshotBuilt) {
        listenerSnapshot.reserve(listeners.size());
        for(const auto& l:listeners)
          listenerSnapshot.emplace_back(l.first,l.second);
        listenerSnapshotBuilt=true;
        }
      for(const auto& listener:listenerSnapshot)
        if(listeners.find(listener.first)!=listeners.end())
          (*listener.second)(chunk.id,previous,next);
      }
    }
  if(focusChanged && !focusListeners.empty()) {
    const auto callbacks=focusListeners;
    for(const auto& listener:callbacks)
      if(focusListeners.find(listener.first)!=focusListeners.end())
        (*listener.second)();
    }
  if(!viewListeners.empty()) {
    const auto callbacks=viewListeners;
    for(const auto& listener:callbacks)
      if(viewListeners.find(listener.first)!=viewListeners.end())
        (*listener.second)();
    }
  counters.peakNear=std::max(counters.peakNear,uint64_t(counters.near));
  if(transitions!=0) {
    recentTransitions.emplace_back(started,transitions);
    counters.transitionsLastSecond+=transitions;
    }
  while(!recentTransitions.empty() && started-recentTransitions.front().first>=std::chrono::seconds(1)) {
    counters.transitionsLastSecond-=recentTransitions.front().second;
    recentTransitions.pop_front();
    }

  const auto workStarted=Clock::now();
  const auto deadline=workStarted+WorkBudget;
  while(!work.empty() && Clock::now()<deadline) {
    if(work.front()(deadline))
      work.pop_front();
    }
  const auto finished=Clock::now();
  counters.workMs=std::chrono::duration<double,std::milli>(finished-workStarted).count();
  counters.updateMs=std::chrono::duration<double,std::milli>(finished-started).count();
  }

ChunkResidency::State ChunkResidency::desired(ChunkId id) const {
  const auto index=indexOf(id);
  if(index!=size_t(-1))
    return states[index];
  throw std::out_of_range("chunk is not in the world table");
  }

ChunkResidency::State ChunkResidency::desired(ChunkId id, State previous) const {
  const auto index=indexOf(id);
  if(index!=size_t(-1) && chunks.entries[index].triangleCount!=0)
    return desired(index);
  if(!focused)
    return State::Outside;
  const auto radius=previous==State::Near ? NearExitRadius : NearRadius;
  if(cellDistance(id,heroCell)<=radius || cellDistance(id,cameraCell)<=radius)
    return State::Near;
  // Vobs can occupy cells with no landscape triangles. Their horizontal cell
  // bounds still participate in the same Far distance and exit hysteresis.
  const float minX=float(id.x)*ChunkId::Size, minZ=float(id.z)*ChunkId::Size;
  const float dx=std::max({minX-cameraPosition.x,0.f,cameraPosition.x-minX-ChunkId::Size});
  const float dz=std::max({minZ-cameraPosition.z,0.f,cameraPosition.z-minZ-ChunkId::Size});
  const float far=farDistance+(previous==State::Far ? FarExitMargin : 0.f);
  return dx*dx+dz*dz<=far*far ? State::Far : State::Outside;
  }

std::string ChunkResidency::Stats::vobProbeFields() const {
  return "vob_near="+std::to_string(vobNear)+" vob_far="+std::to_string(vobFar)+
      " vob_outside="+std::to_string(vobOutside)+" vob_created="+std::to_string(vobCreated)+
      " vob_released="+std::to_string(vobReleased)+" vob_pending="+std::to_string(vobPending)+
      " vob_draw_instances="+std::to_string(vobDrawInstances)+
      " vob_publication_ms="+std::to_string(vobPublicationMs)+" vob_create_ms="+std::to_string(vobCreateMs)+
      " vob_near_missing="+std::to_string(vobNearMissing)+
      " vob_near_missing_seconds="+std::to_string(vobNearMissingSeconds)+
      " vob_ready_ms="+std::to_string(vobReadyMs);
  }

size_t ChunkResidency::indexOf(ChunkId id) const {
  const auto found=indices.find({id.x,id.z});
  return found==indices.end() ? size_t(-1) : found->second;
  }

uint32_t ChunkResidency::textureDistance(ChunkId id) const {
  if(!focused)
    return std::numeric_limits<uint32_t>::max();
  const auto distance=std::min(cellDistance(id,heroCell),cellDistance(id,cameraCell));
  return uint32_t(std::min<int64_t>(distance,std::numeric_limits<uint32_t>::max()));
  }

uint64_t ChunkResidency::subscribe(Listener listener) {
  const auto subscription=++nextSubscription;
  listeners.emplace(subscription,std::make_shared<Listener>(std::move(listener)));
  return subscription;
  }

uint64_t ChunkResidency::subscribeFocus(FocusListener listener) {
  const auto subscription=++nextSubscription;
  focusListeners.emplace(subscription,std::make_shared<FocusListener>(std::move(listener)));
  return subscription;
  }

uint64_t ChunkResidency::subscribeView(FocusListener listener) {
  const auto subscription=++nextSubscription;
  viewListeners.emplace(subscription,std::make_shared<FocusListener>(std::move(listener)));
  return subscription;
  }

void ChunkResidency::unsubscribe(uint64_t subscription) {
  listeners.erase(subscription);
  focusListeners.erase(subscription);
  viewListeners.erase(subscription);
  }

void ChunkResidency::enqueue(Work task) {
  work.push_back(std::move(task));
  }

void ChunkResidency::recordPublication(double ms, bool far) {
  counters.publicationTimesMs.push_back(ms);
  if(far)
    counters.farPublicationTimesMs.push_back(ms);
  ++counters.published;
  }
