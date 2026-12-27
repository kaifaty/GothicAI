#include "world.h"
#include "worldsound.h"
#include "worldobjects.h"

#include "game/gamehost.h"
#include "game/gamerules.h"
#include "game/globaleffects.h"
#include "game/rpgvocabulary.h"
#include "gameservices.h"
#include "graphics/effect.h"
#include "graphics/mdlvisual.h"
#include "graphics/mesh/protomesh.h"
#include "graphics/pfx/gpuparticles.h"
#include "graphics/pfx/particlefx.h"
#include "graphics/pfx/pfxobjects.h"
#include "graphics/visualfx.h"
#include "graphics/worldview.h"
#include "physics/dynamicworld.h"
#include "physics/physicsnoise.h"
#include "resources.h"
#include "settings.h"
#include "utils/string_frm.h"
#include "world/benchhooks.h"
#include "world/bullet.h"
#include "world/objects/globalfx.h"
#include "world/objects/interactive.h"
#include "world/objects/item.h"
#include "world/objects/npc.h"
#include "world/objects/pfxemitter.h"
#include "world/objects/sound.h"
#include "world/records/itemrecord.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <memory>
#include <string>
#include <string_view>
#include <utility>

namespace {

const char* materialTag(ItemMaterial src) {
  switch(src) {
    case ItemMaterial::MAT_WOOD:
      return "WO";
    case ItemMaterial::MAT_STONE:
      return "ST";
    case ItemMaterial::MAT_METAL:
      return "ME";
    case ItemMaterial::MAT_LEATHER:
      return "LE";
    case ItemMaterial::MAT_CLAY:
      return "CL";
    case ItemMaterial::MAT_GLAS:
      return "GL";
    case ItemMaterial::MAT_COUNT:
      return "UD";
    }
  return "UD";
  }

const char* materialTag(asset::MaterialGroup src) {
  switch(src) {
    case asset::MaterialGroup::UNDEFINED:
    case asset::MaterialGroup::NONE:
      return "UD";
    case asset::MaterialGroup::METAL:
      return "ME";
    case asset::MaterialGroup::STONE:
      return "ST";
    case asset::MaterialGroup::WOOD:
      return "WO";
    case asset::MaterialGroup::EARTH:
      return "EA";
    case asset::MaterialGroup::WATER:
      return "WA";
    case asset::MaterialGroup::SNOW:
      return "SA"; // sand?
    case asset::MaterialGroup::CLAY:
      return "CL";
    }
  return "UD";
  }

}

void World::runEffect(Effect&& e) {
  wobj().runEffect(std::move(e));
  }

void World::stopEffect(const VisualFx& root) {
  auto* vfx = &root;
  while(vfx!=nullptr) {
    globFx->stopEffect(*vfx);
    vfx = vfx->emFXCreate;
    }
  wobj().stopEffect(root);
  }

GlobalFx World::addGlobalEffect(std::string_view what, uint64_t len, const std::string* argv, size_t argc) {
  return globFx->startEffect(what,len,argv,argc);
  }

MeshObjects::Mesh World::addView(std::string_view visual) const {
  return addView(visual,0,0,0);
  }

MeshObjects::Mesh World::addView(std::string_view visual, int32_t headTex, int32_t teetTex, int32_t bodyColor) const {
  if(Resources::isHeadless()) {
    if(auto mesh=Resources::loadMesh(visual))
      return MeshObjects::Mesh(cpuObjects,*mesh,headTex,teetTex,bodyColor,false);
    return MeshObjects::Mesh();
    }
  return view()->addView(visual,headTex,teetTex,bodyColor);
  }

MeshObjects::Mesh World::addView(const ItemRecord& itm) {
  if(Resources::isHeadless())
    return addView(itm.visual,itm.material,0,itm.material);
  return view()->addView(itm.visual,itm.material,0,itm.material);
  }

MeshObjects::Mesh World::addView(const ProtoMesh* visual) {
  if(Resources::isHeadless())
    return visual!=nullptr ? MeshObjects::Mesh(cpuObjects,*visual,0,0,0,false) : MeshObjects::Mesh();
  return view()->addView(visual);
  }

MeshObjects::Mesh World::addAtachView(const ProtoMesh::Attach& visual, const int32_t version) {
  if(Resources::isHeadless())
    return MeshObjects::Mesh(cpuObjects,visual,version,false);
  return view()->addAtachView(visual,version);
  }

MeshObjects::Mesh World::addStaticView(const ProtoMesh* visual, bool staticDraw) {
  if(Resources::isHeadless())
    return visual!=nullptr ? MeshObjects::Mesh(cpuObjects,*visual,0,0,0,staticDraw) : MeshObjects::Mesh();
  return view()->addStaticView(visual,staticDraw);
  }

MeshObjects::Mesh World::addStaticView(std::string_view visual) {
  if(Resources::isHeadless())
    return addStaticView(Resources::loadMesh(visual),true);
  return view()->addStaticView(visual);
  }

MeshObjects::Mesh World::addDecalView(const asset::VisualDecal& decal) {
  if(Resources::isHeadless())
    return MeshObjects::Mesh();
  return view()->addDecalView(decal);
  }

LightGroup::Light World::addLight(const asset::LightPreset& preset) {
  if(Resources::isHeadless())
    return LightGroup::Light();
  return view()->addLight(preset, tickCount());
  }

LightGroup::Light World::addLight(std::string_view preset) {
  if(Resources::isHeadless())
    return LightGroup::Light();
  return view()->addLight(preset, tickCount());
  }

AiOuputPipe *World::openDlgOuput(Npc &player, Npc &npc) {
  return GameHost::inst().openDlgOuput(player,npc);
  }

void World::aiOutputSound(Npc &player, std::string_view msg) {
  wsound->aiOutput(player.position(),msg);
  }

bool World::isInDialog() const {
  return GameHost::inst().isInDialog();
  }

void World::applySpellImpact(int32_t spellId, const Tempest::Vec3& point, Npc* caster, Npc* target) {
  using namespace Tempest;
  if(!Settings::physicsFlags().spellPhysics)
    return;
  const auto kind = rules().physicalSpell(spellId);
  const bool wind = kind==::PhysicalSpell::WindFist;
  if(!wind && kind!=::PhysicalSpell::Fireball)
    return;
  if(wind && caster==nullptr)
    return;
  const Vec3 center = wind ? caster->collosionCenter() : point;
  const float radius = wind ? 1000.f : 400.f;
  auto forward = point-center;
  if(forward.length()<1.e-3f && caster!=nullptr)
    forward = Vec3(std::cos(caster->rotationRad()),0,std::sin(caster->rotationRad()));
  if(forward.length()>1.e-3f)
    forward = Vec3::normalize(forward);
  auto clearPath = [&](const Vec3& to) {
    const auto delta = to-center;
    if(delta.length()<4.f)
      return true;
    const auto hit = physic()->ray(center+Vec3::normalize(delta)*2.f,to);
    return !hit.hasCol || (hit.v-to).length()<8.f;
    };
  auto impulseAt = [&](const Vec3& to, bool testOcclusion=true) {
    const auto delta = to-center;
    const float distance = delta.length();
    if(distance>=radius || (testOcclusion && !clearPath(to)))
      return Vec3();
    const auto radial = distance>1.e-3f ? delta/distance : Vec3(0,1,0);
    if(wind && Vec3::dotProduct(radial,forward)<0.819152f) // 35 degree cone
      return Vec3();
    const float falloff = 1.f-distance/radius;
    auto direction = wind ? forward+Vec3(0,0.35f,0) : radial+Vec3(0,0.35f,0);
    return Vec3::normalize(direction)*((wind ? 450.f : 300.f)*falloff);
    };
  size_t npcHits = 0, itemHits = 0;
  detectNpc(center,radius,[&](Npc& npc) {
    if(&npc==caster || (wind && &npc!=target))
      return;
    const auto impulse = impulseAt(npc.collosionCenter());
    // A heavy creature resists this finite wind impulse. The threshold is a
    // delta velocity, so object scale and species mass use the same rule.
    if(impulse.quadLength()<=0.f || (wind && impulse.length()/npc.physicsMass()<1.f))
      return;
    if(!npc.addSpellImpulse(impulse,true,caster))
      return;
    ++npcHits;
    if(Bench::isActive()) {
      const auto who = Bench::who(&npc);
      char buf[256];
      std::snprintf(buf,sizeof(buf),"spell physics %s %.*s mass %.9g impulse %.9g %.9g %.9g",
                    wind ? "wind" : "fireball",int(who.size()),who.data(),double(npc.physicsMass()),
                    double(impulse.x),double(impulse.y),double(impulse.z));
      Bench::note(buf);
      }
    });
  detectItem(center,radius,[&](Item& item) {
    const auto impulse = impulseAt(item.midPosition());
    if(impulse.quadLength()>0.f && item.addSpellImpulse(impulse,caster))
      ++itemHits;
    });
  const auto vobHits = physic()->applyMovableVobImpulse(center,radius,[&](const Vec3& to, float mass) {
    auto impulse = impulseAt(to,false);
    // Small vessels should scatter through the room. The same finite blast
    // impulse as furniture would launch a light cup at kilometres per second.
    const float limit = mass*10.f; // at most 10 m/s of added velocity
    const float length = impulse.length();
    if(length>limit)
      impulse *= limit/length;
    return impulse;
    },caster);
  if(Bench::isActive()) {
    char buf[256];
    std::snprintf(buf,sizeof(buf),"spell physics impact id %d at %.9g %.9g %.9g npc %zu items %zu vobs %zu",
                  spellId,double(point.x),double(point.y),double(point.z),npcHits,itemHits,vobHits);
    Bench::note(buf);
    }
  }

void World::startSpellField(int32_t spellId, const Tempest::Vec3& point, Npc* caster, Npc* target) {
  if(!Settings::physicsFlags().spellPhysics ||
     rules().physicalSpell(spellId)!=::PhysicalSpell::Whirlwind)
    return;
  const int seconds = rules().whirlwindDuration();
  if(spellFields.size()>=16)
    spellFields.erase(spellFields.begin());
  spellFields.push_back({point,caster,target,tickCount()+uint64_t(seconds)*1000,spellId});
  if(Bench::isActive()) {
    char buf[192];
    std::snprintf(buf,sizeof(buf),"spell physics field start id %d at %.9g %.9g %.9g duration %d",
                  spellId,double(point.x),double(point.y),double(point.z),seconds);
    Bench::note(buf);
    }
  }

void World::tickSpellFields(uint64_t dt) {
  using namespace Tempest;
  if(!Settings::physicsFlags().spellPhysics) {
    spellFields.clear();
    return;
    }
  for(auto i=spellFields.begin();i!=spellFields.end();) {
    if(tickCount()<i->until) {
      ++i;
      continue;
      }
    if(Bench::isActive()) {
      char buf[192];
      std::snprintf(buf,sizeof(buf),"spell physics field end id %d at %.9g %.9g %.9g",i->spellId,
                    double(i->center.x),double(i->center.y),double(i->center.z));
      Bench::note(buf);
      }
    i = spellFields.erase(i);
    }
  const float seconds = float(std::min<uint64_t>(dt,50))*0.001f;
  if(seconds<=0.f)
    return;
  for(const auto& field:spellFields) {
    auto* caster = wobj().validateNpc(field.caster);
    auto impulseAt = [&](const Vec3& position) {
      const auto r = position-field.center;
      const float distance = Vec3(r.x,0,r.z).length();
      if(distance>=350.f || r.y>400.f || r.y< -100.f)
        return Vec3();
      const auto from = field.center+Vec3(0,75,0);
      if(physic()->ray(from,position+Vec3(0,30,0)).hasCol)
        return Vec3();
      const float falloff = 1.f-distance/350.f;
      // World-space force in newtons: lift loses strength above the vortex,
      // while the horizontal component turns inward and around its centre.
      const Vec3 force(-r.z*4.f-r.x*2.f+80.f,
                       std::clamp(1800.f-r.y*6.f,-750.f,1800.f),
                       r.x*4.f-r.z*2.f);
      return force*(seconds*falloff);
      };
    detectNpc(field.center,550.f,[&](Npc& npc) {
      if(&npc==field.target && &npc!=field.caster)
        npc.addSpellImpulse(impulseAt(npc.position()),false,caster);
      });
    detectItem(field.center,550.f,[&](Item& item) {
      const auto impulse = impulseAt(item.position());
      if(impulse.quadLength()>0.f)
        item.addSpellImpulse(impulse,caster);
      });
    }
  }

Bullet& World::shootSpell(const Item &itm, const Npc &npc, Npc *target) {
  Tempest::Vec3   dir     = {1.f,0.f,0.f};
  auto            pos     = npc.collosionCenter();
  const VisualFx* vfx     = rules().spellVfx(itm.spellId());
  float           tgRange = vfx==nullptr ? 0 : vfx->emTrjTargetRange;

  if(target!=nullptr) {
    auto tgPos = target->collosionCenter();
    if(vfx!=nullptr && !vfx->emTrjOriginNode.empty()) {
      pos = npc.mapBone(vfx->emTrjOriginNode);
      }
    if(vfx!=nullptr && !vfx->emTrjTargetNode.empty()) {
      tgPos = target->mapBone(vfx->emTrjTargetNode);
      }
    dir = tgPos-pos;
    } else {
    float a = npc.rotationRad();
    dir.x = std::cos(a);
    dir.z = std::sin(a);
    pos  = npc.mapWeaponBone();
    }

  auto& b = wobj().shootBullet(itm, pos, dir, tgRange, DynamicWorld::spellSpeed);
  b.setTarget(target);
  return b;
  }

Tempest::Vec3 World::bulletVelocity(const Tempest::Vec3& from, const Tempest::Vec3& to) {
  Tempest::Vec3 dir = to - from;

  float lxz   = std::sqrt(dir.x*dir.x+0*0+dir.z*dir.z);
  float speed = DynamicWorld::bulletSpeed;
  float t     = lxz/speed;

  dir/=t;
  dir.y += 0.5f*DynamicWorld::gravity*t;
  return dir;
  }

Bullet& World::shootBullet(const Item &itm, const Npc &npc, Npc *target, const Interactive* inter) {
  Tempest::Vec3 dir = {1.f,0.f,0.f};
  auto          pos = npc.mapWeaponBone();

  if(target!=nullptr) {
    dir = bulletVelocity(pos,target->collosionCenter());
    } else
  if(inter!=nullptr) {
    dir = bulletVelocity(pos,inter->position());
    } else {
    float a = npc.rotationRad();
    dir.x = std::cos(a);
    dir.z = std::sin(a);
    }

  auto& b = wobj().shootBullet(itm, pos, dir, 0, DynamicWorld::bulletSpeed);
  b.setTarget(target);
  return b;
  }

Bullet& World::shootArrow(const Item& itm, const Tempest::Vec3& pos, const Tempest::Vec3& dir, float speed) {
  auto& b = wobj().shootBullet(itm, pos, dir, 0, speed);
  b.setTarget(nullptr);
  return b;
  }

bool World::hasActiveProjectileFrom(const Npc& npc) const {
  return wobj().hasActiveProjectileFrom(npc);
  }

void World::sendPassivePerc(Npc &self, Npc &other, int32_t perc) {
  wobj().sendPassivePerc(self,other,nullptr,nullptr,perc);
  }

void World::sendPassivePerc(Npc& self, Npc& other, Npc& victim, int32_t perc, std::shared_ptr<HeroDeed> deed) {
  wobj().sendPassivePerc(self,other,&victim,nullptr,perc,std::move(deed));
  }

void World::sendPassivePerc(Npc& self, Npc& other, Npc& victim, Item& item, int32_t perc) {
  wobj().sendPassivePerc(self,other,&victim,&item,perc);
  }

void World::sendPassivePerc(Npc &self, Npc &other, Item& item, int32_t perc, std::shared_ptr<HeroDeed> deed) {
  wobj().sendPassivePerc(self,other,nullptr,&item,perc,std::move(deed));
  }

void World::sendImmediatePerc(Npc& self, Npc& other, Npc& victim, int32_t perc) {
  wobj().sendImmediatePerc(self,other,victim,nullptr,perc);
  }

void World::sendImmediatePerc(Npc& self, Npc& other, Npc& victim, Item& item, int32_t perc) {
  wobj().sendImmediatePerc(self,other,victim,&item,perc);
  }

Sound World::addWeaponHitEffect(Npc& src, const Bullet* srcArrow, Npc& reciver) {
  auto p0 = src.centerPosition();
  auto p1 = reciver.centerPosition();

  Tempest::Matrix4x4 pos;
  pos.identity();
  pos.translate((p0+p1)*0.5f);

  const char* armor = "FL";
  if(auto a = reciver.currentArmor()) {
    auto m = ItemMaterial(a->handle().material);
    // NOTE: in vanilla only those sfx are defined for armor
    if(m==ItemMaterial::MAT_METAL || m==ItemMaterial::MAT_WOOD)
      armor = materialTag(m);
    }

  if(srcArrow!=nullptr && !srcArrow->isSpell()) {
    auto m = ItemMaterial(srcArrow->itemMaterial());
    return addHitEffect(materialTag(m),armor,"IAM",pos);
    }

  if(auto w = src.inventory().activeWeapon()) {
    auto m = ItemMaterial(w->handle().material);
    return addHitEffect(materialTag(m),armor,"IAM",pos);
    }

  if(src.isMonster())
    return addHitEffect("JA",armor,"MAM",pos); else
    return addHitEffect("FI",armor,"MAM",pos);
  }

Sound World::addLandHitEffect(ItemMaterial src, asset::MaterialGroup reciver, const Tempest::Matrix4x4& pos) {
  // IHI - item hits item
  // IHL - Item hits Level
  return addHitEffect(materialTag(src),materialTag(reciver),"IHL",pos);
  }

void World::emitPhysicsNoise(const PhysicsNoise& noise) {
  // Gothic has no CS_IHL_CL_* instances. Its existing clay contact samples are
  // named for the reverse pair (wood/metal/stone hitting clay).
  const auto surface = noise.surface==asset::MaterialGroup::UNDEFINED || noise.surface==asset::MaterialGroup::NONE ?
                       "ST" : materialTag(noise.surface);
  const auto claySurface = noise.surface==asset::MaterialGroup::WOOD ? "WO" :
                           noise.surface==asset::MaterialGroup::METAL ? "ME" : "ST";
  const bool splash = noise.surface==asset::MaterialGroup::WATER;
  // Reuse the native splash sample already used by MoveAlgo::emitWaterSplash.
  std::string name = splash ? "CS_INTRO_WATERSPLASH.WAV" :
                     noise.material==MAT_CLAY ? std::string("CS_IHL_")+claySurface+"_CL.wav" :
                                               std::string("CS_IHL_")+materialTag(noise.material)+'_'+surface;
  auto sound = Sound(*this,Sound::T_Regular,name,noise.position,noise.radius,false);
  // Some Gothic installations reference clay samples without shipping them.
  // Reuse the existing vessel impact in that case, keeping the event's material.
  if(sound.isEmpty() && noise.material==MAT_CLAY && !splash) {
    name = std::string("CS_IHL_GL_")+surface;
    sound = Sound(*this,Sound::T_Regular,name,noise.position,noise.radius,false);
    }
  sound.setVolume(sound.volume()*noise.volume);
  sound.play();
  if(Bench::isActive() || Bench::isPhysicsNoiseDebug())
    Bench::physicsNoise(noise,name,!sound.isEmpty());
  if(wview!=nullptr && noise.what.size()>=6 && noise.what.compare(noise.what.size()-6, 6, " break")==0) {
    wview->emitBreakDebris(noise.position, noise.surface, noise.impulse);
    if(noise.what.size()>=12 && noise.what.compare(noise.what.size()-12, 12, " frost break")==0)
      wview->emitGpuParticles(GpuPfx::preset(GpuPfx::Kind::DebrisIce, noise.position + Tempest::Vec3(0.f, 18.f, 0.f), 84u));
    else if(noise.what.size()>=11 && noise.what.compare(noise.what.size()-11, 11, " burn break")==0)
      wview->emitGpuParticles(GpuPfx::preset(GpuPfx::Kind::Embers, noise.position + Tempest::Vec3(0.f, 20.f, 0.f), 48u));
    }
  wobj().emitPhysicsNoise(noise);
  }

Sound World::addWeaponBlkEffect(ItemMaterial src, ItemMaterial reciver, const Tempest::Matrix4x4& pos) {
  // IAI - item attacks item
  return addHitEffect(materialTag(src),materialTag(reciver),"IAI",pos);
  }

Sound World::addHitEffect(std::string_view src, std::string_view dst, std::string_view scheme, const Tempest::Matrix4x4& pos) {
  Tempest::Vec3 pos3;
  pos.project(pos3);

  string_frm sound("CS_",scheme,'_',src,'_',dst);
  auto ret = Sound(*this,::Sound::T_Regular,sound,pos3,2500.f,false);

  string_frm buf("CPFX_",scheme,'_',src,'_',dst);
  if(GameServices::inst().loadParticleFx(buf,true)==nullptr) {
    if(dst=="ME")
      buf = string_frm("CPFX_",scheme,"_METAL");
    else if(dst=="WO")
      buf = string_frm("CPFX_",scheme,"_WOOD");
    else if(dst=="ST")
      buf = string_frm("CPFX_",scheme,"_STONE");
    else
      return ret;
    }
  if(GameServices::inst().loadParticleFx(buf,true)==nullptr)
    return ret;

  Effect e(PfxEmitter(*this,buf),"");
  e.setObjMatrix(pos);
  e.setActive(true);
  runEffect(std::move(e));
  return ret;
  }

bool World::isInSfxRange(const Tempest::Vec3& pos,float margin) const {
  return wsound->isInListenerRange(pos,WorldSound::talkRange+margin);
  }

bool World::isInPfxRange(const Tempest::Vec3& p) const {
  if(Resources::isHeadless() && hasHeadlessViewer)
    return (headlessViewer-p).quadLength()<PfxObjects::viewRage*PfxObjects::viewRage;
  if(Resources::isHeadless())
    return true; // Effects may carry gameplay collision/perception callbacks.
  return wview->isInPfxRange(p);
  }

void World::addDlgSound(std::string_view s, const Tempest::Vec3& pos, float range, uint64_t& timeLen,
                        std::shared_ptr<LipSync::Track>* voice) {
  auto sfx = wsound->addDlgSound(s,pos,range,timeLen,voice);
  sfx.play();
  }

void World::animationPfx(const Animation::MdsParticleEffect& p, MdlVisual& visual, bool inPfxRange) {
  if(p.pfxStop) {
    visual.stopEffect(p.index);
    }
  else if(!p.name.empty()) {
    if(p.name==visual.mutedPfx())
      return;
    // a looped one (FIRE_HOT of the forge) emits and lives until its stop, its slot's next effect, its object's rest
    // or its visual's end; the others live their own time (docs/map/engine.md). Far a looped one starts too: it burns
    // when the viewer comes, its emitter makes no particles out of range. Its particles' own light (particles.d
    // "light") goes with it. Its particles' "node" puts it on that node of the object instead of the event's (a
    // forge's fire on its still root, not on the bone the bellows toss)
    const auto* decl = GameServices::inst().loadParticleFx(p.name);
    const bool  loop = decl!=nullptr && decl->ppsIsLooping;
    if(!inPfxRange && !loop)
      return;
    Effect e(*this,decl,decl!=nullptr && !decl->node.empty() ? std::string_view(decl->node) : std::string_view(p.position));
    e.setActive(true);
    e.setLooped(loop);
    visual.startEffect(*this,std::move(e),p.index,false,loop);
    }
  }
