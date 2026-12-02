#pragma once

#include <Tempest/Texture2d>
#include <Tempest/Vec>

#include <cstdint>
#include <vector>

#include "physics/elementalfield.h"

// Stage 3 of docs/physics-fx-architecture.md: GPU 128x128 RGBA8 world-snapped clipmap for ElementalField.
// Channels: R = fireHeat [0..1], G = burn [0..1], B = frost [0..1], A = updraft [0..1].
// Zero VRAM and zero GPU cost when ElementalField is empty (neutral fallback = fallbackBlack = 0,0,0,0).
class EnvField final {
  public:
    static constexpr int   GridSize   = 128;
    static constexpr float CellSizeCm = ElementalCfg::CellSizeCm; // 1.0 m/texel -> 128 x 128 m window
    static constexpr float ExtentCm   = float(GridSize) * CellSizeCm;
    static constexpr float RecenterCm = 800.f;

    struct Params final {
      bool  active    = false;
      float originX   = 0.f;
      float originZ   = 0.f;
      float invExtent = 1.f / ExtentCm;
      };

    struct Stats final {
      bool     active     = false;
      bool     allocated  = false;
      uint32_t uploads    = 0u;
      uint64_t uploadUs   = 0u;
      size_t   vramBytes  = 0u;
      };

    EnvField() = default;
    ~EnvField();

    EnvField(const EnvField&) = delete;
    EnvField& operator=(const EnvField&) = delete;

    // Pure CPU helpers (unit-tested without a GPU device).
    static void snapOrigin(float camX, float camZ, float& outOriginX, float& outOriginZ);
    static bool rasterize(const std::vector<ElementalField::CellSnapshot>& cells,
                          float originX, float originZ,
                          std::vector<uint8_t>& outRgba8);

    // Update GPU clipmap only when enabled and ElementalField has active cells inside window.
    void update(const ElementalField& field, const Tempest::Vec3& camPos);
    void clear();

    bool                      active()  const { return curParams.active && !mapTexRing[texSlot].isEmpty(); }
    const Params&             params()  const { return curParams; }
    const Tempest::Texture2d& texture() const { return mapTexRing[texSlot]; }
    Stats                     stats()   const { return lastStats; }

  private:
    uint64_t                                 builtEpoch = 0u;
    bool                                     hasBuilt   = false;
    float                                    lastCamX   = 0.f;
    float                                    lastCamZ   = 0.f;
    Params                                   curParams;
    Stats                                    lastStats;
    std::vector<ElementalField::CellSnapshot> snap;
    std::vector<uint8_t>                     stagingRgba;
    Tempest::Texture2d                       mapTexRing[3];
    uint32_t                                 texSlot    = 0u;
  };
