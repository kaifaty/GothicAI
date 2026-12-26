#include "grassbend.h"

#include <Tempest/Device>

#include "graphics/sceneglobals.h"
#include "graphics/shaders.h"
#include "resources.h"

using namespace Tempest;

GrassBendField::~GrassBendField() {
  if(allocated) {
    for(auto& img : tex)
      if(!img.isEmpty())
        Resources::recycle(std::move(img));
    if(actorSsbo.byteSize() != 0)
      Resources::recycle(std::move(actorSsbo));
    allocated = false;
    }
  }

void GrassBendField::reset() {
  primed          = false;
  activeNow       = false;
  pendingDispatch = false;
  lastTick        = uint64_t(-1);
  curGrid         = {};
  prevGrid        = {};
  track.clear();
  }

void GrassBendField::setActors(const GrassBend::ActorInput* actors, size_t count) {
  const size_t n = std::min(count, size_t(GrassBend::MaxActors));
  actorCount = uint32_t(n);
  for(size_t i = 0; i < n; ++i)
    rawActors[i] = actors[i];
  }

void GrassBendField::ensureResources() {
  if(allocated)
    return;
  auto& device = Resources::device();
  for(auto& img : tex)
    img = device.image2d(TextureFormat::RGBA16F, GrassBend::GridSize, GrassBend::GridSize);
  actorSsbo = device.ssbo(BufferHeap::Upload, Uninitialized, sizeof(actorsCpu));
  allocated = true;
  primed    = false;
  curIdx    = 0;
  prevIdx   = 0;
  readIdx   = 0;
  }

void GrassBendField::prepare(SceneGlobals& scene, const Vec3& camPos, uint64_t tickCount, bool active) {
  pendingDispatch = false;
  if(!active || Shaders::inst().grassBend.isEmpty()) {
    activeNow = false;
    primed    = false;
    lastTick  = uint64_t(-1);
    curGrid   = {};
    prevGrid  = {};
    scene.setGrassBendGrid({}, nullptr, {}, nullptr);
    return;
    }

  ensureResources();

  float dtSec = 1.f / 60.f;
  bool  clockReset = false;
  if(lastTick != uint64_t(-1)) {
    if(tickCount >= lastTick && tickCount - lastTick < 1000u)
      dtSec = float(tickCount - lastTick) * 0.001f;
    else
      clockReset = true;
    }
  lastTick = tickCount;
  if(clockReset)
    track.clear();

  // Per-actor horizontal velocity from the last tick's positions, for directional grass parting.
  track.update(rawActors.data(), actorCount, dtSec, actorsCpu.data());
  actorSsbo.update(actorsCpu.data(), 0, sizeof(actorsCpu));

  int32_t newCellX = 0, newCellZ = 0;
  float   originX  = 0.f, originZ = 0.f;
  GrassBend::snapGridOrigin(camPos.x, camPos.z, newCellX, newCellZ, originX, originZ);

  int32_t shiftX   = 0;
  int32_t shiftZ   = 0;
  bool    clearAll = !primed || clockReset;
  if(!clearAll) {
    shiftX = newCellX - gridCellX;
    shiftZ = newCellZ - gridCellZ;
    if(std::abs(shiftX) >= int32_t(GrassBend::GridSize) ||
       std::abs(shiftZ) >= int32_t(GrassBend::GridSize)) {
      shiftX   = 0;
      shiftZ   = 0;
      clearAll = true;
      }
    }

  // Paused frame (dt==0) with no grid shift and already primed: keep both buffers stable with zero motion.
  if(!clearAll && dtSec <= 0.f && shiftX == 0 && shiftZ == 0) {
    prevIdx  = curIdx;
    prevGrid = curGrid;
    activeNow = true;
    scene.setGrassBendGrid(curGrid, &tex[curIdx], prevGrid, &tex[prevIdx]);
    return;
    }

  const uint8_t srcIdx   = curIdx;
  const uint8_t writeIdx = uint8_t(curIdx ^ 1u);

  const Vec4 nextGrid(originX, originZ, GrassBend::InvExtentCm, 1.f);
  prevGrid = clearAll ? nextGrid : curGrid;
  curGrid  = nextGrid;

  GrassBend::Push push;
  push.originX     = originX;
  push.originZ     = originZ;
  push.cellSizeCm  = GrassBend::CellSizeCm;
  push.bendDecay   = GrassBend::decayFactor(dtSec, GrassBend::RecoveryTauSec);
  push.squashDecay = GrassBend::decayFactor(dtSec, GrassBend::SquashTauSec);
  push.shiftX      = shiftX;
  push.shiftZ      = shiftZ;
  push.actorCount  = actorCount;
  push.clearAll    = clearAll ? 1u : 0u;

  readIdx         = srcIdx;
  prevIdx         = clearAll ? writeIdx : srcIdx;
  curIdx          = writeIdx;
  gridCellX       = newCellX;
  gridCellZ       = newCellZ;
  primed          = true;
  activeNow       = true;
  pendingPush     = push;
  pendingDispatch = true;

  scene.setGrassBendGrid(curGrid, &tex[curIdx], prevGrid, &tex[prevIdx]);
  }

void GrassBendField::dispatch(Encoder<CommandBuffer>& cmd) {
  if(!pendingDispatch || !allocated)
    return;
  pendingDispatch = false;
  const auto& pso = Shaders::inst().grassBend;
  if(pso.isEmpty())
    return;

  cmd.setFramebuffer({});
  cmd.setDebugMarker("GrassBend");
  cmd.setPipeline(pso);
  cmd.setBinding(0, tex[readIdx], Sampler::nearest(ClampMode::ClampToEdge));
  cmd.setBinding(1, tex[curIdx]);
  cmd.setBinding(2, actorSsbo);
  cmd.setPushData(pendingPush);
  cmd.dispatch(GrassBend::GridSize / 16u, GrassBend::GridSize / 16u, 1u);
  }
