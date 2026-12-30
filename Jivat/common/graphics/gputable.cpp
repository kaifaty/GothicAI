#include "gputable.h"
#include "resources.h"

#include <algorithm>
#include <cstring>

#include "graphics/shaders.h"

using namespace Tempest;

void GpuTable::commit(Encoder<CommandBuffer>& cmd, uint8_t fId, const void* data, size_t size) {
  constexpr size_t MinBytes = 64*1024;
  auto&        device = Resources::device();
  const auto*  src    = static_cast<const uint8_t*>(data);
  const size_t words  = size/sizeof(uint32_t);

  if(gpu.isEmpty() || gpu.byteSize()<size) {
    // the frames in flight keep the old table
    const size_t capacity = std::max(MinBytes, (size + size/2 + 3) & ~size_t(3));
    Resources::recycle(std::move(gpu));
    gpu = device.ssbo(Uninitialized, capacity);
    if(size>0)
      gpu.updateAsync(data, 0, size);
    current.resize(words);
    if(size>0)
      std::memcpy(current.data(), src, size);
    return;
    }

  // patch.comp: the changed blocks (destination, source and size in words), then their data
  const size_t known = current.size();
  current.resize(words);
  patch.clear();
  for(size_t at=0; at<words; at+=BlockWords) {
    const size_t count = std::min<size_t>(BlockWords, words-at);
    const auto*  block = src + at*sizeof(uint32_t);
    if(at+count<=known && std::memcmp(current.data()+at, block, count*sizeof(uint32_t))==0)
      continue;
    std::memcpy(current.data()+at, block, count*sizeof(uint32_t));
    patch.insert(patch.end(), {uint32_t(at), 0u, uint32_t(count)});
    }
  if(patch.empty())
    return;

  const size_t header = patch.size();
  for(size_t i=0; i<header; i+=3) {
    const auto dst = patch[i], count = patch[i+2];
    patch[i+1] = uint32_t(patch.size());
    patch.insert(patch.end(), current.begin()+dst, current.begin()+dst+count);
    }

  auto&        st    = stage[fId];
  const size_t bytes = patch.size()*sizeof(uint32_t);
  if(st.byteSize()<bytes) {
    Resources::recycle(std::move(st));
    st = device.ssbo(BufferHeap::Upload, Uninitialized, (bytes + bytes/2 + 3) & ~size_t(3));
    }
  // host-visible memory of this frame: the frame that used it last has completed
  st.update(patch.data(), 0, bytes);

  cmd.setFramebuffer({});
  cmd.setBinding(0, gpu);
  cmd.setBinding(1, st);
  cmd.setPipeline(Shaders::inst().patch);
  cmd.dispatch(header/3);
  }

void GpuTable::clear() {
  if(!gpu.isEmpty())
    Resources::recycle(std::move(gpu));
  for(auto& st:stage)
    if(!st.isEmpty())
      Resources::recycle(std::move(st));
  gpu = StorageBuffer();
  for(auto& st:stage)
    st = StorageBuffer();
  current.clear();
  }
