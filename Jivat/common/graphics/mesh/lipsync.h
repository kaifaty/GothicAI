#pragma once

#include <cstdint>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

// Lip sync: the mouth of a speaking character follows the loudness of its voice.
// Gothic heads have no mouth shape per sound, only VISEME: 16 shapes from a nearly closed mouth to a
// wide open one (the original game loops through them while a line lasts). Here every syllable of the
// voice picks a shape that opens about as wide as the syllable is loud, and the shape follows the
// loudness from moment to moment: the mouth closes in pauses and opens wide on loud vowels.
// The track also knows the tone of the voice per 10 ms (the brows of the speaker follow it, SpeechBrows).
class LipSync final {
  public:
    class Track;

    // what to show: two VISEME frames mixed, then scaled
    struct Shape final {
      uint32_t frame0    = 0;
      uint32_t frame1    = 0;
      float    alpha     = 0;
      float    intensity = 0;
      };

    // State for the test bench
    struct Probe final {
      bool     valid     = false;  // the head has mouth shapes
      bool     active    = false;
      float    level     = 0;      // of the voice at this moment
    float    tone      = 0;      // semitones from the median of the line, NaN: none here
      float    mouth     = 0;      // smoothed: how wide the voice wants the mouth open
      float    open      = 0;      // how wide it is shown, relative to the widest shape of the head
      Shape    shape;
      uint32_t picks     = 0;      // shapes picked since the line started
      uint64_t time      = 0;      // ms into the line
      };

    static bool    isEnabled();
    static void    setEnabled(bool e);
    static bool    setParam(std::string_view name, float value);
    static auto    paramList() -> std::string;
    // the live microphone (PlayerVoice): ms its clock stays behind what has arrived, dB its loudness is lowered by
    // while an npc's voice sounds near the hero (the speakers' sound in the microphone)
    static uint64_t liveBufferMs();
    static float    liveDuckDb();

    // how wide each VISEME frame of the head opens the mouth, 0..1; empty: the head has none
    void           setShapes(std::vector<float> open);
    bool           hasShapes() const { return !open.empty(); }

    void           start(std::shared_ptr<Track> track, uint64_t now);
    void           stop();                          // the line is cut off: the mouth closes
    bool           needsUpdate() const { return active; }
    bool           isSpeaking(uint64_t now) const;  // a voice line moves the mouth
    uint64_t       voiceLeft(uint64_t now) const;   // ms of the voice left, 0: none or not known yet (streaming)
    // the rule a syllable starts by (as update finds them): the voice rises `rise` above the quietest moment after the
    // last one, which ended when the voice fell below `dip` of its loudest moment
    static void    syllableRule(float& dip, float& rise);
    uint32_t       syllableCount() const { return syllables; }  // syllables of voices started so far
    // the syllables judged so far, how loud the latest one is (dB of the speech band, its loudest 10 ms): a syllable
    // is judged on JudgeMs of its sound (LiveJudgeMs of a live voice, which has none ahead) once that has arrived
    static constexpr uint64_t JudgeMs     = 150;
    static constexpr uint64_t LiveJudgeMs = 80;
    uint32_t       judgedCount()   const { return judged; }
    float          judgedDb()      const { return judgedLoud; }
    bool           isLive()        const { return live; }       // the voice now (or last) is a live microphone
    float          syllablePeak()  const { return sylLoud; }    // how loud the latest one gets, 0..1
    float          voiceLevel()    const { return lvl; }        // how loud the voice is now, 0..1
    // per frame; false: nothing to show
    bool           update(uint64_t now, uint64_t dt, Shape& out);
    void           probe(Probe& p) const;

    static Probe       subjectProbe;  // the npc the test bench watches
    static const void* probeNpc;

  private:
    uint64_t       lineTime(uint64_t now) const;
    void           pick(float need, uint64_t now);

    std::vector<float>     open;
    std::shared_ptr<Track> track;
    uint64_t               startTick = 0;
    uint64_t               time      = 0;  // ms into the line, debug
    bool                   active    = false;
    bool                   live      = false;  // the voice is a live microphone (its own times, LiveAttack...)
    float                  lvl       = 0;  // level of the voice now
    float                  mouth     = 0;  // smoothed
    float                  sylMax    = 0;  // the loudest moment of the current syllable so far
    float                  sylPeak   = 1;  // how loud it gets (looked ahead): the shape is shown fully there
    float                  dipMin    = 0;  // the quietest moment after it
    bool                   inDip     = true;
    uint32_t               cur       = 0;
    uint32_t               prev      = 0;
    float                  blend     = 1;  // 0..1 from prev to cur
    uint64_t               lastPick  = 0;
    uint32_t               picks     = 0;
    uint32_t               syllables = 0;
    float                  sylLoud   = 0;
    uint64_t               sylAt     = 0;      // ms of the line the latest syllable starts at...
    bool                   sylPending = false; // ...not judged yet
    uint32_t               judged    = 0;
    float                  judgedLoud = -100;
    uint32_t               rnd       = 1;
    Shape                  shown;
    float                  shownOpen = 0;
  };
