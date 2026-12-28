#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace MusicRender {

inline constexpr uint32_t SampleRate  = 44100;
inline constexpr uint16_t Channels    = 2;
inline constexpr uint64_t MaxRenderMs = 600000;

struct Resolver {
  std::function<std::vector<uint8_t>(std::string_view file)> readSegment;
  std::function<std::vector<uint8_t>(std::string_view file)> readStyle;
  std::function<std::vector<uint8_t>(std::string_view file)> readDls;
  };

struct Result {
  bool                       ok = false;
  std::vector<uint8_t>       wavBytes;
  uint32_t                   sampleRate  = SampleRate;
  uint16_t                   channels    = Channels;
  uint64_t                   durationMs  = 0;
  uint64_t                   loopStartMs = 0;
  uint64_t                   loopEndMs   = 0;
  std::optional<std::string> failure;
  };

// Deterministically renders an .SGT segment (with its referenced .STY/.DLS files) via
// Dx8::DirectMusic + Dx8::Music + Dx8::Mixer + TinySoundFont into 44,100 Hz stereo PCM16 RIFF/WAVE.
Result renderSegment(const std::vector<uint8_t>& sgtBytes,
                     const Resolver& resolver,
                     uint64_t maxDurationMs = MaxRenderMs);

// Encodes interleaved PCM16 frames into a canonical 44-byte RIFF/WAVE container.
std::vector<uint8_t> encodeWavPcm16(const int16_t* samples,
                                    size_t frameCount,
                                    uint32_t sampleRate = SampleRate,
                                    uint16_t channels   = Channels);

}
