#include "watersound.h"

#include "game/gamehost.h"
#include "resources.h"

#include <Tempest/Log>

#include <algorithm>
#include <cctype>
#include <cmath>

using namespace Tempest;

namespace {
constexpr int32_t PatchCells = 16;
constexpr float   CellArea   = 0.0625f;      // m2
constexpr float   WetMm      = 20.f;
constexpr float   StillSpeed = 0.1f;         // m/s: slower water makes no sound
constexpr float   LoudSpeed  = 1.5f;         // m/s over it: faster water is no louder without foam
constexpr float   ReachPower = 0.15f;        // of a m2 at 1 m/s; a m2 of foam has 1
constexpr float   FoamFrom = 0.1f, FoamTo = 0.5f; // the share of foam between a reach and a rapid
constexpr float   FallWidth  = 12.f;         // m, wider ones are not louder
constexpr float   FallPower  = 2.f;          // of a m2 of its face
constexpr float   NearCm     = 300.f;        // the ear is never closer to a whole patch
constexpr float   Loudness   = 0.35f;        // of the power that arrives; the bank of a strong rapid comes near to 1
constexpr float   SampleRms  = 0.13f;
constexpr float   FadeSec    = 0.25f, OpenSec = 0.35f;
constexpr float   Silent     = 0.003f;
constexpr float   VoiceCm    = 200.f, VoiceRangeCm = 1.e7f; // the distance is in the volume already
constexpr float   ReplaceCm  = 1500.f;
constexpr float   ReplacePower = 0.4f;

bool same(std::string_view a, std::string_view b) {
  return std::ranges::equal(a, b, [](char x, char y) { return std::toupper(uint8_t(x)) == std::toupper(uint8_t(y)); });
  }

float rms(const Sound& sound) {
  size_t         count = 0;
  uint16_t       channels = 0;
  uint32_t       rate = 0;
  const int16_t* data = sound.samples16(count, channels, rate);
  if(data == nullptr || count == 0)
    return 0.f;
  double sum = 0;
  for(size_t i = 0; i < count; ++i)
    sum += double(data[i]) * double(data[i]);
  return float(std::sqrt(sum / double(count)) / 32768.0);
  }
}

std::vector<WaterSound::Patch> WaterSound::gather(std::span<const RiverState::Tile> tiles) {
  constexpr int32_t N = RiverState::TileSize;
  std::vector<Patch> out;
  for(const auto& tile : tiles)
    for(int32_t pz = 0; pz < N; pz += PatchCells)
      for(int32_t px = 0; px < N; px += PatchCells) {
        float wet = 0, foam = 0, reach = 0;
        Vec3  where = {}, rapid = {};
        for(int32_t z = pz; z < pz + PatchCells; ++z)
          for(int32_t x = px; x < px + PatchCells; ++x) {
            const auto& c = tile.cells[size_t(z) * size_t(N) + size_t(x)];
            if(float(c.depth) < WetMm)
              continue;
            const Vec3 p = {(float(tile.x * N + x) + 0.5f) * RiverState::CellCm,
                            tile.base + float(c.level) * RiverState::LevelCm,
                            (float(tile.z * N + z) + 0.5f) * RiverState::CellCm};
            const float f = float(c.foam) / 65535.f;
            const float v = std::max(std::hypot(float(c.speedX), float(c.speedZ)) * 0.001f - StillSpeed, 0.f);
            const float r = std::min(v * v, LoudSpeed * LoudSpeed);
            wet += 1.f;
            foam += f;
            reach += r;
            rapid += p * f;
            where += p * r;
            }
        if(wet <= 0.f)
          continue;
        const float part  = std::clamp((foam / wet - FoamFrom) / (FoamTo - FoamFrom), 0.f, 1.f);
        const float share = part * part * (3.f - 2.f * part);
        if(foam * share * CellArea > 0.01f)
          out.push_back({rapid / foam, foam * share * CellArea, Rapid});
        if(reach * (1.f - share) * CellArea * ReachPower > 0.001f)
          out.push_back({where / reach, reach * (1.f - share) * CellArea * ReachPower, Reach});
        }
  return out;
  }

WaterSound::Patch WaterSound::fall(const Vec3& foot, float widthCm, float heightCm) {
  return {foot, std::min(widthCm * 0.01f, FallWidth) * heightCm * 0.01f * FallPower, Fall};
  }

WaterSound::Mix WaterSound::mix(std::span<const Patch> patches, const Vec3& listener) {
  constexpr float NearM2 = NearCm * NearCm * 1.e-4f;
  Mix                       out;
  std::array<float, Voices> power = {}, most = {};
  for(const auto& p : patches) {
    const Vec3  d     = p.pos - listener;
    const float range = RangeCm[p.kind], quad = d.quadLength();
    if(quad >= range * range)
      continue;
    const float fade = 1.f - quad / (range * range);
    const float soft = 1.f / std::sqrt(quad + NearCm * NearCm);
    const float heard = p.power * fade * fade / (quad * 1.e-4f + NearM2);
    const float ux = d.x * soft, uz = d.z * soft;
    // What is near or above is around the listener. The four shares make 1.
    const float around = 0.25f * (1.f - ux * ux - uz * uz);
    const std::array<float, Sides> side = {std::max(ux, 0.f), std::max(-ux, 0.f), std::max(uz, 0.f), std::max(-uz, 0.f)};
    for(size_t i = 0; i < Sides; ++i) {
      const size_t v = size_t(p.kind) * Sides + i;
      const float  e = heard * (around + side[i] * side[i]);
      power[v] += e;
      out[v].towards += d * (soft * e);
      if(e > most[v]) {
        most[v]        = e;
        out[v].loudest = p.pos;
        }
      }
    }
  for(size_t v = 0; v < Voices; ++v) {
    out[v].volume  = std::min(std::sqrt(power[v] * Loudness), 1.f);
    const float l  = out[v].towards.length();
    out[v].towards = l > 1.e-6f ? out[v].towards / l : Vec3(0, 1, 0);
    }
  return out;
  }

void WaterSound::setFalls(std::vector<Patch> next) {
  for(const auto& f : next)
    if(std::ranges::none_of(falls, [&](const Patch& o) { return (o.pos - f.pos).quadLength() < 1.f; }))
      Log::i("[water-sound] fall ", f.pos.x, " ", f.pos.y, " ", f.pos.z, " power ", f.power);
  falls = std::move(next);
  all   = river;
  all.insert(all.end(), falls.begin(), falls.end());
  ++version;
  }

void WaterSound::update() {
  const auto* state = gathered || rivers == nullptr ? nullptr : rivers->get();
  if(state == nullptr)
    return;
  river    = gather(state->tiles());
  gathered = true;
  setFalls(std::move(falls));
  Log::i("[water-sound] ", river.size(), " patches of rivers");
  }

void WaterSound::tick(const WaterSoundNames& names, const Vec3& listener, uint64_t now, bool enabled, const Load& load,
                      const Occlusion& occlusion) {
  const float dt = last == 0 ? 0.f : std::min(float(now - last) * 0.001f, 0.1f);
  last = now;
  if(!gathered)
    return;
  if(!loaded && enabled) {
    loaded = true;
    const std::array<std::string_view, Kinds> files = {names.reach, names.rapid, names.fall};
    for(size_t k = 0; k < Kinds; ++k) {
      if(files[k].empty())
        continue;
      samples[k]    = std::make_unique<const Sound>(Resources::loadSoundBuffer(files[k]));
      const float r = rms(*samples[k]);
      level[k]      = r > 0.f ? SampleRms / r : 0.f;
      }
    }

  const auto  target = enabled ? mix(all, listener) : Mix{};
  const float follow = 1.f - std::exp(-dt / FadeSec), clear = 1.f - std::exp(-dt / OpenSec);
  // One ray in a tick: the hills between a river and the listener change slowly.
  turn = (turn + 1) % Voices;
  for(size_t v = 0; v < Voices; ++v) {
    auto& c = channels[v];
    const size_t k = v / Sides;
    c.volume += (target[v].volume - c.volume) * follow;
    if(c.volume < Silent && target[v].volume < Silent) {
      c.voice = {};
      continue;
      }
    if(c.voice.isEmpty()) {
      if(c.failed || samples[k] == nullptr || samples[k]->isEmpty())
        continue;
      c.voice = load(*samples[k]);
      if(c.voice.isEmpty()) {
        c.failed = true; // no device, or too many voices
        continue;
        }
      c.open = 1.f - occlusion(target[v].loudest);
      c.voice.setMaxDistance(VoiceRangeCm);
      c.voice.setVolume(0.f);
      c.voice.setLooping(true);
      c.voice.setLowPass(lowGain, lowHigh);
      // The sides play one recording, each from its own place in it.
      c.voice.setCurrentTime(samples[k]->timeLength() * (v % Sides) / Sides);
      c.voice.play();
      }
    if(v == turn && target[v].volume >= Silent) {
      // several ticks of the smoothing at once
      const float step = 1.f - std::pow(1.f - clear, float(Voices));
      c.open += (1.f - occlusion(target[v].loudest) - c.open) * step;
      }
    if(target[v].volume >= Silent)
      c.voice.setPosition(listener + target[v].towards * VoiceCm);
    c.voice.setVolume(std::min(c.volume * c.open * level[k], 1.f));
    }
  }

void WaterSound::setPaused(bool p) {
  if(paused == p)
    return;
  paused = p;
  for(auto& c : channels) {
    if(c.voice.isEmpty())
      continue;
    if(paused)
      c.voice.pause(); else
      c.voice.play();
    }
  }

void WaterSound::setLowPass(float gain, float gainHigh) {
  if(gain == lowGain && gainHigh == lowHigh)
    return;
  lowGain = gain;
  lowHigh = gainHigh;
  for(auto& c : channels)
    c.voice.setLowPass(gain, gainHigh);
  }

bool WaterSound::replaces(const WaterSoundNames& names, std::string_view clip, const Vec3& pos) const {
  if(!gathered || std::ranges::none_of(names.replaced, [&](std::string_view n) { return same(n, clip); }))
    return false;
  return std::ranges::any_of(all, [&](const Patch& p) {
    const Vec3 d = p.pos - pos;
    return p.power >= ReplacePower && d.x * d.x + d.z * d.z < ReplaceCm * ReplaceCm;
    });
  }
