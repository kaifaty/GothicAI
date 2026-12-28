#include "clustershoots.h"

#include <Tempest/Device>
#include <Tempest/Log>
#include <algorithm>
#include <stdexcept>

#include "graphics/clusterpagepool.h"
#include "graphics/meshlevels.h"
#include "graphics/mesh/shootdata.h"
#include "graphics/shaders.h"
#include "resources.h"
#include "visbuffer.h"

using namespace Tempest;

namespace {
  // 13 shoot counters, a dispatch command, ordering stats and 256 bins. Round the
  // clear up to a whole copy.comp workgroup before the per-entry scratch.
  constexpr uint32_t OrderHeader = 320;
  constexpr uint32_t SampleWords = 23;

  // shoot_density.glsl: fields F0..F2, followed by the raw seven-bit .clod level.
  constexpr size_t RasterLevels = 3+128;
  using RasterSample = uint64_t[2][RasterLevels][9];

  void copyRaster(Encoder<CommandBuffer>& cmd, const StorageBuffer& dst, const StorageBuffer& src) {
    cmd.setFramebuffer({});
    cmd.setBinding(0,dst);
    cmd.setBinding(1,src);
    cmd.setPipeline(Shaders::inst().copyBuf);
    cmd.dispatchThreads(sizeof(RasterSample)/sizeof(uint32_t));
    }
  }

uint32_t ClusterShoots::add(std::vector<uint32_t>&& words) {
  if(words.empty())
    return 0;
  const auto it = std::find_if(slots.begin(), slots.end(), [](const auto& slot) { return slot.empty(); });
  if(it==slots.end())
    throw std::runtime_error("Too many shoot assets for the GPU ID");
  const auto index = uint32_t(it-slots.begin());
  // The GPU does not need the magic. isClosedShoot() of shoot_data.glsl reads this instead.
  words[0] = ShootData::isClosed(words) ? 1u : 0u;
  Log::i("[shoots] slot=", index, " placements=", words[4], " groups=", words[6], " closed=", words[0],
         " bytes=", uint64_t(words.size()*sizeof(uint32_t)));
  *it = std::move(words);
  dirty = true;
  return index+1u;
  }

void ClusterShoots::remove(uint32_t slot) {
  if(slot==0)
    return;
  slots[slot-1] = {};
  dirty = true;
  }

void ClusterShoots::resetDevice() {
  data = {};
  jobs = {};
  indirect = {};
  zero = {};
  sunBudget = {};
  budgetReady = false;
  samples = {};
  raster = {};
  rasterZero = {};
  rasterSamples = {};
  dirty = true;
  }

void ClusterShoots::beginVoxelStats(Encoder<CommandBuffer>& cmd, uint8_t fId) {
  auto& device = Resources::device();
  auto& sample = rasterSamples[fId%rasterSamples.size()];
  RasterSample counts = {};
  if(raster.isEmpty()) {
    raster     = device.ssbo(BufferHeap::Device, Uninitialized, sizeof(counts));
    rasterZero = device.ssbo(counts, sizeof(counts));
    }
  if(sample.frame!=0) {
    device.readBytes(sample.read, &counts, sizeof(counts));
    for(size_t view=0; view<2; ++view)
      for(size_t level=0; level<RasterLevels; ++level) {
        const auto& v = counts[view][level];
        if(v[0]!=0)
          Log::i("[voxel-stats] frame=", sample.frame, view==0 ? " camera" : " sun",
                 " level=", level<3 ? "F" : "V", level<3 ? level : level-3, " jobs=", v[0],
                 " boxes=", v[1], " culled=", v[2], " depthReject=", v[3], " rays=", v[4],
                 " boxMiss=", v[5], " steps=", v[6], " hits=", v[7], " fast=", v[8]);
        }
    sample.frame = 0;
    }
  copyRaster(cmd, raster, rasterZero);
  }

void ClusterShoots::endVoxelStats(Encoder<CommandBuffer>& cmd, uint8_t fId, uint64_t frame) {
  auto& sample = rasterSamples[fId%rasterSamples.size()];
  if(sample.read.isEmpty())
    sample.read = Resources::device().ssbo(BufferHeap::Readback, Uninitialized, sizeof(RasterSample));
  copyRaster(cmd, sample.read, raster);
  sample.frame = frame;
  }

void ClusterShoots::prepare(uint8_t fId, uint64_t frame) {
  static_assert(ClusterPagePool::FramesInFlight == 3);
  sampleIndex = uint32_t(fId % samples.size());
  sampleFrame = (frame % 60u == 0u || MeshLevels::vsmFrameStatsEnabled()) ? frame : 0u;
  for(auto& s : samples[sampleIndex]) {
    if(s.frame==0)
      continue;
    uint32_t values[SampleWords] = {};
    Resources::device().readBytes(s.read, values, sizeof(values));
    Log::i("[shoots] frame=", s.frame, &s==&samples[sampleIndex][0] ? " camera" : " sun",
           " jobs=", values[3], " groups=", values[4], " fallback=", values[5],
           " overflow=", values[6], " signature=", values[7], " fields=", values[8]+values[9]+values[10],
           " levels=", values[8], ",", values[9], ",", values[10], " culled=", values[11], " mixed=", values[12],
           " ordered=", values[16], " bins=", values[17]);
    if(values[18]|values[19]|values[20]|values[21]|values[22])
      Log::i("[shoot-lod] frame=", s.frame, &s==&samples[sampleIndex][0] ? " camera" : " sun",
             " ranges=", values[18], ",", values[19], ",", values[20], ",", values[21], ",", values[22]);
    s.frame = 0;
    }
  if(!dirty)
    return;
  size_t count = slots.size();
  for(const auto& slot : slots)
    count += slot.size();
  Resources::recycle(std::move(data));
  // densityVersion() of shoot_data.glsl.
  fields = std::any_of(slots.begin(), slots.end(), [](const auto& slot) {
    return slot.size()>1u && slot[1]>=2u && slot[1]<ShootData::ThinnedVersion;
    });
  if(count>slots.size()) {
    auto& dev = Resources::device();
    if(count>dev.properties().ssbo.maxRange / sizeof(uint32_t) || count>UINT32_MAX)
      throw std::runtime_error("Shoot data exceeds the device storage buffer range");
    std::vector<uint32_t> words(slots.size());
    words.reserve(count);
    for(size_t i=0; i<slots.size(); ++i) {
      if(slots[i].empty())
        continue;
      words[i] = uint32_t(words.size());
      words.insert(words.end(), slots[i].begin(), slots[i].end());
      }
    data = dev.ssbo(words.data(), words.size()*sizeof(uint32_t));
    if(jobs.isEmpty()) {
      const uint32_t init[OrderHeader] = {0u,1u,1u};
      const uint32_t cap = uint32_t(std::min(65535, dev.properties().compute.maxGroups.x));
      jobs     = dev.ssbo(BufferHeap::Device, Uninitialized, size_t(cap)*16u);
      zero     = dev.ssbo(init, sizeof(init));
      // Previous decision, signed pair deltas for 2 mips x 16 rings and queue reuse.
      const uint32_t budget[1+2*16+1] = {};
      sunBudget = dev.ssbo(budget, sizeof(budget));
      }
    }
  dirty = false;
  }

void ClusterShoots::begin(Encoder<CommandBuffer>& cmd, uint32_t capacity, bool shadow) {
  const bool sort = !Shaders::inst().shootOrder.isEmpty();
  const size_t words = sort ? OrderHeader + size_t(capacity)*(shadow ? 5u : 2u) : SampleWords;
  if(indirect.byteSize()<words*sizeof(uint32_t)) {
    Resources::recycle(std::move(indirect));
    indirect = Resources::device().ssbo(BufferHeap::Device, Uninitialized, words*sizeof(uint32_t));
    }
  cmd.setBinding(0, indirect);
  cmd.setBinding(1, zero);
  cmd.setPipeline(Shaders::inst().copyBuf);
  cmd.dispatchThreads(sort ? OrderHeader : SampleWords);
  }

void ClusterShoots::order(Encoder<CommandBuffer>& cmd, bool shadow,
                          const StorageBuffer& counts, const StorageBuffer& queue) {
  const auto& pipeline = Shaders::inst().shootOrder;
  if(!pipeline.isEmpty()) {
    const bool sortAll = shadow ? ClusterPagePool::sunVoxelsSorted() : VisBuffer::fineHiZEnabled();
    // Only the voxel list is reordered. Both the camera payload and the
    // paired triangle groups at the end of the VSM queue stay in place.
    struct Push { uint32_t shadow, scatter; } push = {(shadow ? 1u : 0u) | (sortAll ? 2u : 0u), 0u};
    cmd.setBinding(0,indirect);
    cmd.setBinding(1,counts);
    cmd.setBinding(2,queue);
    cmd.setPipeline(pipeline);
    cmd.setPushData(push);
    cmd.dispatch(1u);
    push.scatter = 1u;
    cmd.setPushData(push);
    cmd.dispatchIndirect(indirect,13u*sizeof(uint32_t));
    }
  if(sampleFrame==0)
    return;
  auto& s = samples[sampleIndex][shadow ? 1 : 0];
  if(s.read.isEmpty())
    s.read = Resources::device().ssbo(BufferHeap::Readback, Uninitialized, SampleWords*sizeof(uint32_t));
  cmd.setBinding(0, s.read);
  cmd.setBinding(1, indirect);
  cmd.setPipeline(Shaders::inst().copyBuf);
  cmd.dispatchThreads(SampleWords);
  s.frame = sampleFrame;
  }

void ClusterShoots::bind(Encoder<CommandBuffer>& cmd, const StorageBuffer& meta, const StorageBuffer& poses) const {
  cmd.setBinding(21, data);
  cmd.setBinding(22, meta);
  cmd.setBinding(23, poses);
  cmd.setBinding(24, jobs);
  cmd.setBinding(25, indirect);
  cmd.setBinding(26, sunBudget);
  }

void ClusterShoots::expand(Encoder<CommandBuffer>& cmd, bool shadow, bool emit) {
  auto& sh = Shaders::inst();
  cmd.setPipeline(shadow ? (emit ? sh.shootSunEmit : sh.shootSun) : sh.shootCamera);
  cmd.dispatchIndirect(indirect, 0u);
  if(shadow && !emit) {
    cmd.setPipeline(sh.shootSunBudget);
    cmd.dispatch(1u);
    budgetReady = true;
    }
  }
