#pragma once

#include "graphics/riverstate.h"

#include <Tempest/SoundEffect>
#include <Tempest/Vec>

#include <array>
#include <cstdint>
#include <functional>
#include <memory>
#include <span>
#include <string_view>
#include <vector>

struct WaterSoundNames;

// The sound of running water, made from the steady rivers of the world (graphics/riverstate.h) and its falls.
//   - the cells of a river are gathered into patches of 4 m: the foam gives the power of a rapid, the speed of a reach
//   - a fall is as powerful as it is wide and high
//   - every kind has four voices, one to each side of the listener. A patch shares its power between the sides it lies
//     on, so a walk along a river changes the volume and the direction of the voices and never moves a patch from one to
//     another at once
// The number of voices does not depend on the world. Lakes and the sea are not here.
class WaterSound final {
  public:
    enum Kind : uint8_t { Reach, Rapid, Fall, Kinds };
    static constexpr size_t Sides  = 4;
    static constexpr size_t Voices = size_t(Kinds) * Sides;
    static constexpr std::array<float, Kinds> RangeCm = {3000.f, 8000.f, 10000.f};

    struct Patch {
      Tempest::Vec3 pos;
      float         power = 0.f;
      Kind          kind  = Reach;
      };
    struct Voice {
      float         volume = 0.f;
      Tempest::Vec3 towards;      // of length 1, from the listener
      Tempest::Vec3 loudest;      // the patch heard most in it
      };
    using Mix = std::array<Voice, Voices>;

    static std::vector<Patch> gather(std::span<const RiverState::Tile> tiles);
    static Patch              fall(const Tempest::Vec3& foot, float widthCm, float heightCm);
    static Mix                mix(std::span<const Patch> patches, const Tempest::Vec3& listener);

    using Load      = std::function<Tempest::SoundEffect(const Tempest::Sound&)>;
    using Occlusion = std::function<float(const Tempest::Vec3& source)>; // 0 is open, 1 is shut

    void setRivers(std::shared_ptr<const RiverStateLoad> state) { rivers = std::move(state); }
    void setFalls(std::vector<Patch> falls);
    // true when the rivers have just come: ask for the falls too.
    bool ready() const { return gathered; }
    void update();

    // Fades to silence when it is not enabled.
    void tick(const WaterSoundNames& names, const Tempest::Vec3& listener, uint64_t now, bool enabled, const Load& load,
              const Occlusion& occlusion);
    // The voices loop, so they stop with the world: tick() does not come then.
    void setPaused(bool paused);
    // Under water: see WorldSound.
    void setLowPass(float gain, float gainHigh);

    // Whether a source that the world has here is one of those this sound stands for.
    bool     replaces(const WaterSoundNames& names, std::string_view clip, const Tempest::Vec3& pos) const;
    // Changes with the answers of the above.
    uint32_t revision() const { return version; }

  private:
    struct Channel {
      Tempest::SoundEffect voice;
      float                volume = 0.f, open = 1.f;
      bool                 failed = false;
      };

    std::shared_ptr<const RiverStateLoad> rivers;
    std::vector<Patch>                    river, falls, all;
    std::array<Channel, Voices>           channels;
    std::array<float, Kinds>              level = {}; // brings the recordings to one loudness
    std::array<std::unique_ptr<const Tempest::Sound>, Kinds> samples;
    float                                 lowGain = 1.f, lowHigh = 1.f;
    uint64_t                              last = 0;
    uint32_t                              version = 0;
    size_t                                turn = 0;
    bool                                  gathered = false, loaded = false, paused = false;
  };
