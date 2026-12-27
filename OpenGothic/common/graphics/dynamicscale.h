#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstddef>

// The share of the frame the scene is drawn at, picked by the GPU time of the last frames (graphics plan, dynamic
// resolution; reports/render-features/2026-12-22-dynamic-scale). Pure: no device, no renderer, no clock of its own.
//
// The GPU time of a view is close to a constant plus a part in proportion to the pixels: 1 024 spruces on an RTX 3080,
// the run through the forest, measured 22.86, 17.18 and 12.90 ms at 1, 0.75 and 0.5 of the frame's width, and a line
// through the ends gives 17.1 ms in the middle. So a level is chosen by a prediction, not by trying the neighbours.
namespace DynamicScale {

// Few and far apart: every change allocates the internal targets again and starts the histories of their size over.
inline constexpr std::array<float,5> Ladder = {0.5f, 7.f/12.f, 2.f/3.f, 0.75f, 5.f/6.f};

struct Config {
  float targetMs = 7.5f;    // GPU time to stay under
  float minScale = 0.5f;
  float maxScale = 5.f/6.f;
  bool  operator == (const Config&) const = default;
  };

// The constant part of the time as a share of the time at the full frame. Measured 0.36-0.42; each direction takes
// the side it must not be wrong on: down expects less relief than measured, up expects more cost.
inline constexpr float FixedShareDown = 0.45f;
inline constexpr float FixedShareUp   = 0.25f;

inline float predictMs(float ms, float from, float to, float fixedShare) {
  const auto cost = [&](float s) { return fixedShare + (1.f - fixedShare)*s*s; };
  return ms*cost(to)/cost(from);
  }

class Controller final {
  public:
    static constexpr size_t   Window       = 12;    // samples a decision takes the median of
    static constexpr size_t   ShortWindow  = 5;     // ...when far over the target
    static constexpr uint32_t SettleFrames = 6;     // samples dropped after a change: frames in flight and new histories
    static constexpr float    OverShare    = 1.03f; // down above target times this
    static constexpr float    FarOverShare = 1.25f;
    static constexpr float    DownAim      = 0.97f; // a level down has to be predicted under target times this
    static constexpr float    UpAim        = 0.93f; // ...and a level up under this
    static constexpr float    UpHoldMs     = 2000;  // room for a level up has to last this long
    static constexpr float    UpHoldMaxMs  = 32000;
    static constexpr float    PingPongMs   = 8000;  // down this soon after up: the next up waits twice as long
    static constexpr float    CalmMs       = 30000; // no change for this long: the wait for an up is short again
    static constexpr float    NoReliefMs   = 15000; // the pause after a change down that saved nothing, twice as long each time
    static constexpr float    NoReliefMaxMs = 120000;

    void configure(const Config& c) {
      if(c==cfg && configured)
        return;
      cfg        = c;
      configured = true;
      lo = 0;
      hi = Ladder.size()-1;
      while(lo<hi && Ladder[lo]<cfg.minScale-1e-3f)
        ++lo;
      while(hi>lo && Ladder[hi]>cfg.maxScale+1e-3f)
        --hi;
      level = std::clamp<size_t>(2, lo, hi); // 2/3, the share whose look was accepted (2026-11-15)
      dropSamples();
      }

    float    scale()    const { return Ladder[level]; }
    float    medianMs() const { return lastMedian; }
    uint32_t changes()  const { return changeCount; }

    // A cut keeps the level, but the previous view's samples and backoff no longer apply.
    void dropSamples() {
      clearWindow();
      sinceChange = 0;
      pauseMs     = 0;
      noReliefMs  = NoReliefMs;
      upHoldMs    = UpHoldMs;
      lastUp      = false;
      lastMedian  = 0;
      }

    // `gpuMs` of a finished frame, `dtMs` of the wall clock since the previous sample; true when the scale changed
    bool addSample(float gpuMs, float dtMs) {
      if(!(gpuMs>0.f) || !std::isfinite(gpuMs))
        return false;
      dtMs         = std::clamp(dtMs, 0.f, 100.f);
      sinceChange += dtMs;
      if(pauseMs>0.f)
        pauseMs -= dtMs;
      if(settle>0) {
        --settle;
        return false;
        }
      samples[count++] = gpuMs;
      windowMs        += dtMs;

      const bool far = count==ShortWindow && median(ShortWindow)>cfg.targetMs*FarOverShare;
      if(count<Window && !far)
        return false;
      const float ms = median(count);
      const float tw = windowMs;
      count      = 0;
      windowMs   = 0;
      lastMedian = ms;
      return decide(ms, tw);
      }

  private:
    float median(size_t n) const {
      std::array<float,Window> s = samples;
      std::nth_element(s.begin(), s.begin()+std::ptrdiff_t(n/2), s.begin()+std::ptrdiff_t(n));
      return s[n/2];
      }

    bool decide(float ms, float windowLen) {
      const bool over = ms>cfg.targetMs*OverShare;
      // The first window after a change down. Where the time is a wait for the screen and not work (a driver that
      // counts the swapchain's semaphore in), it stays the same to a few percent, whatever the scene costs: the
      // sharper level comes back. A scene that grew heavier meanwhile moves the time and does not end up here.
      if(check) {
        check = false;
        const float expected = beforeMs - predictMs(beforeMs, Ladder[beforeLevel], Ladder[level], FixedShareDown);
        if(over && expected>beforeMs*0.05f && std::abs(ms-beforeMs)<expected*0.2f) {
          pauseMs    = noReliefMs;
          noReliefMs = std::min(noReliefMs*2.f, NoReliefMaxMs);
          return change(beforeLevel);
          }
        noReliefMs = NoReliefMs;
        }
      if(sinceChange>CalmMs)
        upHoldMs = UpHoldMs;

      if(over) {
        upMs = 0;
        // A failed probe blocks another drop, not recovery in a lighter view.
        if(level==lo || pauseMs>0.f)
          return false;
        size_t to = level-1;
        while(to>lo && predictMs(ms, scale(), Ladder[to], FixedShareDown)>cfg.targetMs*DownAim)
          --to;
        if(lastUp && sinceChange<PingPongMs)
          upHoldMs = std::min(upHoldMs*2.f, UpHoldMaxMs);
        beforeMs    = ms;
        beforeLevel = level;
        change(to);
        check       = true;
        return true;
        }

      if(level<hi && predictMs(ms, scale(), Ladder[level+1], FixedShareUp)<=cfg.targetMs*UpAim) {
        upMs += windowLen;
        if(upMs>=upHoldMs) {
          pauseMs    = 0;
          noReliefMs = NoReliefMs;
          change(level+1);
          lastUp = true;
          return true;
          }
        return false;
        }
      upMs = 0;
      return false;
      }

    bool change(size_t to) {
      const bool moved = to!=level;
      level       = to;
      lastUp      = false;
      sinceChange = 0;
      clearWindow();
      if(moved)
        ++changeCount;
      return moved;
      }

    void clearWindow() {
      count    = 0;
      windowMs = 0;
      settle   = SettleFrames;
      upMs     = 0;
      check    = false;
      }

    Config                   cfg;
    bool                     configured  = false;
    size_t                   lo = 0, hi = Ladder.size()-1, level = 2;
    std::array<float,Window> samples     = {};
    size_t                   count       = 0;
    uint32_t                 settle      = 0;
    float                    windowMs    = 0;
    float                    sinceChange = 0;
    float                    upMs        = 0;
    float                    upHoldMs    = UpHoldMs;
    float                    pauseMs     = 0;
    float                    noReliefMs  = NoReliefMs;
    float                    lastMedian  = 0;
    float                    beforeMs    = 0;
    size_t                   beforeLevel = 0;
    bool                     check       = false;
    bool                     lastUp      = false;
    uint32_t                 changeCount = 0;
  };

}
