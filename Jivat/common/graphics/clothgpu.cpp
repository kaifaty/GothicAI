#include "clothgpu.h"
#include "resources.h"

#include <Tempest/Device>
#include <Tempest/RenderState>
#include <Tempest/Shader>

#include <chrono>
#include <cstring>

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

void Shaders::compileClothGpuShaders(bool historySupported) {
  auto& device = Resources::device();

  clothGpuSim = computeShader("cloth_gpu_sim.comp.sprv");

  RenderState gbufState;
  gbufState.setCullFaceMode(RenderState::CullMode::NoCull);
  gbufState.setZTestMode(RenderState::ZTestMode::LEqual);
  gbufState.setZWriteEnabled(true);

  {
    const auto vsBlob = GothicShader::get("cloth_gpu.vert.sprv");
    const auto vs     = device.shader(vsBlob.data, vsBlob.len);

    const char* fragNames[4] = {
      "cloth_gpu.frag.sprv",
      "cloth_gpu_hist.frag.sprv",
      "cloth_gpu_orm.frag.sprv",
      "cloth_gpu_orm_hist.frag.sprv",
      };
    for(int i = 0; i < 4; ++i) {
      if((i & 1) != 0 && !historySupported)
        continue;
      const auto fsBlob = GothicShader::get(fragNames[i]);
      const auto fs     = device.shader(fsBlob.data, fsBlob.len);
      clothGpuDraw[i]   = device.pipeline(Triangles, gbufState, vs, fs);
      }
  }
  {
    const auto vsBlob = GothicShader::get("cloth_gpu_shadow.vert.sprv");
    const auto fsBlob = GothicShader::get("cloth_gpu_shadow.frag.sprv");
    const auto vs     = device.shader(vsBlob.data, vsBlob.len);
    const auto fs     = device.shader(fsBlob.data, fsBlob.len);
    clothGpuShadow    = device.pipeline(Triangles, gbufState, vs, fs);
  }
  }

void ClothGpu::Item::reset() {
  if(auto* o = liveOwner())
    o->freeSlot(id);
  ownerGuard.reset();
  id = 0u;
  }

void ClothGpu::Item::setAnchor(const Matrix4x4& mat) {
  if(auto* o = liveOwner())
    o->setSlotAnchor(id, mat);
  }

void ClothGpu::Item::setCapsules(const ClothGpuCfg::CapsuleGpu* caps, uint32_t count) {
  if(auto* o = liveOwner())
    o->setSlotCapsules(id, caps, count);
  }

void ClothGpu::Item::setFloorY(float y, bool hasFloor) {
  if(auto* o = liveOwner())
    o->setSlotFloorY(id, y, hasFloor);
  }

void ClothGpu::Item::setFrostBurn(float frost, float burn) {
  if(auto* o = liveOwner())
    o->setSlotFrostBurn(id, frost, burn);
  }

void ClothGpu::Item::setVisible(bool visible) {
  if(auto* o = liveOwner())
    o->setSlotVisible(id, visible);
  }

void ClothGpu::Item::setColors(const Vec4& mainColor, const Vec4& trimColor) {
  if(auto* o = liveOwner())
    o->setSlotColors(id, mainColor, trimColor);
  }

void ClothGpu::Item::forceReset() {
  if(auto* o = liveOwner())
    o->forceSlotReset(id);
  }

ClothGpu::ClothGpu(const SceneGlobals& scene) : scene(scene) {
  freeVerts.push_back({0u, ClothGpuCfg::MaxVerts});
  }

ClothGpu::~ClothGpu() {
  if(selfGuard)
    *selfGuard = nullptr;
  if(!buffersReady)
    return;
  Resources::recycle(std::move(stateSsbo));
  for(auto& b : instUpload)
    Resources::recycle(std::move(b));
  for(auto& b : activeUpload)
    Resources::recycle(std::move(b));
  }

void ClothGpu::ensureBuffers() {
  if(buffersReady)
    return;
  auto& device          = Resources::device();
  const size_t stateSz  = size_t(ClothGpuCfg::MaxVerts) * 3u * sizeof(Vec4);
  stateSsbo             = device.ssbo(BufferHeap::Device, Uninitialized, stateSz);
  buffersReady          = true;
  lastStats.initialized = true;
  lastStats.vramBytes   = stateSz;
  }

bool ClothGpu::allocVertsLocked(uint32_t count, uint32_t& outOffset) {
  for(size_t i = 0; i < freeVerts.size(); ++i) {
    if(freeVerts[i].count >= count) {
      outOffset = freeVerts[i].offset;
      freeVerts[i].offset += count;
      freeVerts[i].count  -= count;
      if(freeVerts[i].count == 0u)
        freeVerts.erase(freeVerts.begin() + ptrdiff_t(i));
      return true;
      }
    }
  return false;
  }

void ClothGpu::freeVertsLocked(uint32_t offset, uint32_t count) {
  if(count == 0u)
    return;
  freeVerts.push_back({offset, count});
  std::sort(freeVerts.begin(), freeVerts.end(), [](const Slice& a, const Slice& b) {
    return a.offset < b.offset;
    });
  size_t dst = 0u;
  for(size_t i = 1u; i < freeVerts.size(); ++i) {
    if(freeVerts[dst].offset + freeVerts[dst].count == freeVerts[i].offset)
      freeVerts[dst].count += freeVerts[i].count;
    else
      freeVerts[++dst] = freeVerts[i];
    }
  freeVerts.resize(dst + 1u);
  }

ClothGpu::Item ClothGpu::add(const ClothGpuCfg::ClothDesc& desc, const Matrix4x4& anchor) {
  std::lock_guard<std::mutex> guard(sync);
  if(aliveCount >= ClothGpuCfg::MaxCloths)
    return Item();

  const uint32_t cols   = ClothGpuCfg::clampSide(desc.cols);
  const uint32_t rows   = ClothGpuCfg::clampSide(desc.rows);
  const uint32_t vCount = cols * rows;
  uint32_t vOff = 0u;
  if(!allocVertsLocked(vCount, vOff))
    return Item();

  uint32_t id = 0u;
  if(!freeIds.empty()) {
    id = freeIds.back();
    freeIds.pop_back();
    } else {
    id = uint32_t(slots.size());
    slots.emplace_back();
    }

  Slot& s        = slots[id];
  s              = Slot{};
  s.alive        = true;
  s.visible      = true;
  s.needsReset   = true;
  s.hasPrevPos   = true;
  s.vertOffset   = vOff;
  s.vertCount    = vCount;
  s.cols         = cols;
  s.rows         = rows;
  s.pinMode      = desc.pinMode;
  s.preset       = uint32_t(desc.preset);
  s.seed         = mixHash(seedCounter++ * 747796405u + id * 2654435761u);
  s.hasFloor     = desc.hasFloor;
  s.floorY       = anchor.at(3, 1) - desc.height - 20.f;
  s.desc         = desc;
  s.anchor       = anchor;
  s.prevAnchor   = {anchor.at(3, 0), anchor.at(3, 1), anchor.at(3, 2)};
  ++aliveCount;
  lastStats.slotCount = aliveCount;
  return Item(selfGuard, id);
  }

void ClothGpu::freeSlot(uint32_t id) {
  std::lock_guard<std::mutex> guard(sync);
  if(id >= slots.size() || !slots[id].alive)
    return;
  freeVertsLocked(slots[id].vertOffset, slots[id].vertCount);
  slots[id].alive = false;
  freeIds.push_back(id);
  if(aliveCount > 0u)
    --aliveCount;
  lastStats.slotCount = aliveCount;
  }

void ClothGpu::setSlotAnchor(uint32_t id, const Matrix4x4& mat) {
  std::lock_guard<std::mutex> guard(sync);
  if(id >= slots.size() || !slots[id].alive)
    return;
  Slot& s = slots[id];
  const Vec3 curPos(mat.at(3, 0), mat.at(3, 1), mat.at(3, 2));
  if(s.hasPrevPos && ClothGpuCfg::shouldReset(s.prevAnchor, curPos))
    s.needsReset = true;
  s.prevAnchor = curPos;
  s.hasPrevPos = true;
  s.anchor     = mat;
  }

void ClothGpu::setSlotCapsules(uint32_t id, const ClothGpuCfg::CapsuleGpu* caps, uint32_t count) {
  std::lock_guard<std::mutex> guard(sync);
  if(id >= slots.size() || !slots[id].alive)
    return;
  Slot& s = slots[id];
  s.capsuleCnt = (caps != nullptr) ? std::min(count, ClothGpuCfg::MaxCapsules) : 0u;
  for(uint32_t i = 0u; i < s.capsuleCnt; ++i)
    s.capsules[i] = caps[i];
  }

void ClothGpu::setSlotFloorY(uint32_t id, float y, bool hasFloor) {
  std::lock_guard<std::mutex> guard(sync);
  if(id >= slots.size() || !slots[id].alive)
    return;
  slots[id].floorY   = y;
  slots[id].hasFloor = hasFloor;
  }

void ClothGpu::setSlotFrostBurn(uint32_t id, float frost, float burn) {
  std::lock_guard<std::mutex> guard(sync);
  if(id >= slots.size() || !slots[id].alive)
    return;
  slots[id].frost = std::clamp(frost, 0.f, 1.f);
  slots[id].burn  = std::clamp(burn,  0.f, 1.f);
  }

void ClothGpu::setSlotVisible(uint32_t id, bool visible) {
  std::lock_guard<std::mutex> guard(sync);
  if(id >= slots.size() || !slots[id].alive)
    return;
  if(!slots[id].visible && visible)
    slots[id].needsReset = true;
  slots[id].visible = visible;
  }

void ClothGpu::setSlotColors(uint32_t id, const Vec4& mainColor, const Vec4& trimColor) {
  std::lock_guard<std::mutex> guard(sync);
  if(id >= slots.size() || !slots[id].alive)
    return;
  slots[id].desc.colorMain = mainColor;
  slots[id].desc.colorTrim = trimColor;
  }

void ClothGpu::forceSlotReset(uint32_t id) {
  std::lock_guard<std::mutex> guard(sync);
  if(id >= slots.size() || !slots[id].alive)
    return;
  slots[id].needsReset = true;
  }

void ClothGpu::clear() {
  std::lock_guard<std::mutex> guard(sync);
  for(auto& s : slots) {
    if(s.alive) {
      freeVertsLocked(s.vertOffset, s.vertCount);
      s.alive = false;
      }
    }
  slots.clear();
  freeIds.clear();
  freeVerts.clear();
  freeVerts.push_back({0u, ClothGpuCfg::MaxVerts});
  aliveCount           = 0u;
  activeDraws.clear();
  lastStats.slotCount    = 0u;
  lastStats.activeCloths = 0u;
  lastStats.activeVerts  = 0u;
  lastStats.activeTris   = 0u;
  }

bool ClothGpu::empty() const {
  std::lock_guard<std::mutex> guard(sync);
  return aliveCount == 0u;
  }

void ClothGpu::tick(uint64_t tickCount) {
  std::lock_guard<std::mutex> guard(sync);
  lastStats.enabled = ClothGpuCfg::enabled();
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
  }

void ClothGpu::prepare(uint8_t fId) {
  const auto t0       = std::chrono::steady_clock::now();
  const auto& shaders = Shaders::inst();

  activeDraws.clear();
  if(shaders.clothGpuSim.isEmpty() || !ClothGpuCfg::enabled()) {
    std::lock_guard<std::mutex> guard(sync);
    pendingDtSec           = 0.f;
    lastStats.enabled      = ClothGpuCfg::enabled();
    lastStats.activeCloths = 0u;
    lastStats.activeVerts  = 0u;
    lastStats.activeTris   = 0u;
    lastStats.simUs        = 0u;
    return;
    }

  const Vec3 camPos = scene.originLwc;
  float    dtSec    = 0.f;
  float    timeSec  = 0.f;
  uint32_t totVerts = 0u;
  uint32_t totTris  = 0u;

  cpuInstances.clear();
  cpuActiveIds.clear();

  {
    std::lock_guard<std::mutex> guard(sync);
    dtSec        = std::clamp(pendingDtSec, 0.f, 0.033f);
    pendingDtSec = 0.f;
    timeSec      = float(simTimeSec);
    lastStats.enabled   = true;
    lastStats.slotCount = aliveCount;

    if(aliveCount == 0u) {
      lastStats.activeCloths = 0u;
      lastStats.activeVerts  = 0u;
      lastStats.activeTris   = 0u;
      lastStats.simUs        = 0u;
      return;
      }

    cpuInstances.reserve(aliveCount);
    cpuActiveIds.reserve(aliveCount);
    activeDraws.reserve(aliveCount);

    for(Slot& s : slots) {
      if(!s.alive || !s.visible)
        continue;
      const Vec3  aPos(s.anchor.at(3, 0), s.anchor.at(3, 1), s.anchor.at(3, 2));
      const float distM = (aPos - camPos).length() * 0.01f;
      if(distM > ClothGpuCfg::MaxVisibleDistM)
        continue;

      const uint32_t instId = uint32_t(cpuInstances.size());
      ClothGpuCfg::InstanceGpu g{};
      g.anchorMat = s.anchor;
      g.dims      = {s.desc.widthTop, s.desc.widthBot, s.desc.height, s.floorY};
      uint32_t flags = 0u;
      if(s.needsReset)
        flags |= ClothGpuCfg::FlagReset;
      if(s.hasFloor)
        flags |= ClothGpuCfg::FlagHasFloor;
      g.grid      = {s.cols, s.rows, s.vertOffset,
                     (s.pinMode & 0xFFu) | ((flags & 0xFFu) << 8u) | ((s.preset & 0xFFu) << 16u)};
      g.physics   = {s.desc.complianceStruct, s.desc.complianceBend, s.desc.damping, s.desc.aeroDrag};
      g.windFade  = {s.desc.windScale, s.desc.flutterScale, ClothGpuCfg::fadeWeight(distM), s.frost};
      g.colorMain = s.desc.colorMain;
      g.colorTrim = {s.desc.colorTrim.x, s.desc.colorTrim.y, s.desc.colorTrim.z, s.burn};
      g.capInfo   = {s.capsuleCnt, s.seed, 0u, 0u};
      for(uint32_t k = 0u; k < s.capsuleCnt; ++k)
        g.capsules[k] = s.capsules[k];

      s.needsReset = false;

      cpuInstances.push_back(g);
      cpuActiveIds.push_back(instId);
      activeDraws.push_back({instId, ClothGpuCfg::drawVertexCount(s.cols, s.rows), distM <= ClothGpuCfg::ShadowDistM});
      totVerts += s.vertCount;
      totTris  += ClothGpuCfg::triangleCount(s.cols, s.rows);
      }
  }

  if(cpuInstances.empty()) {
    std::lock_guard<std::mutex> guard(sync);
    lastStats.activeCloths = 0u;
    lastStats.activeVerts  = 0u;
    lastStats.activeTris   = 0u;
    lastStats.simUs        = 0u;
    return;
    }

  ensureBuffers();

  const size_t instBytes   = cpuInstances.size() * sizeof(ClothGpuCfg::InstanceGpu);
  const size_t activeBytes = cpuActiveIds.size() * sizeof(uint32_t);
  reserveUpload(instUpload[fId],   instBytes);
  reserveUpload(activeUpload[fId], activeBytes);
  instUpload[fId].update(cpuInstances.data(), 0, instBytes);
  activeUpload[fId].update(cpuActiveIds.data(), 0, activeBytes);
  frameDtSec   = dtSec;
  frameTimeSec = timeSec;

  const uint64_t elapsedUs = uint64_t(std::chrono::duration_cast<std::chrono::microseconds>(
      std::chrono::steady_clock::now() - t0).count());
  {
    std::lock_guard<std::mutex> guard(sync);
    lastStats.activeCloths = uint32_t(cpuActiveIds.size());
    lastStats.activeVerts  = totVerts;
    lastStats.activeTris   = totTris;
    lastStats.simUs        = elapsedUs;
  }
  }

void ClothGpu::simulate(Encoder<CommandBuffer>& cmd, uint8_t fId) {
  if(activeDraws.empty())
    return;
  const auto& shaders = Shaders::inst();

  struct SimPush final {
    float    dt;
    float    timeSec;
    uint32_t activeCount;
    uint32_t maxVerts;
    };
  const SimPush push = {frameDtSec, frameTimeSec, uint32_t(cpuActiveIds.size()), ClothGpuCfg::MaxVerts};

  cmd.setDebugMarker("ClothGpuSim");
  cmd.setFramebuffer({});
  cmd.setPipeline(shaders.clothGpuSim);
  cmd.setBinding(0, scene.uboGlobal[SceneGlobals::V_Main]);
  cmd.setBinding(1, instUpload[fId]);
  cmd.setBinding(2, activeUpload[fId]);
  cmd.setBinding(3, stateSsbo);
  if(scene.envFieldTex != nullptr && !scene.envFieldTex->isEmpty())
    cmd.setBinding(4, *scene.envFieldTex, Sampler::bilinear(ClampMode::ClampToEdge));
  else
    cmd.setBinding(4, Resources::fallbackBlack(), Sampler::bilinear(ClampMode::ClampToEdge));
  cmd.setPushData(push);
  cmd.dispatch(cpuActiveIds.size(), 1u, 1u);
  }

void ClothGpu::drawGBuffer(Encoder<CommandBuffer>& cmd, uint8_t fId, bool historyOwner) {
  if(!buffersReady || activeDraws.empty() || !ClothGpuCfg::enabled())
    return;

  const auto& shaders = Shaders::inst();
  const int   idx     = (Shaders::options().doMaterialMaps ? 2 : 0) + (historyOwner ? 1 : 0);
  const auto& pso     = shaders.clothGpuDraw[idx];
  if(pso.isEmpty())
    return;

  struct DrawPush final {
    uint32_t instId;
    uint32_t maxVerts;
    };

  cmd.setPipeline(pso);
  cmd.setBinding(0, scene.uboGlobal[SceneGlobals::V_Main]);
  cmd.setBinding(1, instUpload[fId]);
  cmd.setBinding(2, stateSsbo);
  if(scene.envFieldTex != nullptr && !scene.envFieldTex->isEmpty())
    cmd.setBinding(3, *scene.envFieldTex, Sampler::bilinear(ClampMode::ClampToEdge));
  else
    cmd.setBinding(3, Resources::fallbackBlack(), Sampler::bilinear(ClampMode::ClampToEdge));

  for(const DrawEntry& d : activeDraws) {
    const DrawPush push = {d.instId, ClothGpuCfg::MaxVerts};
    cmd.setPushData(push);
    cmd.draw(nullptr, 0, d.drawVerts);
    }
  }

void ClothGpu::drawShadow(Encoder<CommandBuffer>& cmd, uint8_t fId, uint8_t layer) {
  if(!buffersReady || activeDraws.empty() || !ClothGpuCfg::enabled())
    return;

  const auto& shaders = Shaders::inst();
  if(shaders.clothGpuShadow.isEmpty())
    return;

  struct DrawPush final {
    uint32_t instId;
    uint32_t maxVerts;
    };

  const auto view = SceneGlobals::VisCamera(SceneGlobals::V_Shadow0 + layer);
  cmd.setPipeline(shaders.clothGpuShadow);
  cmd.setBinding(0, scene.uboGlobal[view]);
  cmd.setBinding(1, instUpload[fId]);
  cmd.setBinding(2, stateSsbo);

  for(const DrawEntry& d : activeDraws) {
    if(!d.castShadow)
      continue;
    const DrawPush push = {d.instId, ClothGpuCfg::MaxVerts};
    cmd.setPushData(push);
    cmd.draw(nullptr, 0, d.drawVerts);
    }
  }
