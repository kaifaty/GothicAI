#include "import/musicrender.h"

#include "dmusic/directmusic.h"
#include "dmusic/dlscollection.h"
#include "dmusic/mixer.h"
#include "dmusic/music.h"
#include "dmusic/patternlist.h"
#include "dmusic/riff.h"
#include "dmusic/segment.h"
#include "dmusic/style.h"

#include <Tempest/TextCodec>

#include <algorithm>
#include <cstring>
#include <limits>
#include <stdexcept>

namespace MusicRender {
namespace {

struct SegmentHeader {
  bool     present     = false;
  uint32_t dwRepeats   = 0;
  uint32_t mtLength    = 0;
  uint32_t mtPlayStart = 0;
  uint32_t mtLoopStart = 0;
  uint32_t mtLoopEnd   = 0;
  };

SegmentHeader readSegmentHeader(const std::vector<uint8_t>& sgtBytes) {
  SegmentHeader out;
  if(sgtBytes.size() < 12)
    return out;
  try {
    Dx8::Riff riff(sgtBytes.data(), sgtBytes.size());
    if(!riff.is("RIFF"))
      return out;
    char form[4] = {};
    riff.read(form, 4);
    if(std::memcmp(form, "DMSG", 4) != 0)
      return out;
    riff.read([&](Dx8::Riff& chunk) {
      if(chunk.is("segh") && chunk.remaning() >= 20) {
        out.present = true;
        chunk.read(&out.dwRepeats, sizeof(out.dwRepeats));
        chunk.read(&out.mtLength, sizeof(out.mtLength));
        chunk.read(&out.mtPlayStart, sizeof(out.mtPlayStart));
        chunk.read(&out.mtLoopStart, sizeof(out.mtLoopStart));
        chunk.read(&out.mtLoopEnd, sizeof(out.mtLoopEnd));
        }
      });
    }
  catch(...) {
    }
  return out;
  }

void putLe16(std::vector<uint8_t>& out, uint16_t v) {
  out.push_back(uint8_t(v & 0xFFu));
  out.push_back(uint8_t((v >> 8) & 0xFFu));
  }

void putLe32(std::vector<uint8_t>& out, uint32_t v) {
  out.push_back(uint8_t(v & 0xFFu));
  out.push_back(uint8_t((v >> 8) & 0xFFu));
  out.push_back(uint8_t((v >> 16) & 0xFFu));
  out.push_back(uint8_t((v >> 24) & 0xFFu));
  }

} // namespace

std::vector<uint8_t> encodeWavPcm16(const int16_t* samples,
                                    size_t frameCount,
                                    uint32_t sampleRate,
                                    uint16_t channels) {
  if(sampleRate == 0 || (channels != 1 && channels != 2))
    throw std::runtime_error("music render: invalid WAV parameters");

  const uint64_t totalSamples = uint64_t(frameCount) * uint64_t(channels);
  const uint64_t dataBytes64  = totalSamples * sizeof(int16_t);
  if(dataBytes64 > std::numeric_limits<uint32_t>::max() - 36u)
    throw std::runtime_error("music render: WAV exceeds 4 GiB limit");

  const uint32_t dataBytes  = uint32_t(dataBytes64);
  const uint32_t riffSize   = 36u + dataBytes;
  const uint16_t blockAlign = uint16_t(channels * sizeof(int16_t));
  const uint32_t byteRate   = sampleRate * uint32_t(blockAlign);

  std::vector<uint8_t> wav;
  wav.reserve(44u + dataBytes);

  const auto pushTag = [&wav](const char* tag) {
    wav.insert(wav.end(), tag, tag + 4);
    };

  pushTag("RIFF");
  putLe32(wav, riffSize);
  pushTag("WAVE");

  pushTag("fmt ");
  putLe32(wav, 16u);
  putLe16(wav, 1u); // PCM
  putLe16(wav, channels);
  putLe32(wav, sampleRate);
  putLe32(wav, byteRate);
  putLe16(wav, blockAlign);
  putLe16(wav, 16u);

  pushTag("data");
  putLe32(wav, dataBytes);
  if(dataBytes > 0 && samples != nullptr) {
    const auto* raw = reinterpret_cast<const uint8_t*>(samples);
    wav.insert(wav.end(), raw, raw + dataBytes);
    }
  return wav;
  }

Result renderSegment(const std::vector<uint8_t>& sgtBytes,
                     const Resolver& resolver,
                     uint64_t maxDurationMs) {
  Result res;
  if(sgtBytes.empty()) {
    res.failure = "empty segment";
    return res;
    }

  try {
    Dx8::Riff sgtRiff(sgtBytes.data(), sgtBytes.size());
    Dx8::Segment segment(sgtRiff);
    const SegmentHeader segh = readSegmentHeader(sgtBytes);

    Dx8::DirectMusic::Native callbacks;
    callbacks.segment = [&](const char16_t* file) {
      if(!resolver.readSegment)
        throw std::runtime_error("no segment resolver");
      const auto bytes = resolver.readSegment(Tempest::TextCodec::toUtf8(file));
      Dx8::Riff riff(bytes.data(), bytes.size());
      return Dx8::Segment(riff);
      };
    callbacks.style = [&](const char16_t* file) {
      if(!resolver.readStyle)
        throw std::runtime_error("no style resolver");
      const auto bytes = resolver.readStyle(Tempest::TextCodec::toUtf8(file));
      Dx8::Riff riff(bytes.data(), bytes.size());
      return Dx8::Style(riff);
      };
    callbacks.dls = [&](const char16_t* file) {
      if(!resolver.readDls)
        throw std::runtime_error("no DLS resolver");
      const auto bytes = resolver.readDls(Tempest::TextCodec::toUtf8(file));
      Dx8::Riff riff(bytes.data(), bytes.size());
      return Dx8::DlsCollection::parse(riff);
      };

    Dx8::DirectMusic dm(std::move(callbacks));

    uint64_t normalMs = 0;
    uint64_t allMs    = 0;
    double   tempo    = 0.0;
    for(const auto& track : segment.track) {
      if(track.sttr == nullptr)
        continue;
      for(const auto& styleRef : track.sttr->styles) {
        const Dx8::Style& stl = dm.style(styleRef.reference);
        if(stl.styh.dblTempo > 0.0)
          tempo = stl.styh.dblTempo;
        for(const auto& p : stl.patterns) {
          const uint32_t len = (stl.styh.dblTempo > 0.0 && p.header.timeSig.bBeat > 0)
                                 ? p.timeLength(stl.styh.dblTempo)
                                 : 0u;
          allMs += len;
          if(p.header.wEmbellishment == Dx8::DMUS_EMBELLISHT_NORMAL)
            normalMs += len;
          }
        }
      }

    const Dx8::PatternList patterns = dm.load(segment);
    if(patterns.size() == 0) {
      res.failure = "segment produced no playable patterns";
      return res;
      }

    uint64_t durationMs = normalMs > 0 ? normalMs : allMs;
    if(durationMs == 0) {
      res.failure = "segment has zero duration";
      return res;
      }
    const uint64_t ceilingMs = maxDurationMs > 0 ? maxDurationMs : MaxRenderMs;
    durationMs = std::min(durationMs, ceilingMs);

    uint64_t loopStartMs = 0;
    uint64_t loopEndMs   = durationMs;
    if(segh.present && tempo > 0.0 && segh.mtLength > 0 && segh.mtLoopEnd > segh.mtLoopStart &&
       segh.mtLoopEnd <= segh.mtLength) {
      const double msPerTick = 60000.0 / (768.0 * tempo);
      const uint64_t ls = uint64_t(double(segh.mtLoopStart) * msPerTick);
      const uint64_t le = uint64_t(double(segh.mtLoopEnd) * msPerTick);
      if(le > ls && le <= durationMs) {
        loopStartMs = ls;
        loopEndMs   = le;
        }
      }

    Dx8::Music music;
    music.addPattern(patterns);
    music.setVolume(1.0f);

    Dx8::Mixer mixer;
    mixer.setVolume(1.0f);
    mixer.setMusic(music);
    mixer.setMusicVolume(1.0f);

    int16_t prime[Channels] = {};
    mixer.mix(prime, 0);

    const uint64_t totalFrames = std::max<uint64_t>(1u, (durationMs * uint64_t(SampleRate) + 999u) / 1000u);
    std::vector<int16_t> pcm(size_t(totalFrames) * Channels, 0);

    static constexpr size_t kBlockFrames = 4096;
    size_t offsetFrames = 0;
    while(offsetFrames < size_t(totalFrames)) {
      const size_t chunk = std::min(kBlockFrames, size_t(totalFrames) - offsetFrames);
      mixer.mix(pcm.data() + offsetFrames * Channels, chunk);
      offsetFrames += chunk;
      }

    if(durationMs >= 25 && mixer.currentPlayTime() == 0) {
      res.failure = "segment has zero playable notes";
      return res;
      }

    res.wavBytes    = encodeWavPcm16(pcm.data(), size_t(totalFrames), SampleRate, Channels);
    res.sampleRate  = SampleRate;
    res.channels    = Channels;
    res.durationMs  = durationMs;
    res.loopStartMs = loopStartMs;
    res.loopEndMs   = loopEndMs;
    res.ok          = true;
    return res;
    }
  catch(const std::exception& e) {
    res.ok = false;
    res.wavBytes.clear();
    res.failure = e.what();
    return res;
    }
  }

}
