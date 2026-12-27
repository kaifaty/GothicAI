#include "pfxbucket.h"
#include "resources.h"

#include <algorithm>
#include <cassert>
#include <cmath>
#include <cstring>

#include "frameprofile.h"
#include "graphics/mesh/submesh/pfxemittermesh.h"
#include "graphics/shaders.h"
#include "graphics/visualobjects.h"
#include "graphics/drawcommands.h"
#include "graphics/hearthfire.h"
#include "graphics/worldview.h"
#include "pfxobjects.h"
#include "particlefx.h"
#include "particletarget.h"
#include "world/chunkresidency.h"

#include <Tempest/Log>

using namespace Tempest;

// particles.d "lean": a longer way in a frame is a teleport, a longer frame is a pause; the spring's substep and
// damping; how much longer the card is at its largest lean
static constexpr float LeanJumpCm      = 300.f;
static constexpr float MeshBornBiasCm  = 10.f;  // a mesh-born sprite of an own effect is drawn this much nearer
static constexpr uint64_t LeanLongFrameMs = 250;
static constexpr float LeanSubstepMs   = 8.f;
static constexpr float LeanDamping     = 0.6f;
static constexpr float LeanStretch     = 0.2f;
// particles.d "wind": the shelter is asked again a metre on, not more often than this, and fades in over this
static constexpr float    WindAskCm  = 100.f;
static constexpr uint64_t WindAskMs  = 300;
static constexpr float    WindFadeMs = 500.f;
// particles.d "plume": the air's spring as a flame's default (lean.response), the largest lean as a flame's cap
static constexpr float PlumeResponseMs = 120.f;
static constexpr float PlumeMaxTan     = 2.747f;  // 70 degrees


static uint64_t ppsDiff(const ParticleFx& decl, bool loop, uint64_t time0, uint64_t time1) {
  if(time1<=time0)
    return 0;
  if(decl.prefferedTime==0 && time0==0 && !loop)
    return uint64_t(decl.ppsValue*1000.f);
  if(!loop) {
    time0 = std::min(decl.prefferedTime,time0);
    time1 = std::min(decl.prefferedTime,time1);
    }
  const float pps     = decl.ppsScale(time1)*decl.ppsValue;
  uint64_t    emitted0 = uint64_t(pps*float(time0)/1000.f);
  uint64_t    emitted1 = uint64_t(pps*float(time1)/1000.f);
  return emitted1-emitted0;
  }

float PfxBucket::ParState::lifeTime() const {
  return 1.f-life/float(maxLife);
  }

std::mt19937 PfxBucket::rndEngine;

bool PfxBucket::Draw::isEmpty() const {
  return count==0 || pfxGpu.isEmpty();
  }

PfxBucket::PfxBucket(const ParticleFx &decl, PfxObjects& parent, const SceneGlobals& scene, VisualObjects& visual)
  :decl(decl), parent(parent),
   push{decl.hazeShift>0
          ? Push{0.f, decl.hazeShift, 1.f/decl.hazeCell, 0.f, 0u, 15.0f}
          : Push{decl.taaReactive(),
                 decl.hdrFrom,
                 decl.hdrTo>decl.hdrFrom ? 1.f/(decl.hdrTo-decl.hdrFrom) : 0.f,
                 decl.hdrEdge,
                 HearthFire::packFlamePush(
                   HearthFire::classifyFlame(decl.dbgName,
                                             decl.visTexName,
                                             decl.visMaterial.alpha==Material::AdditiveLight,
                                             decl.flipFrames>1,
                                             decl.hdrTo>decl.hdrFrom,
                                             decl.hazeShift>0.f),
                   decl.flipCols,
                   decl.flipRows),
                 decl.softDepth>0.f ? decl.softDepth : 15.0f}},
   visual(visual)  {
  uint64_t lt      = decl.maxLifetime();
  uint64_t pps     = uint64_t(std::ceil(decl.maxPps()));
  uint64_t reserve = (lt*pps+1000-1)/1000;
  blockSize        = decl.flipSteady ? size_t(std::ceil(decl.ppsValue)) : size_t(reserve);
  if(blockSize==0)
    blockSize=1;

  isAutoHaze    = FireHaze::isAutoHazeName(decl.dbgName);
  isFireEmitter = (decl.visMaterial.alpha==Material::AdditiveLight) && GpuPfx::isFireEmitterName(decl.dbgName);
  if(isFireEmitter) {
    const float sizeCm  = std::max(decl.visSizeStart.x, decl.visSizeStart.y);
    fireSizeScale       = sizeCm > 0.f ? std::clamp(sizeCm / 32.f, 0.7f, 2.0f) : 1.0f;
    fireRateScale       = std::max(0.5f, decl.ppsValue * 0.08f);
    emitsAutoFireEmbers = GpuPfx::shouldEmitAutoFireEmbers(decl.dbgName, decl.own, decl.flipFrames>0);
    fireHazeScale       = FireHaze::classifyFireScale(decl.dbgName, sizeCm);
    }

  meshBornBias = decl.own && decl.shpType==ParticleFx::EmitterType::Mesh && !decl.visZBias;
  bits0Base    = 0;
  bits0Base   |= uint32_t(decl.visZBias ? 1 : 0);
  bits0Base   |= uint32_t(decl.visTexIsQuadPoly ? 1 : 0) << 1;
  bits0Base   |= uint32_t(decl.visYawAlign ? 1 : 0) << 2;
  bits0Base   |= uint32_t(decl.visOrientation) << 4;
  if(meshBornBias)
    bits0Base |= 1u;
  if(decl.leanRise>0 || (decl.stretchMs>0 && decl.visOrientation!=ParticleFx::Orientation::None))
    bits0Base |= uint32_t(3) << 4;
  if(decl.minPixels>0)
    bits0Base |= uint32_t(std::clamp(decl.minPixels*16.f+0.5f, 1.f, 255.f)) << 7;

  const bool isGBufferAlpha = (decl.visMaterial.alpha==Material::Solid || decl.visMaterial.alpha==Material::AlphaTest);
  for(size_t i=0; i<Resources::MaxFramesInFlight; ++i) {
    auto& item = this->item[i];
    if(decl.visMaterial.tex==nullptr)
      continue;

    item.pMain    = Shaders::inst().materialPipeline(decl.visMaterial, DrawCommands::Pfx, Shaders::T_Main, false);
    item.pShadow  = Shaders::inst().materialPipeline(decl.visMaterial, DrawCommands::Pfx, Shaders::T_Shadow, false);
    if(isGBufferAlpha && item.pMain!=nullptr)
      item.pHistory = Shaders::inst().materialPipeline(decl.visMaterial, DrawCommands::Pfx, Shaders::T_HistoryGBuffer, false);
    }

  if(decl.hasTrails()) {
    maxTrlTime = uint64_t(decl.trlFadeSpeed*1000.f);

    Material mat = decl.visMaterial;
    mat.tex = decl.trlTexture;

    for(size_t i=0; i<Resources::MaxFramesInFlight; ++i) {
      auto& item = this->itemTrl[i];
      if(mat.tex==nullptr)
        continue;

      item.pMain    = Shaders::inst().materialPipeline(mat, DrawCommands::Pfx, Shaders::T_Main, false);
      item.pShadow  = Shaders::inst().materialPipeline(mat, DrawCommands::Pfx, Shaders::T_Shadow, false);
      if(isGBufferAlpha && item.pMain!=nullptr)
        item.pHistory = Shaders::inst().materialPipeline(mat, DrawCommands::Pfx, Shaders::T_HistoryGBuffer, false);
      }
    }
  if(decl.isDecal() && (textureResidency=visual.textureResidencyManager())!=nullptr) {
    textureSubscription=textureResidency->subscribe([this](ChunkId chunk, ChunkResidency::State, ChunkResidency::State next) {
      FrameProfile::Scope timing(FrameProfile::Zone::TextureDemand);
      std::lock_guard<std::recursive_mutex> guard(this->parent.sync);
      const auto found=textureChunks.find({chunk.x,chunk.z});
      if(found==textureChunks.end())
        return;
      for(auto id:found->second)
        setTextureDemand(impl[id],next!=ChunkResidency::State::Outside);
      });
    }
  }

PfxBucket::~PfxBucket() {
  std::lock_guard<std::recursive_mutex> guard(parent.sync);
  if(textureResidency)
    textureResidency->unsubscribe(textureSubscription);
  for(auto& emitter:impl)
    setTextureDemand(emitter,false);
  }

void PfxBucket::setTextureDemand(ImplEmitter& emitter, bool active) {
  std::lock_guard<std::recursive_mutex> guard(parent.sync);
  if(emitter.textureDemand==active)
    return;
  const auto category=decl.isDecal() ? Resources::TextureCategory::Static : Resources::TextureCategory::Dynamic;
  Resources::textureDemand(decl.visMaterial,category,active);
  if(decl.hasTrails()) {
    Material trail;
    trail.tex=decl.trlTexture;
    Resources::textureDemand(trail,category,active);
    }
  emitter.textureDemand=active;
  }

void PfxBucket::updateTextureDemand(size_t id) {
  FrameProfile::Scope timing(FrameProfile::Zone::TextureDemand);
  std::lock_guard<std::recursive_mutex> guard(parent.sync);
  auto& emitter=impl[id];
  if(decl.isDecal()) {
    const auto chunk=ChunkId::fromPosition(emitter.pos.x,emitter.pos.z);
    const std::pair key{chunk.x,chunk.z};
    if(emitter.st==S_Free || key!=emitter.textureChunk) {
      if(auto found=textureChunks.find(emitter.textureChunk);found!=textureChunks.end()) {
        found->second.erase(id);
        if(found->second.empty())
          textureChunks.erase(found);
        }
      }
    emitter.textureChunk=key;
    if(emitter.st!=S_Free)
      textureChunks[key].insert(id);
    }
  const bool active=emitter.st!=S_Free && (!decl.isDecal() || visual.textureChunkActive(emitter.pos));
  setTextureDemand(emitter,active);
  }

bool PfxBucket::isEmpty() const {
  for(size_t i=0; i<Resources::MaxFramesInFlight; ++i) {
    if(!item[i].isEmpty())
      return false;
    //if(!itemTrl[i].isEmpty())
    //  return false;
    }
  return impl.size()==0;
  }

bool PfxBucket::isEmptyForFrame(uint8_t fId) const {
  return item[fId].isEmpty() && itemTrl[fId].isEmpty();
  }

size_t PfxBucket::liveDynamicParticles() const {
  if(decl.isDecal())
    return 0;
  size_t total = 0;
  for(const auto& p : block)
    total += p.count;
  return total;
  }

void PfxBucket::invalidateDecal() {
  if(!decl.isDecal())
    return;
  decalSsboDirty = true;
  for(auto& dirty:forceUpdate)
    dirty = true;
  }

size_t PfxBucket::allocBlock() {
  decalSsboDirty = true;
  dirtyGpuMask   = (1u << Resources::MaxFramesInFlight) - 1u;
  for(size_t i=0; i<Resources::MaxFramesInFlight; ++i)
    forceUpdate[i] = true;

  const size_t i = freeBlocks.take(block.size(),[&](size_t i){ return !block[i].allocated; });
  if(i<block.size()) {
    block[i].allocated = true;
    block[i].timeTotal = 0;
    block[i].births    = {};
    block[i].flicker   = 1.f;
    return i;
    }

  block.emplace_back();

  Block& b = block.back();
  b.allocated = true;
  b.offset    = particles.size();
  b.timeTotal = 0;

  particles.resize(particles.size()+blockSize);

  for(size_t i=0; i<blockSize; ++i)
    particles[b.offset+i].life = 0;
  return block.size()-1;
  }

void PfxBucket::freeBlock(size_t& i) {
  if(i==size_t(-1))
    return;
  auto& b = block[i];
  assert(b.count==0);

  decalSsboDirty = true;
  dirtyGpuMask   = (1u << Resources::MaxFramesInFlight) - 1u;

  b.allocated = false;
  freeBlocks.release(i);
  i = size_t(-1);
  }

PfxBucket::Block& PfxBucket::getBlock(ImplEmitter &e) {
  if(e.block==size_t(-1)) {
    e.block = allocBlock();
    auto& p = block[e.block];
    p.pos   = e.pos;
    // a new flame: upright, and small if it grows (particles.d "lean.grow")
    p.lean  = Vec3(0,1,0);
    p.grow  = decl.leanGrowMs>0 ? decl.leanGrowFrom : 1.f;
    }
  return block[e.block];
  }

PfxBucket::Block& PfxBucket::getBlock(PfxSlot& e) {
  return getBlock(impl[e.id]);
  }

size_t PfxBucket::allocEmitter() {
  const size_t i = freeEmitters.take(impl.size(),[&](size_t i){ return impl[i].st==S_Free; });
  if(i<impl.size()) {
    auto& b = impl[i];
    b.st      = S_Inactive;
    b.flicker = {};
    // a new flame in an old slot: it has not moved yet and has no air of the last one
    b.carried = false;
    b.air     = {};
    b.airRate = {};
    b.grownMs = 0;
    b.spent   = false;
    b.born    = parent.now;
    updateTextureDemand(i);
    return i;
    }
  impl.emplace_back();
  auto& e = impl.back();
  e.block = size_t(-1); // no backup memory
  e.st    = S_Inactive;
  e.born  = parent.now;
  updateTextureDemand(impl.size()-1);
  for(size_t i=0; i<Resources::MaxFramesInFlight; ++i)
    forceUpdate[i] = true;

  return impl.size()-1;
  }

void PfxBucket::releaseEmitter(ImplEmitter& e) {
  e.st = S_Free;
  freeEmitters.release(size_t(&e-impl.data()));
  }

void PfxBucket::freeEmitter(size_t& id) {
  auto& v = impl[id];
  if(v.block!=size_t(-1)) {
    auto& b = getBlock(v);
    v.st    = S_Fade;
    if(b.count==0) {
      freeBlock(v.block);
      releaseEmitter(v);
      }
    } else {
    releaseEmitter(v);
    }
  for(size_t i=0; i<Resources::MaxFramesInFlight; ++i)
    forceUpdate[i] = true;
  updateTextureDemand(id);
  v.next.reset();
  v.skin = nullptr;  // its owner's palette may go: a free or fading emitter emits no more
  id = size_t(-1);
  shrink();
  }

bool PfxBucket::shrink() {
  while(impl.size()>0) {
    auto& b = impl.back();
    if(b.st!=S_Free)
      break;
    impl.pop_back();
    }
  while(block.size()>0) {
    auto& b = block.back();
    if(b.allocated)
      break;
    block.pop_back();
    }
  if(particles.size()!=block.size()*blockSize) {
    particles.resize(block.size()*blockSize);
    return true;
    }
  return false;
  }

float PfxBucket::randf() {
  return float(rndEngine()%10000)/10000.f;
  }

float PfxBucket::randf(float base, float var) {
  return (2.f*randf()-1.f)*var + base;
  }

void PfxBucket::init(PfxBucket::Block& block, ImplEmitter& emitter, size_t particle) {
  auto& p   = particles[particle];
  p.landed  = false;

  if(decl.ppsValue<0) {
    // decal
    p.life    = uint16_t(-1)/2;
    p.maxLife = uint16_t(-1);
    } else if(decl.flipSteady) {
    p.life    = uint16_t(-1);
    p.maxLife = p.life;
    } else {
    p.life    = uint16_t(randf(decl.lspPartAvg,decl.lspPartVar));
    p.maxLife = p.life;
    }

  // TODO: pfx.shpDistribType, pfx.shpDistribWalkSpeed;
  switch(decl.shpType) {
    case ParticleFx::EmitterType::Point:{
      p.pos = Vec3();
      break;
      }
    case ParticleFx::EmitterType::Line:{
      float at = randf();
      p.pos = Vec3(at,at,at);
      break;
      }
    case ParticleFx::EmitterType::Box:{
      if(decl.shpIsVolume) {
        p.pos = Vec3(randf()*2.f-1.f,
                     randf()*2.f-1.f,
                     randf()*2.f-1.f);
        //p.pos*=0.5;
        } else {
        // TODO
        p.pos = Vec3(randf()*2.f-1.f,
                     randf()*2.f-1.f,
                     randf()*2.f-1.f);
        //p.pos*=0.5;
        }
      break;
      }
    case ParticleFx::EmitterType::Sphere:{
      float theta = float(2.0*M_PI)*randf();
      float phi   = std::acos(1.f - 2.f * randf());
      p.pos = Vec3(std::sin(phi) * std::cos(theta),
                   std::sin(phi) * std::sin(theta),
                   std::cos(phi));
      //p.pos*=0.5;
      if(decl.shpIsVolume)
        p.pos*=randf();
      break;
      }
    case ParticleFx::EmitterType::Circle:{
      float a = float(2.0*M_PI)*randf();
      p.pos = Vec3(std::sin(a),
                   0,
                   std::cos(a));
      //p.pos*=0.5;
      if(decl.shpIsVolume)
        p.pos = p.pos*std::sqrt(randf());
      break;
      }
    case ParticleFx::EmitterType::Mesh:{
      p.pos = Vec3();
      auto mesh = (emitter.mesh!=nullptr) ? emitter.mesh : decl.shpMesh;
      auto pose = (emitter.mesh!=nullptr) ? emitter.pose : nullptr;
      auto skin = (emitter.mesh!=nullptr) ? emitter.skin : nullptr;
      if(mesh!=nullptr) {
        auto pos = skin!=nullptr ? mesh->randCoord(randf(),pose,skin->data(),skin->size()) : mesh->randCoord(randf(),pose);
        if(emitter.mesh!=nullptr && pose==nullptr && skin==nullptr) {
          // a static mesh given to the emitter (an item's, graphics/itemview): the point is the mesh's own, the
          // emitter's matrix is the mesh's and places it
          p.pos = emitter.direction[0]*pos.x +
                  emitter.direction[1]*pos.y +
                  emitter.direction[2]*pos.z;
          break;
          }
        pos -= emitter.pos;
        // an own effect's emitter may sit on a bone (the fire on a body): the point of the mesh is the world's
        p.pos = decl.own ? pos : emitter.direction[0]*pos.x +
                                 emitter.direction[1]*pos.y +
                                 emitter.direction[2]*pos.z;
        }
      break;
      }
    }

  if(decl.shpType!=ParticleFx::EmitterType::Point &&
     decl.shpType!=ParticleFx::EmitterType::Mesh) {
    Vec3 dim = decl.shpDim*decl.shpScale(block.timeTotal);
    p.pos.x*=dim.x;
    p.pos.y*=dim.y;
    p.pos.z*=dim.z;
    }

  switch(decl.shpFOR) {
    case ParticleFx::Frame::Object:
    case ParticleFx::Frame::Node: {
      p.pos += ParticleFx::inAxes(emitter.direction,decl.shpOffsetVec);
      break;
      }
    case ParticleFx::Frame::World: {
      p.pos += decl.shpOffsetVec;
      break;
      }
    }

  switch(decl.dirMode) {
    case ParticleFx::Dir::Rand: {
      float dy    = 1.f - 2.f * randf();
      float sn    = std::sqrt(1-dy*dy);
      float theta = float(2.0*M_PI)*randf();
      float dx    = sn * std::cos(theta);
      float dz    = sn * std::sin(theta);

      p.dir       = Vec3(dx,dy,dz);
      break;
      }
    case ParticleFx::Dir::Dir: {
      float dirAngleHeadVar = decl.dirAngleHeadVar;
      float dirAngleElevVar = decl.dirAngleElevVar;

      // HACK: STARGATE_PARTICLES
      if(decl.dirAngleHeadVar>=180)
        dirAngleHeadVar = 0;
      if(decl.dirAngleElevVar>=180 )
        dirAngleElevVar = 0;

      float head = (90+randf(decl.dirAngleHead,dirAngleHeadVar))*float(M_PI)/180.f;
      float elev = (   randf(decl.dirAngleElev,dirAngleElevVar))*float(M_PI)/180.f;

      float dx = std::cos(elev) * std::cos(head);
      float dy = std::sin(elev);
      float dz = std::cos(elev) * std::sin(head);

      switch(decl.dirFOR) {
        case ParticleFx::Frame::Object:
        case ParticleFx::Frame::Node: {
          p.dir = emitter.direction[0]*dx +
                  emitter.direction[1]*dy +
                  emitter.direction[2]*dz;
          break;
          }
        case ParticleFx::Frame::World: {
          p.dir = Vec3(dx,dy,dz);
          break;
          }
        }
      break;
      }
    case ParticleFx::Dir::Target:
      Vec3 targetPos = emitter.pos;
      switch(decl.dirModeTargetFOR) {
        case ParticleFx::Frame::World:
          targetPos = decl.dirModeTargetPos;
          break;
        case ParticleFx::Frame::Node:
        case ParticleFx::Frame::Object: {
          if(emitter.targetNpc!=nullptr) {
            // MFX_WINDFIST_CAST
            auto mt = emitter.targetNpc->transform();
            mt.project(targetPos);
            } else {
            // IRRLICHT_DIE
            targetPos = emitter.pos;
            }
          break;
          }
        }
      p.dir += targetPos - (emitter.pos+p.pos);
      break;
    }

  if(!decl.useEmittersFOR)
    p.pos += emitter.pos;

  auto l = p.dir.length();
  if(l!=0.f) {
    float velocity = randf(decl.velAvg,decl.velVar);
    p.dir = p.dir*velocity/l;
    }

  if(emitter.trail.quadLength()>0 && !decl.useEmittersFOR)
    p.pos -= emitter.trail*randf();

  if(decl.plumeCm>0 && !decl.useEmittersFOR) {
    // born on the leaning flame (particles.d "plume"): plumeCm along it instead of straight over the fire, and
    // with the wind the flame's gas has taken
    // the flame feels its own share of the wind, not this effect's
    const Vec3  wind = emitter.wind*decl.plumeWind;
    const Vec3  air  = emitter.air-emitter.wind+wind;
    const Vec3  flat = Vec3(air.x,0,air.z);
    const float len  = flat.length();
    const float t    = std::min(len/decl.plumeRise, PlumeMaxTan);
    if(t>1e-4f) {
      const float cs = 1.f/std::sqrt(1.f+t*t);
      p.pos += flat*(decl.plumeCm*t*cs/len) - Vec3(0,decl.plumeCm*(1.f-cs),0);
      }
    p.dir += wind;
    }
  }

void PfxBucket::finalize(Block& block, size_t particle) {
  particles[particle+block.offset] = {};
  block.births.died(particle,blockSize);
  dirtyGpuMask = (1u << Resources::MaxFramesInFlight) - 1u;
  }

void PfxBucket::tick(Block& sys, ImplEmitter& emitter, size_t particle, uint64_t dt) {
  ParState& ps = particles[particle+sys.offset];
  if(ps.life==0)
    return;

  if(decl.flipSteady)
    return;

  if(ps.life<=dt){
    ps.life = 0;
    sys.count--;
    finalize(sys,particle);
    return;
    }

  const float dtF = float(dt);

  // eval particle
  ps.life  = uint16_t(ps.life-dt);
  if(ps.landed) {
    // it lies where it landed while its trail draws in (tickTrail: the head stays, the rest ages out)
    if(maxTrlTime!=0)
      tickTrail(ps,emitter,dt);
    return;
    }
  const Vec3 was = ps.pos;
  if(decl.motion.active()) {
    // own curl and drag (particles.d): substeps, drag integrated exactly, the field in world space
    const Vec3  origin = decl.useEmittersFOR ? emitter.pos : Vec3();
    const float t0     = float((parent.now>=dt ? parent.now-dt : 0)%3600000u);
    PfxMotion::step(decl.motion, decl.flyGravity, ps.pos, ps.dir, origin, t0, dtF,
                    decl.useEmittersFOR ? Vec3() : emitter.wind);
    } else {
    ps.pos  += ps.dir*dtF;
    ps.dir  += decl.flyGravity*dtF;
    }

  if(decl.land!=nullptr && parent.ground && !decl.useEmittersFOR) {
    // particles.d "land": the way of this tick against the world's static geometry; at the ground the particle
    // asks for its landing effect and stops there; it lives on only for its trail to draw in
    Vec3 hit;
    if(parent.ground(was,ps.pos,hit)) {
      ps.pos    = hit;
      ps.dir    = Vec3();
      ps.landed = true;
      ps.life   = uint16_t(std::min<uint64_t>(ps.life,maxTrlTime));
      parent.landAsked.emplace_back(decl.land,hit);
      if(ps.life==0) {
        sys.count--;
        finalize(sys,particle);
        return;
        }
      }
    }

  if(maxTrlTime!=0)
    tickTrail(ps,emitter,dt);
  }

void PfxBucket::tickTrail(ParState& ps, ImplEmitter& emitter, uint64_t dt) {
  for(auto& i:ps.trail)
    i.time+=dt;

  Trail tx;
  if(decl.useEmittersFOR)
    tx.pos = ps.pos + emitter.pos; else
    tx.pos = ps.pos;

  if(ps.trail.size()==0) {
    ps.trail.push_back(tx);
    }
  else if(ps.trail.back().pos!=tx.pos) {
    bool extrude = false;
    if(false && ps.trail.size()>1) {
      auto u = tx.pos              - ps.trail[ps.trail.size()-2].pos;
      auto v = ps.trail.back().pos - ps.trail[ps.trail.size()-2].pos;
      if(std::abs(Vec3::dotProduct(u,v)-u.length()*v.length()) < 0.001f)
        extrude = true;
      }
    if(extrude)
      ps.trail.back() = tx; else
      ps.trail.push_back(tx);
    }
  else {
    ps.trail.back().time = 0;
    }

  for(size_t rm=0; rm<=ps.trail.size(); ++rm) {
    if(rm==ps.trail.size() || ps.trail[rm].time<maxTrlTime) {
      ps.trail.erase(ps.trail.begin(),ps.trail.begin()+int(rm));
      break;
      }
    }
  }

void PfxBucket::tick(uint64_t dt, const Vec3& viewPos) {
  if(decl.isDecal()) {
    implTickDecals(dt,viewPos);
    } else {
    implTickCommon(dt,viewPos);
    }
  }

void PfxBucket::implTickCommon(uint64_t dt, const Vec3& viewPos) {
  bool doShrink = false;
  for(auto& emitter:impl) {
    if(emitter.st==S_Free)
      continue;

    const auto  dp     = emitter.pos-viewPos;
    const float dist2  = dp.quadLength();
    const bool  nearby = (dist2<PfxObjects::viewRage*PfxObjects::viewRage);
    if(emitter.st==S_Active && nearby && decl.hazeShift>0.f && !isAutoHaze) {
      parent.explicitHazePos.push_back(emitter.pos);
      }
    if(isFireEmitter && emitter.st==S_Active && nearby && dt>0 && dist2<3200.f*3200.f) {
      if(emitsAutoFireEmbers) {
        const uint32_t eid = uint32_t(size_t(&emitter-impl.data())) ^
                             uint32_t(reinterpret_cast<uintptr_t>(this) >> 4u);
        parent.world.emitFireGpuSparks(emitter.pos, fireRateScale, float(dt)*0.001f, eid, fireSizeScale);
        }
      if(fireHazeScale != FireHaze::Scale::None && dist2 < FireHaze::MaxDistanceCm * FireHaze::MaxDistanceCm) {
        const float liftY = (fireHazeScale == FireHaze::Scale::Large) ? 28.f : 14.f;
        parent.autoHazeCandidates.push_back({emitter.pos + Vec3(0.f, liftY, 0.f), fireHazeScale});
        }
      }

    if(emitter.next==nullptr && decl.ppsCreateEm!=nullptr && emitter.waitforNext<dt && emitter.st==S_Active) {
      emitter.next.reset(new PfxSlot(parent,decl.ppsCreateEm));
      auto& e = *emitter.next;
      e.setPosition(emitter.pos.x,emitter.pos.y,emitter.pos.z);
      e.setActive(true);
      e.setLooped(emitter.isLoop);
      }

    if(emitter.waitforNext>=dt)
      emitter.waitforNext-=dt;

    if(emitter.flicker.active() && emitter.block!=size_t(-1)) {
      auto& p = getBlock(emitter);
      p.flicker = PfxMotion::flicker(emitter.flicker, parent.now);
      if(PfxMotion::logEnabled())
        Log::i("flicker pfx seed=", emitter.flicker.seed, " t=", parent.now, " s=", p.flicker);
      }

    // (an emitter out of its loop keeps its steady flame for as long as its emission keys last: the fire on a body)
    const bool spent = emitter.spent && emitter.block!=size_t(-1) &&
                       (decl.prefferedTime==0 || getBlock(emitter).timeTotal>=decl.prefferedTime);
    if(decl.flipSteady && emitter.block!=size_t(-1) && (emitter.st!=S_Active || !nearby || spent)) {
      // steady particles never die on their own: they go with their emitter or when it is out of view range
      auto& p = getBlock(emitter);
      for(size_t i=0;i<blockSize;++i)
        if(particles[p.offset+i].life!=0)
          finalize(p,i);
      p.count = 0;
      if(emitter.st==S_Fade || !nearby) {
        freeBlock(emitter.block);
        if(emitter.st==S_Fade) {
          releaseEmitter(emitter);
          updateTextureDemand(size_t(&emitter-impl.data()));
          }
        doShrink = true;
        continue;
        }
      }

    if(decl.wind>0 && nearby && emitter.st==S_Active) {
      const bool moved = (emitter.pos-emitter.openAt).quadLength()>WindAskCm*WindAskCm;
      if((!emitter.openAsked || moved) && (emitter.openTime==0 || parent.now-emitter.openTime>=WindAskMs)) {
        const auto sample = parent.shelter ? parent.shelter(emitter.pos,parent.wind) : std::optional<float>(1.f);
        emitter.openTime = parent.now;
        if(sample) {
          emitter.openTo = std::clamp(*sample,0.f,1.f);
          if(!emitter.openAsked)
            emitter.open = emitter.openTo;
          emitter.openAsked = true;
          emitter.openAt = emitter.pos;
          }
        }
      // a carried flame comes out of a door: the wind rises over about half a second
      emitter.open += (emitter.openTo-emitter.open)*std::min(1.f,float(dt)/WindFadeMs);
      emitter.wind  = parent.wind*(decl.wind*emitter.open);
      }

    if(decl.flipSteady || decl.inherit>0 || decl.plumeCm>0) {
      // a steady particle is its emitter's flame: it goes where the emitter goes (a torch in a hand); a living one
      // takes the share "inherit" of the way, so the tail behind a carried flame stays short
      // tongues born on a body's mesh go with the body, not with the bone their emitter sits on (a swinging hand)
      Vec3 at = emitter.pos;
      if(decl.own && decl.shpType==ParticleFx::EmitterType::Mesh && emitter.mesh!=nullptr &&
         emitter.skin!=nullptr && !emitter.skin->empty()) {
        const auto& m = (*emitter.skin)[0];
        at = Vec3(m.at(3,0),m.at(3,1),m.at(3,2));
        }
      const auto  moved = at-emitter.steadyAt;
      const float share = decl.flipSteady ? 1.f : decl.inherit;
      if(emitter.block!=size_t(-1) && moved.quadLength()>0 && !(decl.useEmittersFOR && !decl.flipSteady)) {
        auto& p = getBlock(emitter);
        for(size_t i=0;i<blockSize;++i)
          if(particles[p.offset+i].life!=0)
            particles[p.offset+i].pos += moved*share;
        }
      if((decl.leanRise>0 || decl.plumeCm>0) && dt>0) {
        // the air past the wick is minus the emitter's motion; a jump (a teleport, the first frame) is no motion
        const bool jump   = !emitter.carried || moved.quadLength()>LeanJumpCm*LeanJumpCm || dt>LeanLongFrameMs;
        const Vec3 target = emitter.wind - (jump ? Vec3() : moved*(1.f/float(dt)));
        if(dt>LeanLongFrameMs) {
          emitter.air     = target;
          emitter.airRate = Vec3();
          } else {
          // a damped spring: the flame answers in about leanResponseMs and swings a little past
          const float w = 2.f/(decl.leanRise>0 ? decl.leanResponseMs : PlumeResponseMs);
          const int   n = std::max(1, int(std::ceil(float(dt)/LeanSubstepMs)));
          const float h = float(dt)/float(n);
          for(int i=0; i<n; ++i) {
            emitter.airRate += ((target-emitter.air)*(w*w) - emitter.airRate*(2.f*LeanDamping*w))*h;
            emitter.air     += emitter.airRate*h;
            }
          }
        emitter.grownMs += float(dt);
        if(emitter.block!=size_t(-1) && decl.leanRise>0 && decl.leanGrowMs>0) {
          // a launched flame grows out of the small one it was lit from (a bolt out of the flame on the palm)
          const float k = std::min(emitter.grownMs/decl.leanGrowMs, 1.f);
          getBlock(emitter).grow = decl.leanGrowFrom + (1.f-decl.leanGrowFrom)*k*k*(3.f-2.f*k);
          }
        if(emitter.block!=size_t(-1) && decl.leanRise>0) {
          const Vec3  flat = Vec3(emitter.air.x,0,emitter.air.z);
          const float t    = std::min(flat.length()/decl.leanRise, decl.leanMaxTan);
          const float len  = 1.f + LeanStretch*(decl.leanMaxTan>0 ? t/decl.leanMaxTan : 0.f);
          const float cs   = 1.f/std::sqrt(1.f+t*t);
          const Vec3  side = t>1e-4f ? flat*(t*cs/flat.length()) : Vec3();
          getBlock(emitter).lean = Vec3(side.x,cs,side.z)*len;
          }
        }
      // a fast emitter (a flying bolt) drops its tail along the way of the tick, not in a clump per frame
      emitter.trail    = (emitter.carried && decl.inherit>0 && decl.inherit<1 &&
                          moved.quadLength()<=LeanJumpCm*LeanJumpCm) ? moved : Vec3();
      emitter.steadyAt = at;
      emitter.carried  = true;
      }

    if(emitter.block!=size_t(-1)) {
      auto& p = getBlock(emitter);
      if(p.count>0 && !decl.flipSteady) {
        size_t rem = p.count;
        for(size_t i=0; i<blockSize && rem>0; ++i) {
          if(particles[p.offset+i].life==0)
            continue;
          --rem;
          tick(p,emitter,i,dt);
          }
        if(p.count==0 && (emitter.st==S_Fade || !nearby)) {
          // free mem
          freeBlock(emitter.block);
          if(emitter.st==S_Fade) {
            releaseEmitter(emitter);
            updateTextureDemand(size_t(&emitter-impl.data()));
            }
          doShrink = true;
          continue;
          }
        }
      }

    if(emitter.st==S_Active && nearby) {
      auto& p = getBlock(emitter);
      uint64_t dE = 0;
      if(decl.flipSteady) {
        dE = p.count==0 && !emitter.spent ? uint64_t(blockSize) : 0;
        } else {
        // a looped pulse counts from the emitter's birth, not from its block (ParticleFx::keySpan)
        const auto keys = decl.keySpan(emitter.isLoop,emitter.born,parent.now,dt,p.timeTotal);
        dE = ppsDiff(decl,emitter.isLoop,keys.first,keys.second);
        }
      tickEmit(p,emitter,dE);
      }

    if(emitter.block!=size_t(-1)) {
      auto& p = getBlock(emitter);
      p.timeTotal+=dt;
      }
    }

  if(doShrink)
    shrink();
  }

void PfxBucket::implTickDecals(uint64_t, const Vec3&) {
  for(auto& emitter:impl) {
    if(emitter.st==S_Free)
      continue;

    auto& p = getBlock(emitter);
    if(emitter.st==S_Active || emitter.st==S_Inactive) {
      if(p.count==0) {
        tickEmit(p,emitter,1);
        decalSsboDirty = true;
        }
      } else
    if(emitter.st==S_Fade) {
      for(size_t i=0; i<blockSize; ++i)
        particles[p.offset+i].life = 0;
      p.count = 0;
      freeBlock(emitter.block);
      releaseEmitter(emitter);
      decalSsboDirty = true;
      updateTextureDemand(size_t(&emitter-impl.data()));
      }
    }
  }

void PfxBucket::tickEmit(Block& p, ImplEmitter& emitter, uint64_t emited) {
  p.births.emit(blockSize,emited,
    [&](size_t i) { return particles[p.offset+i].life!=0; },
    [&](size_t i) {
      init(p,emitter,p.offset+i);
      if(particles[p.offset+i].life!=0)
        p.count++;
      });
  }

// RGB9E5: a non-negative HDR colour in 32 bits (unpackRgb9e5 in pfx.vert)
static uint32_t packRgb9e5(const Vec3& c) {
  const float maxV = 65408.f;
  const float r = std::clamp(c.x, 0.f, maxV), g = std::clamp(c.y, 0.f, maxV), b = std::clamp(c.z, 0.f, maxV);
  const float m = std::max({r, g, b});
  if(m<=1e-6f)
    return 0;
  uint32_t mBits;
  std::memcpy(&mBits, &m, sizeof(mBits));
  int e = std::max(-16, int((mBits >> 23) & 0xFFu) - 127) + 16;
  const uint32_t invBits = uint32_t((24 - e) + 127) << 23;
  float invDenom;
  std::memcpy(&invDenom, &invBits, sizeof(invDenom));
  if(int(m*invDenom + 0.5f)==512) {
    invDenom *= 0.5f;
    ++e;
    }
  const auto q = [&](float v) { return uint32_t(std::min(511, int(v*invDenom + 0.5f))); };
  return q(r) | (q(g) << 9) | (q(b) << 18) | (uint32_t(e) << 27);
  }

// Irradiance of point lights at a particle, as light.frag lights a surface facing them, a quarter of it (a thin
// puff scatters to all sides and lets most light through), without the shadow; held at 1/0.02 next to the
// source, where the inverse square would light a puff over a fire like a lamp.
static Vec3 pointLightAt(const std::vector<LightGroup::Near>& lights, const Vec3& at) {
  Vec3 sum;
  for(auto& l:lights) {
    const float factor = (l.pos-at).quadLength()/(l.range*l.range);
    if(factor>=1.f)
      continue;
    const float smooth = 1.f - factor*factor;
    sum += l.color * (0.25f/std::max(factor, 0.02f) * smooth*smooth);
    }
  return sum;
  }

void PfxBucket::buildSsbo(bool readOnlyLights) {
  buildSsboTrails();

  if(decl.isDecal()) {
    if(!decalSsboDirty)
      return;
    decalSsboDirty = false;
    }

  const bool wasEmpty = pfxCpu.empty();
  pfxCpu.clear();

  // smoke and steam (blended, lit in the forward pass) take the light of the fires next to them
  const bool lit = decl.visMaterial.alpha==Material::AlphaFunc::Transparent;
  auto& lights = scratchNearLights;
  lights.clear();

  const auto  colorS          = decl.visTexColorStart;
  const auto  colorE          = decl.visTexColorEnd;
  const auto  visSizeStart    = decl.visSizeStart;
  const auto  visSizeEndScale = decl.visSizeEndScale;
  const auto  visAlphaStart   = decl.visAlphaStart;
  const auto  visAlphaEnd     = decl.visAlphaEnd;
  const auto  visAlphaFunc    = decl.visMaterial.alpha;
  const bool  hasFlip         = decl.flipFrames>0;
  const float flipFramesF     = float(decl.flipFrames);
  const float flipFpsScale    = decl.flipFps * 0.001f;
  const uint32_t flipBitsBase = hasFlip
                                  ? ((1u << 6) | (uint32_t(decl.flipCols-1) << 7) | (uint32_t(decl.flipRows-1) << 10))
                                  : 0u;

  for(auto& p:block) {
    if(p.count==0)
      continue;
    if(lit) {
      if(readOnlyLights)
        parent.world.lights().nearLightsReadOnly(p.pos, 300.f, lights);
      else
        parent.world.lights().nearLights(p.pos, 300.f, lights);
      }

    size_t seen = 0;
    for(size_t pId=0; pId<blockSize && seen<p.count; ++pId) {
      ParState& ps = particles[pId+p.offset];
      if(ps.life==0)
        continue;
      ++seen;
      if(ps.landed)
        continue;
      auto& px = pfxCpu.emplace_back();

      const float a     = decl.flipSteady ? 0.f : ps.lifeTime();
      const Vec3  cl    = colorS*(1.f-a)        + colorE*a;
      //const float clA   = visAlphaStart*(1.f-a) + visAlphaEnd*a;
      //NOTE: particles even with harsh transition, appear to have some fade in/out anyway in bvanilla game
      const float clA   = decl.flipSteady ? visAlphaStart
                        : (std::min(a, 0.1f)/0.1f)*visAlphaStart*(1.f-a) + (std::min(1.f-a, 0.1f)/0.1f)*visAlphaEnd*a;

      const float scale = 1.f*(1.f-a) + a*visSizeEndScale;
      float szX   = visSizeStart.x*scale*p.grow;
      float szY   = visSizeStart.y*scale*p.grow;
      uint32_t flipSeed = 0;
      if(decl.flipFrames>0) {
        flipSeed = uint32_t(pId+p.offset)*2654435761u ^ uint32_t(ps.maxLife)*40503u;
        if(!decl.flipSteady && decl.leanRise<=0) {
          const float jScale = 0.76f + 0.50f * float((flipSeed >> 8) & 255u) / 255.f;
          szX *= jScale;
          szY *= jScale;
          }
        }
      const float szZ   = 0.1f*((szX+szY)*0.5f);

      struct Color {
        uint8_t r=255;
        uint8_t g=255;
        uint8_t b=255;
        uint8_t a=255;
        } color;

      if(visAlphaFunc==Material::AlphaFunc::AdditiveLight) {
        color.r = uint8_t(cl.x*clA);
        color.g = uint8_t(cl.y*clA);
        color.b = uint8_t(cl.z*clA);
        color.a = uint8_t(255);
        } else {
        color.r = uint8_t(cl.x);
        color.g = uint8_t(cl.y);
        color.b = uint8_t(cl.z);
        color.a = uint8_t(clA*255);
        }
      if(p.flicker!=1.f) {
        // the flame's signal (vobs.d "flicker"): the brightness, up to white
        const float k = p.flicker * (visAlphaFunc==Material::AlphaFunc::AdditiveLight ? clA : 1.f);
        color.r = uint8_t(std::min(255.f, cl.x*k));
        color.g = uint8_t(std::min(255.f, cl.y*k));
        color.b = uint8_t(std::min(255.f, cl.z*k));
        }
      uint32_t colorU32;
      std::memcpy(&colorU32,&color,4);
      buildBilboard(px,p,ps, colorU32, szX,szY,szZ);
      px.colorB = (lit && !lights.empty()) ? packRgb9e5(pointLightAt(lights, px.pos)) : 0;
      if(hasFlip) {
        // the atlas frame by the particle's age (a steady one: by its emitter's clock) from its own start frame
        // (a hash of its slot and birth time)
        const uint32_t seed  = uint32_t(pId+p.offset)*2654435761u ^ uint32_t(ps.maxLife)*40503u;
        const float    age   = decl.flipSteady ? float(p.timeTotal%3600000u) : float(ps.maxLife-ps.life);
        // once: the whole atlas over the particle's life, from the first frame, the last one held
        const float    t     = decl.flipOnce ? std::min(age/float(std::max<uint16_t>(ps.maxLife,1))*flipFramesF, flipFramesF-1.f)
                                             : age*flipFpsScale + float(seed%997u)*(1.f/997.f)*flipFramesF;
        const uint32_t ti    = uint32_t(t);
        const uint32_t f0    = ti % decl.flipFrames;
        const uint32_t f1    = decl.flipOnce ? std::min<uint32_t>(f0+1,decl.flipFrames-1u) : (f0+1)%decl.flipFrames;
        const uint32_t blend = uint32_t((t - float(ti))*127.f + 0.5f);
        px.bits0 |= flipBitsBase | (f0 << 13) | (f1 << 19) | (blend << 25);
        if(!decl.flipSteady && decl.visOrientation==ParticleFx::Orientation::None && !decl.visYawAlign && decl.leanRise<=0) {
          // Break visual cloning on non-oriented flipbook bursts/mist via per-particle roll and horizontal mirror.
          const float uRot   = float((seed >> 16) & 255u) / 255.f * 2.f - 1.f;
          const float maxRot = decl.flipOnce ? 0.38f : 0.65f;
          px.dir = Vec3(uRot * maxRot, (seed & 1u) ? -1.f : 1.f, 0.f);
          }
        }
      }
    }
  if(!pfxCpu.empty() || !wasEmpty)
    dirtyGpuMask = (1u << Resources::MaxFramesInFlight) - 1u;
  }

void PfxBucket::buildSsboTrails() {
  if(!decl.hasTrails())
    return;

  trlCpu.reserve(trlCpu.size());
  trlCpu.clear();

  for(auto& p:particles) {
    if(p.life==0)
      continue;
    if(p.trail.size()<2)
      continue;

    float maxT = float(std::min(maxTrlTime,p.trail[0].time));
    for(size_t r=1; r<p.trail.size(); ++r) {
      PfxState st;
      buildTrailSegment(st,p.trail[r-1],p.trail[r],maxT);
      trlCpu.push_back(st);
      }
    }
  }

void PfxBucket::buildBilboard(PfxState& v, const Block& p, const ParState& ps, const uint32_t color,
                              float szX, float szY, float szZ) {
  if(decl.useEmittersFOR)
    v.pos = ps.pos + p.pos; else
    v.pos = ps.pos;

  v.size  = Vec3(szX,szY,szZ);
  v.color = color;
  v.bits0 = bits0Base;
  v.dir   = ps.dir;
  if(meshBornBias) {
    // a tongue born on a body's surface stands half inside the body: without the step to the camera only those
    // past the silhouette were seen, a rim of fire around a dark body (pfx.vert: visZBias, size.z in cm)
    v.size.z = MeshBornBiasCm;
    }
  if(decl.leanRise>0) {
    // a leaning flame card (particles.d "lean", pfx.vert): orientation 3 with a flipbook, dir the way from the
    // card's lower edge to its upper in card heights
    v.dir    = p.lean;
    v.size.z = decl.leanAlong; // pfx.vert: the least length of the card seen along the flame, in card heights
    // a growing card keeps its lower edge where the full one has it
    v.pos.y -= 0.5f*szY*(1.f/p.grow - 1.f);
    }
  else if(decl.stretchMs>0 && decl.visOrientation!=ParticleFx::Orientation::None) {
    // own streak (particles.d "stretch", pfx.vert): orientation 3, size.z the path of stretchMs at the velocity in cm
    v.size.z = ps.dir.length()*decl.stretchMs;
    }
  }

void PfxBucket::buildTrailSegment(PfxState& v, const Trail& a, const Trail& b, float maxT) {
  float    tA  = 1.f - float(a.time)/maxT;
  float    tB  = 1.f - float(b.time)/maxT;

  uint32_t clA = mkTrailColor(tA);
  uint32_t clB = mkTrailColor(tB);

  v.pos    = a.pos;
  v.color  = clA;
  v.size   = Vec3(decl.trlWidth,tA,tB);
  v.bits0  = uint32_t(1) << 3;
  v.dir    = b.pos  - a.pos;
  v.colorB = clB;
  }

uint32_t PfxBucket::mkTrailColor(float clA) const {
  struct Color {
    uint8_t r=255;
    uint8_t g=255;
    uint8_t b=255;
    uint8_t a=255;
    } color;

  clA = std::max(0.f, std::min(clA, 1.f));

  if(decl.visMaterial.alpha==Material::AlphaFunc::AdditiveLight) {
    color.r = uint8_t(255*clA);
    color.g = uint8_t(255*clA);
    color.b = uint8_t(255*clA);
    color.a = uint8_t(255);
    }
  else if(decl.visMaterial.alpha==Material::AlphaFunc::Transparent || decl.hazeShift>0) {
    color.r = 255;
    color.g = 255;
    color.b = 255;
    color.a = uint8_t(clA*255);
    }
  uint32_t cl;
  std::memcpy(&cl,&color,sizeof(cl));
  return cl;
  }

static size_t nextPfxCapacity(size_t bytes) {
  size_t cap = 256;
  while(cap<bytes)
    cap <<= 1;
  return cap;
  }

void PfxBucket::preFrameUpdate(const SceneGlobals& scene, uint8_t fId) {
  auto& device = Resources::device();
  const uint32_t fBit = 1u << fId;

  const auto uploadMapped = [](StorageBuffer& ssbo, const void* src, size_t bytes) {
    if(auto* mapped = ssbo.mappedData()) {
      std::memcpy(mapped, src, bytes);
      ssbo.flushMapped(0, bytes);
      } else {
      ssbo.updateAsync(src, 0, bytes);
      }
    };

  if(item[fId].pMain!=nullptr || item[fId].pShadow!=nullptr) {
    // hidden staging under the hood
    auto& ssbo = item[fId].pfxGpu;
    const size_t cpuBytes = pfxCpu.size()*sizeof(PfxBucket::PfxState);
    item[fId].count = pfxCpu.size();
    if(cpuBytes==0) {
      forceUpdate[fId] = false;
      dirtyGpuMask &= ~fBit;
      } else if(decl.isDecal()) {
      if(cpuBytes>ssbo.byteSize()) {
        ssbo = device.ssbo(BufferHeap::Device, pfxCpu);
        forceUpdate[fId] = false;
        dirtyGpuMask &= ~fBit;
        } else if((dirtyGpuMask & fBit)!=0 || forceUpdate[fId]) {
        // A decal buffer lives in device memory: a plain update there waits for the GPU to finish the
        // frame in flight (Metal). The copy is queued ahead of this frame's commands, nobody reads this
        // frame's buffer before it, so the wait buys nothing.
        ssbo.updateAsync(pfxCpu.data(), 0, cpuBytes);
        forceUpdate[fId] = false;
        dirtyGpuMask &= ~fBit;
        }
      } else {
      if(cpuBytes>ssbo.byteSize()) {
        ssbo = device.ssbo(BufferHeap::Upload, Tempest::Uninitialized, nextPfxCapacity(cpuBytes));
        uploadMapped(ssbo, pfxCpu.data(), cpuBytes);
        forceUpdate[fId] = false;
        dirtyGpuMask &= ~fBit;
        } else if((dirtyGpuMask & fBit)!=0 || forceUpdate[fId]) {
        uploadMapped(ssbo, pfxCpu.data(), cpuBytes);
        forceUpdate[fId] = false;
        dirtyGpuMask &= ~fBit;
        }
      }
    }

  if(itemTrl[fId].pMain!=nullptr || itemTrl[fId].pShadow!=nullptr) {
    auto& ssbo = itemTrl[fId].pfxGpu;
    const size_t trlBytes = trlCpu.size()*sizeof(PfxBucket::PfxState);
    itemTrl[fId].count = trlCpu.size();
    if(trlBytes>0) {
      if(trlBytes>ssbo.byteSize())
        ssbo = device.ssbo(BufferHeap::Upload, Tempest::Uninitialized, nextPfxCapacity(trlBytes));
      uploadMapped(ssbo, trlCpu.data(), trlBytes);
      }
    }
  }

void PfxBucket::drawGBuffer(Tempest::Encoder<Tempest::CommandBuffer>& cmd, const SceneGlobals& scene,
                            uint8_t fId, bool historyOwner, const PubDraw& pub) {
  for(auto i:{Material::Solid, Material::AlphaTest}) {
    drawCommon(cmd, scene, item[fId],    SceneGlobals::V_Main, i, false, pub, historyOwner);
    drawCommon(cmd, scene, itemTrl[fId], SceneGlobals::V_Main, i, true,  pub, historyOwner);
    }
  }

void PfxBucket::drawShadow(Tempest::Encoder<Tempest::CommandBuffer>& cmd, const SceneGlobals& scene, uint8_t fId, int layer,
                           const PubDraw& pub) {
  auto view = SceneGlobals::VisCamera(SceneGlobals::V_Shadow0 + layer);
  for(auto i:{Material::Solid, Material::AlphaTest}) {
    drawCommon(cmd, scene, item[fId],    view, i, false, pub);
    drawCommon(cmd, scene, itemTrl[fId], view, i, true, pub);
    }
  }

void PfxBucket::drawMultiply(Tempest::Encoder<Tempest::CommandBuffer>& cmd, const SceneGlobals& scene, uint8_t fId,
                             const PubDraw& pub) {
  for(auto i:{Material::Multiply, Material::Multiply2}) {
    drawCommon(cmd, scene, item[fId],    SceneGlobals::V_Main, i, false, pub);
    drawCommon(cmd, scene, itemTrl[fId], SceneGlobals::V_Main, i, true, pub);
    }
  }

void PfxBucket::drawTranslucent(Tempest::Encoder<Tempest::CommandBuffer>& cmd, const SceneGlobals& scene, uint8_t fId,
                                const PubDraw& pub) {
  if(pub.hazeShift>0)
    return; // drawHaze
  for(auto i:{/*Material::Water, */Material::Transparent, Material::AdditiveLight, Material::Ghost}) {
    drawCommon(cmd, scene, item[fId],    SceneGlobals::V_Main, i, false, pub);
    drawCommon(cmd, scene, itemTrl[fId], SceneGlobals::V_Main, i, true, pub);
    }
  }

bool PfxBucket::hasHaze(uint8_t fId) const {
  return decl.hazeShift>0 && item[fId].pMain!=nullptr && !item[fId].isEmpty();
  }

void PfxBucket::drawHaze(Tempest::Encoder<Tempest::CommandBuffer>& cmd, const SceneGlobals& scene, uint8_t fId,
                         const PubDraw& pub) {
  if(pub.hazeShift>0)
    drawCommon(cmd, scene, item[fId], SceneGlobals::V_Main, Material::Ghost, false, pub);
  }

void PfxBucket::drawCommon(Tempest::Encoder<Tempest::CommandBuffer>& cmd, const SceneGlobals& scene, const Draw& itm,
                           SceneGlobals::VisCamera view, Material::AlphaFunc func, bool trl, const PubDraw& pub,
                           bool historyOwner) {
  if(itm.isEmpty())
    return;

  if(pub.alpha!=func)
    return;

  const RenderPipeline* pso = nullptr;
  switch(view) {
    case SceneGlobals::V_Shadow0:
    case SceneGlobals::V_Shadow1:
    case SceneGlobals::V_Vsm:
      pso = itm.pShadow;
      break;
    case SceneGlobals::V_Main:
      pso = historyOwner ? itm.pHistory : itm.pMain;
      break;
    case SceneGlobals::V_HiZ:
    case SceneGlobals::V_Count:
      break;
    }
  if(pso==nullptr)
    return;

  if(view==SceneGlobals::V_Main || Material::isTextureInShadowPass(pub.alpha)) {
    auto smp = SceneGlobals::isShadowView(SceneGlobals::VisCamera(view)) ? Sampler::trillinear() : Sampler::anisotrophy();
    if(trl) {
      cmd.setBinding(L_Diffuse, pub.trl);
      }
    else if(!pub.frames.empty() && pub.texAniFPSInv!=0) {
      auto frame = size_t((itm.timeShift+scene.tickCount)/pub.texAniFPSInv);
      cmd.setBinding(L_Diffuse, pub.frames[frame%pub.frames.size()]);
      }
    else {
      cmd.setBinding(L_Diffuse, pub.tex);
      }
    cmd.setBinding(L_Sampler, smp);
    if(view==SceneGlobals::V_Main && pub.alpha==Material::Transparent && !pub.normal.isEmpty() && !pub.orm.isEmpty() &&
       Shaders::options().doMaterialMaps) {
      cmd.setBinding(L_Normal, pub.normal);
      cmd.setBinding(L_Orm,    pub.orm);
      }
    }

  if(view==SceneGlobals::V_Main && Material::isShadowmapRequired(pub.alpha)) {
    cmd.setBinding(L_Shadow0,  *scene.shadowMap[0],Resources::shadowSampler());
    cmd.setBinding(L_Shadow1,  *scene.shadowMap[1],Resources::shadowSampler());
    DrawCommands::bindSunVsm(cmd, scene, L_VsmPageTbl, L_VsmPageAtlas);
    }

  if(view==SceneGlobals::V_Main && Material::isSceneInfoRequired(pub.alpha)) {
    // a haze shifts the finished frame (the copy made before its pass), a ghost the opaque scene
    cmd.setBinding(L_SceneClr, pub.hazeShift>0 ? *scene.sceneHaze : *scene.sceneColor, Sampler::bilinear(ClampMode::MirroredRepeat));
    cmd.setBinding(L_GDepth,   *scene.sceneDepth, Sampler::nearest (ClampMode::MirroredRepeat));
    }

  if(view==SceneGlobals::V_Main && pub.alpha==Material::Transparent) {
    cmd.setBinding(L_Irradiance, *scene.irradianceLut);
    }

  if(view==SceneGlobals::V_Main && (pub.alpha==Material::Transparent || pub.alpha==Material::AdditiveLight)) {
    // soft particles (main_pfx_f/_e): the opaque depth, to fade where a sprite meets the scene
    cmd.setBinding(L_GDepth, *scene.sceneDepth, Sampler::nearest(ClampMode::ClampToEdge));
    }

  if(view==SceneGlobals::V_Main && Material::isFogRequired(pub.alpha)) {
    cmd.setBinding(L_FogLut,   *scene.fogLut,   Sampler::bilinear(ClampMode::ClampToEdge));
    cmd.setBinding(L_FogLutMs, *scene.fogLutMs, Sampler::bilinear(ClampMode::ClampToEdge));
    cmd.setBinding(L_FogOcc,   *scene.fogOcclusion);
    }

  cmd.setBinding(L_Scene, scene.uboGlobal[view]);
  cmd.setBinding(L_Pfx,   itm.pfxGpu);
  if(view==SceneGlobals::V_Main && (pub.alpha==Material::Transparent || pub.alpha==Material::AdditiveLight || pub.alpha==Material::Ghost)) {
    // the weight of the TAA reactive mask (graphics plan 1v), the "hdr" of an additive effect (main.frag PushPfx)
    cmd.setPushData(push);
    }
  cmd.setPipeline(*pso);
  cmd.draw(nullptr, 0, 6, 0, itm.count);
  }

void PfxBucket::drawCommonBatched(Tempest::Encoder<Tempest::CommandBuffer>& cmd, const SceneGlobals& scene,
                                  uint8_t fId, bool trl, SceneGlobals::VisCamera view,
                                  Material::AlphaFunc func, const PubDraw& pub,
                                  PfxBindState& st, bool historyOwner) const {
  const Draw& itm = trl ? itemTrl[fId] : item[fId];
  if(itm.isEmpty())
    return;

  if(pub.alpha!=func)
    return;

  const RenderPipeline* pso = nullptr;
  switch(view) {
    case SceneGlobals::V_Shadow0:
    case SceneGlobals::V_Shadow1:
    case SceneGlobals::V_Vsm:
      pso = itm.pShadow;
      break;
    case SceneGlobals::V_Main:
      pso = historyOwner ? itm.pHistory : itm.pMain;
      break;
    case SceneGlobals::V_HiZ:
    case SceneGlobals::V_Count:
      break;
    }
  if(pso==nullptr)
    return;

  const bool isMainView   = (view==SceneGlobals::V_Main);
  const bool isShadowView = SceneGlobals::isShadowView(view);

  const Texture2d* diffTex = nullptr;
  uintptr_t        diffId  = 0;
  if(isMainView || Material::isTextureInShadowPass(pub.alpha)) {
    if(trl) {
      diffTex = &pub.trl;
      }
    else if(!pub.frames.empty() && pub.texAniFPSInv!=0) {
      auto frame = size_t((itm.timeShift+scene.tickCount)/pub.texAniFPSInv);
      diffTex = &pub.frames[frame%pub.frames.size()];
      }
    else {
      diffTex = &pub.tex;
      }
    if(diffTex!=nullptr && !diffTex->isEmpty()) {
      if(st.model.diffuseId!=0 && st.boundDiffuse.sharesImpl(*diffTex)) {
        diffId = st.model.diffuseId;
        } else {
        uintptr_t nextId = st.model.diffuseId + 1u;
        if(nextId==0)
          nextId = 1u;
        diffId = nextId;
        }
      }
    }

  const auto step = EncodeBatchOpt::evaluatePfxBind(
    st.model,
    reinterpret_cast<uintptr_t>(pso),
    uint8_t(pub.alpha),
    isMainView,
    isShadowView,
    diffId,
    pub.hazeShift>0.f);

  if(diffTex!=nullptr && step.bindDiffuse) {
    cmd.setBinding(L_Diffuse, *diffTex);
    st.boundDiffuse = diffTex->isEmpty() ? Texture2d() : diffTex->shared();
    }
  if(step.bindSampler) {
    auto smp = isShadowView ? Sampler::trillinear() : Sampler::anisotrophy();
    cmd.setBinding(L_Sampler, smp);
    }
  if(isMainView && pub.alpha==Material::Transparent && !pub.normal.isEmpty() && !pub.orm.isEmpty() &&
     Shaders::options().doMaterialMaps) {
    if(st.boundNormal.isEmpty() || !st.boundNormal.sharesImpl(pub.normal)) {
      cmd.setBinding(L_Normal, pub.normal);
      st.boundNormal = pub.normal.shared();
      }
    if(st.boundOrm.isEmpty() || !st.boundOrm.sharesImpl(pub.orm)) {
      cmd.setBinding(L_Orm, pub.orm);
      st.boundOrm = pub.orm.shared();
      }
    }

  if(step.bindShadow) {
    cmd.setBinding(L_Shadow0,  *scene.shadowMap[0], Resources::shadowSampler());
    cmd.setBinding(L_Shadow1,  *scene.shadowMap[1], Resources::shadowSampler());
    DrawCommands::bindSunVsm(cmd, scene, L_VsmPageTbl, L_VsmPageAtlas);
    }

  if(step.bindSceneClr) {
    cmd.setBinding(L_SceneClr, pub.hazeShift>0 ? *scene.sceneHaze : *scene.sceneColor,
                   Sampler::bilinear(ClampMode::MirroredRepeat));
    }
  if(step.bindGDepthMirror) {
    cmd.setBinding(L_GDepth, *scene.sceneDepth, Sampler::nearest(ClampMode::MirroredRepeat));
    }
  if(step.bindGDepthClamp) {
    cmd.setBinding(L_GDepth, *scene.sceneDepth, Sampler::nearest(ClampMode::ClampToEdge));
    }
  if(step.bindIrradiance) {
    cmd.setBinding(L_Irradiance, *scene.irradianceLut);
    }

  if(step.bindFog) {
    cmd.setBinding(L_FogLut,   *scene.fogLut,   Sampler::bilinear(ClampMode::ClampToEdge));
    cmd.setBinding(L_FogLutMs, *scene.fogLutMs, Sampler::bilinear(ClampMode::ClampToEdge));
    cmd.setBinding(L_FogOcc,   *scene.fogOcclusion);
    }

  if(step.bindCommon) {
    cmd.setBinding(L_Scene, scene.uboGlobal[view]);
    }

  // L_Pfx and pushData must NEVER be cached across draws.
  cmd.setBinding(L_Pfx, itm.pfxGpu);
  if(step.pushData) {
    cmd.setPushData(push);
    }
  if(step.bindPso || st.boundPso!=pso) {
    cmd.setPipeline(*pso);
    st.boundPso = pso;
    }
  cmd.draw(nullptr, 0, 6, 0, itm.count);
  }
