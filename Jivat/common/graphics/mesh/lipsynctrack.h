#pragma once

#include "lipsync.h"

#include <atomic>
#include <cstddef>
#include <mutex>

namespace Tempest {
class Sound;
}

// Loudness of a voice line, a value per 10 ms. Filled at once from a sound file, or bit by bit
// from a voice that is still arriving (the bridge's streamed TTS).
// And its tone (fundamental frequency) per 10 ms, found as the sound arrives: YIN (de Cheveigne, Kawahara 2002)
// on 30 ms of the sound brought down to 8 kHz, 60..400 Hz, a step without a clear period has none. A step's tone
// is known once 25 ms of the sound after it is here (or the sound is finished).
class LipSync::Track final {
  public:
    explicit Track(uint32_t rate);
    // nullptr if the sound has no 16-bit samples; name: of the line (the seed of what the face does with it)
    static std::shared_ptr<Track> fromSound(const Tempest::Sound& snd, std::string_view name = {});

    void     append(const int16_t* pcm, size_t count, uint16_t channels = 1);
    void     finish();
    // a streamed voice tells how much of it has been played (from the audio thread)
    void     setPlayed(uint64_t ms) { played.store(int64_t(ms)); }
    int64_t  playedMs() const { return played.load(); }  // -1: it plays from the start of the line
    // A live microphone has no future audio: sample its played time without the recorded voice lead.
    // Its loudness is measured against a speech level of its own (LiveRef), not only the loudest moment so
    // far: a breath before the first word is not stretched to a wide mouth; a step not here yet holds the last
    void     setLiveInput() { liveInput = true; }
    bool     isLiveInput() const { return liveInput; }
    // dB added to the loudness of the steps appended from now on (a live track: an npc's voice is in the
    // microphone, LiveDuck), 0: as it is
    void     setLiveGain(float db);

    float    level(uint64_t ms) const;                 // 0..1: how wide the voice opens the mouth
    float    peak (uint64_t from, uint64_t to) const;  // the largest level in [from,to]
    float    loudestDb(uint64_t from, uint64_t to) const;  // the loudest step in [from,to], dB of the speech band
    uint64_t durationMs() const;
    bool     isFinished() const;
    // the first stretch of at least minMs after `from` where the level stays below `below`: [start, end) in ms,
    // end - where the voice is back or the end of what has arrived. A stretch already going on at `from` is
    // not one (the gestures want a pause after their word, not the one before it)
    bool     quietRun(uint64_t from, float below, uint64_t minMs, uint64_t& start, uint64_t& end) const;

    // the tone at `ms`: Hz, 0 - none there or not known yet
    float    toneHz(uint64_t ms) const;
    // the tone at `ms` in semitones from the median of the line's toned steps so far; false: none
    bool     tone(uint64_t ms, float& semitones) const;
    // ms of the line whose tone is known (the steps before it)
    uint64_t toneKnownMs() const;
    // the name of the line, if its maker gave one (a sound file, a line id of the bridge)
    void     setName(std::string_view n);
    auto     name() const -> std::string;
    // it is the voice of that line: its name is the line's id or the id with ".WAV" (case aside, as the game names
    // sounds; the bridge's streamed voice has the id, a sound file of it "<id>.WAV")
    bool     isOf(std::string_view line) const;

  private:
    struct Biquad final {
      float b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0;
      float z1 = 0, z2 = 0;
      float run(float x);
      };
    float    implLevel(size_t step) const;
    void     pushTone(float x);
    void     findTones(bool flush);
    float    yin(size_t at) const;
    float    implMedian() const;

    mutable std::mutex   sync;
    uint32_t             rate     = 0;
    size_t               perStep  = 0;
    Biquad               hp, lp;        // speech band: rumble and hiss do not open the mouth
    double               acc      = 0;  // sum of squares in the current step
    size_t               accN     = 0;
    std::vector<float>   db;            // loudness per step
    float                peakDb   = -100;
    bool                 finished = false;
    std::atomic<int64_t> played{-1};
    bool                 liveInput = false;
    float                liveGain  = 0;

    // the tone: the sound without what lies above 1 kHz, brought down to 8 kHz
    Biquad               toneLp[2];
    double               decStep  = 1;  // input samples per sample at 8 kHz
    double               decAt    = 1;  // where the next one lies, in input samples from the last one
    float                decLast  = 0;
    std::vector<float>   dec;           // at 8 kHz, from sample decBase on (the older ones are dropped)
    size_t               decBase  = 0;
    std::vector<float>   hz;            // per step, 0: none
    mutable float        medianSt = 0;  // log2 of the median tone of the toned steps, in semitones
    mutable size_t       medianOf = 0;  // ...of so many toned steps
    size_t               toned    = 0;
    std::string          lineName;
  };
