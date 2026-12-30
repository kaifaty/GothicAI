#pragma once

#include "asset/modeltypes.h"

#include <cstddef>
#include <filesystem>
#include <fstream>
#include <memory>
#include <mutex>
#include <string_view>
#include <utility>

// Keep the opened generation alive while background readers use its offsets.
class ClipArchive final {
  public:
    struct Clip {
      std::string name;
      uint32_t layer=0,frameCount=0;
      float fps=0;
      std::vector<uint32_t> nodeIndex;
      std::vector<asset::Vec3> roots;
      uint64_t offset=0,bytes=0;
      std::string digest;
      };

    static constexpr std::string_view Magic="JCA1";
    static constexpr size_t MaxIndex=64*1024*1024, MaxBlock=256*1024*1024;
    static constexpr size_t MaxClips=100000, MaxText=4096;

    static std::shared_ptr<const ClipArchive> open(const std::filesystem::path& file,std::string_view fingerprint);
    const Clip* find(std::string_view upperManKey) const;
    std::vector<asset::AnimationSample> read(const Clip& clip) const;
    size_t cpuBytes() const;
    size_t indexBytes() const { return indexSize; }
    // Full validation for offline publication only.
    void verify() const;

  private:
    ClipArchive()=default;
    mutable std::ifstream stream;
    mutable std::mutex cursor;
    std::vector<std::pair<std::string,Clip>> index;
    size_t indexSize=0;
    uint64_t payloadSize=0;
  };
