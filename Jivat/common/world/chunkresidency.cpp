#include "chunkresidency.h"
#include "worldchunkcookedsource.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <optional>
#include <stdexcept>

namespace {

int64_t cellDistance(ChunkId a, ChunkId b) noexcept {
  return std::max(std::abs(int64_t(a.x)-b.x),std::abs(int64_t(a.z)-b.z));
  }

uint64_t packChunkKey(int32_t x, int32_t z) noexcept {
  return (uint64_t(uint32_t(x))<<32) | uint64_t(uint32_t(z));
  }

uint64_t hashChunkKey(uint64_t k) noexcept {
  k ^= k >> 30;
  k *= 0xbf58476d1ce4e5b9ull;
  k ^= k >> 27;
  k *= 0x94d049bb133111ebull;
  k ^= k >> 31;
  return k;
  }

bool isFiniteVec(const Tempest::Vec3& v) noexcept {
  return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z);
  }

double distanceBetween(const Tempest::Vec3& a, const Tempest::Vec3& b) noexcept {
  const double x = double(a.x)-b.x;
  const double y = double(a.y)-b.y;
  const double z = double(a.z)-b.z;
  return std::sqrt(x*x+y*y+z*z);
  }

}

ChunkResidency::ChunkResidency(const ChunkTable& table)
  : chunks(table),
    states(table.entries.size(),State::Outside) {
  const size_t n = table.entries.size();
  counters.outside = n;
  if(n==0u)
    return;

  geoms.resize(n);
  hasGeometry.resize(n);

  size_t cap = 16u;
  const size_t target = n*2u+1u;
  while(cap<target)
    cap <<= 1u;
  indexSlots.resize(cap);
  const size_t mask = cap-1u;

  for(size_t i=0;i<n;++i) {
    const auto& entry = table.entries[i];
    const auto id = entry.id;
    geoms[i] = ChunkGeom{
      id.x, id.z,
      entry.min.x, entry.min.y, entry.min.z,
      entry.max.x, entry.max.y, entry.max.z
      };
    const bool hasGeo = entry.triangleCount!=0u;
    hasGeometry[i] = hasGeo ? uint8_t(1) : uint8_t(0);
    if(hasGeo && (!std::isfinite(entry.min.x) || !std::isfinite(entry.min.y) || !std::isfinite(entry.min.z) ||
                  !std::isfinite(entry.max.x) || !std::isfinite(entry.max.y) || !std::isfinite(entry.max.z)))
      hasNanGeom = true;

    const uint64_t k = packChunkKey(id.x,id.z);
    size_t slot = static_cast<size_t>(hashChunkKey(k)) & mask;
    while(indexSlots[slot].value!=size_t(-1)) {
      if(indexSlots[slot].key==k)
        break; // preserve std::map::emplace first-wins semantics on duplicate ChunkId
      slot = (slot+1u) & mask;
      }
    if(indexSlots[slot].value==size_t(-1)) {
      indexSlots[slot].key   = k;
      indexSlots[slot].value = i;
      }
    }
  }

bool ChunkResidency::enabled() {
  const auto* enabled=std::getenv("JIVAT_STREAMING");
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
  const bool finiteCam = isFiniteVec(camera);
  const bool validZFar = std::isfinite(zFar) && zFar>=0.f;
  const bool exactSameView = focused && lastScanComplete && !focusChanged &&
                             camera==cameraPosition && zFar==farDistance &&
                             finiteCam && validZFar;

  if(focused) {
    lastMove=std::max(distanceBetween(hero,heroPosition),distanceBetween(camera,cameraPosition))*0.01;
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
    odometer+=std::max(distanceBetween(hero,heroPosition)+distanceBetween(nextHero,heroAhead),
                       distanceBetween(camera,cameraPosition)+distanceBetween(nextCamera,cameraAhead))*0.01;
    heroAhead=nextHero;
    cameraAhead=nextCamera;
    } else {
    const double seconds=std::chrono::duration<double>(now.time_since_epoch()).count();
    heroVelocity.reset();
    cameraVelocity.reset();
    heroVelocity.add(hero,seconds);
    cameraVelocity.add(camera,seconds);
    }
  // Reject stale velocity on stops and reversals. Cap a half-second
  // forecast at one cell even during fast camera flight.
  // Follow the player through camera lag. A detached camera (including
  // a flythrough) predicts its own path, independent of the hero.
  const bool follow=hero!=heroPosition && distanceBetween(hero,camera)<=ChunkId::Size;
  const auto velocity=follow ? heroVelocity.velocity() : cameraVelocity.velocity();
  const auto delta=follow ? hero-heroPosition : camera-cameraPosition;
  const float speed=velocity.length();
  predicting=focused && !viewJumped() && std::isfinite(speed) && speed>0 &&
             Tempest::Vec3::dotProduct(velocity,delta)>0;
  if(predicting)
    predictedEye=camera+velocity*std::min(0.5f,float(ChunkId::Size)/speed);
  heroCell=nextHeroCell;
  cameraCell=nextCameraCell;
  heroPosition=hero;
  cameraPosition=camera;
  farDistance=zFar;
  focused=true;

  bool skipChunkScan = exactSameView;
  if(!skipChunkScan && lastScanComplete && !focusChanged && safeValid && finiteCam && validZFar) {
    const double camMove = distanceBetween(camera,safeCameraPos);
    const double farDelta = std::abs(double(zFar)-double(safeZFar));
    if(camMove+farDelta<safeFarMargin)
      skipChunkScan = true;
    }

  size_t transitions=0;
  if(!skipChunkScan) {
    // Invalidate fast-path validity before scanning so any mid-scan exception or
    // nested re-entrant update() forces a clean authoritative full scan next time.
    lastScanComplete = false;
    safeValid        = false;
    safeFarMargin    = 0.0;
    const uint64_t myScanGen = ++scanGeneration;
    struct ScanDepthGuard final {
      uint32_t& depth;
      explicit ScanDepthGuard(uint32_t& d) noexcept : depth(d) { ++depth; }
      ~ScanDepthGuard() noexcept { --depth; }
      ScanDepthGuard(const ScanDepthGuard&)            = delete;
      ScanDepthGuard& operator=(const ScanDepthGuard&) = delete;
      } scanDepthGuard(chunkScanDepth);

    counters.near=0;
    counters.far=0;
    counters.outside=0;

    const float farSq     = zFar*zFar;
    const float farExit   = zFar+FarExitMargin;
    const float farExitSq = farExit*farExit;

    bool  hasOutsideGeo    = false;
    bool  hasFarGeo        = false;
    float minOutsideDistSq = std::numeric_limits<float>::infinity();
    float maxFarDistSq     = 0.f;

    std::optional<ListenerList<Listener>::DispatchScope> listenerScope;
    const size_t count = states.size();
    for(size_t i=0;i<count;++i) {
      const auto& g = geoms[i];
      const ChunkId chunkId{g.x,g.z};
      const auto previous=states[i];
      const auto radius=previous==State::Near ? NearExitRadius : NearRadius;
      State next=State::Outside;
      float distSq = 0.f;
      const bool hasGeo = hasGeometry[i]!=0u;

      if(cellDistance(chunkId,heroCell)<=radius || cellDistance(chunkId,cameraCell)<=radius) {
        next=State::Near;
        } else if(hasGeo) {
        const float dx=std::max({g.minX-camera.x,0.f,camera.x-g.maxX});
        const float dy=std::max({g.minY-camera.y,0.f,camera.y-g.maxY});
        const float dz=std::max({g.minZ-camera.z,0.f,camera.z-g.maxZ});
        distSq = dx*dx+dy*dy+dz*dz;
        const float limitSq = previous==State::Far ? farExitSq : farSq;
        if(distSq<=limitSq) {
          next=State::Far;
          if(distSq>maxFarDistSq)
            maxFarDistSq = distSq;
          hasFarGeo = true;
          } else {
          if(distSq<minOutsideDistSq)
            minOutsideDistSq = distSq;
          hasOutsideGeo = true;
          }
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
      if(!listeners.empty()) {
        if(!listenerScope.has_value())
          listenerScope.emplace(listeners);
        const size_t snapCount = listenerScope->snapshotCount;
        for(size_t li=0;li<snapCount;++li) {
          if(!listeners.entries[li].active)
            continue;
          Listener* fn = listeners.entries[li].fn.get();
          (*fn)(chunkId,previous,next);
          }
        }
      }

    const bool cleanOutermostScan = (chunkScanDepth==1u && scanGeneration==myScanGen);
    if(cleanOutermostScan) {
      lastScanComplete = true;
      if(!hasNanGeom && finiteCam && validZFar) {
        double margin = std::numeric_limits<double>::infinity();
        if(hasOutsideGeo)
          margin = std::isfinite(minOutsideDistSq)
                     ? std::min(margin,std::sqrt(double(minOutsideDistSq))-double(zFar))
                     : 0.0;
        if(hasFarGeo)
          margin = std::min(margin,double(zFar)+double(FarExitMargin)-std::sqrt(double(maxFarDistSq)));
        const double slack = std::max(1.0,(double(zFar)+double(FarExitMargin))*1.e-4);
        safeFarMargin = std::max(0.0,margin-slack);
        safeCameraPos = camera;
        safeZFar      = zFar;
        safeValid     = true;
        }
      }
    }

  if(focusChanged && !focusListeners.empty()) {
    ListenerList<FocusListener>::DispatchScope scope(focusListeners);
    for(size_t i=0;i<scope.snapshotCount;++i) {
      if(!focusListeners.entries[i].active)
        continue;
      FocusListener* fn = focusListeners.entries[i].fn.get();
      (*fn)();
      }
    }
  if(!viewListeners.empty()) {
    ListenerList<FocusListener>::DispatchScope scope(viewListeners);
    for(size_t i=0;i<scope.snapshotCount;++i) {
      if(!viewListeners.entries[i].active)
        continue;
      FocusListener* fn = viewListeners.entries[i].fn.get();
      (*fn)();
      }
    }

  counters.peakNear=std::max(counters.peakNear,uint64_t(counters.near));
  if(transitions!=0) {
    recentTransitions.emplaceBack(started,transitions);
    counters.transitionsLastSecond+=transitions;
    }
  while(!recentTransitions.empty() && started-recentTransitions.front().first>=std::chrono::seconds(1)) {
    counters.transitionsLastSecond-=recentTransitions.front().second;
    recentTransitions.popFront();
    }

  if(work.empty()) {
    counters.workMs = 0.0;
    const auto finished=Clock::now();
    counters.updateMs=std::chrono::duration<double,std::milli>(finished-started).count();
    } else {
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
  }

ChunkResidency::State ChunkResidency::desired(ChunkId id) const {
  const auto index=indexOf(id);
  if(index!=size_t(-1))
    return states[index];
  throw std::out_of_range("chunk is not in the world table");
  }

ChunkResidency::State ChunkResidency::desired(ChunkId id, State previous) const {
  const auto index=indexOf(id);
  if(index!=size_t(-1) && hasGeometry[index]!=0u)
    return states[index];
  if(!focused)
    return State::Outside;
  const auto radius=previous==State::Near ? NearExitRadius : NearRadius;
  if(cellDistance(id,heroCell)<=radius)
    return State::Near;
  return cameraDesiredAt(id,previous,index);
  }

ChunkResidency::State ChunkResidency::cameraDesired(ChunkId id, State previous) const {
  if(!focused)
    return State::Outside;
  const auto radius=previous==State::Near ? NearExitRadius : NearRadius;
  if(cellDistance(id,cameraCell)<=radius)
    return State::Near;
  return cameraDesiredAt(id,previous,indexOf(id));
  }

ChunkResidency::State ChunkResidency::cameraDesiredAt(ChunkId id, State previous, size_t index) const {
  if(!focused)
    return State::Outside;
  const auto radius=previous==State::Near ? NearExitRadius : NearRadius;
  if(cellDistance(id,cameraCell)<=radius)
    return State::Near;
  const float far=farDistance+(previous==State::Far ? FarExitMargin : 0.f);
  return inFarRange(id,index,cameraPosition,far) ? State::Far : State::Outside;
  }

bool ChunkResidency::predicts(ChunkId id,bool casting) const {
  if(!focused) return false;
  if(!casting && arrival && cellDistance(id,*arrival)<=NearRadius) return true;
  if(!casting && !predicting) return false;
  const auto& eye=casting ? heroPosition : predictedEye;
  return cellDistance(id,ChunkId::fromPosition(eye.x,eye.z))<=NearRadius ||
         inFarRange(id,indexOf(id),eye,farDistance);
  }

bool ChunkResidency::inFarRange(ChunkId id,size_t index,const Tempest::Vec3& eye,float far) const {
  if(index!=size_t(-1) && hasGeometry[index]!=0u) {
    const auto& g = geoms[index];
    const float dx=std::max({g.minX-eye.x,0.f,eye.x-g.maxX});
    const float dy=std::max({g.minY-eye.y,0.f,eye.y-g.maxY});
    const float dz=std::max({g.minZ-eye.z,0.f,eye.z-g.maxZ});
    return dx*dx+dy*dy+dz*dz<=far*far;
    }
  // Vobs can occupy cells with no landscape triangles. Their horizontal cell
  // bounds still participate in the same Far distance and exit hysteresis.
  const float minX=float(id.x)*ChunkId::Size, minZ=float(id.z)*ChunkId::Size;
  const float dx=std::max({minX-eye.x,0.f,eye.x-minX-ChunkId::Size});
  const float dz=std::max({minZ-eye.z,0.f,eye.z-minZ-ChunkId::Size});
  return dx*dx+dz*dz<=far*far;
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
  if(indexSlots.empty())
    return size_t(-1);
  const uint64_t k = packChunkKey(id.x,id.z);
  const size_t mask = indexSlots.size()-1u;
  size_t slot = static_cast<size_t>(hashChunkKey(k)) & mask;
  while(indexSlots[slot].value!=size_t(-1)) {
    if(indexSlots[slot].key==k)
      return indexSlots[slot].value;
    slot = (slot+1u) & mask;
    }
  return size_t(-1);
  }

uint32_t ChunkResidency::textureDistance(ChunkId id) const {
  if(!focused)
    return std::numeric_limits<uint32_t>::max();
  const auto distance=std::min(cellDistance(id,heroCell),cellDistance(id,cameraCell));
  return uint32_t(std::min<int64_t>(distance,std::numeric_limits<uint32_t>::max()));
  }

uint64_t ChunkResidency::subscribe(Listener listener) {
  const auto subscription=++nextSubscription;
  listeners.add(subscription,std::move(listener));
  return subscription;
  }

uint64_t ChunkResidency::subscribeFocus(FocusListener listener) {
  const auto subscription=++nextSubscription;
  focusListeners.add(subscription,std::move(listener));
  return subscription;
  }

uint64_t ChunkResidency::subscribeView(FocusListener listener) {
  const auto subscription=++nextSubscription;
  viewListeners.add(subscription,std::move(listener));
  return subscription;
  }

void ChunkResidency::unsubscribe(uint64_t subscription) {
  if(listeners.remove(subscription))
    return;
  if(focusListeners.remove(subscription))
    return;
  viewListeners.remove(subscription);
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
