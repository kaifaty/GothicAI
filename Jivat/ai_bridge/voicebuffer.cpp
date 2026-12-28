#include "voicebuffer.h"

#include <algorithm>
#include <cstring>

namespace {

class Producer final : public Tempest::SoundProducer {
  public:
    explicit Producer(std::shared_ptr<VoiceBuffer> buf)
      :SoundProducer(uint16_t(buf->rate()),1), buf(std::move(buf)) {}

    void renderSound(int16_t* out, size_t n) override {
      // Tempest's buffer callback passes the size in stereo frames (bytes/4) for every source;
      // the buffer of a mono source holds twice as many samples
      buf->render(out,2*n);
      }

  private:
    std::shared_ptr<VoiceBuffer> buf;
  };

}

void VoiceBuffer::append(const uint8_t* pcm16, size_t bytes) {
  const size_t count = bytes/2;
  if(count==0)
    return;
  // Allocate, copy, and run lip-sync DSP completely outside `sync` so the real-time
  // audio render thread is never stalled on heap reallocation or YIN pitch analysis.
  std::vector<int16_t> block(count);
  std::memcpy(block.data(), pcm16, count*sizeof(int16_t));
  lips->append(block.data(), count);
  std::lock_guard<std::mutex> guard(sync);
  chunks.push_back(Chunk{std::move(block), 0});
  totalSamples += count;
  }

void VoiceBuffer::finish() {
  {
    std::lock_guard<std::mutex> guard(sync);
    ended = true;
    }
  lips->finish();
  }

bool VoiceBuffer::isFinished() const {
  std::lock_guard<std::mutex> guard(sync);
  return ended;
  }

bool VoiceBuffer::isDrained() const {
  std::lock_guard<std::mutex> guard(sync);
  return ended && playedSamples>=totalSamples;
  }

uint64_t VoiceBuffer::durationMs() const {
  std::lock_guard<std::mutex> guard(sync);
  return freq>0 ? uint64_t(totalSamples)*1000/freq : 0;
  }

void VoiceBuffer::render(int16_t* out, size_t n) {
  std::vector<std::vector<int16_t>> retired;
  retired.reserve(4);
  uint64_t playedMs = 0;
  {
    std::lock_guard<std::mutex> guard(sync);
    size_t have = 0;
    while(have<n && !chunks.empty()) {
      auto& front = chunks.front();
      const size_t avail = front.samples.size() - front.offset;
      const size_t take  = std::min(n - have, avail);
      std::memcpy(out + have, front.samples.data() + front.offset, take*sizeof(int16_t));
      front.offset += take;
      have += take;
      if(front.offset>=front.samples.size()) {
        retired.push_back(std::move(front.samples));
        chunks.pop_front();
        }
      }
    if(have<n)
      std::memset(out + have, 0, (n - have)*sizeof(int16_t));
    if(recording)
      recording(out, ended ? have : n);
    playedSamples += have;
    playedMs = freq>0 ? uint64_t(playedSamples)*1000/freq : 0;
    }
  lips->setPlayed(playedMs);
  // `retired` frees consumed chunk buffers here, outside `sync`.
  }

void VoiceBuffer::record(std::function<void(const int16_t*,size_t)> sink) {
  std::lock_guard<std::mutex> guard(sync);
  recording = std::move(sink);
  }

std::unique_ptr<Tempest::SoundProducer> VoiceBuffer::producer(std::shared_ptr<VoiceBuffer> buf) {
  return std::make_unique<Producer>(std::move(buf));
  }
