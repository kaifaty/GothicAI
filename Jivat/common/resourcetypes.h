#pragma once

#include <Tempest/Vec>

#include <cstdint>
#include <limits>

namespace ResourceTypes {

enum FrameLimits {
  MaxFramesInFlight = 2,
  ShadowLayers      = 2,
  };

struct Vertex {
  float    pos[3];
  float    norm[3];
  float    uv[2];
  uint32_t color;
  };

struct VertexA {
  float    norm[3];
  float    uv[2];
  uint32_t color;          // not a colour: 0xFFFFFFFF for the rest normal only; else normalLocal is valid and this
                           // is the height over the lowest point of the rest pose, 0.01 cm, 16 bits
  float    pos[4][3];
  uint8_t  boneId[4];
  float    weights[4];
  uint32_t normalLocal[4]; // the normal in each bone's rest frame, octahedral snorm16x2 (packedmesh.cpp)
  };

struct VertexL {
  Tempest::Vec3 pos;
  Tempest::Vec4 cen;
  Tempest::Vec3 color;
  };

enum class TextureCategory : uint8_t { Landscape, Static, Dynamic, Other };

// World load with levels by screen size: while a world holds this, a texture that can have a tail is read at its
// coarsest allowed level whatever its TextureLoadScope; finishTextureLoading before the first frame then loads the
// wanted levels. With texture_screen_mips=0 the scopes decide, as before.
class TextureStartup {
  public:
    TextureStartup()=default;
    ~TextureStartup() { end(); }
    TextureStartup(const TextureStartup&) = delete;
    TextureStartup& operator=(const TextureStartup&) = delete;
    void begin();
    void end();
  private:
    bool active = false;
  };

inline constexpr uint32_t TextureAlwaysFull = uint32_t(-1);
// What one owner asks of the textures of its material: the ring of its chunk to the hero's or camera's chunk
// (TextureAlwaysFull: an owner with no place, the whole chain) and, for an owner measured on screen, its resolution
// exponent (texturelevels.h; NoExponent: the ring decides). With the look-ahead (step 4) `resolution` is from the
// closest point of the view's path and `present` from the view as it is, for the shortfall; NoExponent: the same.
struct TextureNeed {
  uint32_t ring       = TextureAlwaysFull;
  int32_t  resolution = std::numeric_limits<int32_t>::min();
  int32_t  present    = std::numeric_limits<int32_t>::min();
  bool operator==(const TextureNeed& other) const {
    return ring==other.ring && resolution==other.resolution && present==other.present;
    }
  bool operator!=(const TextureNeed& other) const { return !(*this==other); }
  };

}
