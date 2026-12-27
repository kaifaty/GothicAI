#include "pfxemitter.h"
#include "resources.h"
#include "loadprobe.h"

#include <Tempest/Log>

#include "graphics/worldview.h"
#include "graphics/pfx/pfxobjects.h"
#include "graphics/pfx/particlefx.h"

#include "world/world.h"
#include "world/objects/npc.h"
#include "world/voblayer.h"
#include "utils/fileext.h"
#include "gameservices.h"

using namespace Tempest;

PfxEmitter::PfxEmitter(World& world, std::string_view name)
  :PfxEmitter(world,GameServices::inst().loadParticleFx(name)) {
  }

PfxEmitter::PfxEmitter(World& world, const ParticleFx* decl) {
  if(Resources::isHeadless()) {
    cpuDecl = decl;
    cpuWorld = &world;
    return;
    }
  *this = PfxEmitter(world.view()->pfxGroup,decl);
  setBorn(world.tickCount());
  }

PfxEmitter::PfxEmitter(PfxObjects& owner, const ParticleFx* decl)
  :slot(owner,decl) {
  if(decl!=nullptr)
    for(const auto* other:decl->with)
      extra.emplace_back(owner,other);
  }

PfxEmitter::PfxEmitter(World& world, const WorldEntities::SceneEntry& vob) {
  LoadProbe::Vobs::Scope probe("pfx");
  if(FileExt::hasExt(vob.visual->name,"PFX"))
    *this=PfxEmitter(world,vob.visual->name,VobLayer::flicker(vob));
  else if(auto decal=dynamic_cast<const asset::VisualDecal*>(vob.visual.get()))
    *this=PfxEmitter(world,*decal,vob.facing,vob.bias);
  }

PfxEmitter::PfxEmitter(World& world, std::string_view name, const PfxMotion::Flicker* flicker) {
  auto decl=GameServices::inst().loadParticleFx(name);
  if(Resources::isHeadless()) {
    cpuDecl=decl;
    cpuWorld=&world;
    return;
    }
  if(decl==nullptr || decl->visMaterial.tex==nullptr)
    return;
  slot=PfxSlot(world.view()->pfxGroup,*decl,flicker);
  setBorn(world.tickCount());
  }

PfxEmitter::PfxEmitter(World& world, const asset::VisualDecal& decal, asset::SpriteAlignment facing, int32_t bias) {
  if(!Resources::isHeadless())
    slot=PfxSlot(world.view()->pfxGroup,Material(decal),decal,facing,bias);
  }

PfxEmitter::~PfxEmitter() {
  }

PfxEmitter::PfxEmitter(PfxEmitter && b)
  :PfxEmitter() {
  *this = std::move(b);
  }

PfxEmitter& PfxEmitter::operator=(PfxEmitter &&b) {
  slot = std::move(b.slot);
  extra = std::move(b.extra);
  std::swap(zone,  b.zone);
  std::swap(cpuDecl,b.cpuDecl);
  std::swap(cpuWorld,b.cpuWorld);
  std::swap(cpuPosition,b.cpuPosition);
  std::swap(cpuActive,b.cpuActive);
  std::swap(cpuLooped,b.cpuLooped);
  std::swap(cpuStarted,b.cpuStarted);
  std::swap(cpuStopped,b.cpuStopped);
  return *this;
  }

void PfxEmitter::setPosition(float x, float y, float z) {
  setPosition(Vec3(x,y,z));
  }

void PfxEmitter::setPosition(const Vec3& pos) {
  if(cpuDecl!=nullptr) {
    cpuPosition = pos;
    zone.setPosition(pos);
    return;
    }
  if(slot.isEmpty())
    return;
  auto guard = slot.lock();
  slot.setPosition(pos);
  zone.setPosition(pos);
  for(auto& i:extra) {
    auto g = i.lock();
    i.setPosition(pos);
    }
  }

bool PfxEmitter::renderPosition(Vec3& out) const {
  return slot.renderPosition(out);
  }

bool PfxEmitter::position(Vec3& out) const {
  if(cpuDecl!=nullptr) {
    out = cpuPosition;
    return true;
    }
  return slot.renderPosition(out);
  }

void PfxEmitter::setTarget(const Npc* tg) {
  slot.setTarget(tg);
  for(auto& i:extra)
    i.setTarget(tg);
  }

void PfxEmitter::setDirection(const Matrix4x4& d) {
  slot.setDirection(d);
  for(auto& i:extra)
    i.setDirection(d);
  }

void PfxEmitter::setActive(bool act) {
  if(cpuDecl!=nullptr) {
    if(cpuActive!=act) {
      if(act)
        cpuStarted = cpuWorld->tickCount();
      else
        cpuStopped = cpuWorld->tickCount();
      cpuActive = act;
      }
    return;
    }
  slot.setActive(act);
  for(auto& i:extra)
    i.setActive(act);
  }

bool PfxEmitter::isActive() const {
  if(cpuDecl!=nullptr)
    return cpuActive;
  return slot.isActive();
  }

void PfxEmitter::setLooped(bool loop) {
  if(cpuDecl!=nullptr) {
    cpuLooped = loop;
    return;
    }
  slot.setLooped(loop);
  for(auto& i:extra)
    i.setLooped(loop);
  }

void PfxEmitter::setBorn(uint64_t worldTime) {
  slot.setBorn(worldTime);
  for(auto& i:extra)
    i.setBorn(worldTime);
  }

void PfxEmitter::setMesh(const MeshObjects::Mesh* mesh, const Pose* pose, const std::vector<Tempest::Matrix4x4>* skin) {
  slot.setMesh(mesh,pose,skin);
  for(auto& i:extra)
    i.setMesh(mesh,pose,skin);
  }

void PfxEmitter::setPhysicsEnable(World& p, std::function<void (Npc&)> cb) {
  if(cpuDecl!=nullptr) {
    zone = CollisionZone(p,cpuPosition,*cpuDecl);
    zone.setCallback(std::move(cb));
    return;
    }
  if(slot.isEmpty())
    return;
  auto guard = slot.lock();
  zone = CollisionZone(p, slot.position(), slot.decl());
  zone.setCallback(cb);
  }

void PfxEmitter::setPhysicsDisable() {
  zone = CollisionZone();
  }

uint64_t PfxEmitter::effectPrefferedTime() const {
  if(cpuDecl!=nullptr)
    return cpuDecl->effectPrefferedTime();
  if(slot.isEmpty())
    return 0;
  return slot.decl().effectPrefferedTime();
  }

bool PfxEmitter::isAlive() const {
  if(cpuDecl!=nullptr) {
    const uint64_t now = cpuWorld->tickCount();
    if(cpuActive && cpuLooped)
      return true;
    const uint64_t until = cpuActive ? cpuStarted+cpuDecl->effectPrefferedTime()+cpuDecl->maxLifetime()
                                    : cpuStopped+cpuDecl->maxLifetime();
    return now<until;
    }
  for(auto& i:extra)
    if(i.isAlive())
      return true;
  return slot.isAlive();
  }

void PfxEmitter::setObjMatrix(const Matrix4x4 &mt) {
  setPosition (mt.at(3,0),mt.at(3,1),mt.at(3,2));
  setDirection(mt);
  slot.setShapeMatrix(mt);
  for(auto& i:extra)
    i.setShapeMatrix(mt);
  }
