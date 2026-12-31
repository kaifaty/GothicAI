#pragma once

#include <Tempest/CommandBuffer>
#include <Tempest/Encoder>
#include <Tempest/StorageBuffer>
#include <cstdint>
#include <vector>

#include "resourcetypes.h"

// A table of records the CPU builds whole and the GPU keeps in one buffer (DrawBuckets, LandscapeSeamField). The changed blocks go up in
// the commands of the frame, after the earlier frames have read the previous records. The buffer, and with it every
// cached descriptor set that holds it, lives until the table outgrows it.
class GpuTable final {
  public:
    static constexpr uint32_t BlockWords = 1024; // words one workgroup of patch.comp copies

    template<class T>
    void commit(Tempest::Encoder<Tempest::CommandBuffer>& cmd, uint8_t fId, const std::vector<T>& records) {
      static_assert(sizeof(T)%sizeof(uint32_t)==0);
      commit(cmd, fId, records.data(), records.size()*sizeof(T));
      }

    void clear(); // the frames in flight keep the buffers

    const Tempest::StorageBuffer& ssbo() const { return gpu; }

  private:
    void commit(Tempest::Encoder<Tempest::CommandBuffer>& cmd, uint8_t fId, const void* data, size_t size);

    Tempest::StorageBuffer gpu;
    Tempest::StorageBuffer stage[ResourceTypes::MaxFramesInFlight];
    std::vector<uint32_t>  current; // what the GPU's table holds after the commands recorded so far
    std::vector<uint32_t>  patch;
  };
