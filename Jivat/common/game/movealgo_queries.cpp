#include "movealgo.h"
#include "game/gamerules.h"
#include "graphics/bodywetness.h"

#include "physics/dynamicworld.h"
#include "world/objects/npc.h"
#include "world/world.h"
#include "settings.h"
#include "world/simhooks.h"

#include <algorithm>
#include <cmath>
#include <limits>

bool MoveAlgo::testSlide(const Tempest::Vec3& pos, DynamicWorld::CollisionTest& out) const {
  // check ground
  const auto norm = normalRay(pos);
  return testSlide(pos, norm, out);
  }

bool MoveAlgo::testSlide(const Tempest::Vec3& pos, const Tempest::Vec3& norm, DynamicWorld::CollisionTest& out) const {
  const float slideBegin = std::min(slideAngle(), 1.f);
  const float slideEnd   = slideAngle2();

  out.normal = norm;

  if(!(slideEnd<norm.y && norm.y<slideBegin)) {
    return false;
    }

  const auto tangent = Tempest::Vec3::crossProduct(norm, Tempest::Vec3(0,1,0));
  const auto slide   = Tempest::Vec3::crossProduct(norm, tangent);

  if(!npc.testMove(pos+slide*gravity*0.15f))
    return false;
  return true;
  }

namespace {

MoveAlgo::NavTolerances& activeNavTolerances() {
  static MoveAlgo::NavTolerances t{};
  return t;
  }

uint64_t& navTolerancesGen() {
  static uint64_t gen = 1;
  return gen;
  }

} // namespace

void MoveAlgo::setNavTolerances(const NavTolerances& t) {
  activeNavTolerances() = t;
  ++navTolerancesGen();
  }

void MoveAlgo::resetNavTolerances() {
  activeNavTolerances() = NavTolerances{};
  ++navTolerancesGen();
  }

const MoveAlgo::NavTolerances& MoveAlgo::navTolerances() {
  return activeNavTolerances();
  }

const MoveAlgo::GuildCache& MoveAlgo::guildMetrics() const {
  const auto gl  = npc.guild();
  const auto gen = navTolerancesGen();
  if(guildCache.guild!=gl || guildCache.navGen!=gen) {
    const auto& g = npc.world().rules().guildVal();
    const auto& nt = activeNavTolerances();
    constexpr float k = float(M_PI)/180.f;
    const float stp = nt.maxStepHeightCm>0.f ? nt.maxStepHeightCm : float(g.step_height[gl]);
    const float slideDeg = nt.maxSlideAngleDeg>0.f ? nt.maxSlideAngleDeg : float(g.slide_angle[gl]);
    guildCache.guild          = gl;
    guildCache.navGen         = gen;
    guildCache.stepHeight     = stp>0.f ? stp : 50.f;
    guildCache.slideAngle     = std::sin((90.f-slideDeg)*k);
    guildCache.slideAngle2    = std::sin(float(g.slide_angle2[gl])*k);
    guildCache.maxSlope       = std::acos(std::clamp(guildCache.slideAngle,0.f,1.f));
    guildCache.waterKnee      = float(g.water_depth_knee[gl]);
    guildCache.waterChest     = float(g.water_depth_chest[gl]);
    guildCache.falldownHeight = nt.ledgeDropCm>0.f ? nt.ledgeDropCm : float(g.falldown_height[gl]);
    guildCache.flyOverWater   = g.water_depth_chest[gl]==flyOverWaterHint &&
                                g.water_depth_knee [gl]==flyOverWaterHint;
    }
  return guildCache;
  }

float MoveAlgo::stepHeight() const {
  return guildMetrics().stepHeight;
  }

bool MoveAlgo::isEdgeMoveBlocked(const Tempest::Vec3& modelDirection) const {
  if(!npc.isPlayer() || npc.isDown() || (flags!=Run && flags!=Slide) || npc.bodyStateMasked()==BS_JUMP)
    return false;
  const auto weapon = npc.weaponState();
  if(weapon!=WeaponState::Bow && weapon!=WeaponState::CBow)
    return false;

  Tempest::Vec3 dir;
  applyRotation(dir,modelDirection);
  dir.y = 0;
  const float len = dir.length();
  if(len==0.f)
    return false;

  const auto pos = npc.position();
  // Less than 2 mm of an independent 2 cm probe can pass: the guard is holding this direction.
  // Rechecking geometry lets retreating, strafing or turning away resume without a stale blocked flag.
  return edgeMoveFraction(pos,pos+dir*(2.f/len))<0.1f;
  }

MoveAlgo::EdgeProbe MoveAlgo::edgeAhead(const Tempest::Vec3& direction, float range) const {
  static constexpr float maxDrop = 100.f;
  static constexpr float step = 10.f;
  const float len = std::sqrt(direction.x*direction.x+direction.z*direction.z);
  if(len==0.f || range<=0.f)
    return {};
  const Tempest::Vec3 dir(direction.x/len,0,direction.z/len);
  const auto from = npc.position();
  const float up = stepHeight()+eps;
  auto floor = [&](float distance, float height) {
    const auto point = from+dir*distance;
    return npc.world().physic()->landRay({point.x,height+up,point.z});
    };
  auto r = floor(0,from.y);
  if(!r.hasCol)
    return {};

  // Match edgeMoveFraction: follow each supported surface, so a continuous hill is not an edge.
  float lo = 0, height = r.v.y;
  for(float distance=std::min(step,range);; distance=std::min(distance+step,range)) {
    r = floor(distance,height);
    if(!r.hasCol || height-r.v.y>maxDrop) {
      const float drop = r.hasCol ? height-r.v.y : std::numeric_limits<float>::infinity();
      float hi = distance;
      for(int i=0;i<8;++i) {
        const float mid = (lo+hi)*0.5f;
        const auto q = floor(mid,height);
        if(q.hasCol && height-q.v.y<=maxDrop)
          lo = mid; else
          hi = mid;
        }
      return {true,lo,drop,height};
      }
    if(distance>=range)
      return {};
    lo = distance;
    height = r.v.y;
    }
  }

float MoveAlgo::edgeMoveFraction(const Tempest::Vec3& from, const Tempest::Vec3& to) const {
  static constexpr float margin  = 30.f;
  static constexpr float maxDrop = 100.f;
  static constexpr float step    = 10.f;

  const auto  dp   = to-from;
  const float dist = std::sqrt(dp.x*dp.x+dp.z*dp.z);
  if(dist==0.f)
    return 1.f;

  const float up = stepHeight()+eps;
  auto floor = [&](float d, float height) {
    const auto p = from+dp*(d/dist);
    return npc.world().physic()->landRay({p.x,height+up,p.z});
    };
  auto r = floor(0,from.y);
  if(!r.hasCol)
    return 1.f;

  // Follow the surface rather than comparing its height with the hero: small steps and continuous
  // slopes stay traversable. Probe beyond the actual move to leave room before a dangerous drop.
  float lo = 0, height = r.v.y;
  const float end = dist+margin;
  for(float d=std::min(step,end);; d=std::min(d+step,end)) {
    r = floor(d,height);
    if(!r.hasCol || height-r.v.y>maxDrop) {
      float hi = d;
      for(int i=0; i<8; ++i) {
        const float mid = (lo+hi)*0.5f;
        const auto  q   = floor(mid,height);
        if(q.hasCol && height-q.v.y<=maxDrop)
          lo = mid; else
          hi = mid;
        }
      return std::clamp((lo-margin)/dist,0.f,1.f);
      }
    if(d>=end)
      return 1.f;
    lo     = d;
    height = r.v.y;
    }
  }

float MoveAlgo::slideAngle() const {
  return guildMetrics().slideAngle;
  }

float MoveAlgo::slideAngle2() const {
  return guildMetrics().slideAngle2;
  }

float MoveAlgo::waterDepthKnee() const {
  return guildMetrics().waterKnee;
  }

float MoveAlgo::waterDepthChest() const {
  return guildMetrics().waterChest;
  }

float MoveAlgo::falldownHeight() const {
  return guildMetrics().falldownHeight;
  }

bool MoveAlgo::canFlyOverWater() const {
  return guildMetrics().flyOverWater;
  }

bool MoveAlgo::canFallByGravity() const {
  return falldownHeight()!=9999;
  }

bool MoveAlgo::checkLastBounce() const {
  uint64_t ticks = npc.world().tickCount();
  return lastBounce<ticks;
  }

float MoveAlgo::waterRay(const Tempest::Vec3& pos) const {
  const auto epoch=npc.world().physic()->streamedGeometryEpoch();
  const auto live=npc.world().physic()->waterRevision(pos);
  if(cacheW.streamedEpoch!=epoch || cacheW.liveRevision!=live || std::fabs(cacheW.x-pos.x)>eps || std::fabs(cacheW.y-pos.y)>eps || std::fabs(cacheW.z-pos.z)>eps) {
    const float stp = stepHeight();
    if(movePrefetch!=nullptr && movePrefetch->hasWater &&
       movePrefetch->epoch==npc.world().physic()->geometryEpoch() &&
       movePrefetch->waterPos==pos && movePrefetch->waterStepHeight==stp) {
      static_cast<DynamicWorld::RayWaterResult&>(cacheW) = movePrefetch->water;
      } else {
      static_cast<DynamicWorld::RayWaterResult&>(cacheW) = npc.world().physic()->waterRay(pos, stp);
      }
    cacheW.x = pos.x;
    cacheW.y = pos.y;
    cacheW.z = pos.z;
    cacheW.streamedEpoch=epoch;
    cacheW.liveRevision=live;
    }
  if(!std::isfinite(cacheW.wdepth))
    return cacheW.wdepth;
  npc.world().physic()->askWater(pos);
  if(cacheW.wdepth-pos.y>BodyWetness::MinDepthCm)
    npc.touchWater();
  // Feet on the bottom use the stable shoreline. A passing crest must
  // not toggle the jump key between climbing and diving.
  if(flags!=Swim && flags!=Dive)
    return cacheW.wdepth;
  const auto* physics=npc.world().physic();
  const Tempest::Vec3 surface(pos.x,cacheW.wdepth,pos.z);
  const float wave=physics->waveHeight(surface);
  // Downward flow depresses a swimmer's buoyant equilibrium, without
  // changing the waterline or triggering a dive.
  const float push=flags==Swim ? std::clamp(-physics->waterVelocityAt(surface,surface.y).velocityMs.y*2.f,0.f,18.f) : 0.f;
  return cacheW.wdepth+wave-push;
  }

float MoveAlgo::immersion() const {
  if(flags==Swim || flags==Dive)
    return 1.f;
  if(flags!=InWater)
    return 0.f;
  const auto pos = npc.position();
  return std::clamp((waterRay(pos)-pos.y)/std::max(1.f,waterDepthChest()),0.f,1.f);
  }

float MoveAlgo::waterLevel() const {
  return waterRay(npc.position());
  }

float MoveAlgo::wadingDepth() const {
  // The water its last step already asked for: a standing or a dry character casts no ray.
  if(!std::isfinite(cacheW.wdepth))
    return 0.f;
  const auto pos = npc.position();
  if(std::fabs(cacheW.x-pos.x)>50.f || std::fabs(cacheW.z-pos.z)>50.f)
    return 0.f;
  return std::max(0.f,cacheW.wdepth-pos.y);
  }

void MoveAlgo::rayMain(const Tempest::Vec3& pos) const {
  const auto* physic = npc.world().physic();
  const uint64_t geomEpoch = physic->geometryEpoch();
  const uint64_t landEpoch = physic->landscapeStaticEpoch();
  const float threshold = npc.physic.groundOffset() + 1.f;
  const float dy = fallSpeed.y<0 ? 0.f : threshold+100.f; // 1 meter extra offset (0 = whole world)
  const bool sameFrameHit = cache.geomEpoch==geomEpoch &&
                            std::fabs(cache.x-pos.x)<=eps && std::fabs(cache.y-pos.y)<=eps && std::fabs(cache.z-pos.z)<=eps;
  if(sameFrameHit)
    return;
  const float yTop = pos.y + threshold;
  const float yBot = dy==0.f ? -1.e9f : yTop - dy;
  const bool crossFrameHit = cache.epoch==landEpoch && cache.dy==dy &&
                             cache.x==pos.x && cache.y==pos.y && cache.z==pos.z &&
                             !physic->overlapsMovedLandscape(pos.x,yTop,yBot,pos.z);
  if(crossFrameHit) {
    // Restore landRay's normal in case tickCharacterVirtual overwrote cache.n with moved.groundNormal.
    cache.n = cache.rayN;
    cache.geomEpoch = geomEpoch;
    return;
    }
  if(movePrefetch!=nullptr && movePrefetch->hasLand &&
     movePrefetch->epoch==geomEpoch &&
     movePrefetch->landPos==pos && movePrefetch->landDy==dy) {
    static_cast<DynamicWorld::RayLandResult&>(cache) = movePrefetch->land;
    } else {
    const auto  spos = Tempest::Vec3(pos.x, yTop, pos.z);
    static_cast<DynamicWorld::RayLandResult&>(cache) = physic->landRay(spos,dy);
    }
  cache.x         = pos.x;
  cache.y         = pos.y;
  cache.z         = pos.z;
  cache.dy        = dy;
  cache.rayN      = cache.n;
  cache.epoch     = landEpoch;
  cache.geomEpoch = geomEpoch;
  }

bool MoveAlgo::prefetchMoveQueries(uint64_t dt, MovePrefetch& out) const {
  out.world.valid = false;
  out.hasLand = false;
  out.hasWater = false;
  if(flags!=Run || npc.isPlayer() || npc.usesSimplifiedMovement() ||
     npc.isDown() || npc.bodySuspended() || npc.interactive()!=nullptr ||
     npc.spellFrozen() || npc.spellWhirling() || npc.isMeleeStunned() ||
     npc.isMeleeCharging() || !npc.physic.hasBody() || !npc.physic.isEnabled())
    return false;
  const auto* hero = npc.world().player();
  const bool human = npc.isHuman();
  const bool cvEnabled = human ? Settings::physicsFlags().npcCharacterVirtual :
                                 Settings::physicsFlags().monsterCharacterVirtual &&
                                 Settings::physicsFlags().allowsMonsterCharacterVirtual(false,canFlyOverWater());
  if(SimHooks::navDemosForceCharacterVirtual(npc) && human)
    return false;
  if(MeleeFighter::keepPhysics(cvEnabled,hero!=nullptr,npc.isMeleeFighter(),npcVirtualInRange,
                               hero!=nullptr ? npc.qDistTo(*hero) : 0.f))
    return false;
  const auto* physic = npc.world().physic();
  if(physic==nullptr)
    return false;

  const auto pos0 = npc.position();
  float predAngle = npc.rotation();
  const uint64_t now = npc.world().tickCount();
  const bool waitMove = npc.waitTime>=now || npc.aniWaitTime>=now || npc.outWaitTime>now;
  if(!waitMove && npc.go2.flag!=Npc::GT_No && npc.go2.flag!=Npc::GT_Flee && checkLastBounce()) {
    if(npc.isRotationAllowed()) {
      const auto target = npc.go2.target();
      const auto dpos = target - pos0;
      if(dpos.x!=0.f || dpos.z!=0.f) {
        const float step = float(npc.world().rules().guildVal().turn_speed[npc.guild()])*(float(dt)/1000.f);
        const float a = Npc::angleDir(dpos.x,dpos.z);
        const float da = a - predAngle;
        const double rad = double(da)*M_PI/180.0;
        if(std::cos(rad)<=0.0)
          return false; // rotateTo calls stopWalkAnim while turning around
        if(float(std::abs(int(da)%360))<=(step*2.f)) {
          predAngle = a;
          } else {
          const auto sgn = std::sin(rad);
          if(sgn!=0.0) {
            const int rot = (sgn<0.0) ? +1 : -1;
            predAngle = predAngle - float(rot)*step;
            }
          }
        }
      }
    }

  auto dp = npc.animMoveSpeed(dt);
  if(dp!=Tempest::Vec3()) {
    Tempest::Vec3 rotated;
    rotated.y = dp.y;
    const float rot = float(predAngle*M_PI)/180.f + float(M_PI/2);
    applyRotation(rotated,dp,rot);
    rotated.x *= -mulSpeed;
    rotated.z *= -mulSpeed;
    dp = rotated;
    }
  if(!waitMove) {
    const auto clampGo2 = [&](const Tempest::Vec3& to) {
      const auto d = to - pos0;
      const float qLen = d.x*d.x + d.z*d.z;
      const float qSpeed = dp.x*dp.x + dp.z*dp.z;
      if(qSpeed>0.01f) {
        const float k = std::sqrt(std::min(qLen,qSpeed)/qSpeed);
        dp.x *= k;
        dp.z *= k;
        }
      };
    if(npc.go2.npc)
      clampGo2(npc.go2.npc->position());
    else if(npc.go2.wp)
      clampGo2(npc.go2.wp->position());
    else if(npc.go2.flag!=Npc::GT_No)
      clampGo2(npc.go2.pos);
    }

  const auto pos1 = pos0 + dp;
  const bool needLand = std::fabs(cache.x-pos1.x)>eps || std::fabs(cache.y-pos1.y)>eps || std::fabs(cache.z-pos1.z)>eps;
  const bool needWater = cacheW.streamedEpoch!=physic->streamedGeometryEpoch() ||
                         cacheW.liveRevision!=physic->waterRevision(pos1) ||
                         std::fabs(cacheW.x-pos1.x)>eps || std::fabs(cacheW.y-pos1.y)>eps || std::fabs(cacheW.z-pos1.z)>eps;
  if(dp==Tempest::Vec3() && !needLand && !needWater)
    return false;
  const auto physPos = npc.physic.position();
  const bool skipMove = std::fabs(pos1.x-physPos.x)<2.f && std::fabs(pos1.y-physPos.y)<2.f && std::fabs(pos1.z-physPos.z)<2.f;
  if(skipMove && !needLand && !needWater)
    return false;

  const uint64_t epoch = physic->geometryEpoch();
  out.epoch = epoch;

  if(!skipMove)
    npc.physic.prefetchMove(pos1,out.world);

  if(!out.world.valid || out.world.worldClear) {
    if(needLand) {
      const float threshold = npc.physic.groundOffset() + 1.f;
      const float dy = fallSpeed.y<0 ? 0.f : threshold+100.f;
      const Tempest::Vec3 spos(pos1.x,pos1.y+threshold,pos1.z);
      out.land = physic->landRay(spos,dy);
      out.landPos = pos1;
      out.landDy = dy;
      out.hasLand = true;
      }
    if(needWater) {
      const float stp = stepHeight();
      out.water = physic->waterRay(pos1,stp);
      out.waterPos = pos1;
      out.waterStepHeight = stp;
      out.hasWater = true;
      }
    }
  return out.world.valid || out.hasLand || out.hasWater;
  }

float MoveAlgo::dropRay(const Tempest::Vec3& pos, bool &hasCol) const {
  rayMain(pos);
  hasCol = cache.hasCol;
  return cache.v.y;
  }

Tempest::Vec3 MoveAlgo::normalRay(const Tempest::Vec3& pos) const {
  rayMain(pos);
  return cache.n;
  }

asset::MaterialGroup MoveAlgo::groundMaterial() const {
  const float stp = stepHeight();
  if(cacheW.wdepth+stp>cache.v.y)
    return asset::MaterialGroup::WATER;
  return cache.mat;
  }

Tempest::Vec3 MoveAlgo::groundNormal() const {
  return cache.n;
  }

std::string_view MoveAlgo::portalName() {
  return portal;
  }

std::string_view MoveAlgo::formerPortalName() {
  return formerPortal;
  }
