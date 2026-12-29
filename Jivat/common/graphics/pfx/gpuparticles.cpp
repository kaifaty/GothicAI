#include "gpuparticles.h"
#include "resources.h"

#include <Tempest/Device>
#include <Tempest/Log>

#include <chrono>

#include "graphics/sceneglobals.h"
#include "graphics/shaders.h"
#include "shader.h"

using namespace Tempest;

namespace {

void reserveUpload(StorageBuffer& buf, size_t bytes) {
  if(buf.byteSize() >= bytes)
    return;
  Resources::recycle(std::move(buf));
  buf = Resources::device().ssbo(BufferHeap::Upload, Uninitialized, std::max<size_t>(bytes + bytes / 2, 4096));
  }

uint32_t mixHash(uint32_t x) {
  x ^= x >> 16u;
  x *= 0x7FEB352Du;
  x ^= x >> 15u;
  x *= 0x846CA68Bu;
  x ^= x >> 16u;
  return x;
  }

} // namespace

void Shaders::compileGpuParticlesShaders() {
  auto& device = Resources::device();

  gpuPfxInit     = computeShader("gpu_particles_init.comp.sprv");
  gpuPfxPrepare  = computeShader("gpu_particles_prepare.comp.sprv");
  gpuPfxEmit     = computeShader("gpu_particles_emit.comp.sprv");
  gpuPfxSim      = computeShader("gpu_particles_sim.comp.sprv");
  gpuPfxFinalize = computeShader("gpu_particles_finalize.comp.sprv");

  const auto vsBlob = GothicShader::get("gpu_particles.vert.sprv");
  const auto fsBlob = GothicShader::get("gpu_particles.frag.sprv");
  const auto vs     = device.shader(vsBlob.data, vsBlob.len);
  const auto fs     = device.shader(fsBlob.data, fsBlob.len);

  {
    RenderState addState;
    addState.setCullFaceMode(RenderState::CullMode::NoCull);
    addState.setZTestMode(RenderState::ZTestMode::LEqual);
    addState.setZWriteEnabled(false);
    addState.setBlendSource(RenderState::BlendMode::SrcAlpha);
    addState.setBlendDest(RenderState::BlendMode::One);
    gpuPfxDrawAdd = device.pipeline(Triangles, addState, vs, fs);
  }
  {
    RenderState alphaState;
    alphaState.setCullFaceMode(RenderState::CullMode::NoCull);
    alphaState.setZTestMode(RenderState::ZTestMode::LEqual);
    alphaState.setZWriteEnabled(false);
    alphaState.setBlendSource(RenderState::BlendMode::SrcAlpha);
    alphaState.setBlendDest(RenderState::BlendMode::OneMinusSrcAlpha);
    gpuPfxDrawAlpha = device.pipeline(Triangles, alphaState, vs, fs);
  }
  }

GpuParticles::GpuParticles(const SceneGlobals& scene) : scene(scene) {
  }

GpuParticles::~GpuParticles() {
  if(!buffersReady)
    return;
  Resources::recycle(std::move(pool));
  Resources::recycle(std::move(deadList));
  Resources::recycle(std::move(alive[0]));
  Resources::recycle(std::move(alive[1]));
  Resources::recycle(std::move(drawAdd));
  Resources::recycle(std::move(drawAlpha));
  Resources::recycle(std::move(counters));
  for(auto& b : spawnUpload)
    Resources::recycle(std::move(b));
  }

void GpuParticles::ensureBuffers() {
  if(buffersReady)
    return;
  auto& device = Resources::device();
  const size_t poolBytes = size_t(GpuPfx::Capacity) * sizeof(GpuPfx::ParticleGpu);
  const size_t listBytes = size_t(GpuPfx::Capacity) * sizeof(uint32_t);
  pool      = device.ssbo(BufferHeap::Device, Uninitialized, poolBytes);
  deadList  = device.ssbo(BufferHeap::Device, Uninitialized, listBytes);
  alive[0]  = device.ssbo(BufferHeap::Device, Uninitialized, listBytes);
  alive[1]  = device.ssbo(BufferHeap::Device, Uninitialized, listBytes);
  drawAdd   = device.ssbo(BufferHeap::Device, Uninitialized, listBytes);
  drawAlpha = device.ssbo(BufferHeap::Device, Uninitialized, listBytes);
  counters  = device.ssbo(BufferHeap::Device, Uninitialized, GpuPfx::CountersBytes);

  lastStats.vramBytes   = poolBytes + listBytes * 5u + GpuPfx::CountersBytes;
  lastStats.initialized = true;
  buffersReady          = true;
  needsInit             = true;
  ping                  = 0u;
  }

void GpuParticles::enqueueLocked(const GpuPfx::SpawnParams& params) {
  if(params.count == 0u || !GpuPfx::enabled())
    return;
  if(pendingCmds.size() >= GpuPfx::MaxSpawnCmdsPerFrame || pendingSpawns >= GpuPfx::Capacity) {
    lastStats.totalDropped += params.count;
    return;
    }
  const uint32_t allowed = std::min(params.count, GpuPfx::Capacity - pendingSpawns);
  if(allowed < params.count)
    lastStats.totalDropped += (params.count - allowed);

  GpuPfx::SpawnParams clamped = params;
  clamped.count               = allowed;
  const uint32_t seed = mixHash(frameCounter * 2654435761u + uint32_t(pendingCmds.size()) * 747796405u + pendingSpawns);
  pendingCmds.push_back(GpuPfx::packSpawnCmd(clamped, pendingSpawns, seed));
  pendingSpawns += allowed;

  const double lifeTop = double(std::max(0.1f, std::max(params.lifeMin, params.lifeMax)));
  activeUntil          = std::max(activeUntil, simTimeSec + lifeTop + 0.5);
  }

void GpuParticles::emit(const GpuPfx::SpawnParams& params) {
  std::lock_guard<std::mutex> guard(sync);
  enqueueLocked(params);
  }

void GpuParticles::emitBreakDebris(const Vec3& pos, asset::MaterialGroup surface, float impulse) {
  if(!GpuPfx::enabled())
    return;
  const float scale = std::clamp(impulse / 80.f, 0.65f, 1.8f);
  const auto  kind  = GpuPfx::debrisKindForSurface(surface);

  auto debris = GpuPfx::preset(kind, pos + Vec3(0.f, 18.f, 0.f), uint32_t(std::lround(72.f * scale)));
  debris.speedMin *= std::clamp(0.85f + 0.25f * scale, 0.8f, 1.4f);
  debris.speedMax *= std::clamp(0.85f + 0.25f * scale, 0.8f, 1.4f);

  auto dust = GpuPfx::preset(GpuPfx::Kind::Steam, pos + Vec3(0.f, 14.f, 0.f), uint32_t(std::lround(16.f * scale)));
  dust.radius   = 28.f;
  dust.speedMin = 35.f;
  dust.speedMax = 110.f;
  dust.lifeMin  = 0.85f;
  dust.lifeMax  = 1.75f;
  dust.sizeMin  = 18.f;
  dust.sizeMax  = 34.f;
  dust.color    = (kind == GpuPfx::Kind::DebrisWood) ? Vec4(0.42f, 0.34f, 0.24f, 0.30f)
                                                     : Vec4(0.52f, 0.50f, 0.46f, 0.34f);

  std::lock_guard<std::mutex> guard(sync);
  enqueueLocked(debris);
  enqueueLocked(dust);
  }

void GpuParticles::emitFireSparks(const Vec3& pos, float rateScale, float dtSec, uint32_t emitterId, float sizeScale) {
  if(!GpuPfx::enabled() || dtSec <= 0.f)
    return;
  // Open wood fires release sparse, buoyant glowing embers that drift gently upward in the thermal
  // plume — never fast downward metal-grinder spark streaks (Kind::Sparks stays for blade/impact hits).
  const float sz          = std::clamp(sizeScale, 0.6f, 2.0f);
  const float clampedRate = std::clamp(rateScale, 0.35f, 1.8f);
  const float expEmbers   = 2.6f * clampedRate * (0.65f + 0.35f * sz) * dtSec;

  const uint32_t h0 = mixHash(emitterId * 1664525u ^ (frameCounter * 1013904223u));
  const float    r0 = float(h0 & 0xFFFFu) / 65536.f;

  const uint32_t nEmbers = uint32_t(std::floor(expEmbers)) + (r0 < (expEmbers - std::floor(expEmbers)) ? 1u : 0u);
  if(nEmbers == 0u)
    return;

  std::lock_guard<std::mutex> guard(sync);
  auto em = GpuPfx::preset(GpuPfx::Kind::Embers, pos + Vec3(0.f, 12.f * sz, 0.f), nEmbers);
  em.radius   = 12.f * sz;
  em.dir      = {0.f, 1.f, 0.f};
  em.spread   = 0.34f;
  em.speedMin = 24.f;
  em.speedMax = 68.f * (0.85f + 0.15f * sz);
  em.lifeMin  = 0.90f;
  em.lifeMax  = 2.10f;
  em.sizeMin  = 0.45f;
  em.sizeMax  = 0.95f;
  em.color    = {1.0f, 0.44f, 0.08f, 0.88f};
  enqueueLocked(em);
  }

void GpuParticles::addBenchEmitter(GpuPfx::Kind kind, const Vec3& pos, float ratePerSec) {
  std::lock_guard<std::mutex> guard(sync);
  BenchEmitter e;
  e.kind = kind;
  e.pos  = pos;
  e.rate = std::max(0.f, ratePerSec);
  e.seed = mixHash(uint32_t(benchEmitters.size()) + 17u);
  benchEmitters.push_back(e);
  }

void GpuParticles::clearBenchEmitters() {
  std::lock_guard<std::mutex> guard(sync);
  benchEmitters.clear();
  }

void GpuParticles::clear() {
  std::lock_guard<std::mutex> guard(sync);
  pendingCmds.clear();
  pendingSpawns = 0u;
  needsInit     = true;
  activeUntil   = 0.0;
  ping          = 0u;
  }

void GpuParticles::tick(uint64_t tickCount) {
  std::lock_guard<std::mutex> guard(sync);
  ++frameCounter;
  lastStats.enabled       = GpuPfx::enabled();
  lastStats.benchEmitters = benchEmitters.size();

  if(lastTick > tickCount) {
    lastTick     = tickCount;
    pendingDtSec = 0.f;
    return;
    }

  const uint64_t dtMs = tickCount - lastTick;
  lastTick            = tickCount;
  const float dtSec   = std::clamp(float(dtMs) * 0.001f, 0.f, 0.05f);
  pendingDtSec       += dtSec;
  simTimeSec         += double(dtSec);

  if(!GpuPfx::enabled() || dtSec <= 0.f)
    return;

  for(auto& e : benchEmitters) {
    e.accum += e.rate * dtSec;
    const uint32_t n = uint32_t(std::floor(e.accum));
    if(n > 0u) {
      e.accum -= float(n);
      enqueueLocked(GpuPfx::preset(e.kind, e.pos, n));
      }
    }
  }

void GpuParticles::prepare(uint8_t fId) {
  std::lock_guard<std::mutex> guard(sync);
  frame = Frame{};
  frameCmds.clear();
  if(Shaders::inst().gpuPfxInit.isEmpty() || !GpuPfx::enabled()) {
    pendingCmds.clear();
    pendingSpawns       = 0u;
    pendingDtSec        = 0.f;
    lastStats.enabled   = GpuPfx::enabled();
    lastStats.active    = false;
    lastStats.lastFrameCmds  = 0u;
    lastStats.lastFrameSpawn = 0u;
    return;
    }

  frameCmds.swap(pendingCmds);
  frame.cmdCount = uint32_t(frameCmds.size());
  frame.spawns   = pendingSpawns;
  frame.dtSec    = std::clamp(pendingDtSec, 0.f, 0.05f);
  frame.timeSec  = float(simTimeSec);
  frame.active   = (frame.spawns > 0u) || (simTimeSec <= activeUntil);
  frame.seed     = mixHash(frameCounter * 2246822519u + 3266489917u);
  pendingSpawns  = 0u;
  pendingDtSec   = 0.f;

  lastStats.enabled        = true;
  lastStats.active         = frame.active;
  lastStats.lastFrameCmds  = frame.cmdCount;
  lastStats.lastFrameSpawn = frame.spawns;
  lastStats.totalSpawned  += frame.spawns;

  // True 0 ms GPU cost when idle and already initialized
  if(!frame.active && (!needsInit || !buffersReady))
    return;
  ensureBuffers();
  frame.init = needsInit;
  needsInit  = false;
  if(frame.active && frame.spawns > 0u && !frameCmds.empty()) {
    auto& up = spawnUpload[fId];
    reserveUpload(up, frameCmds.size() * sizeof(GpuPfx::SpawnCmdGpu));
    up.update(frameCmds.data(), 0, frameCmds.size() * sizeof(GpuPfx::SpawnCmdGpu));
    }
  }

void GpuParticles::simulate(Encoder<CommandBuffer>& cmd, uint8_t fId) {
  if(!frame.active && !frame.init) {
    lastStats.simUs = 0u;
    return;
    }
  const auto& shaders = Shaders::inst();
  const auto  t0      = std::chrono::steady_clock::now();

  cmd.setFramebuffer({});
  cmd.setDebugMarker("GpuParticles-sim");

  if(frame.init) {
    const uint32_t cap = GpuPfx::Capacity;
    cmd.setPipeline(shaders.gpuPfxInit);
    cmd.setBinding(0, deadList);
    cmd.setBinding(1, counters);
    cmd.setPushData(cap);
    cmd.dispatch((GpuPfx::Capacity + 63u) / 64u, 1u, 1u);
    if(!frame.active) {
      lastStats.simUs = uint64_t(std::chrono::duration_cast<std::chrono::microseconds>(
                                   std::chrono::steady_clock::now() - t0).count());
      return;
      }
    }

  // Pass 1: Prepare deterministic spawn quota & indirect dispatch sizes
  struct PreparePush {
    uint32_t requestedSpawns;
    uint32_t capacity;
    } prepPush = {frame.spawns, GpuPfx::Capacity};

  cmd.setPipeline(shaders.gpuPfxPrepare);
  cmd.setBinding(0, counters);
  cmd.setPushData(prepPush);
  cmd.dispatch(1u, 1u, 1u);

  // Pass 2: Emit new particles on GPU (0 workgroups via dispatchIndirect when frameSpawns == 0)
  if(frame.cmdCount > 0u && frame.spawns > 0u) {
    auto& up = spawnUpload[fId];

    struct EmitPush {
      uint32_t cmdCount;
      uint32_t frameSeed;
      } emitPush = {frame.cmdCount, frame.seed};

    cmd.setPipeline(shaders.gpuPfxEmit);
    cmd.setBinding(0, up);
    cmd.setBinding(1, deadList);
    cmd.setBinding(2, alive[ping]);
    cmd.setBinding(3, pool);
    cmd.setBinding(4, counters);
    cmd.setPushData(emitPush);
    cmd.dispatchIndirect(counters, GpuPfx::OffsetEmitDispatch);
    }

  // Pass 3: Simulate alive particles (WorldWind + FoliageFront + curl-noise + screen-space depth/normal collisions)
  const uint32_t pong = ping ^ 1u;
  const bool hasDepthNormals = (scene.sceneDepth != &Resources::fallbackBlack()) &&
                               (scene.gbufNormals != &Resources::fallbackBlack());
  struct SimPush {
    float    dt;
    float    timeSec;
    uint32_t capacity;
    uint32_t flags;
    } simPush = {frame.dtSec, frame.timeSec, GpuPfx::Capacity, hasDepthNormals ? 1u : 0u};

  cmd.setPipeline(shaders.gpuPfxSim);
  cmd.setBinding(0, scene.uboGlobal[SceneGlobals::V_Main]);
  cmd.setBinding(1, pool);
  cmd.setBinding(2, alive[ping]);
  cmd.setBinding(3, alive[pong]);
  cmd.setBinding(4, deadList);
  cmd.setBinding(5, drawAdd);
  cmd.setBinding(6, drawAlpha);
  cmd.setBinding(7, counters);
  cmd.setBinding(8, *scene.sceneDepth,  Sampler::nearest(ClampMode::ClampToEdge));
  cmd.setBinding(9, *scene.gbufNormals, Sampler::nearest(ClampMode::ClampToEdge));
  if(scene.envFieldTex != nullptr && !scene.envFieldTex->isEmpty())
    cmd.setBinding(10, *scene.envFieldTex, Sampler::bilinear(ClampMode::ClampToEdge));
  else
    cmd.setBinding(10, Resources::fallbackBlack(), Sampler::bilinear(ClampMode::ClampToEdge));
  const bool water = scene.waterSurfaceTex!=nullptr && scene.waterFlowTex!=nullptr;
  if(water) {
    cmd.setBinding(11, *scene.waterSurfaceTex, Sampler::nearest());
    cmd.setBinding(12, *scene.waterFlowTex,    Sampler::bilinear(ClampMode::Repeat));
    } else {
    cmd.setBinding(11, Resources::fallbackBlack(), Sampler::nearest());
    cmd.setBinding(12, Resources::fallbackBlack(), Sampler::nearest());
    }
  cmd.setPushData(simPush);
  cmd.dispatchIndirect(counters, GpuPfx::OffsetSimDispatch);

  // Pass 4: Finalize alive count and both DrawIndirectCommand structs
  cmd.setPipeline(shaders.gpuPfxFinalize);
  cmd.setBinding(0, counters);
  cmd.dispatch(1u, 1u, 1u);

  ping = pong;
  lastStats.simUs = uint64_t(std::chrono::duration_cast<std::chrono::microseconds>(
                               std::chrono::steady_clock::now() - t0).count());
  }

void GpuParticles::drawTranslucent(Encoder<CommandBuffer>& cmd, uint8_t /*fId*/) {
  if(!buffersReady || !frame.active || !GpuPfx::enabled())
    return;
  const auto& shaders = Shaders::inst();
  if(shaders.gpuPfxDrawAdd.isEmpty() || shaders.gpuPfxDrawAlpha.isEmpty())
    return;

  struct DrawPush {
    uint32_t isAdditive;
    float    timeSec;
    };
  const float timeSec = frame.timeSec;

  // Additive sparks & embers (SrcAlpha, One)
  {
    DrawPush push = {1u, timeSec};
    cmd.setBinding(0, scene.uboGlobal[SceneGlobals::V_Main]);
    cmd.setBinding(1, pool);
    cmd.setBinding(2, drawAdd);
    cmd.setBinding(3, *scene.sceneDepth, Sampler::nearest(ClampMode::ClampToEdge));
    cmd.setBinding(4, *scene.fogLut,     Sampler::bilinear(ClampMode::ClampToEdge));
    cmd.setPipeline(shaders.gpuPfxDrawAdd);
    cmd.setPushData(push);
    cmd.drawIndirect(counters, GpuPfx::OffsetDrawAdd);
  }

  // Alpha-blended snow, steam/smoke & faceted micro-debris (SrcAlpha, OneMinusSrcAlpha)
  {
    DrawPush push = {0u, timeSec};
    cmd.setBinding(0, scene.uboGlobal[SceneGlobals::V_Main]);
    cmd.setBinding(1, pool);
    cmd.setBinding(2, drawAlpha);
    cmd.setBinding(3, *scene.sceneDepth, Sampler::nearest(ClampMode::ClampToEdge));
    cmd.setBinding(4, *scene.fogLut,     Sampler::bilinear(ClampMode::ClampToEdge));
    cmd.setPipeline(shaders.gpuPfxDrawAlpha);
    cmd.setPushData(push);
    cmd.drawIndirect(counters, GpuPfx::OffsetDrawAlpha);
  }
  }
