#include "gamemusic.h"

#include "game/definitions/musicdefinitions.h"
#include "game/gamehost.h"
#include "resources.h"
#include "settings.h"
#include "utils/utf8path.h"
#include "world/benchhooks.h"

#include <Tempest/Log>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <stdexcept>

#ifdef TEMPEST_BUILD_AUDIO
#include <stdint.h>
#define OV_EXCLUDE_STATIC_CALLBACKS
#include <minivorbis/minivorbis.h>
#include <opusfile.h>
#endif

using namespace Tempest;

namespace {

constexpr uint16_t SAMPLE_RATE = 44100;
constexpr double   kPi         = 3.14159265358979323846;

uint16_t readLe16(const uint8_t* p) {
  return uint16_t(uint32_t(p[0]) | (uint32_t(p[1]) << 8));
  }

uint32_t readLe32(const uint8_t* p) {
  return uint32_t(p[0]) | (uint32_t(p[1]) << 8) | (uint32_t(p[2]) << 16) | (uint32_t(p[3]) << 24);
  }

bool hasMagic(const std::filesystem::path& path, const char* magic4) {
  std::ifstream f(path, std::ios::binary);
  char buf[4] = {};
  return f && f.read(buf, 4) && std::memcmp(buf, magic4, 4) == 0;
  }

} // namespace

struct StreamMusicProvider::TrackStream {
  virtual ~TrackStream() = default;

  virtual bool seekSourceFrame(uint64_t frame) = 0;
  virtual size_t readSourceFrames(int16_t* stereoOut, size_t maxFrames) = 0;

  uint32_t    srcRate          = 44100;
  uint16_t    srcChannels      = 2;
  uint64_t    totalSrcFrames   = 0;
  uint64_t    srcFrameCursor   = 0;
  uint64_t    loopStartFrame   = 0;
  uint64_t    loopEndFrame     = 0;
  bool        loop             = true;
  bool        finished         = false;
  float       volume           = 1.0f;
  std::string key;

  // Count output, not source reads. The resampler can read ahead of the mix.
  uint64_t played = 0;
  std::vector<uint64_t> phraseEnds;

  uint64_t nextPhrase(uint16_t rate) const {
    // Ignore brief visits. Map the confirmation time into the current loop.
    const uint64_t earliest = played + rate*750u/1000u;
    const uint64_t start = loopStartFrame*rate/srcRate;
    const uint64_t end   = loopEndFrame*rate/srcRate;
    if(!loop || end<=start)
      return played;
    const uint64_t length = end-start;
    const uint64_t repeats = earliest<end ? 0 : (earliest-start)/length;
    const uint64_t offset = repeats*length;
    auto it = std::lower_bound(phraseEnds.begin(),phraseEnds.end(),earliest-offset);
    return offset + (it==phraseEnds.end() ? end : *it);
    }

  // Resampler state when srcRate != outRate
  double               phase = 0.0;
  bool                 hasCarry = false;
  int16_t              prevL = 0, prevR = 0;
  int16_t              curL  = 0, curR  = 0;
  std::vector<int16_t> srcScratch;

  void initBounds(uint64_t loopStartMs, uint64_t loopEndMs, bool shouldLoop) {
    loop = shouldLoop;
    if(srcRate == 0)
      srcRate = 44100;
    loopStartFrame = (loopStartMs * uint64_t(srcRate)) / 1000u;
    if(loopEndMs > 0) {
      const uint64_t endReq = (loopEndMs * uint64_t(srcRate)) / 1000u;
      loopEndFrame = totalSrcFrames > 0 ? std::min(endReq, totalSrcFrames) : endReq;
      } else {
      loopEndFrame = totalSrcFrames;
      }
    if(loopEndFrame > 0 && loopStartFrame >= loopEndFrame)
      loopStartFrame = 0;
    if(totalSrcFrames > 0 && loopStartFrame >= totalSrcFrames)
      loopStartFrame = 0;
    srcFrameCursor = 0;
    phase          = 0.0;
    hasCarry       = false;
    finished       = false;
    }

  size_t readSourceWithLoop(int16_t* dstStereo, size_t framesNeeded) {
    if(finished || framesNeeded == 0)
      return 0;

    size_t produced = 0;
    while(produced < framesNeeded && !finished) {
      size_t canRead = framesNeeded - produced;
      if(loopEndFrame > 0) {
        if(srcFrameCursor >= loopEndFrame) {
          if(!loop) {
            finished = true;
            break;
            }
          if(!seekSourceFrame(loopStartFrame)) {
            finished = true;
            break;
            }
          srcFrameCursor = loopStartFrame;
          }
        const uint64_t remToLoop = loopEndFrame - srcFrameCursor;
        if(remToLoop < canRead)
          canRead = size_t(remToLoop);
        }

      const size_t got = readSourceFrames(dstStereo + produced * 2, canRead);
      if(got == 0) {
        if(!loop || srcFrameCursor <= loopStartFrame) {
          finished = true;
          break;
          }
        if(!seekSourceFrame(loopStartFrame)) {
          finished = true;
          break;
          }
        srcFrameCursor = loopStartFrame;
        continue;
        }
      srcFrameCursor += got;
      produced += got;
      }
    return produced;
    }

  size_t renderStereo(int16_t* out, size_t outFrames, uint16_t outRate) {
    if(finished || outFrames == 0) {
      std::memset(out, 0, outFrames * 2 * sizeof(int16_t));
      return 0;
      }

    if(srcRate == outRate) {
      const size_t got = readSourceWithLoop(out, outFrames);
      if(got < outFrames)
        std::memset(out + got * 2, 0, (outFrames - got) * 2 * sizeof(int16_t));
      return got;
      }

    const double step = double(srcRate) / double(outRate);
    size_t written = 0;
    if(!hasCarry) {
      int16_t first[2] = {};
      if(readSourceWithLoop(first, 1) == 0) {
        std::memset(out, 0, outFrames * 2 * sizeof(int16_t));
        return 0;
        }
      prevL = curL = first[0];
      prevR = curR = first[1];
      hasCarry = true;
      phase = 0.0;
      }

    while(written < outFrames && !finished) {
      while(phase >= 1.0) {
        int16_t next[2] = {};
        if(readSourceWithLoop(next, 1) == 0) {
          finished = true;
          break;
          }
        prevL = curL;
        prevR = curR;
        curL  = next[0];
        curR  = next[1];
        phase -= 1.0;
        }
      if(finished)
        break;
      const double a = phase;
      const double b = 1.0 - a;
      out[written * 2 + 0] = int16_t(std::lround(b * double(prevL) + a * double(curL)));
      out[written * 2 + 1] = int16_t(std::lround(b * double(prevR) + a * double(curR)));
      ++written;
      phase += step;
      }

    if(written < outFrames)
      std::memset(out + written * 2, 0, (outFrames - written) * 2 * sizeof(int16_t));
    return written;
    }
  };

namespace {

struct WavStream final : StreamMusicProvider::TrackStream {
  std::ifstream file;
  uint64_t      dataOffset    = 0;
  uint64_t      dataSize      = 0;
  uint16_t      bitsPerSample = 16;
  uint16_t      blockAlign    = 4;
  std::vector<uint8_t> rawBuf;

  static std::unique_ptr<WavStream> open(const std::filesystem::path& path) {
    auto s = std::make_unique<WavStream>();
    s->file.open(path, std::ios::binary | std::ios::ate);
    if(!s->file)
      return nullptr;

    const std::streamoff endPos = s->file.tellg();
    if(endPos < 12)
      return nullptr;
    const uint64_t fileSize = uint64_t(endPos);
    s->file.seekg(0, std::ios::beg);

    uint8_t riff[12] = {};
    if(!s->file.read(reinterpret_cast<char*>(riff), 12))
      return nullptr;
    if(std::memcmp(riff, "RIFF", 4) != 0 || std::memcmp(riff + 8, "WAVE", 4) != 0)
      return nullptr;

    bool hasFmt = false, hasData = false;
    uint16_t formatTag = 0;

    while(s->file) {
      uint8_t hdr[8] = {};
      if(!s->file.read(reinterpret_cast<char*>(hdr), 8))
        break;
      const uint32_t chunkSize = readLe32(hdr + 4);
      const std::streamoff payloadPos = s->file.tellg();
      if(payloadPos < 0)
        return nullptr;
      const uint64_t payloadOffset = uint64_t(payloadPos);
      if(payloadOffset > fileSize)
        return nullptr;
      const uint64_t remainingBytes = fileSize - payloadOffset;
      if(uint64_t(chunkSize) > remainingBytes)
        return nullptr;

      if(std::memcmp(hdr, "fmt ", 4) == 0) {
        if(chunkSize < 16)
          return nullptr;
        uint8_t fmt[40] = {};
        const uint32_t readBytes = std::min<uint32_t>(chunkSize, 40u);
        if(!s->file.read(reinterpret_cast<char*>(fmt), std::streamsize(readBytes)))
          return nullptr;
        if(chunkSize > readBytes) {
          s->file.seekg(std::streamoff(chunkSize - readBytes), std::ios::cur);
          if(!s->file)
            return nullptr;
          }
        formatTag        = readLe16(fmt + 0);
        s->srcChannels   = readLe16(fmt + 2);
        s->srcRate       = readLe32(fmt + 4);
        s->blockAlign    = readLe16(fmt + 12);
        s->bitsPerSample = readLe16(fmt + 14);
        if(formatTag == 0xFFFEu && chunkSize >= 40) {
          formatTag = readLe16(fmt + 24);
          }
        hasFmt = true;
        } else if(std::memcmp(hdr, "data", 4) == 0) {
        s->dataOffset = payloadOffset;
        s->dataSize   = chunkSize;
        hasData       = true;
        s->file.seekg(std::streamoff(chunkSize), std::ios::cur);
        if(!s->file)
          return nullptr;
        } else {
        s->file.seekg(std::streamoff(chunkSize), std::ios::cur);
        if(!s->file)
          return nullptr;
        }

      if((chunkSize & 1u) != 0 && remainingBytes - uint64_t(chunkSize) >= 1u) {
        s->file.seekg(1, std::ios::cur);
        if(!s->file)
          return nullptr;
        }
      if(hasFmt && hasData)
        break;
      }

    if(!hasFmt || !hasData || formatTag != 1u || s->srcRate == 0 ||
       (s->srcChannels != 1 && s->srcChannels != 2) ||
       (s->bitsPerSample != 8 && s->bitsPerSample != 16))
      return nullptr;

    const uint16_t minBlock = uint16_t(s->srcChannels * (s->bitsPerSample / 8));
    if(s->blockAlign < minBlock)
      s->blockAlign = minBlock;
    s->totalSrcFrames = s->dataSize / s->blockAlign;
    if(s->totalSrcFrames == 0)
      return nullptr;

    s->file.clear();
    s->file.seekg(std::streamoff(s->dataOffset), std::ios::beg);
    return s;
    }

  bool seekSourceFrame(uint64_t frame) override {
    if(frame >= totalSrcFrames)
      frame = 0;
    const uint64_t byteOff = dataOffset + frame * uint64_t(blockAlign);
    file.clear();
    file.seekg(std::streamoff(byteOff), std::ios::beg);
    return !file.fail();
    }

  size_t readSourceFrames(int16_t* stereoOut, size_t maxFrames) override {
    if(srcFrameCursor >= totalSrcFrames || maxFrames == 0)
      return 0;
    const uint64_t remFrames = totalSrcFrames - srcFrameCursor;
    const size_t frames = size_t(std::min<uint64_t>(maxFrames, remFrames));
    const size_t bytesNeeded = frames * size_t(blockAlign);
    rawBuf.resize(bytesNeeded);
    file.read(reinterpret_cast<char*>(rawBuf.data()), std::streamsize(bytesNeeded));
    const size_t gotBytes = size_t(file.gcount());
    const size_t gotFrames = gotBytes / size_t(blockAlign);

    for(size_t i = 0; i < gotFrames; ++i) {
      const uint8_t* p = rawBuf.data() + i * size_t(blockAlign);
      int16_t l = 0, r = 0;
      if(bitsPerSample == 8) {
        l = int16_t((int32_t(p[0]) - 128) << 8);
        r = (srcChannels == 2) ? int16_t((int32_t(p[1]) - 128) << 8) : l;
        } else {
        l = int16_t(readLe16(p));
        r = (srcChannels == 2) ? int16_t(readLe16(p + 2)) : l;
        }
      stereoOut[i * 2 + 0] = l;
      stereoOut[i * 2 + 1] = r;
      }
    return gotFrames;
    }
  };

#ifdef TEMPEST_BUILD_AUDIO
struct OpusStream final : StreamMusicProvider::TrackStream {
  std::unique_ptr<OggOpusFile, decltype(&op_free)> file{nullptr, op_free};
  // The mixer resamples one source frame at a time. Decode a block per call to opusfile.
  std::array<int16_t, 960*2> pcm;
  size_t next = 0, count = 0;

  static std::unique_ptr<OpusStream> open(const std::filesystem::path& path) {
    auto s = std::make_unique<OpusStream>();
    s->file.reset(op_open_file(FileUtil::pathToUtf8(path).c_str(), nullptr));
    if(!s->file)
      return nullptr;
    const auto frames = op_pcm_total(s->file.get(), -1);
    if(frames <= 0)
      return nullptr;
    op_set_dither_enabled(s->file.get(), 0);
    s->srcRate = 48000;
    s->totalSrcFrames = uint64_t(frames);
    return s;
    }

  bool seekSourceFrame(uint64_t frame) override {
    next = count = 0;
    return op_pcm_seek(file.get(), ogg_int64_t(frame)) == 0;
    }

  size_t readSourceFrames(int16_t* stereoOut, size_t maxFrames) override {
    size_t written = 0;
    while(written < maxFrames) {
      if(next == count) {
        const int frames = op_read_stereo(file.get(), pcm.data(), int(pcm.size()));
        if(frames <= 0) {
          if(frames < 0)
            finished = true;
          break;
          }
        next = 0;
        count = size_t(frames);
        }
      const size_t n = std::min(maxFrames - written, count - next);
      std::copy_n(pcm.data() + next*2, n*2, stereoOut + written*2);
      written += n;
      next += n;
      }
    return written;
    }
  };

struct OggStream final : StreamMusicProvider::TrackStream {
  std::ifstream  file;
  OggVorbis_File vf{};
  bool           opened = false;
  std::vector<char> pcmBuf;

  ~OggStream() override {
    if(opened)
      ov_clear(&vf);
    }

  static size_t cbRead(void* ptr, size_t size, size_t nmemb, void* datasource) {
    if(size == 0 || nmemb == 0)
      return 0;
    auto& f = *static_cast<std::ifstream*>(datasource);
    f.read(static_cast<char*>(ptr), std::streamsize(size * nmemb));
    const size_t bytes = size_t(f.gcount());
    if(f.eof())
      f.clear();
    return bytes / size;
    }

  static int cbSeek(void* datasource, ogg_int64_t offset, int whence) {
    auto& f = *static_cast<std::ifstream*>(datasource);
    std::ios_base::seekdir dir = std::ios::beg;
    if(whence == SEEK_CUR)
      dir = std::ios::cur;
    else if(whence == SEEK_END)
      dir = std::ios::end;
    f.clear();
    f.seekg(static_cast<std::streamoff>(offset), dir);
    return f.fail() ? -1 : 0;
    }

  static long cbTell(void* datasource) {
    auto& f = *static_cast<std::ifstream*>(datasource);
    f.clear();
    const auto pos = f.tellg();
    return pos < 0 ? -1L : static_cast<long>(pos);
    }

  static std::unique_ptr<OggStream> open(const std::filesystem::path& path) {
    auto s = std::make_unique<OggStream>();
    s->file.open(path, std::ios::binary);
    if(!s->file)
      return nullptr;

    ov_callbacks cb{};
    cb.read_func  = &cbRead;
    cb.seek_func  = &cbSeek;
    cb.close_func = nullptr;
    cb.tell_func  = &cbTell;

    if(ov_open_callbacks(&s->file, &s->vf, nullptr, 0, cb) != 0)
      return nullptr;
    s->opened = true;

    const vorbis_info* info = ov_info(&s->vf, -1);
    if(info == nullptr || info->rate <= 0 || (info->channels != 1 && info->channels != 2))
      return nullptr;

    s->srcRate     = uint32_t(info->rate);
    s->srcChannels = uint16_t(info->channels);
    const ogg_int64_t total = ov_pcm_total(&s->vf, -1);
    s->totalSrcFrames = total > 0 ? uint64_t(total) : 0;
    return s;
    }

  bool seekSourceFrame(uint64_t frame) override {
    if(!opened)
      return false;
    return ov_pcm_seek(&vf, static_cast<ogg_int64_t>(frame)) == 0;
    }

  size_t readSourceFrames(int16_t* stereoOut, size_t maxFrames) override {
    if(!opened || maxFrames == 0)
      return 0;
    const size_t frameBytes = size_t(srcChannels) * sizeof(int16_t);
    pcmBuf.resize(maxFrames * frameBytes);

    size_t gotFrames = 0;
    while(gotFrames < maxFrames) {
      int section = 0;
      const int wantBytes = int(std::min<size_t>((maxFrames - gotFrames) * frameBytes, 64u * 1024u));
      const long bytes = ov_read(&vf, pcmBuf.data(), wantBytes, 0, 2, 1, &section);
      if(bytes <= 0)
        break;
      const size_t nFrames = size_t(bytes) / frameBytes;
      const auto* src = reinterpret_cast<const int16_t*>(pcmBuf.data());
      if(srcChannels == 2) {
        std::memcpy(stereoOut + gotFrames * 2, src, nFrames * 2 * sizeof(int16_t));
        } else {
        for(size_t i = 0; i < nFrames; ++i) {
          stereoOut[(gotFrames + i) * 2 + 0] = src[i];
          stereoOut[(gotFrames + i) * 2 + 1] = src[i];
          }
        }
      gotFrames += nFrames;
      }
    return gotFrames;
    }
  };
#endif

std::unique_ptr<StreamMusicProvider::TrackStream> openMusicStream(const std::filesystem::path& path,
                                                                  float volume,
                                                                  bool loop,
                                                                  uint64_t loopStartMs,
                                                                  uint64_t loopEndMs) {
  if(path.empty())
    return nullptr;

  std::unique_ptr<StreamMusicProvider::TrackStream> stream;
  if(hasMagic(path, "OggS")) {
#ifdef TEMPEST_BUILD_AUDIO
    stream = OpusStream::open(path);
    if(!stream)
      stream = OggStream::open(path);
#else
    Log::e("music: .ogg playback requires TEMPEST_BUILD_AUDIO: ", FileUtil::pathToUtf8(path));
    return nullptr;
#endif
    } else if(hasMagic(path, "RIFF")) {
    stream = WavStream::open(path);
    } else {
    Log::e("music: unsupported audio container: ", FileUtil::pathToUtf8(path));
    return nullptr;
    }

  if(!stream)
    return nullptr;

  stream->volume = std::clamp(volume, 0.0f, 4.0f);
  stream->initBounds(loopStartMs, loopEndMs, loop);
  return stream;
  }

} // namespace

StreamMusicProvider::StreamMusicProvider(uint16_t rate, uint16_t channels)
  : Tempest::SoundProducer(rate, channels), sampleRate(rate) {
  scratchA.resize(4096u * 2u);
  scratchB.resize(4096u * 2u);
  loader = std::thread([this] { loaderMain(); });
  }

StreamMusicProvider::~StreamMusicProvider() {
  stopLoader();
  }

size_t StreamMusicProvider::crossfadeFrames(uint16_t rate, Def::MusicTransitionType type) {
  switch(type) {
    case Def::MusicTransitionType::IMMEDIATE:
      return size_t(rate) * 50u / 1000u;   // ~50 ms
    case Def::MusicTransitionType::BEAT:
      return size_t(rate) * 400u / 1000u;  // ~400 ms
    case Def::MusicTransitionType::MEASURE:
    case Def::MusicTransitionType::UNKNOWN:
      return size_t(rate) * 1000u / 1000u; // ~1000 ms
    }
  return size_t(rate) * 50u / 1000u;
  }

void StreamMusicProvider::stopLoader() {
  {
  std::lock_guard<std::mutex> guard(pendingSync);
  quitting = true;
  ++requestVersion;
  }
  pendingChanged.notify_one();
  if(loader.joinable())
    loader.join();
  }

void StreamMusicProvider::stopTheme() {
  std::lock_guard<std::mutex> guard(pendingSync);
  cancelTheme();
  }

void StreamMusicProvider::setEnabled(bool b) {
  std::lock_guard<std::mutex> guard(pendingSync);
  if(enable.load() == b)
    return;

  enable.store(b);
  if(b) {
    hasPending = pendingMusic.has_value() && !pendingMusic->file.empty();
    ++requestVersion;
    if(hasPending)
      pendingChanged.notify_one();
    } else {
    pauseTheme();
    }
  }

bool StreamMusicProvider::isEnabled() const {
  return enable.load();
  }

void StreamMusicProvider::pauseTheme() {
  hasPending = false;
  stopPending = true;
  themeStopped.store(true);
  ++requestVersion;
  }

void StreamMusicProvider::cancelTheme() {
  pendingMusic.reset();
  pauseTheme();
  }

void StreamMusicProvider::playStartup(const std::filesystem::path& path) {
  auto stream = openMusicStream(path, 1.f, false, 0, 0);
  if(!stream) {
    Log::e("music: unable to decode startup cue ", FileUtil::pathToUtf8(path));
    return;
    }
  if(Bench::isActive())
    Log::i("Stream music: ", FileUtil::pathToUtf8(path.filename()));
  std::lock_guard<std::mutex> guard(pendingSync);
  pendingStartup = std::move(stream);
  }

void StreamMusicProvider::playTheme(const Def::MusicTheme& theme,
                                    GameMusic::Tags tags,
                                    uint64_t loopStartMs,
                                    uint64_t loopEndMs) {
  std::lock_guard<std::mutex> guard(pendingSync);
  // Loading screens can request the same theme every frame while startup plays.
  if(pendingMusic && pendingMusic->file == theme.file &&
     pendingLoopStartMs == loopStartMs && pendingLoopEndMs == loopEndMs &&
     pendingMusic->vol == theme.vol && pendingMusic->loop == theme.loop &&
     pendingTags == tags && pendingMusic->transsubtype == theme.transsubtype)
    return;
  pendingMusic       = theme;
  const auto* defs = GameHost::inst().musicDefinitions();
  pendingPhraseEnds = defs ? defs->phraseEnds(theme.file) : std::vector<uint32_t>{};
  pendingTags        = tags;
  pendingLoopStartMs = loopStartMs;
  pendingLoopEndMs   = loopEndMs;
  hasPending         = true;
  ++requestVersion;
  pendingChanged.notify_one();
  }

bool StreamMusicProvider::playFile(const std::filesystem::path& path,
                                   float volume,
                                   bool loop,
                                   Def::MusicTransitionType transType,
                                   uint64_t loopStartMs,
                                   uint64_t loopEndMs) {
  try {
    auto stream = openMusicStream(path, volume, loop, loopStartMs, loopEndMs);
    if(!stream)
      return false;

    const std::string key = FileUtil::pathToUtf8(path.generic_string());
    stream->key = key;

    auto next = std::make_unique<PreparedTrack>();
    next->stream    = std::move(stream);
    next->transType = transType;
    next->volume    = std::clamp(volume, 0.0f, 4.0f);
    next->name      = key;

    const uint64_t nextStartFrame = next->stream->loopStartFrame;
    const uint64_t nextEndFrame   = next->stream->loopEndFrame;

    std::lock_guard<std::mutex> guard(pendingSync);
    ++requestVersion;
    next->version   = requestVersion;
    next->sameFile  = (!activePath.empty() && activePath == key &&
                       nextStartFrame == activeLoopStartFrame &&
                       nextEndFrame == activeLoopEndFrame);
    stopPending     = false;
    ready           = std::move(next);
    themeStopped.store(false);
    return true;
    } catch(const std::exception& e) {
    Log::e("music: failed to open ", FileUtil::pathToUtf8(path), ": ", e.what());
    return false;
    }
  }

void StreamMusicProvider::prepareTheme(const ThemeRequest& request) {
  std::string resolvedSource;
  uint32_t trackLoopStartMs = 0;
  uint32_t trackLoopEndMs   = 0;
  const auto path = Resources::resolveMusicAsset(request.theme.file, &resolvedSource,
                                                 &trackLoopStartMs, &trackLoopEndMs);
  if(path.empty())
    throw std::runtime_error("music asset not found: " + request.theme.file);

  const bool hasExplicitBounds    = (request.loopStartMs != 0 || request.loopEndMs != 0);
  const uint64_t effectiveStartMs = hasExplicitBounds ? request.loopStartMs : uint64_t(trackLoopStartMs);
  const uint64_t effectiveEndMs   = hasExplicitBounds ? request.loopEndMs   : uint64_t(trackLoopEndMs);

  auto stream = openMusicStream(path,
                                request.theme.vol,
                                request.theme.loop != 0,
                                effectiveStartMs,
                                effectiveEndMs);
  if(!stream)
    throw std::runtime_error("unable to decode music asset: " + FileUtil::pathToUtf8(path));

  for(auto ms : request.phraseEndsMs) {
    if(uint64_t(ms)*stream->srcRate > stream->loopEndFrame*1000u)
      throw std::runtime_error("phrase beyond loop end: " + request.theme.file);
    stream->phraseEnds.push_back(uint64_t(ms)*sampleRate/1000u);
    }

  const std::string key = FileUtil::pathToUtf8(path.generic_string());
  stream->key = key;

  const uint64_t nextStartFrame = stream->loopStartFrame;
  const uint64_t nextEndFrame   = stream->loopEndFrame;

  auto next = std::make_unique<PreparedTrack>();
  next->stream    = std::move(stream);
  next->transType = request.theme.transsubtype;
  next->tags      = request.tags;
  next->version   = request.version;
  next->name      = request.theme.file;
  next->volume    = std::clamp(request.theme.vol, 0.0f, 4.0f);

  std::lock_guard<std::mutex> guard(pendingSync);
  if(request.version == requestVersion && isEnabled()) {
    next->sameFile = (!activePath.empty() && activePath == key &&
                      nextStartFrame == activeLoopStartFrame &&
                      nextEndFrame == activeLoopEndFrame);
    ready.swap(next);
    }
  }

void StreamMusicProvider::loaderMain() {
  for(;;) {
    std::unique_lock<std::mutex> guard(pendingSync);
    pendingChanged.wait(guard, [this] {
      return quitting || !benchmarkTheme.empty() || (hasPending && enable.load());
      });
    if(!benchmarkTheme.empty()) {
      std::string name;
      name.swap(benchmarkTheme);
      guard.unlock();
      Log::i("Stream music: ", name);
      continue;
      }
    if(quitting)
      return;

    ThemeRequest request{*pendingMusic, pendingTags, pendingLoopStartMs, pendingLoopEndMs, requestVersion, pendingPhraseEnds};
    hasPending = false;
    guard.unlock();
    try {
      if(request.theme.file.empty()) {
        guard.lock();
        if(request.version == requestVersion)
          cancelTheme();
        continue;
        }
      prepareTheme(request);
      }
    catch(const std::exception& err) {
      Log::e("unable to load music \"", request.theme.file, "\": ", err.what());
      guard.lock();
      if(request.version == requestVersion)
        cancelTheme();
      }
    }
  }

void StreamMusicProvider::renderSound(int16_t* out, size_t n) {
  if(n == 0)
    return;

  {
  std::unique_lock<std::mutex> guard(pendingSync, std::try_to_lock);
  if(guard && pendingStartup)
    startup = std::move(pendingStartup);
  // Keep the latest theme queued at frame zero until the one-shot ends.
  if(startup && isEnabled()) {
    if(guard)
      guard.unlock();
    const size_t count = startup->renderStereo(out, n, sampleRate);
    if(count==n)
      return;
    startup.reset();
    // On contention, keep the silence renderStereo wrote after the last sample.
    if(!guard.try_lock())
      return;
    out += count*2;
    n -= count;
    }
  if(guard) {
    if(stopPending) {
      active.reset();
      fadingOut.reset();
      activePath.clear();
      activeLoopStartFrame = 0;
      activeLoopEndFrame   = 0;
      fadePos = 0;
      fadeLen = 0;
      stopPending = false;
      }
    bool apply = ready && ready->version == requestVersion && ready->version != appliedVersion && isEnabled();
    if(apply && !ready->sameFile && active && !active->finished &&
       !active->phraseEnds.empty() && !ready->stream->phraseEnds.empty() &&
       ((currentTags | ready->tags) & (GameMusic::Fgt | GameMusic::Thr))==0) {
      if(!ready->switchFrame)
        ready->switchFrame = active->nextPhrase(sampleRate);
      apply = active->played + n/2 >= *ready->switchFrame;
      }
    if(apply) {
      currentTags = ready->tags;
      if(ready->sameFile && active && !active->finished) {
        active->volume = ready->volume;
        active->loop   = ready->stream->loop;
        appliedVersion = ready->version;
        ready.reset();
        } else {
        if(active && !active->finished) {
          fadingOut = std::move(active);
          fadePos   = 0;
          fadeLen   = crossfadeFrames(sampleRate, ready->transType);
          } else {
          fadingOut.reset();
          fadePos = 0;
          fadeLen = 0;
          }
        active     = std::move(ready->stream);
        activePath = active ? active->key : std::string();
        if(active) {
          activeLoopStartFrame = active->loopStartFrame;
          activeLoopEndFrame   = active->loopEndFrame;
          } else {
          activeLoopStartFrame = 0;
          activeLoopEndFrame   = 0;
          }
        if(Bench::isActive()) {
          benchmarkTheme = ready->name;
          pendingChanged.notify_one();
          }
        appliedVersion = ready->version;
        ready.reset();
        }
      themeStopped.store(false);
      }
    }
  }

  if(!isEnabled() || themeStopped.load() || (!active && !fadingOut)) {
    std::memset(out, 0, n * 2u * sizeof(int16_t));
    return;
    }

  if(scratchA.size() < n * 2u)
    scratchA.resize(n * 2u);
  if(scratchB.size() < n * 2u)
    scratchB.resize(n * 2u);

  if(active)
    active->played += active->renderStereo(scratchA.data(), n, sampleRate);
  else
    std::memset(scratchA.data(), 0, n * 2u * sizeof(int16_t));

  if(fadingOut)
    fadingOut->renderStereo(scratchB.data(), n, sampleRate);

  const float activeVol = active ? active->volume : 0.0f;
  const float fadeVol   = fadingOut ? fadingOut->volume : 0.0f;

  for(size_t i = 0; i < n; ++i) {
    float gIn  = 1.0f;
    float gOut = 0.0f;
    if(fadingOut && fadeLen > 0 && fadePos < fadeLen) {
      const float t = float(fadePos) / float(fadeLen);
      gIn  = float(std::sin(double(t) * (kPi * 0.5)));
      gOut = float(std::cos(double(t) * (kPi * 0.5)));
      ++fadePos;
      } else if(fadingOut) {
      gIn  = 1.0f;
      gOut = 0.0f;
      }

    const float l = float(scratchA[i * 2 + 0]) * activeVol * gIn +
                    float(scratchB[i * 2 + 0]) * fadeVol   * gOut;
    const float r = float(scratchA[i * 2 + 1]) * activeVol * gIn +
                    float(scratchB[i * 2 + 1]) * fadeVol   * gOut;

    out[i * 2 + 0] = int16_t(std::clamp<int32_t>(int32_t(std::lround(l)), -32768, 32767));
    out[i * 2 + 1] = int16_t(std::clamp<int32_t>(int32_t(std::lround(r)), -32768, 32767));
    }

  if(fadingOut && (fadePos >= fadeLen || fadingOut->finished))
    fadingOut.reset();
  }

GameMusic* GameMusic::instance = nullptr;

GameMusic::GameMusic() {
  instance = this;
  if(!Resources::isHeadless())
    device = std::make_unique<Tempest::SoundDevice>();

  Settings::inst().onSettingsChanged.bind(this, &GameMusic::setupSettings);
  setupSettings();
  }

GameMusic::~GameMusic() {
  sound    = SoundEffect();
  impl     = nullptr;
  instance = nullptr;
  Settings::inst().onSettingsChanged.ubind(this, &GameMusic::setupSettings);
  }

GameMusic& GameMusic::inst() {
  return *instance;
  }

GameMusic::Tags GameMusic::mkTags(GameMusic::Tags daytime, GameMusic::Tags mode) {
  return Tags(daytime | mode);
  }

void GameMusic::setEnabled(bool e) {
  if(impl != nullptr)
    impl->setEnabled(e);
  silentEnabled = e;
  }

bool GameMusic::isEnabled() const {
  return impl != nullptr ? impl->isEnabled() : silentEnabled;
  }

void GameMusic::playStartup(const std::filesystem::path& path) {
  if(impl!=nullptr)
    impl->playStartup(path);
  }

void GameMusic::setMusic(GameMusic::Music m) {
  const char* clsTheme = "";
  switch(m) {
    case GameMusic::SysLoading:
      clsTheme = "SYS_Loading";
      break;
    }
  if(const auto* defs = GameHost::inst().musicDefinitions()) {
    if(auto* theme = (*defs)[clsTheme])
      setMusic(*theme, GameMusic::mkTags(GameMusic::Std, GameMusic::Day));
    }
  }

void GameMusic::setMusic(const Def::MusicTheme& theme, Tags tags) {
  const bool changed = (currentMusic.theme.file != theme.file);
  currentMusic.theme = theme;
  currentMusic.tags  = tags;
  if(impl != nullptr) {
    std::pair<uint64_t, uint64_t> bounds{0, 0};
    if(const auto* defs = GameHost::inst().musicDefinitions())
      bounds = defs->loopBounds(theme);
    impl->playTheme(currentMusic.theme, currentMusic.tags, bounds.first, bounds.second);
    } else if(changed && Bench::isActive() && !theme.file.empty()) {
    Log::i("Stream music: ", theme.file);
    }
  }

void GameMusic::stopMusic() {
  setEnabled(false);
  }

void GameMusic::setupSettings() {
  const int musicEnabled = Settings::getI("SOUND", "musicEnabled");
  if(!device) {
    setEnabled(musicEnabled != 0);
    return;
    }
  const float musicVolume = Settings::getF("SOUND", "musicVolume");

  if(impl == nullptr) {
    auto p = std::make_unique<StreamMusicProvider>(SAMPLE_RATE, 2);
    impl   = p.get();
    if(!currentMusic.theme.file.empty()) {
      std::pair<uint64_t, uint64_t> bounds{0, 0};
      if(const auto* defs = GameHost::inst().musicDefinitions())
        bounds = defs->loopBounds(currentMusic.theme);
      impl->playTheme(currentMusic.theme, currentMusic.tags, bounds.first, bounds.second);
      }
    sound = device->load(std::move(p));
    sound.play();
    }

  setEnabled(musicEnabled != 0);
  sound.setVolume(musicVolume);
  }
