// Live GPU contract for Nanite Voxels (Stage V2: VisBuffer-Voxel compute rasterizer,
// VisBuffer tile binning, zero-texture-fetch voxel resolve, depth ordering, rigged wind,
// and JIVAT_NANITE_VOXELS=0|1 / JIVAT_VISBUFFER_SW=0 parity).
// Runs asset-free (no Gothic base) on Apple Silicon Metal (32-bit 2-pass) and Vulkan (64-bit).

#include "platform_services.h"

#include "camera.h"
#include "gltfmesh.h"
#include "meshclusterlod.h"
#include "resources.h"
#include "graphics/clusterpagepool.h"
#include "graphics/meshlevels.h"
#include "graphics/mesh/clusterlod.h"
#include "graphics/mesh/clusterpages.h"
#include "graphics/mesh/clustervoxels.h"
#include "graphics/mesh/protomesh.h"
#include "graphics/mesh/skeleton.h"
#include "graphics/mesh/shootdata.h"
#include "graphics/renderer.h"
#include "graphics/shaders.h"
#include "graphics/visbuffer.h"
#include "graphics/visualobjects.h"
#include "graphics/vsmcache.h"
#include "graphics/worldview.h"

#include <Tempest/CommandBuffer>
#include <Tempest/Device>
#include <Tempest/Fence>
#include <Tempest/Pixmap>
#if defined(__APPLE__)
#include <Tempest/MetalApi>
#else
#include <Tempest/VulkanApi>
#endif

#include <miniz.h>

#include <algorithm>
#include <array>
#include <bit>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <numeric>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

#if defined(_WIN32)
#include <process.h>
#else
#include <unistd.h>
#endif

namespace {

int currentPid() {
#if defined(_WIN32)
  return _getpid();
#else
  return int(::getpid());
#endif
  }

void setEnvVar(const char* name, const char* value) {
#if defined(_WIN32)
  _putenv_s(name, value);
#else
  ::setenv(name, value, 1);
#endif
  }

size_t assertions = 0;

void require(bool condition, const std::string& message) {
  ++assertions;
  if(!condition)
    throw std::runtime_error(message);
  }

void textFile(const std::filesystem::path& path, std::string_view text) {
  std::filesystem::create_directories(path.parent_path());
  std::ofstream out(path, std::ios::binary);
  out.write(text.data(), std::streamsize(text.size()));
  require(bool(out), "unable to write " + path.string());
  }

void word(std::vector<uint8_t>& out, uint32_t value) {
  for(int i = 0; i < 4; ++i)
    out.push_back(uint8_t(value >> (8 * i)));
  }

void writeDxt5Dds(const std::filesystem::path& path, uint32_t width, uint32_t height,
                  uint8_t r, uint8_t g, uint8_t b, uint8_t a) {
  std::filesystem::create_directories(path.parent_path());
  const uint16_t c = uint16_t(((r >> 3) << 11) | ((g >> 2) << 5) | (b >> 3));
  std::array<uint8_t, 16> blk {};
  blk[0]  = a;
  blk[1]  = a;
  blk[8]  = uint8_t(c & 0xFFu);
  blk[9]  = uint8_t(c >> 8u);
  blk[10] = blk[8];
  blk[11] = blk[9];

  const size_t payloadBytes = size_t((width + 3u) / 4u) * size_t((height + 3u) / 4u) * 16u;
  std::vector<uint8_t> bytes(128 + payloadBytes, 0);
  auto putWord = [&](size_t at, uint32_t v) {
    for(size_t i = 0; i < 4; ++i)
      bytes[at * 4 + i] = uint8_t(v >> (i * 8));
    };
  putWord(0,  0x20534444u); // "DDS "
  putWord(1,  124u);
  putWord(2,  0xA1007u);
  putWord(3,  height);
  putWord(4,  width);
  putWord(5,  uint32_t(payloadBytes));
  putWord(7,  1u);
  putWord(19, 32u);
  putWord(20, 4u);
  putWord(21, 0x35545844u); // "DXT5"
  putWord(27, 0x401008u);

  for(size_t off = 128; off < bytes.size(); off += 16)
    std::memcpy(bytes.data() + off, blk.data(), 16);

  std::ofstream out(path, std::ios::binary);
  out.write(reinterpret_cast<const char*>(bytes.data()), std::streamsize(bytes.size()));
  require(bool(out), "unable to write DDS " + path.string());
  }

void writeDxt1Dds(const std::filesystem::path& path, uint32_t width, uint32_t height,
                  uint8_t r, uint8_t g, uint8_t b) {
  std::filesystem::create_directories(path.parent_path());
  const uint16_t c = uint16_t(((r >> 3) << 11) | ((g >> 2) << 5) | (b >> 3));
  std::array<uint8_t, 8> blk {};
  blk[0] = uint8_t(c & 0xFFu);
  blk[1] = uint8_t(c >> 8u);
  blk[2] = blk[0];
  blk[3] = blk[1];

  const size_t payloadBytes = size_t((width + 3u) / 4u) * size_t((height + 3u) / 4u) * 8u;
  std::vector<uint8_t> bytes(128 + payloadBytes, 0);
  auto putWord = [&](size_t at, uint32_t v) {
    for(size_t i = 0; i < 4; ++i)
      bytes[at * 4 + i] = uint8_t(v >> (i * 8));
    };
  putWord(0,  0x20534444u); // "DDS "
  putWord(1,  124u);
  putWord(2,  0xA1007u);
  putWord(3,  height);
  putWord(4,  width);
  putWord(5,  uint32_t(payloadBytes));
  putWord(7,  1u);
  putWord(19, 32u);
  putWord(20, 4u);
  putWord(21, 0x31545844u); // "DXT1"
  putWord(27, 0x401008u);

  for(size_t off = 128; off < bytes.size(); off += 8)
    std::memcpy(bytes.data() + off, blk.data(), 8);

  std::ofstream out(path, std::ios::binary);
  out.write(reinterpret_cast<const char*>(bytes.data()), std::streamsize(bytes.size()));
  require(bool(out), "unable to write DDS " + path.string());
  }

struct PrimData {
  std::string           matName;
  std::vector<float>    pos;
  std::vector<float>    nrm;
  std::vector<float>    uv;
  std::vector<uint32_t> idx;
  };

void writeMultiPrimGlb(const std::filesystem::path& path, const std::vector<PrimData>& prims) {
  std::filesystem::create_directories(path.parent_path());
  std::vector<uint8_t> bin;
  std::string bufferViews;
  std::string accessors;
  std::string materials;
  std::string primitives;

  uint32_t bvIdx  = 0;
  uint32_t accIdx = 0;

  for(size_t pi = 0; pi < prims.size(); ++pi) {
    const auto& p = prims[pi];
    require(!p.pos.empty() && !p.idx.empty(), "GLB primitive must be non-empty");
    const uint32_t vCount = uint32_t(p.pos.size() / 3u);

    float mn[3] = {p.pos[0], p.pos[1], p.pos[2]};
    float mx[3] = {p.pos[0], p.pos[1], p.pos[2]};
    for(uint32_t i = 0; i < vCount; ++i) {
      for(int k = 0; k < 3; ++k) {
        mn[k] = std::min(mn[k], p.pos[i * 3u + size_t(k)]);
        mx[k] = std::max(mx[k], p.pos[i * 3u + size_t(k)]);
        }
      }

    auto appendView = [&](const void* data, size_t len) -> uint32_t {
      while(bin.size() % 4u != 0u)
        bin.push_back(0u);
      const size_t off = bin.size();
      const auto* bytes = reinterpret_cast<const uint8_t*>(data);
      bin.insert(bin.end(), bytes, bytes + len);
      if(bvIdx > 0u)
        bufferViews += ",";
      bufferViews += "{\"buffer\":0,\"byteOffset\":" + std::to_string(off) +
                     ",\"byteLength\":" + std::to_string(len) + "}";
      return bvIdx++;
      };

    const uint32_t posBv = appendView(p.pos.data(), p.pos.size() * sizeof(float));
    const uint32_t nrmBv = appendView(p.nrm.data(), p.nrm.size() * sizeof(float));
    const uint32_t uvBv  = appendView(p.uv.data(),  p.uv.size()  * sizeof(float));
    const uint32_t idxBv = appendView(p.idx.data(), p.idx.size() * sizeof(uint32_t));

    auto appendAcc = [&](const std::string& s) -> uint32_t {
      if(accIdx > 0u)
        accessors += ",";
      accessors += s;
      return accIdx++;
      };

    const uint32_t posAcc = appendAcc(
      "{\"bufferView\":" + std::to_string(posBv) + ",\"componentType\":5126,\"count\":" + std::to_string(vCount) +
      ",\"type\":\"VEC3\",\"min\":[" + std::to_string(mn[0]) + "," + std::to_string(mn[1]) + "," + std::to_string(mn[2]) +
      "],\"max\":[" + std::to_string(mx[0]) + "," + std::to_string(mx[1]) + "," + std::to_string(mx[2]) + "]}");
    const uint32_t nrmAcc = appendAcc(
      "{\"bufferView\":" + std::to_string(nrmBv) + ",\"componentType\":5126,\"count\":" + std::to_string(vCount) +
      ",\"type\":\"VEC3\"}");
    const uint32_t uvAcc = appendAcc(
      "{\"bufferView\":" + std::to_string(uvBv) + ",\"componentType\":5126,\"count\":" + std::to_string(vCount) +
      ",\"type\":\"VEC2\"}");
    const uint32_t idxAcc = appendAcc(
      "{\"bufferView\":" + std::to_string(idxBv) + ",\"componentType\":5125,\"count\":" + std::to_string(p.idx.size()) +
      ",\"type\":\"SCALAR\"}");

    if(pi > 0u) {
      materials  += ",";
      primitives += ",";
      }
    materials += "{\"name\":\"" + p.matName + "\",\"alphaMode\":\"OPAQUE\"}";
    primitives += "{\"attributes\":{\"POSITION\":" + std::to_string(posAcc) +
                  ",\"NORMAL\":" + std::to_string(nrmAcc) +
                  ",\"TEXCOORD_0\":" + std::to_string(uvAcc) +
                  "},\"indices\":" + std::to_string(idxAcc) +
                  ",\"material\":" + std::to_string(pi) + ",\"mode\":4}";
    }

  const size_t binLen = bin.size();
  while(bin.size() % 4u != 0u)
    bin.push_back(0u);

  std::string json =
    "{\"asset\":{\"version\":\"2.0\"},\"scene\":0,\"scenes\":[{\"nodes\":[0]}],\"nodes\":[{\"mesh\":0}],"
    "\"buffers\":[{\"byteLength\":" + std::to_string(binLen) + "}],"
    "\"bufferViews\":[" + bufferViews + "],"
    "\"accessors\":[" + accessors + "],"
    "\"materials\":[" + materials + "],"
    "\"meshes\":[{\"primitives\":[" + primitives + "]}]}";
  while(json.size() % 4u != 0u)
    json += ' ';

  std::vector<uint8_t> out;
  word(out, 0x46546c67u);
  word(out, 2u);
  word(out, uint32_t(12 + 8 + json.size() + 8 + bin.size()));
  word(out, uint32_t(json.size()));
  word(out, 0x4e4f534au);
  out.insert(out.end(), json.begin(), json.end());
  word(out, uint32_t(bin.size()));
  word(out, 0x004e4942u);
  out.insert(out.end(), bin.begin(), bin.end());

  std::ofstream file(path, std::ios::binary);
  file.write(reinterpret_cast<const char*>(out.data()), std::streamsize(out.size()));
  require(bool(file), "unable to write GLB " + path.string());
  }

// Synthesizes a 2-submesh spruce tree in metres:
//   Prim 0: vertical bark trunk cylinder (y = 0.0..1.7 m, r = 0.24 m)
//   Prim 1: dense opaque 3D needle crown (y = 1.4..4.6 m, r = 1.65 -> 0.20 m)
void writeSpruceGlb(const std::filesystem::path& path, std::string_view barkMat, std::string_view needleMat) {
  PrimData bark;
  bark.matName = std::string(barkMat);
  constexpr uint32_t segs  = 12u;
  constexpr uint32_t rings = 8u;
  for(uint32_t r = 0; r <= rings; ++r) {
    const float ty  = float(r) / float(rings);
    const float y   = ty * 1.75f;
    const float rad = 0.28f * (1.f - 0.25f * ty);
    for(uint32_t s = 0; s <= segs; ++s) {
      const float a = float(s) / float(segs) * 6.2831853f;
      const float c = std::cos(a);
      const float sn = std::sin(a);
      bark.pos.insert(bark.pos.end(), {rad * c, y, rad * sn});
      bark.nrm.insert(bark.nrm.end(), {c, 0.f, sn});
      bark.uv.insert(bark.uv.end(),   {float(s) / float(segs), ty});
      }
    }
  const uint32_t stride = segs + 1u;
  for(uint32_t r = 0; r < rings; ++r) {
    for(uint32_t s = 0; s < segs; ++s) {
      const uint32_t i00 = r * stride + s;
      const uint32_t i10 = i00 + 1u;
      const uint32_t i01 = i00 + stride;
      const uint32_t i11 = i01 + 1u;
      bark.idx.insert(bark.idx.end(), {i00, i01, i11, i00, i11, i10});
      }
    }

  PrimData needles;
  needles.matName = std::string(needleMat);
  auto addQuad = [&](float cx, float cy, float cz,
                     float ux, float uy, float uz,
                     float vx, float vy, float vz,
                     float nx, float ny, float nz) {
    const uint32_t base = uint32_t(needles.pos.size() / 3u);
    const float sgn[4][2] = {{-1.f, -1.f}, {1.f, -1.f}, {1.f, 1.f}, {-1.f, 1.f}};
    const float uvs[4][2] = {{0.f, 0.f}, {1.f, 0.f}, {1.f, 1.f}, {0.f, 1.f}};
    for(int k = 0; k < 4; ++k) {
      needles.pos.push_back(cx + ux * sgn[k][0] + vx * sgn[k][1]);
      needles.pos.push_back(cy + uy * sgn[k][0] + vy * sgn[k][1]);
      needles.pos.push_back(cz + uz * sgn[k][0] + vz * sgn[k][1]);
      needles.nrm.insert(needles.nrm.end(), {nx, ny, nz});
      needles.uv.insert(needles.uv.end(),   {uvs[k][0], uvs[k][1]});
      }
    needles.idx.insert(needles.idx.end(), {base + 0u, base + 1u, base + 2u, base + 0u, base + 2u, base + 3u});
    };

  uint32_t rng = 0x5EED1234u;
  auto nextF = [&]() -> float {
    rng = rng * 1664525u + 1013904223u;
    return float((rng >> 8u) & 0xFFFFu) / 65535.f;
    };

  // Dense conical foliage volume built from crossed opaque 3D needle tufts so both L0 triangles
  // and 4x4x4 voxel bricks have rich, cohesive silhouette and crown normal orientation.
  constexpr int layers = 16;
  for(int ly = 0; ly < layers; ++ly) {
    const float t      = (float(ly) + 0.5f) / float(layers);
    const float yBase  = 1.45f + t * 3.15f;
    const float maxRad = 1.65f * (1.f - 0.84f * t) + 0.14f;
    const int   tufts  = std::max(10, int(std::round(42.f * (1.f - 0.65f * t))));
    for(int ti = 0; ti < tufts; ++ti) {
      const float ang = (float(ti) + nextF() * 0.6f) / float(tufts) * 6.2831853f;
      const float rr  = maxRad * (0.28f + 0.72f * std::sqrt(nextF()));
      const float cx  = std::cos(ang) * rr;
      const float cz  = std::sin(ang) * rr;
      const float cy  = yBase + (nextF() - 0.5f) * 0.22f;
      // Outward crown normal
      float nx = cx;
      float ny = 0.55f * (cy - 2.4f) + 0.35f;
      float nz = cz;
      const float nLen = std::max(std::sqrt(nx * nx + ny * ny + nz * nz), 1e-4f);
      nx /= nLen; ny /= nLen; nz /= nLen;

      const float hs = 0.18f + 0.06f * nextF();
      const float tx = -std::sin(ang);
      const float tz =  std::cos(ang);
      // Crossed pair of quads (vertical + horizontal tilt) so crown reads solidly from all angles.
      addQuad(cx, cy, cz, tx * hs, 0.f, tz * hs, 0.f, hs, 0.f, nx, ny, nz);
      addQuad(cx, cy, cz, std::cos(ang) * hs, 0.f, std::sin(ang) * hs, 0.f, hs * 0.85f, 0.f, nx, ny, nz);
      }
    }

  writeMultiPrimGlb(path, {bark, needles});
  }

// Solid vertical stone wall slab in metres (covers x in [-2.4, 0.0], y in [0.0, 5.2], z in [-0.2, 0.2]).
void writeWallGlb(const std::filesystem::path& path, std::string_view matName) {
  PrimData wall;
  wall.matName = std::string(matName);
  constexpr uint32_t gn = 12u;
  for(uint32_t y = 0; y <= gn; ++y) {
    const float ty = float(y) / float(gn);
    for(uint32_t x = 0; x <= gn; ++x) {
      const float tx = float(x) / float(gn);
      wall.pos.insert(wall.pos.end(), {-2.6f + 2.6f * tx, ty * 5.2f, 0.15f});
      wall.nrm.insert(wall.nrm.end(), {0.f, 0.f, 1.f});
      wall.uv.insert(wall.uv.end(),   {tx, ty});
      }
    }
  const uint32_t stride = gn + 1u;
  for(uint32_t y = 0; y < gn; ++y) {
    for(uint32_t x = 0; x < gn; ++x) {
      const uint32_t i00 = y * stride + x;
      const uint32_t i10 = i00 + 1u;
      const uint32_t i01 = i00 + stride;
      const uint32_t i11 = i01 + 1u;
      wall.idx.insert(wall.idx.end(), {i00, i10, i11, i00, i11, i01});
      }
    }
  writeMultiPrimGlb(path, {wall});
  }

// Large flat horizontal ground plane in metres (x,z in [-28, +28] m, y = 0) to receive VSM shadows.
void writeGroundGlb(const std::filesystem::path& path, std::string_view matName) {
  PrimData gnd;
  gnd.matName = std::string(matName);
  constexpr uint32_t gn = 16u;
  for(uint32_t z = 0; z <= gn; ++z) {
    const float tz = float(z) / float(gn);
    for(uint32_t x = 0; x <= gn; ++x) {
      const float tx = float(x) / float(gn);
      gnd.pos.insert(gnd.pos.end(), {-28.f + 56.f * tx, 0.f, -28.f + 56.f * tz});
      gnd.nrm.insert(gnd.nrm.end(), {0.f, 1.f, 0.f});
      gnd.uv.insert(gnd.uv.end(),   {tx * 8.f, tz * 8.f});
      }
    }
  const uint32_t stride = gn + 1u;
  for(uint32_t z = 0; z < gn; ++z) {
    for(uint32_t x = 0; x < gn; ++x) {
      const uint32_t i00 = z * stride + x;
      const uint32_t i10 = i00 + 1u;
      const uint32_t i01 = i00 + stride;
      const uint32_t i11 = i01 + 1u;
      gnd.idx.insert(gnd.idx.end(), {i00, i01, i11, i00, i11, i10});
      }
    }
  writeMultiPrimGlb(path, {gnd});
  }

ClusterPages::Asset cookVoxelTreeClod(const std::filesystem::path& glbPath,
                                      uint8_t needleR, uint8_t needleG, uint8_t needleB,
                                      float baseVoxelSizeCm,
                                      float transitionErrorMult,
                                      bool rigged, bool skinned = false) {
  std::vector<uint8_t> bytes;
  const auto mesh = loadGltfMesh(glbPath, &bytes);
  const auto crc  = uint32_t(mz_crc32(0, bytes.data(), bytes.size()));
  require(mesh.sub_meshes.size() == 2u, "spruce GLB must have 2 submeshes (bark + needles)");

  std::vector<ClusterPages::TreeBone> rig;
  if(rigged) {
    rig = {
      {{0.f,   0.f, 0.f}, ClusterPages::InvalidIndex, {0.f, 1.f, 0.f}, 0u},
      {{0.f, 120.f, 0.f}, 0u,                         {0.f, 1.f, 0.f}, 1u},
      {{0.f, 240.f, 0.f}, 1u,                         {1.f, 0.f, 0.f}, 2u},
      {{0.f, 360.f, 0.f}, 2u,                         {0.f, 0.f, 1.f}, 3u},
      };
    require(ClusterPages::validateTreeRig(rig), "rigged voxel tree bones must validate");
    }

  std::vector<ClusterLod::Vertex>   verts;
  std::vector<ClusterLod::Triangle> tris;
  std::vector<ClusterLod::Skin>     skin;
  for(uint32_t s = 0; s < uint32_t(mesh.sub_meshes.size()); ++s) {
    const auto& sub  = mesh.sub_meshes[s];
    const uint32_t vBase = uint32_t(verts.size());
    for(const auto& w : sub.wedges) {
      const auto& p = mesh.positions[w.index];
      ClusterLod::Vertex v {};
      v.position = {p.x, p.y, p.z};
      v.normal   = {w.normal.x, w.normal.y, w.normal.z};
      v.uv       = {w.texture.x, w.texture.y};
      // Encode radial crown openness in vertex alpha for foliage, 1.0 for bark.
      const float rDist = std::sqrt(p.x * p.x + p.z * p.z);
      const uint8_t openA = (s == 1u)
                              ? uint8_t(std::clamp(int(std::lround((0.40f + 0.60f * std::clamp(rDist / 140.f, 0.f, 1.f)) * 255.f)), 0, 255))
                              : 255u;
      v.color = 0x00FFFFFFu | (uint32_t(openA) << 24u);
      verts.push_back(v);
      if(rigged) {
        const float h = std::clamp(p.y / 460.f, 0.f, 1.f);
        if(h < 0.35f)
          skin.push_back({0u, 1u, uint8_t(std::lround((h / 0.35f) * 255.f))});
        else if(h < 0.70f)
          skin.push_back({1u, 2u, uint8_t(std::lround(((h - 0.35f) / 0.35f) * 255.f))});
        else
          skin.push_back({2u, 3u, uint8_t(std::lround(((h - 0.70f) / 0.30f) * 255.f))});
        }
      }
    for(const auto& tri : sub.triangles)
      tris.push_back({{vBase + tri.wedges[0], vBase + tri.wedges[1], vBase + tri.wedges[2]}, s, s == 1u});
    }

  std::vector<uint8_t> locks(verts.size(), 0u);
  ClusterLod::BuildStats bStats;
  const auto triGraph = ClusterLod::buildFoliage(verts, tris, locks, bStats, false, skin);

  ClusterVoxels::TextureSample barkTex;
  barkTex.width  = 2u;
  barkTex.height = 2u;
  barkTex.rgba8  = {138, 86, 48, 255, 138, 86, 48, 255, 138, 86, 48, 255, 138, 86, 48, 255};
  ClusterVoxels::TextureSample needleTex;
  needleTex.width  = 2u;
  needleTex.height = 2u;
  needleTex.rgba8  = {needleR, needleG, needleB, 255, needleR, needleG, needleB, 255,
                      needleR, needleG, needleB, 255, needleR, needleG, needleB, 255};
  const std::array<uint8_t, 2> isFoliage = {0u, 1u};
  const std::array<ClusterVoxels::TextureSample, 2> textures = {barkTex, needleTex};

  ClusterVoxels::BuildOptions vOpts {};
  vOpts.baseVoxelSizeCm     = baseVoxelSizeCm;
  vOpts.levelCount          = 4u;
  vOpts.transitionErrorMult = transitionErrorMult;
  vOpts.baseRoughness       = 0.76f;
  vOpts.materialIsFoliage   = isFoliage;
  vOpts.materialTextures    = textures;
  vOpts.rigBones            = rig;

  auto voxRes = ClusterVoxels::buildFoliageVoxels(triGraph, vOpts);
  if(skinned) {
    for(auto& cluster : voxRes.voxelClusters)
      for(auto& brick : cluster.bricks) {
        require(brick.boneId<rig.size(), "missing primary voxel bone");
        brick.secondBone = uint16_t((brick.boneId+1u)%rig.size());
        brick.weight = 190;
        }
    }
  require(!voxRes.voxelClusters.empty(), "buildFoliageVoxels must produce voxel clusters for " + glbPath.string());
  if(!rigged && baseVoxelSizeCm == 6.0f && needleG > needleR) {
    for(size_t li = 0; li < voxRes.levelMetrics.size(); ++li) {
      const auto& lm = voxRes.levelMetrics[li];
      std::cout << "  cooked V" << li << ": voxelCm=" << lm.voxelSizeCm
                << " clusters=" << lm.clusterCount << " bricks=" << lm.brickCount << "\n";
      }
    }

  ClusterPages::BuildOptions pOpts {};
  pOpts.voxelClusters = voxRes.voxelClusters;
  std::vector<float> windPad;
  if(rigged) {
    windPad.assign(voxRes.graph.vertices.size(), 0.f);
    float maxTravel = 0.f;
    for(size_t i = 0; i < voxRes.graph.vertices.size(); ++i) {
      windPad[i] = ClusterPages::computeTreeWindTravel(rig, voxRes.graph.vertices[i].position, voxRes.graph.skin[i]);
      maxTravel  = std::max(maxTravel, windPad[i]);
      }
    pOpts.vertexSkin         = voxRes.graph.skin;
    pOpts.vertexWindPadCm    = windPad;
    pOpts.rigBones           = rig;
    pOpts.rigHeightCm        = 460.f;
    pOpts.rigMaxWindTravelCm = maxTravel;
    }

  const auto built = ClusterPages::build(voxRes.graph, pOpts);
  require(built.hasVoxels() && ClusterPages::validate(built), "built voxel ClusterPages::Asset must validate");

  const uint32_t flags = MeshClusterLod::PagedFlagVoxels |
                         (rigged ? MeshClusterLod::PagedFlagOfflineWindBounds : 0u);
  MeshClusterLod::writePagedAsset(glbPath, bytes.size(), crc, built, flags);
  auto rd = MeshClusterLod::readPagedMetadata(glbPath, bytes.size(), crc);
  require(rd && rd->hasVoxels(),
          "written .clod v5 must roundtrip hasVoxels()");
  return built;
  }

// One visible contour, split into a fan of independently addressable needle groups.
// Their identical conservative boxes touch the same sun pages. More than 2 mips
// x 4 pages x 2 tiny meshlets makes an unexpanded tree distinguishable in VSM.
constexpr uint32_t ShootGroups = 17;

void writeShootFixture(const std::filesystem::path& glb, uint32_t version = ShootData::Version) {
  PrimData leaf {"OWN_VOX_GREEN", {-0.1f,-0.1f,0, 0.1f,-0.1f,0, 0,0.1f,0},
                 {0,0,1, 0,0,1, 0,0,1}, {0,0, 1,0, 0.5f,1}, {0,1,2}};
  auto bark = leaf;
  bark.matName = "OWN_VOX_BARK";
  for(size_t i=0; i<bark.pos.size(); i+=3)
    bark.pos[i] += 4.f; // outside the camera and the leaf's shadow pages
  writeMultiPrimGlb(glb, {bark,leaf});
  const auto tree = cookVoxelTreeClod(glb, 46,152,54, 6.f,1.f,true);
  using namespace ShootData;
  const bool thinned = version==ThinnedVersion;
  const bool field = version>=SparseVersion && !thinned;
  const bool parts = field && version>=PartsVersion;
  const bool surface = version>=SurfaceVersion;
  const bool detail = version>=DetailVersion;
  const bool masked = version>=MaskVersion;
  const uint32_t p = HeaderWords+tree.clusterCount, g = p+PlacementWords+(field || thinned ? 2u : 0u);
  const uint32_t fallback = g+ShootGroups*GroupWords;
  std::vector<uint32_t> w {Magic,version,0,tree.clusterCount,1,p,ShootGroups,g};
  w.resize(fallback+1);
  for(const auto& page : tree.pages) {
    const std::span<const uint8_t> data(tree.pageBlob.data()+page.blobOffset,page.byteSize);
    for(uint32_t i=0; i<page.clusterCount; ++i) {
      ClusterPages::DecodedCluster cl;
      require(ClusterPages::decodeCluster(data,i,cl), "cannot decode shoot fixture");
      if(cl.isVoxel || cl.meta.material!=1)
        continue;
      w[HeaderWords+cl.globalClusterIndex] = Leader|1u;
      w[fallback] = i;
      }
    }
  auto bits = [](float v) { return std::bit_cast<uint32_t>(v); };
  w[p] = w[p+5] = w[p+10] = bits(1.f); // identity on the root bone
  w[p+13] = 255;
  w[p+15] = ShootGroups;
  w[p+19] = 1;
  w[p+20] = w[p+21] = bits(10.f);
  w[p+22] = bits(16.f); // Loose placement box, with all group boxes on z=0.
  w[p+23] = fallback;
  w[p+27] = bits(15.f);
  if(thinned) {
    w[g-2] = 6u | (10u<<16);
    w[g-1] = 13u | (15u<<16);
    }
  for(uint32_t i=0; i<ShootGroups; ++i) {
    const auto at = g+i*GroupWords;
    w[at+3] = uint32_t(w.size());
    w[at+4] = w[at+5] = bits(10.f);
    w[at+7] = 3u | (1u<<8);
    if(parts)
      w[at+7] |= (i==0 ? 1u : Parts)<<16;
    auto vertex = [&](float x, float y) { w.insert(w.end(), {bits(x),bits(y),0,0,0,0xffffffffu}); };
    vertex(-10.f+20.f*float(i)/ShootGroups,-10.f);
    vertex(-10.f+20.f*float(i+1)/ShootGroups,-10.f);
    vertex(0.f,10.f);
    w.push_back(0x020100u);
    }
  if(field) {
    // One box contains two strips separated by a slit across the old triangle.
    // Rays must traverse the empty front brick before reaching either strip.
    const auto start = uint32_t(w.size());
    w[g-2] = start;
    w.resize(start+3);
    if(surface) {
      w.insert(w.end(),15,0xff36982eu);
      w.push_back(0xff1824efu); // Red identifies the residual twig.
      w.insert(w.end(),256,0xffffffffu);
      }
    for(uint32_t level=0; level<3; ++level) {
      w[start+level] = uint32_t(w.size())-start;
      const uint32_t n = 4u>>level;
      const uint32_t shape = n | (n<<10) | ((3u*n)<<20);
      w.insert(w.end(), {bits(-10.f),bits(-10.f),bits(-30.f),bits(5.f*float(1u<<level)),
                         shape|(detail && level==0 ? 0xc0000000u : 0x80000000u),1,0xff36982eu,0,shape});
      if(level==0) {
        w.insert(w.end(),{0,3,0});
        w.insert(w.end(),16,0xff0101ffu);
        if(parts) {
          // All intermediate states own just the first group. The residual
          // must have lost the left strip, never drawing it behind the fan.
          // Leave row 1 neutral. The second half starts at a different
          // rank because the first also contains a profile on the left.
          constexpr uint64_t mask = 0x8808880888088809ull;
          const uint32_t profiles = 3+16+Parts-1+(surface ? WoodWords : 0);
          const uint32_t extra = masked ? MaskWords+std::popcount(mask) : detail ? DetailWords : 0;
          w.insert(w.end(),Parts-1,profiles+extra);
          if(surface)
            w.insert(w.end(),WoodWords,0);
          if(masked)
            w.insert(w.end(),{uint32_t(mask),uint32_t(mask>>32),profiles+MaskWords});
          if(detail) {
            for(uint32_t i=0; i<64; ++i) {
              const bool changed = ((mask>>i)&1u)!=0;
              if(changed || !masked)
                w.push_back(!changed ? 0x44444444u : (i&8u) ? 0x44004400u : 0x00440044u);
              }
            }
          w.insert(w.end(),16,0xff010101u);
          if(surface)
            w.insert(w.end(),WoodWords,0xffffffffu);
          }
        } else {
        if(level==1)
          w.insert(w.end(),{0,2});
        else
          w.push_back(1);
        w.insert(w.end(),16,0xffffffffu);
        if(surface)
          w.insert(w.end(),WoodWords,0);
        }
      }
    }
  ShootData::write(std::filesystem::path(glb).replace_extension(".clod"),w,tree.clusterCount,uint32_t(tree.rigBones.size()));
  }

struct Fixture {
  std::filesystem::path root;
  std::filesystem::path content;

  Fixture() {
    root    = std::filesystem::temp_directory_path() / ("gothic-vis-voxel-gpu-" + std::to_string(currentPid()));
    std::filesystem::remove_all(root);
    content = root / "content";
    std::filesystem::create_directories(root / "game");

    writeDxt5Dds(content / "materials/vox-bark.dds",    8, 8, 138,  86,  48, 255);
    writeDxt5Dds(content / "materials/vox-green.dds",   8, 8,  46, 152,  54, 255);
    writeDxt5Dds(content / "materials/vox-red.dds",     8, 8, 210,  56,  44, 255);
    writeDxt5Dds(content / "materials/vox-wall.dds",    8, 8, 175, 118,  66, 255);
    writeDxt5Dds(content / "materials/vox-ground.dds",  8, 8, 215, 210, 198, 255);
    writeDxt5Dds(content / "materials/vox-orm.dds",     8, 8, 255, 194,   0, 255);
    writeDxt1Dds(content / "materials/vox-skin.dds",    8, 8, 210, 145,  88);

    const auto greenGlb  = content / "meshes/prop/vox-tree.glb";
    const auto statGlb   = content / "meshes/prop/vox-static.glb";
    const auto redGlb    = content / "meshes/prop/vox-red.glb";
    const auto bigGlb    = content / "meshes/prop/vox-big.glb";
    const auto rigGlb    = content / "meshes/prop/vox-rig.glb";
    const auto wallGlb   = content / "meshes/prop/vox-wall.glb";
    const auto groundGlb = content / "meshes/prop/vox-ground.glb";

    writeSpruceGlb(greenGlb, "OWN_VOX_BARK", "OWN_VOX_GREEN");
    writeSpruceGlb(statGlb,  "OWN_VOX_BARK", "OWN_VOX_STATIC_GREEN");
    writeSpruceGlb(redGlb,   "OWN_VOX_BARK", "OWN_VOX_RED");
    writeSpruceGlb(bigGlb,   "OWN_VOX_BARK", "OWN_VOX_GREEN");
    writeSpruceGlb(rigGlb,   "OWN_VOX_BARK", "OWN_VOX_GREEN");
    writeWallGlb(wallGlb,     "OWN_VOX_WALL");
    writeGroundGlb(groundGlb, "OWN_VOX_GROUND");

    (void)cookVoxelTreeClod(greenGlb,  46, 152, 54,  6.0f, 1.0f, false);
    (void)cookVoxelTreeClod(statGlb,   46, 152, 54,  6.0f, 1.0f, false);
    (void)cookVoxelTreeClod(redGlb,   210,  56, 44,  6.0f, 1.0f, false);
    // Large voxel bricks (4*14 = 56 cm) with early transition error (3.5 cm) so at z=11 m bricks
    // project > 64 px^2 and exercise the cooperative 64-lane sBigBricks[] rasterizer path.
    (void)cookVoxelTreeClod(bigGlb,    46, 152, 54, 14.0f, 0.25f, false);
    (void)cookVoxelTreeClod(rigGlb,    46, 152, 54,  6.0f, 1.0f, true, true);
    writeShootFixture(content / "meshes/prop/vox-shoot.glb");
    writeShootFixture(content / "meshes/prop/vox-field.glb",ShootData::SparseVersion);
    writeShootFixture(content / "meshes/prop/vox-parts.glb",ShootData::PartsVersion);
    writeShootFixture(content / "meshes/prop/vox-surface.glb",ShootData::SurfaceVersion);
    writeShootFixture(content / "meshes/prop/vox-detail.glb",ShootData::DetailVersion);
    writeShootFixture(content / "meshes/prop/vox-masked.glb",ShootData::MaskVersion);
    writeShootFixture(content / "meshes/prop/vox-thinned.glb",ShootData::ThinnedVersion);

    textFile(content / "materials/materials.json",
             R"({"OWN_VOX_BARK.TGA":{"albedo":"vox-bark.dds","orm":"vox-orm.dds"},)"
             R"("OWN_VOX_WALL.TGA":{"albedo":"vox-wall.dds","orm":"vox-orm.dds"},)"
             R"("OWN_SKIN_SOLID.TGA":{"albedo":"vox-skin.dds","orm":"vox-orm.dds"},)"
             R"("OWN_VOX_GROUND.TGA":{"albedo":"vox-ground.dds","orm":"vox-orm.dds"},)"
             R"("OWN_VOX_STATIC_GREEN.TGA":{"albedo":"vox-green.dds","orm":"vox-orm.dds","two_sided":"flip"},)"
             R"("OWN_VOX_GREEN.TGA":{"albedo":"vox-green.dds","orm":"vox-orm.dds","two_sided":"flip",)"
             R"("foliage":{"anchor":"tree","wind":1.0,"flutter":1.0,"translucency":0.35}},)"
             R"("OWN_VOX_RED.TGA":{"albedo":"vox-red.dds","orm":"vox-orm.dds","two_sided":"flip",)"
             R"("foliage":{"anchor":"tree","wind":1.0,"flutter":1.0,"translucency":0.35}}})");

    textFile(content / "meshes/meshes.json",
             R"({"OWN_VOX_TREE":{"glb":"prop/vox-tree.glb"},)"
             R"("OWN_VOX_STATIC":{"glb":"prop/vox-static.glb"},)"
             R"("OWN_VOX_RED":{"glb":"prop/vox-red.glb"},)"
             R"("OWN_VOX_BIG":{"glb":"prop/vox-big.glb"},)"
             R"("OWN_VOX_RIG":{"glb":"prop/vox-rig.glb"},)"
             R"("OWN_VOX_SHOOT":{"glb":"prop/vox-shoot.glb"},)"
             R"("OWN_VOX_FIELD":{"glb":"prop/vox-field.glb"},)"
             R"("OWN_VOX_PARTS":{"glb":"prop/vox-parts.glb"},)"
             R"("OWN_VOX_SURFACE":{"glb":"prop/vox-surface.glb"},)"
             R"("OWN_VOX_DETAIL":{"glb":"prop/vox-detail.glb"},)"
             R"("OWN_VOX_MASKED":{"glb":"prop/vox-masked.glb"},)"
             R"("OWN_VOX_THINNED":{"glb":"prop/vox-thinned.glb"},)"
             R"("OWN_VOX_WALL":{"glb":"prop/vox-wall.glb"},)"
             R"("OWN_VOX_GROUND":{"glb":"prop/vox-ground.glb"}})");
    }

  ~Fixture() {
    std::error_code ec;
    std::filesystem::remove_all(root, ec);
    }

  void mount() const {
    const auto utf8 = content.string();
    setEnvVar("JIVAT_CONTENT", utf8.c_str());
    }
  };

struct RegionStats {
  int    greenPx  = 0;
  int    redPx    = 0;
  int    warmPx   = 0;
  int    barkPx   = 0;
  double greenR   = 0.0;
  double greenG   = 0.0;
  double greenB   = 0.0;
  };

RegionStats analyzeRegion(const Tempest::Pixmap& p, uint32_t x0, uint32_t y0, uint32_t x1, uint32_t y1) {
  RegionStats s {};
  const auto* d = reinterpret_cast<const uint8_t*>(p.data());
  const uint32_t w = p.w();
  const uint32_t h = p.h();
  x1 = std::min(x1, w);
  y1 = std::min(y1, h);
  for(uint32_t y = y0; y < y1; ++y) {
    for(uint32_t x = x0; x < x1; ++x) {
      const size_t o = (size_t(y) * w + x) * 4u;
      const int r = d[o + 0];
      const int g = d[o + 1];
      const int b = d[o + 2];
      // Tree needles: green strictly dominates both red and blue.
      if(g - r > 18 && g - b > 14) {
        ++s.greenPx;
        s.greenR += double(r);
        s.greenG += double(g);
        s.greenB += double(b);
        }
      // Red foliage variant: red strictly dominates both green and blue.
      if(r - g > 28 && r - b > 28)
        ++s.redPx;
      // Warm brown wall: red > green > blue and distinctly warmer than sky.
      if(r - b > 20 && r >= g && g >= b && (g - r) <= 5)
        ++s.warmPx;
      // Shaded brown bark (also handles RT-GI canopy occlusion on Vulkan RTX where ambient is cooler/darker).
      if(r >= b + 4 && r >= g && g >= b && (r + g + b) > 12)
        ++s.barkPx;
      }
    }
  if(s.greenPx > 0) {
    s.greenR /= double(s.greenPx);
    s.greenG /= double(s.greenPx);
    s.greenB /= double(s.greenPx);
    }
  return s;
  }

struct DrawOutput {
  Tempest::Pixmap pix;
  uint32_t        visClusters   = 0u;
  uint32_t        voxelGroupsX  = 0u;
  uint32_t        voxelCount    = 0u;
  uint32_t        vsmVoxelPairs = 0u;
  uint32_t        skinTotal     = 0u;
  uint32_t        skinHw        = 0u;
  uint32_t        skinSw        = 0u;
  uint32_t        vsmVoxelDropped = 0u;
  uint32_t        nearSunTriangles = 0u;
  uint32_t        dualGroups = 0u;
  std::vector<std::array<uint32_t,4>> shootPayload;
  };

// Deliberately cross the scatter workgroup boundary, leave empty bins
// and retain the immutable payload IDs (camera) or complete page pairs (sun).
void checkFieldOrder(Tempest::Device& device, bool sun) {
  constexpr uint32_t count = 259u;
  const uint32_t stride = sun ? 4u : 1u;
  const uint32_t offset = sun ? 0u : 7u*count;
  std::vector<uint32_t> control(320u+(1u+stride)*count);
  std::vector<uint32_t> counts(56u);
  std::vector<uint32_t> queue(sun ? 4u*(count+1u) : 8u*count,0xfeedfaceu);
  auto expected = queue;
  counts[sun ? 8 : 55] = count;
  counts[52] = 128u;
  counts[53] = 1u;
  for(uint32_t i=0; i<count; ++i) {
    const uint32_t key = i==0u ? 0u : (i<129u ? 1u : 255u);
    const uint32_t src = 320u + (1u+stride)*(count-1u-i);
    control[src] = (control[32u+key]++ << 8u) | key;
    for(uint32_t k=0; k<stride; ++k)
      expected[offset+stride*i+k] = control[src+1u+k] = 4u*i+k;
    }
  control[8] = count-1u;
  auto work = device.ssbo(control);
  auto args = device.ssbo(counts);
  auto list = device.ssbo(queue);
  Tempest::CommandBuffer cmd;
  {
    auto enc = cmd.startEncoding(device);
    enc.setBinding(0,work);
    enc.setBinding(1,args);
    enc.setBinding(2,list);
    enc.setPipeline(Shaders::inst().shootOrder);
    enc.setPushData(std::array<uint32_t,2>{uint32_t(sun),0u});
    enc.dispatch(1u);
    enc.setPushData(std::array<uint32_t,2>{uint32_t(sun),1u});
    enc.dispatchIndirect(work,13u*sizeof(uint32_t));
  }
  device.submit(cmd).wait();
  device.readBytes(list,queue.data(),queue.size()*sizeof(uint32_t));
  device.readBytes(args,counts.data(),counts.size()*sizeof(uint32_t));
  require(queue==expected,"field order must preserve every ID, page and neighbouring record");
  require(counts[53]==(sun ? 1u : 3u),"camera must schedule consecutive rows without changing sun dispatch");
  }

void runGpuContract(const Fixture& fx, const std::string& mode) {
  fx.mount();
  setEnvVar("JIVAT_VISBUFFER", "1");
#if !defined(__APPLE__)
  // On Vulkan the default admission budget equals the 524288-entry voxel
  // queue. Admit the full stress scene so test 5 reaches the queue limit.
  if(mode=="default")
    setEnvVar("JIVAT_VSM_PAIRS", "1048576");
#endif
  if(mode == "voxels-off")
    setEnvVar("JIVAT_NANITE_VOXELS", "0");
  else
    setEnvVar("JIVAT_NANITE_VOXELS", "1");

  if(mode == "sw-off")
    setEnvVar("JIVAT_VISBUFFER_SW_PX", "0");

#if defined(__APPLE__)
  Tempest::MetalApi api;
#else
  Tempest::VulkanApi api;
#endif
  Tempest::Device device(api);
  Resources resources(device, Resources::Audio::Off);
  platform::Services services(fx.root / "game");

  const bool expectVoxels = (mode != "voxels-off");
  require(VisBuffer::naniteVoxelsEnabled() == expectVoxels,
          "VisBuffer::naniteVoxelsEnabled() must reflect JIVAT_NANITE_VOXELS");

  {
    const auto* proto = Resources::loadMesh("own_vox_tree.3ds");
    require(proto != nullptr && proto->attach.size() == 1u, "own_vox_tree.3ds must load");
    if(expectVoxels) {
      require(proto->attach[0].pagedAsset != nullptr && proto->attach[0].pagedAsset->hasVoxels &&
              proto->attach[0].pagedAsset->clusterCount > 0u,
              "own_vox_tree.3ds must load as paged Nanite Voxel asset with hasVoxels=true");
      require(proto->attach[0].rtIbo().byteSize() > 0u,
              "own_vox_tree.3ds must build greedy-meshed RT Proxy-BLAS index buffer from root voxels");
      } else {
      require(proto->attach[0].pagedAsset == nullptr,
              "own_vox_tree.3ds must disable paged voxel asset when JIVAT_NANITE_VOXELS=0");
      }
  }

  Renderer renderer;
  if(mode=="default" && !Shaders::inst().shootOrder.isEmpty()) {
    checkFieldOrder(device,false);
    checkFieldOrder(device,true);
    }
  bool vsmCurrentlyOn = Shaders::options().doVirtualShadow;

  auto makeRendererRun = [&](auto&& populateScene, Tempest::Vec3 camPos, float pitchDeg,
                             uint32_t w, uint32_t h, int frames, uint64_t tickStep,
                             bool enableVsm = false, bool checkCenter = true, bool readShoots = false,
                             bool compareProfile = false) -> DrawOutput {
    WorldView view(std::pair{Tempest::Vec3{-5000, -500, -5000}, Tempest::Vec3{5000, 1500, 5000}}, "VOXEL.ZEN");
    auto items = populateScene(view);
    (void)items;

    Camera camera;
    camera.setViewport(w, h);
    camera.setPosition(camPos);
    camera.setAngles({pitchDeg, -90.f});
    if(checkCenter) {
      auto ndc = Tempest::Vec3{0.f, 260.f, 0.f};
      camera.viewProj().project(ndc);
      require(std::abs(ndc.x) < 0.05f && std::abs(ndc.y) < 0.05f && ndc.z > 0.f && ndc.z < 1.f,
              "camera must point directly at spruce tree center");
      }

    services.game.view = &view;
    services.game.cam  = &camera;

    if(enableVsm != vsmCurrentlyOn && Shaders::isVsmSupported()) {
      services.game.toggleVsm();
      vsmCurrentlyOn = enableVsm;
      }
    renderer.onWorldChanged();
    renderer.resetTemporal();
    auto frame = device.attachment(Tempest::TextureFormat::RGBA8, w, h);

    uint32_t step = 0u;
    for(int i = 0; i < frames; ++i) {
      const auto fId = uint8_t((step++) % Resources::MaxFramesInFlight);
      Resources::resetRecycled(fId);
      Resources::updateTextures(nullptr);
      services.game.ticks += tickStep;
      // The two profile fixtures load different pages asynchronously. Compare
      // one settled sample without accumulating different streaming histories.
      if(compareProfile && i+1==frames)
        renderer.resetTemporal();
      Tempest::CommandBuffer cmd;
      {
        auto enc = cmd.startEncoding(device);
        renderer.draw(frame, enc, fId, view, camera);
      }
      device.submit(cmd).wait();
      // Give the async page-streaming thread a few milliseconds to finish uploading leaf pages.
      if(i + 1 < frames)
        std::this_thread::sleep_for(std::chrono::milliseconds(8));
      }

    DrawOutput out;
    out.pix = device.readPixels(frame);
    if(out.pix.format() != Tempest::TextureFormat::RGBA8)
      out.pix = Tempest::Pixmap(out.pix, Tempest::TextureFormat::RGBA8);

    const auto& pool = ClusterPagePool::inst();
    if(pool.visQueueReady() && !pool.visDrawIndirectSsbo().isEmpty()) {
      std::array<uint32_t, 56> ind {};
      device.readBytes(pool.visDrawIndirectSsbo(), ind.data(), ind.size() * sizeof(uint32_t));
      out.visClusters  = ind[12];
      out.voxelGroupsX = ind[52];
      out.voxelCount   = ind[55];
      if(readShoots && ind[12]>0u) {
        require(ind[12]<=pool.visPayloadCapacity(), "shoot payload overflow");
        out.shootPayload.resize(ind[12]);
        device.readBytes(pool.visPayloadSsbo(),out.shootPayload.data(),ind[12]*sizeof(out.shootPayload.front()));
        }
      const auto st = pool.stats();
      std::cout << "  [frame-end w=" << w << " z=" << camPos.z
                << "] hwTri=" << ind[1] << " hwMesh=" << ind[4] << " swTri=" << ind[11]
                << " vox=" << ind[55] << " resident=" << st.residentPages << "\n";
      }
    if(enableVsm && pool.hasVsmVoxelQueue()) {
      std::array<uint32_t, ClusterPagePool::VsmVoxelWords> vInd {};
      device.readBytes(pool.vsmVoxelIndSsbo(), vInd.data(), vInd.size() * sizeof(uint32_t));
      out.vsmVoxelPairs = vInd[8];
      out.vsmVoxelDropped = vInd[9];
      out.nearSunTriangles = vInd[17]+vInd[18];
      out.dualGroups = vInd[27];
      if(MeshLevels::vsmFrameStatsEnabled())
        require(std::accumulate(vInd.begin()+10, vInd.begin()+17, 0u)==out.vsmVoxelPairs,
                "voxel shadow mip counters disagree with the queue");
      }
    const auto& vb = renderer.visBufferState();
    if(vb.rasterizedSkinnedThisFrame() && vb.skinnedDrawIndSsbo().byteSize() >= 16u * sizeof(uint32_t)) {
      std::array<uint32_t, 16> sInd {};
      device.readBytes(vb.skinnedDrawIndSsbo(), sInd.data(), sInd.size() * sizeof(uint32_t));
      out.skinTotal = sInd[3];
      out.skinHw    = sInd[11];
      out.skinSw    = sInd[15];
      }
    return out;
    };

  if(mode == "voxels-off") {
    const auto fallback = makeRendererRun(
      [](WorldView& v) {
        std::vector<MeshObjects::Mesh> items;
        items.push_back(v.addStaticView("OWN_VOX_TREE.3DS"));
        items.back().setObjMatrix(Tempest::Matrix4x4::mkIdentity());
        return items;
      },
      {0.f, 260.f, 2400.f}, 0.f, 256u, 256u, 4, 16u);
    const auto st = analyzeRegion(fallback.pix, 64, 32, 192, 192);
    std::cout << "GPU voxels-off fallback: greenPx=" << st.greenPx << " voxelCount=" << fallback.voxelCount << "\n";
    require(fallback.voxelCount == 0u, "voxels-off must dispatch 0 voxel clusters");
    require(st.greenPx > 120, "voxels-off fallback must still render green spruce crown");
    return;
    }

  // Test 1: Close triangles (z=3.8 m at 512x512 -> 1 px ~ 1.5 cm << 6 cm voxel threshold)
  //      -> Mid Nanite Voxels (z=24 m, small bricks) -> Far Voxels (z=48 m)
  // 20 frames lets multi-hop page streaming (root -> V2 -> V1 -> V0 -> L0 triangles) finish uploading.
  const auto closeOut = makeRendererRun(
    [](WorldView& v) {
      std::vector<MeshObjects::Mesh> items;
      items.push_back(v.addStaticView("OWN_VOX_TREE.3DS"));
      items.back().setObjMatrix(Tempest::Matrix4x4::mkIdentity());
      return items;
    },
    {0.f, 260.f, 380.f}, 0.f, 512u, 512u, 22, 16u);

  const auto midOut = makeRendererRun(
    [](WorldView& v) {
      std::vector<MeshObjects::Mesh> items;
      items.push_back(v.addStaticView("OWN_VOX_TREE.3DS"));
      items.back().setObjMatrix(Tempest::Matrix4x4::mkIdentity());
      return items;
    },
    {0.f, 260.f, 2400.f}, 0.f, 256u, 256u, 4, 16u);

  const auto farOut = makeRendererRun(
    [](WorldView& v) {
      std::vector<MeshObjects::Mesh> items;
      items.push_back(v.addStaticView("OWN_VOX_TREE.3DS"));
      items.back().setObjMatrix(Tempest::Matrix4x4::mkIdentity());
      return items;
    },
    {0.f, 260.f, 4800.f}, 0.f, 256u, 256u, 4, 16u);

  const auto stClose = analyzeRegion(closeOut.pix, 64, 32, 448, 400);
  const auto stMid   = analyzeRegion(midOut.pix,   80, 56, 176, 176);
  const auto stMidBark = analyzeRegion(midOut.pix, 110, 148, 146, 210);
  const auto stFar   = analyzeRegion(farOut.pix,   96, 88, 160, 168);

  std::cout << "GPU Test 1 (Close/Mid/Far, mode=" << mode << "):\n"
            << "  close z=3.8m:  voxelCount=" << closeOut.voxelCount
            << " greenPx=" << stClose.greenPx
            << " meanRGB=(" << int(stClose.greenR) << "," << int(stClose.greenG) << "," << int(stClose.greenB) << ")\n"
            << "  mid   z=24m:   voxelCount=" << midOut.voxelCount << " groupsX=" << midOut.voxelGroupsX
            << " greenPx=" << stMid.greenPx << " barkPx=" << stMidBark.barkPx
            << " meanRGB=(" << int(stMid.greenR) << "," << int(stMid.greenG) << "," << int(stMid.greenB) << ")\n"
            << "  far   z=48m:   voxelCount=" << farOut.voxelCount
            << " greenPx=" << stFar.greenPx << "\n";

  require(closeOut.voxelCount == 0u, "close camera (3.8 m) must render foliage via L0 triangles, not voxels");
  require(stClose.greenPx > 5000, "close L0 triangle crown must render dense green foliage");
  require(midOut.voxelCount > 0u && midOut.voxelGroupsX > 0u,
          "mid camera (24 m) must route foliage to VisBuffer-Voxel compute rasterizer");
  require(stMid.greenPx > 120, "mid Nanite Voxels crown must render dense green foliage");
  require(stMidBark.barkPx >= 4, "mid tree must keep brown bark trunk intact via triangle path");
  require(farOut.voxelCount > 0u && stFar.greenPx > 25,
          "far camera (48 m) must render coarser Nanite Voxels crown");

  // Color continuity check: voxel crown green channel must stay consistent with L0 triangle crown
  // (catches sRGB double-gamma or wrong byte-order decoding bugs).
  const double lumaClose = 0.2126 * stClose.greenR + 0.7152 * stClose.greenG + 0.0722 * stClose.greenB;
  const double lumaMid   = 0.2126 * stMid.greenR   + 0.7152 * stMid.greenG   + 0.0722 * stMid.greenB;
  const double lumaRatio = lumaMid / std::max(lumaClose, 1.0);
  std::cout << "  color continuity: lumaClose=" << lumaClose << " lumaMid=" << lumaMid
            << " ratio=" << lumaRatio << "\n";
  require(lumaRatio > 0.55 && lumaRatio < 1.65,
          "Nanite Voxels crown luminance must stay close to L0 triangle crown (no gamma bug)");

  if(mode == "sw-off")
    return;

  // Test 2: Cooperative 64-lane big-brick path (area > 64 px^2 per brick).
  const auto bigOut = makeRendererRun(
    [](WorldView& v) {
      std::vector<MeshObjects::Mesh> items;
      items.push_back(v.addStaticView("OWN_VOX_BIG.3DS"));
      items.back().setObjMatrix(Tempest::Matrix4x4::mkIdentity());
      return items;
    },
    {0.f, 260.f, 1100.f}, 0.f, 256u, 256u, 4, 16u);
  const auto stBig = analyzeRegion(bigOut.pix, 48, 32, 208, 200);
  std::cout << "GPU Test 2 (Big Bricks > 64 px^2 cooperative path): voxelCount=" << bigOut.voxelCount
            << " greenPx=" << stBig.greenPx << "\n";
  require(bigOut.voxelCount > 0u && stBig.greenPx > 1200,
          "cooperative 64-lane big-brick path must rasterize dense green voxel crown");

  // Test 3: Strict depth ordering (Voxel vs Voxel front/back + HW Triangle Wall vs Voxel).
  auto mkTranslate = [](float tx, float ty, float tz) {
    auto m = Tempest::Matrix4x4::mkIdentity();
    m.translate(tx, ty, tz);
    return m;
    };

  const auto redFront = makeRendererRun(
    [&](WorldView& v) {
      std::vector<MeshObjects::Mesh> items;
      items.push_back(v.addStaticView("OWN_VOX_RED.3DS"));
      items.back().setObjMatrix(mkTranslate(0.f, 0.f, 450.f));
      items.push_back(v.addStaticView("OWN_VOX_TREE.3DS"));
      items.back().setObjMatrix(mkTranslate(0.f, 0.f, -450.f));
      return items;
    },
    {0.f, 260.f, 3200.f}, 0.f, 256u, 256u, 4, 16u);

  const auto greenFront = makeRendererRun(
    [&](WorldView& v) {
      std::vector<MeshObjects::Mesh> items;
      items.push_back(v.addStaticView("OWN_VOX_RED.3DS"));
      items.back().setObjMatrix(mkTranslate(0.f, 0.f, -450.f));
      items.push_back(v.addStaticView("OWN_VOX_TREE.3DS"));
      items.back().setObjMatrix(mkTranslate(0.f, 0.f, 450.f));
      return items;
    },
    {0.f, 260.f, 3200.f}, 0.f, 256u, 256u, 4, 16u);

  const auto stRedFront   = analyzeRegion(redFront.pix,   100, 80, 156, 156);
  const auto stGreenFront = analyzeRegion(greenFront.pix, 100, 80, 156, 156);
  std::cout << "GPU Test 3a (Voxel-vs-Voxel depth): redFront(red=" << stRedFront.redPx
            << ", green=" << stRedFront.greenPx << ") greenFront(green=" << stGreenFront.greenPx
            << ", red=" << stGreenFront.redPx << ")\n";
  require(redFront.voxelCount > 0u && stRedFront.redPx > 80 && stRedFront.redPx > stRedFront.greenPx * 2,
          "closer red voxel tree must strictly occlude farther green voxel tree");
  require(greenFront.voxelCount > 0u && stGreenFront.greenPx > 80 && stGreenFront.greenPx > stGreenFront.redPx * 2,
          "closer green voxel tree must strictly occlude farther red voxel tree");

  // HW opaque wall at z=+400 covering x < 0 (left half of screen) vs green voxel tree at z=0.
  const auto wallClip = makeRendererRun(
    [&](WorldView& v) {
      std::vector<MeshObjects::Mesh> items;
      items.push_back(v.addStaticView("OWN_VOX_TREE.3DS"));
      items.back().setObjMatrix(Tempest::Matrix4x4::mkIdentity());
      items.push_back(v.addStaticView("OWN_VOX_WALL.3DS"));
      items.back().setObjMatrix(mkTranslate(0.f, 0.f, 400.f));
      return items;
    },
    {0.f, 260.f, 2400.f}, 0.f, 256u, 256u, 4, 16u);

  const auto stLeft  = analyzeRegion(wallClip.pix, 84,  68, 124, 164);
  const auto stRight = analyzeRegion(wallClip.pix, 132, 68, 172, 164);
  std::cout << "GPU Test 3b (HW-Triangle vs Voxel early-Z): left(wall=" << stLeft.barkPx
            << ", green=" << stLeft.greenPx << ") right(green=" << stRight.greenPx
            << ", wall=" << stRight.barkPx << ")\n";
  require(wallClip.voxelCount > 0u, "wall-clip scene must still dispatch voxel tree");
  require(stLeft.barkPx > 400 && stLeft.greenPx == 0,
          "opaque HW triangle wall in front must reject all voxel pixels behind it");
  require(stRight.greenPx > 60,
          "unoccluded right half of voxel tree must remain visible beside HW wall");

  // Test 4: Rigged wind voxel tree (TreePose + voxelComposeWorldMat + motion vectors).
  const auto rigOut = makeRendererRun(
    [](WorldView& v) {
      std::vector<MeshObjects::Mesh> items;
      items.push_back(v.addStaticView("OWN_VOX_RIG.3DS"));
      items.back().setObjMatrix(Tempest::Matrix4x4::mkIdentity());
      return items;
    },
    {0.f, 260.f, 2400.f}, 0.f, 256u, 256u, 8, 120u);
  const auto stRig = analyzeRegion(rigOut.pix, 80, 56, 176, 176);
  std::cout << "GPU Test 4 (Rigged Wind Voxels): voxelCount=" << rigOut.voxelCount
            << " greenPx=" << stRig.greenPx << "\n";
  require(rigOut.voxelCount > 0u && stRig.greenPx > 120,
          "rigged wind Nanite Voxels tree must compose TreePose and render green crown");

  // Test 5 (Stage V3): VSM-Voxel Sun Shadows + VsmCache (uncached, static cached, & rigged dynamic wind).
  if(Shaders::isVsmSupported()) {
    services.game.time = 10 * 3600 * 1000; // 10:00 AM angled sun
    const Tempest::Vec3 vsmCam {0.f, 750.f, 2200.f};
    const float vsmPitch = 20.f;

    const auto gndOnly = makeRendererRun(
      [](WorldView& v) {
        std::vector<MeshObjects::Mesh> items;
        items.push_back(v.addStaticView("OWN_VOX_GROUND.3DS"));
        items.back().setObjMatrix(Tempest::Matrix4x4::mkIdentity());
        return items;
      },
      vsmCam, vsmPitch, 256u, 256u, 8, 120u, true, false);

    // 5a: Uncached VSM (single casterMask==0 pass) proves static voxel tree emits vsmVoxelPairs > 0 and casts shadow.
    VsmCache::setEnabled(false);
    const auto vsmUncached = makeRendererRun(
      [](WorldView& v) {
        std::vector<MeshObjects::Mesh> items;
        items.push_back(v.addStaticView("OWN_VOX_GROUND.3DS"));
        items.back().setObjMatrix(Tempest::Matrix4x4::mkIdentity());
        items.push_back(v.addStaticView("OWN_VOX_TREE.3DS"));
        items.back().setObjMatrix(Tempest::Matrix4x4::mkIdentity());
        return items;
      },
      vsmCam, vsmPitch, 256u, 256u, 8, 120u, true, false);
    VsmCache::setEnabled(std::nullopt);

    require(vsmUncached.vsmVoxelDropped==0u, "single tree must not overflow the voxel shadow queue");
    if(mode=="default") {
      const uint32_t cap = ClusterPagePool::inst().vsmVoxelCapacity();
      require(vsmUncached.vsmVoxelPairs>0u, "missing voxel shadow pairs");
      // Overlap identical trees to exceed the queue without changing the visible page set.
      VsmCache::setEnabled(false);
      const auto overflow = makeRendererRun(
        [&](WorldView& v) {
          std::vector<MeshObjects::Mesh> items;
          items.push_back(v.addStaticView("OWN_VOX_GROUND.3DS"));
          items.back().setObjMatrix(Tempest::Matrix4x4::mkIdentity());
          const auto count = cap / vsmUncached.vsmVoxelPairs + 2u;
          for(uint32_t i=0; i<count; ++i) {
            items.push_back(v.addStaticView("OWN_VOX_TREE.3DS"));
            items.back().setObjMatrix(Tempest::Matrix4x4::mkIdentity());
            }
          return items;
        }, vsmCam, vsmPitch, 256u, 256u, 8, 120u, true, false);
      VsmCache::setEnabled(std::nullopt);
      std::cout << "  overflow: pairs=" << overflow.vsmVoxelPairs << " dropped=" << overflow.vsmVoxelDropped << "\n";
      require(overflow.vsmVoxelPairs==cap && overflow.vsmVoxelDropped>0u, "missing voxel shadow overflow");
      }

    // 5b: VsmCache=1 non-wind static voxel tree: cached in staticPageData (0 dynamic voxel pairs on steady frame) + shadow intact!
    const auto vsmStatic = makeRendererRun(
      [](WorldView& v) {
        std::vector<MeshObjects::Mesh> items;
        items.push_back(v.addStaticView("OWN_VOX_GROUND.3DS"));
        items.back().setObjMatrix(Tempest::Matrix4x4::mkIdentity());
        items.push_back(v.addStaticView("OWN_VOX_STATIC.3DS"));
        items.back().setObjMatrix(Tempest::Matrix4x4::mkIdentity());
        return items;
      },
      vsmCam, vsmPitch, 256u, 256u, 8, 120u, true, false);

    // 5c: VsmCache=1 rigged wind voxel tree: DynamicOverlay emits dynamic voxel pairs + vsm_page_prepare marks tiles!
    const auto vsmRig = makeRendererRun(
      [](WorldView& v) {
        std::vector<MeshObjects::Mesh> items;
        items.push_back(v.addStaticView("OWN_VOX_GROUND.3DS"));
        items.back().setObjMatrix(Tempest::Matrix4x4::mkIdentity());
        items.push_back(v.addStaticView("OWN_VOX_RIG.3DS"));
        items.back().setObjMatrix(Tempest::Matrix4x4::mkIdentity());
        return items;
      },
      vsmCam, vsmPitch, 256u, 256u, 8, 120u, true, false);

    require(vsmStatic.vsmVoxelDropped==0u && vsmRig.vsmVoxelDropped==0u, "voxel drops must reset between passes");
    auto measureCastShadow = [](const Tempest::Pixmap& base, const Tempest::Pixmap& withTree) {
      const auto* b = reinterpret_cast<const uint8_t*>(base.data());
      const auto* t = reinterpret_cast<const uint8_t*>(withTree.data());
      const uint32_t w = base.w();
      const uint32_t h = base.h();
      int shadowPx = 0;
      double sumLit = 0.0, sumShad = 0.0;
      for(uint32_t y = 80; y < h - 8; ++y) {
        for(uint32_t x = 16; x < w - 16; ++x) {
          const size_t o = (size_t(y) * w + x) * 4u;
          // Exclude pixels that are green foliage or warm brown trunk themselves; count only neutral ground!
          const int tr = t[o + 0], tg = t[o + 1], tb = t[o + 2];
          if(tg - tr > 12 || tr - tb > 22)
            continue;
          const double lb = 0.2126 * b[o + 0] + 0.7152 * b[o + 1] + 0.0722 * b[o + 2];
          const double lt = 0.2126 * tr       + 0.7152 * tg       + 0.0722 * tb;
          if(lb > 70.0 && (lb - lt) > 10.0) {
            ++shadowPx;
            sumLit  += lb;
            sumShad += lt;
            }
          }
        }
      const double ratio = (shadowPx > 0 && sumLit > 1.0) ? (sumShad / sumLit) : 1.0;
      return std::pair{shadowPx, ratio};
      };

    const auto [uncShadPx,    uncRatio]    = measureCastShadow(gndOnly.pix, vsmUncached.pix);
    const auto [staticShadPx, staticRatio] = measureCastShadow(gndOnly.pix, vsmStatic.pix);
    const auto [rigShadPx,    rigRatio]    = measureCastShadow(gndOnly.pix, vsmRig.pix);
    std::cout << "GPU Test 5 (VSM-Voxel Sun Shadows + VsmCache): "
              << "uncached(vsmPairs=" << vsmUncached.vsmVoxelPairs << ", shadowPx=" << uncShadPx
              << ", ratio=" << uncRatio << ") "
              << "cachedStatic(dynPairs=" << vsmStatic.vsmVoxelPairs << ", shadowPx=" << staticShadPx
              << ", ratio=" << staticRatio << ") "
              << "rigged(vsmPairs=" << vsmRig.vsmVoxelPairs << ", shadowPx=" << rigShadPx
              << ", ratio=" << rigRatio << ")\n";
    require(vsmUncached.vsmVoxelPairs > 0u,
            "VSM-Voxel uncached tree must emit voxel pairs into vsmVoxelClusters[]");
    require(uncShadPx >= 60 && uncRatio < 0.90,
            "VSM-Voxel uncached tree must cast a real sun shadow onto the ground plane");
    // 1x1 sun pages cache in staticPageData (only rare merged >1x1 super-pages remain uncached),
    // so non-wind static trees drop >= 95% of dynamic voxel pairs vs uncached and stay >= 4x below rigged wind trees.
    require(vsmStatic.vsmVoxelPairs * 4u < vsmRig.vsmVoxelPairs && vsmStatic.vsmVoxelPairs * 10u < vsmUncached.vsmVoxelPairs,
            "VsmCache static voxel tree must cache 1x1 pages in staticPageData with near-zero dynamic voxel pairs");
    require(staticShadPx >= 60 && staticRatio < 0.90,
            "VsmCache static voxel tree must preserve its cast sun shadow from staticPageData");
    require(vsmRig.vsmVoxelPairs > 0u && vsmRig.vsmVoxelPairs < vsmUncached.vsmVoxelPairs,
            "VSM-Voxel rigged wind tree must cache coarse mips in staticPageData and emit only near dynamic voxel pairs");
    require(rigShadPx >= 60 && rigRatio < 0.90,
            "VSM-Voxel rigged wind tree must cast a real sun shadow through VsmCache dynamic overlay");
    }

  auto imageMae = [](const Tempest::Pixmap& a, const Tempest::Pixmap& b, int& maxDiff) {
    const auto* pa = reinterpret_cast<const uint8_t*>(a.data());
    const auto* pb = reinterpret_cast<const uint8_t*>(b.data());
    const size_t n = size_t(a.w()) * size_t(a.h()) * 3u;
    double sum = 0.0;
    maxDiff = 0;
    for(size_t i = 0; i < size_t(a.w()) * size_t(a.h()); ++i) {
      for(size_t c = 0; c < 3u; ++c) {
        const int d = std::abs(int(pa[i * 4u + c]) - int(pb[i * 4u + c]));
        sum += double(d);
        maxDiff = std::max(maxDiff, d);
        }
      }
    return n > 0u ? (sum / double(n)) : 0.0;
    };

  // Test 6 (Stage A1): ClusterTreePose prev-frame ping-pong parity + Movable VisBuffer parity.
  {

    // 6a: ClusterTreePose prev-frame reuse (treePoseOpt=1 vs 0) across consecutive wind ticks.
    const uint64_t savedTicks = services.game.ticks;
    ClusterPagePool::setTreePoseOptOverride(false);
    services.game.ticks = 50000u;
    const auto poseOff = makeRendererRun(
      [](WorldView& v) {
        std::vector<MeshObjects::Mesh> items;
        items.push_back(v.addStaticView("OWN_VOX_RIG.3DS"));
        items.back().setObjMatrix(Tempest::Matrix4x4::mkIdentity());
        return items;
      },
      {0.f, 260.f, 2400.f}, 0.f, 256u, 256u, 6, 120u, false, true);

    ClusterPagePool::setTreePoseOptOverride(true);
    services.game.ticks = 50000u;
    const auto poseOn = makeRendererRun(
      [](WorldView& v) {
        std::vector<MeshObjects::Mesh> items;
        items.push_back(v.addStaticView("OWN_VOX_RIG.3DS"));
        items.back().setObjMatrix(Tempest::Matrix4x4::mkIdentity());
        return items;
      },
      {0.f, 260.f, 2400.f}, 0.f, 256u, 256u, 6, 120u, false, true);
    ClusterPagePool::setTreePoseOptOverride(std::nullopt);
    services.game.ticks = savedTicks;

    int poseMaxDiff = 0;
    const double poseMae = imageMae(poseOn.pix, poseOff.pix, poseMaxDiff);
    std::cout << "GPU Test 6a (ClusterTreePose prev-frame reuse): voxelCount=" << poseOn.voxelCount
              << " mae=" << poseMae << " (max=" << poseMaxDiff << ")\n";
    require(poseOn.voxelCount > 0u && poseOn.voxelCount == poseOff.voxelCount,
            "treePoseOpt=1 must dispatch identical voxel cluster count to treePoseOpt=0");
    require(poseMae <= 0.15 && poseMaxDiff <= 2,
            "ClusterTreePose prev-frame ping-pong reuse must match legacy 2-pass solve");

    // 6b: DrawCommands::Movable (.clod staticDraw=false) routing into VisBuffer + visual parity.
    // Close range (z=3.8m) selects L0 triangles so both VisBuffer (movableVisBuffer=1) and legacy GBuffer (=0)
    // render identical triangle geometry (voxels only exist in VisBuffer). Warm up page residency first so both
    // runs start with identical resident L0 pages and identical tick/cloud state.
    const auto* movProto = Resources::loadMesh("OWN_VOX_STATIC.3DS");
    require(movProto != nullptr && !movProto->attach.empty() && movProto->attach[0].pagedAsset != nullptr,
            "OWN_VOX_STATIC.3DS must load as a paged .clod asset for Movable VisBuffer contract");
    VisBuffer::setMovableVisBufferOverride(true);
    services.game.ticks = 60000u;
    (void)makeRendererRun(
      [movProto](WorldView& v) {
        std::vector<MeshObjects::Mesh> items;
        items.push_back(v.addStaticView(movProto, false));
        items.back().setObjMatrix(Tempest::Matrix4x4::mkIdentity());
        return items;
      },
      {0.f, 260.f, 380.f}, 0.f, 256u, 256u, 22, 16u, false, true);

    services.game.ticks = 60000u;
    const auto movOn = makeRendererRun(
      [movProto](WorldView& v) {
        std::vector<MeshObjects::Mesh> items;
        items.push_back(v.addStaticView(movProto, false));
        items.back().setObjMatrix(Tempest::Matrix4x4::mkIdentity());
        return items;
      },
      {0.f, 260.f, 380.f}, 0.f, 256u, 256u, 4, 16u, false, true);

    VisBuffer::setMovableVisBufferOverride(false);
    services.game.ticks = 60000u;
    const auto movOff = makeRendererRun(
      [movProto](WorldView& v) {
        std::vector<MeshObjects::Mesh> items;
        items.push_back(v.addStaticView(movProto, false));
        items.back().setObjMatrix(Tempest::Matrix4x4::mkIdentity());
        return items;
      },
      {0.f, 260.f, 380.f}, 0.f, 256u, 256u, 4, 16u, false, true);
    VisBuffer::setMovableVisBufferOverride(std::nullopt);
    services.game.ticks = savedTicks;

    int movMaxDiff = 0;
    const double movMae = imageMae(movOn.pix, movOff.pix, movMaxDiff);
    const auto stMovOn  = analyzeRegion(movOn.pix,  32, 16, 224, 200);
    const auto stMovOff = analyzeRegion(movOff.pix, 32, 16, 224, 200);
    std::cout << "GPU Test 6b (Movable VisBuffer): visClusters(on/off)=" << movOn.visClusters
              << "/" << movOff.visClusters << " vox(on/off)=" << movOn.voxelCount
              << "/" << movOff.voxelCount << " greenPx(on/off)=" << stMovOn.greenPx
              << "/" << stMovOff.greenPx << " mae=" << movMae << " (max=" << movMaxDiff << ")\n";
    require(movOn.visClusters > 0u && movOff.visClusters == 0u,
            "Movable .clod instance must route through VisBuffer when movableVisBuffer=1 and legacy GBuffer when 0");
    require(stMovOn.greenPx > 500 && stMovOff.greenPx > 500,
            "Movable VisBuffer and legacy DrawCommands::Movable must both render full L0 foliage");
    require(movMae <= 0.5, "Movable VisBuffer must match legacy DrawCommands::Movable within 0.5/255 MAE");
    }

  // Test 7 (Block A · Stage A2): GPU-Skinned Animated VisBuffer (HW + SW + depth competition vs Static/Voxel).
  {
    auto buildSkinnedProto = []() -> std::unique_ptr<ProtoMesh> {
      asset::ModelHierarchy hier {};
      asset::Mat4 idMat {};
      idMat[0] = {1.f, 0.f, 0.f, 0.f};
      idMat[1] = {0.f, 1.f, 0.f, 0.f};
      idMat[2] = {0.f, 0.f, 1.f, 0.f};
      idMat[3] = {0.f, 0.f, 0.f, 1.f};

      asset::ModelHierarchyNode n0 {};
      n0.parent_index = -1;
      n0.name         = "BIP01";
      n0.transform    = idMat;
      n0.transform[3] = {0.f, 160.f, 0.f, 1.f};

      asset::ModelHierarchyNode n1 {};
      n1.parent_index = 0;
      n1.name         = "BIP01 SPINE";
      n1.transform    = idMat;
      n1.transform[3] = {0.f, 100.f, 0.f, 1.f};

      hier.nodes = {n0, n1};
      hier.bbox  = {{-120.f, 120.f, -120.f}, {120.f, 400.f, 120.f}};
      hier.collision_bbox = hier.bbox;

      asset::SoftSkinMesh skin {};
      auto& m = skin.mesh;
      asset::Material mat {};
      mat.name       = "OWN_SKIN_SOLID";
      mat.texture    = "OWN_SKIN_SOLID.TGA";
      mat.color      = {255, 255, 255, 255};
      mat.alpha_func = asset::AlphaFunction::NONE;
      mat.group      = asset::MaterialGroup::STONE;
      m.materials.push_back(mat);

      asset::SubMesh sub {};
      sub.mat = mat;

      constexpr int Segs  = 8;
      constexpr int Rings = 5; // y = 160, 210, 260, 310, 360
      constexpr float R   = 58.f;
      for(int r = 0; r < Rings; ++r) {
        const float y  = 160.f + float(r) * 50.f;
        const float w1 = std::clamp(float(r - 1) / 2.f, 0.f, 1.f);
        const float w0 = 1.f - w1;
        for(int s = 0; s < Segs; ++s) {
          const float ang = float(s) * (2.f * 3.14159265f / float(Segs));
          const float cx  = std::cos(ang);
          const float sz  = std::sin(ang);
          const asset::Vec3 modelPos {cx * R, y, sz * R};
          const asset::Vec3 nrm      {cx, 0.f, sz};
          const uint16_t vIdx = uint16_t(m.positions.size());
          m.positions.push_back(modelPos);

          std::vector<asset::SkinWeight> wts;
          if(w0 > 0.f)
            wts.push_back({w0, {modelPos.x, modelPos.y - 160.f, modelPos.z}, uint8_t(0)});
          if(w1 > 0.f)
            wts.push_back({w1, {modelPos.x, modelPos.y - 260.f, modelPos.z}, uint8_t(1)});
          skin.weights.push_back(std::move(wts));

          asset::MeshWedge wedge {};
          wedge.normal  = nrm;
          wedge.texture = {float(s) / float(Segs), float(r) / float(Rings - 1)};
          wedge.index   = vIdx;
          sub.wedges.push_back(wedge);
          }
        }
      for(int r = 0; r + 1 < Rings; ++r) {
        for(int s = 0; s < Segs; ++s) {
          const int sn = (s + 1) % Segs;
          const uint16_t i00 = uint16_t(r * Segs + s);
          const uint16_t i01 = uint16_t(r * Segs + sn);
          const uint16_t i10 = uint16_t((r + 1) * Segs + s);
          const uint16_t i11 = uint16_t((r + 1) * Segs + sn);
          sub.triangles.push_back({{i00, i10, i01}});
          sub.triangles.push_back({{i01, i10, i11}});
          }
        }
      m.sub_meshes.push_back(std::move(sub));
      m.bbox = hier.bbox;

      asset::ModelMesh lib {};
      lib.meshes.push_back(std::move(skin));
      auto sk = std::make_unique<Skeleton>(hier, nullptr, "OWN_SKIN_TEST.MDH");
      return std::make_unique<ProtoMesh>(lib, std::move(sk), "OWN_SKIN_TEST.MDM");
      };

    auto mkSkinnedBones = [](float tx, float ty, float tz, float bendDeg) {
      std::array<Tempest::Matrix4x4, 2> bones {};
      bones[0] = Tempest::Matrix4x4::mkIdentity();
      bones[0].translate(tx, ty + 160.f, tz);
      bones[1] = Tempest::Matrix4x4::mkIdentity();
      bones[1].translate(tx, ty + 260.f, tz);
      bones[1].rotateOZ(bendDeg);
      return bones;
      };

    auto skinProto = buildSkinnedProto();
    require(skinProto != nullptr && !skinProto->skined.empty(),
            "synthetic 2-bone AnimMesh ProtoMesh must build");

    const uint64_t savedTicks7 = services.game.ticks;
    auto runSkinned = [&](bool skinVisOn, float swPx, Tempest::Vec3 camPos, float npcZ, bool withTree) {
      VisBuffer::setSkinVisBufferOverride(skinVisOn);
      VisBuffer::setSwThresholdOverride(swPx);
      services.game.ticks = 70000u;
      const auto bones = mkSkinnedBones(0.f, 0.f, npcZ, 22.f);
      const auto objM  = mkTranslate(0.f, 0.f, npcZ);
      auto out = makeRendererRun(
        [&](WorldView& v) {
          std::vector<MeshObjects::Mesh> items;
          items.push_back(v.addView(skinProto.get()));
          items.back().setSkeleton(skinProto->skeleton.get());
          items.back().setPose(objM, bones.data());
          if(withTree) {
            items.push_back(v.addStaticView("OWN_VOX_TREE.3DS"));
            items.back().setObjMatrix(Tempest::Matrix4x4::mkIdentity());
            }
          return items;
        },
        camPos, 0.f, 256u, 256u, 4, 16u, false, true);
      VisBuffer::setSkinVisBufferOverride(std::nullopt);
      VisBuffer::setSwThresholdOverride(std::nullopt);
      services.game.ticks = savedTicks7;
      return out;
      };

    // 7a: Near HW Skinned VisBuffer (swPx=0) vs Legacy DrawCommands::Animated.
    const auto skinHwOn  = runSkinned(true,  0.f, {0.f, 260.f, 480.f}, 0.f, false);
    const auto skinHwOff = runSkinned(false, 0.f, {0.f, 260.f, 480.f}, 0.f, false);
    int hwMaxDiff = 0;
    const double hwMae  = imageMae(skinHwOn.pix, skinHwOff.pix, hwMaxDiff);
    const auto stHwOn   = analyzeRegion(skinHwOn.pix,  48, 32, 208, 224);
    const auto stHwOff  = analyzeRegion(skinHwOff.pix, 48, 32, 208, 224);
    std::cout << "GPU Test 7a (Skinned VisBuffer HW): skinTotal/Hw/Sw=" << skinHwOn.skinTotal << "/"
              << skinHwOn.skinHw << "/" << skinHwOn.skinSw << " warmPx(on/off)=" << stHwOn.warmPx
              << "/" << stHwOff.warmPx << " mae=" << hwMae << " (max=" << hwMaxDiff << ")\n";
    require(skinHwOn.skinTotal > 0u && skinHwOn.skinHw > 0u && skinHwOn.skinSw == 0u,
            "Test 7a must route skinned AnimMesh through HW VisBuffer (swPx=0)");
    require(skinHwOff.skinTotal == 0u, "skinVisBuffer=0 must bypass Skinned VisBuffer completely");
    require(stHwOn.warmPx > 2500 && stHwOff.warmPx > 2500,
            "Skinned VisBuffer HW and legacy Animated must both render dense warm skinned mesh");
    require(hwMae <= 0.5, "Skinned VisBuffer HW must match legacy Animated within 0.5/255 MAE");

    // 7b: Distant SW Compute Skinned VisBuffer (swPx=64, meshlet <= 64 px) vs Legacy DrawCommands::Animated.
    const auto skinSwOn  = runSkinned(true,  64.f, {0.f, 260.f, 2200.f}, 0.f, false);
    const auto skinSwOff = runSkinned(false, 64.f, {0.f, 260.f, 2200.f}, 0.f, false);
    int swMaxDiff = 0;
    const double swMae  = imageMae(skinSwOn.pix, skinSwOff.pix, swMaxDiff);
    const auto stSwOn   = analyzeRegion(skinSwOn.pix,  80, 64, 176, 192);
    const auto stSwOff  = analyzeRegion(skinSwOff.pix, 80, 64, 176, 192);
    std::cout << "GPU Test 7b (Skinned VisBuffer SW): skinTotal/Hw/Sw=" << skinSwOn.skinTotal << "/"
              << skinSwOn.skinHw << "/" << skinSwOn.skinSw << " warmPx(on/off)=" << stSwOn.warmPx
              << "/" << stSwOff.warmPx << " mae=" << swMae << " (max=" << swMaxDiff << ")\n";
    require(skinSwOn.skinTotal > 0u && skinSwOn.skinSw > 0u && skinSwOn.skinHw == 0u,
            "Test 7b must route distant skinned AnimMesh through SW compute VisBuffer");
    require(stSwOn.warmPx > 120 && stSwOff.warmPx > 120,
            "Skinned VisBuffer SW and legacy Animated must both render distant skinned mesh");
    require(swMae <= 0.5, "Skinned VisBuffer SW must match legacy Animated within 0.5/255 MAE");

    // 7c: Depth competition between Skinned VisBuffer (both HW and SW) and Static/Voxel VisBuffer.
    const auto npcFrontHw = runSkinned(true, 0.f,  {0.f, 260.f, 2400.f}, +450.f, true);
    const auto npcBackHw  = runSkinned(true, 0.f,  {0.f, 260.f, 2400.f}, -450.f, true);
    const auto stFrontHw  = analyzeRegion(npcFrontHw.pix, 112, 96, 144, 152);
    const auto stBackHw   = analyzeRegion(npcBackHw.pix,  112, 96, 144, 152);
    std::cout << "GPU Test 7c-HW (Skinned HW vs Voxel depth): front(warm=" << stFrontHw.warmPx
              << ", green=" << stFrontHw.greenPx << ") back(warm=" << stBackHw.warmPx
              << ", green=" << stBackHw.greenPx << ")\n";
    require(npcFrontHw.skinHw > 0u && npcFrontHw.voxelCount > 0u,
            "Test 7c-HW must run Skinned HW alongside Nanite Voxels in the same VisBuffer");
    require(stFrontHw.warmPx > 120 && stBackHw.greenPx > stFrontHw.greenPx + 80,
            "Closer Skinned HW NPC must occlude Voxel tree, and Voxel tree must occlude farther Skinned HW NPC");

    const auto npcFrontSw = runSkinned(true, 64.f, {0.f, 260.f, 2400.f}, +450.f, true);
    const auto npcBackSw  = runSkinned(true, 64.f, {0.f, 260.f, 2400.f}, -450.f, true);
    const auto stFrontSw  = analyzeRegion(npcFrontSw.pix, 112, 96, 144, 152);
    const auto stBackSw   = analyzeRegion(npcBackSw.pix,  112, 96, 144, 152);
    std::cout << "GPU Test 7c-SW (Skinned SW vs Voxel depth): front(warm=" << stFrontSw.warmPx
              << ", green=" << stFrontSw.greenPx << ") back(warm=" << stBackSw.warmPx
              << ", green=" << stBackSw.greenPx << ")\n";
    require(npcFrontSw.skinSw > 0u && npcFrontSw.voxelCount > 0u,
            "Test 7c-SW must run Skinned SW alongside Nanite Voxels in the same VisBuffer");
    require(stFrontSw.warmPx > 120 && stBackSw.greenPx > stFrontSw.greenPx + 80,
            "Closer Skinned SW NPC must occlude Voxel tree, and Voxel tree must occlude farther Skinned SW NPC");
    }

  if(mode=="default") {
    const auto* proto = Resources::loadMesh("own_vox_shoot.3ds");
    require(proto && proto->attach.size()==1 && proto->attach[0].pagedAsset, "shoot tree must load as paged geometry");
    const auto slot = proto->attach[0].pagedAsset->shootSlot;
    bool enabled = true;
    if(const auto* value = std::getenv("JIVAT_TREE_SHOOTS"))
      VsmCache::parseSwitch(value,enabled);
    enabled = enabled && ClusterPagePool::bvhEnabled();
    require((slot!=0)==enabled, "shoot slot must follow the shoot and BVH switches");
    const bool shadow = Shaders::isVsmSupported() && MeshLevels::vsmFrameStatsEnabled();
    if(shadow)
      VsmCache::setEnabled(true);
    auto shoot = [&](float z, bool compareProfile = false) {
      return makeRendererRun([&](WorldView& v) {
        std::vector<MeshObjects::Mesh> items;
        items.push_back(v.addStaticView(proto,true));
        items.back().setObjMatrix(Tempest::Matrix4x4::mkIdentity());
        return items;
        }, {0.f,0.f,z}, 0.f, 512u,512u, 20,16u, shadow,false,true,compareProfile);
      };
    // The radius still exceeds 20 cm with the default 341p internal TAAU view.
    const auto nearShot = shoot(20.f);
    const auto emptyEdge = shoot(37.f);
    const auto farShot = shoot(120.f);
    if(shadow)
      VsmCache::setEnabled(std::nullopt);
    std::cout << "GPU Test 6 (shoots): camera=" << nearShot.shootPayload.size() << "/" << farShot.shootPayload.size()
              << " dual=" << nearShot.dualGroups << "/" << farShot.dualGroups << "/" << emptyEdge.dualGroups
              << " sun=" << nearShot.nearSunTriangles << "/" << farShot.nearSunTriangles
              << (shadow ? "\n" : " (sun counters require VSM and JIVAT_VSM_STATS=frames)\n");
    auto contour = [](const DrawOutput& out) {
      return out.shootPayload.size()==1 && (out.shootPayload[0][1]&0xc0000000u)==0x80000000u &&
             out.voxelCount==0;
      };
    require(farShot.dualGroups==0 && emptyEdge.dualGroups==0,
            "contours must not enter the two-page shoot draw");
    require(contour(farShot), "far shoot must restore the paged contour");
    require(contour(emptyEdge), "empty space inside the shoot box must retain the contour");
    if(!enabled) {
      require(contour(nearShot), "disabled shoots must keep the paged contour up close");
      return;
      }
    require(nearShot.shootPayload.size()==ShootGroups && nearShot.voxelCount==0,
            "near shoot must replace the whole contour");
    const auto shootId = 0xc0000000u | ((slot-1u)<<25);
    uint32_t groups = 0;
    for(const auto& entry : nearShot.shootPayload) {
      const auto group = entry[1]&4095u;
      require((entry[1]&~4095u)==shootId && group<ShootGroups && (entry[3]>>8)!=0,
              "expected rigged shoot group from placement zero");
      groups |= 1u<<group;
      }
    require(groups==(1u<<ShootGroups)-1u, "missing or duplicated shoot group");
    require(analyzeRegion(nearShot.pix,128,128,384,384).greenPx>1000, "shoot groups must render green foliage");
    if(shadow) {
      if(!Shaders::inst().shootSunDual.isEmpty())
        require(nearShot.dualGroups>=ShootGroups && nearShot.dualGroups*2<=nearShot.nearSunTriangles,
                "the two sun levels must share a group decode and keep both page hits");
      require(nearShot.nearSunTriangles>0 && nearShot.nearSunTriangles%ShootGroups==0,
              "each near dynamic sun page must receive every shoot group without the contour");
      require(emptyEdge.nearSunTriangles>0 && emptyEdge.nearSunTriangles<ShootGroups,
              "dynamic sun pages must keep the contour outside the group boxes");
      require(farShot.nearSunTriangles>0 && farShot.nearSunTriangles<ShootGroups,
              "distant dynamic sun pages must retain the contour");
      }
    proto = Resources::loadMesh("own_vox_thinned.3ds");
    require(proto && proto->attach.size()==1 && proto->attach[0].pagedAsset, "thinned shoot must load");
    const auto full = shoot(20.f);
    const auto thin = shoot(55.f);
    require(full.shootPayload.size()==6 && full.voxelCount==0, "expected only the first needle range");
    uint32_t thinGroups = 0;
    for(const auto& e : thin.shootPayload) {
      require((e[1]&0xc0000000u)==0xc0000000u && (e[1]&4095u)<ShootGroups, "invalid needle range ID");
      thinGroups |= 1u<<(e[1]&4095u);
      }
    require((thinGroups==(15u<<6) || thinGroups==(7u<<10) || thinGroups==(3u<<13) || thinGroups==(3u<<15)) &&
            size_t(std::popcount(thinGroups))==thin.shootPayload.size() && thin.voxelCount==0,
            "select one complete thinned range without a density field");
    if(shadow)
      require(full.nearSunTriangles!=0 && full.nearSunTriangles%2==0 &&
              thin.nearSunTriangles!=0 && thin.nearSunTriangles%2==0,
              "both fine sun levels must emit whole two-group ranges");
    proto = Resources::loadMesh("own_vox_field.3ds");
    require(proto && proto->attach.size()==1 && proto->attach[0].pagedAsset, "density tree must load");
    const auto strips = shoot(37.f);
    require(strips.shootPayload.size()==1 && strips.voxelCount==1, "field must replace its entire contour");
    require(analyzeRegion(strips.pix,0,128,240,384).greenPx>500 &&
            analyzeRegion(strips.pix,272,128,512,384).greenPx>500 &&
            analyzeRegion(strips.pix,248,248,264,264).greenPx==0, "field must preserve the central gap");
    if(shadow)
      require(strips.vsmVoxelPairs>0 && strips.nearSunTriangles==0, "sun must use the field without its contour");
    proto = Resources::loadMesh("own_vox_parts.3ds");
    require(proto && proto->attach.size()==1 && proto->attach[0].pagedAsset, "partitioned shoot must load");
    const auto mixed = shoot(37.f);
    require(mixed.shootPayload.size()==2 && mixed.voxelCount==1 &&
            (mixed.shootPayload[0][1]&4095u)==0u && (mixed.shootPayload[1][1]&4095u)>=4u,
            "transition needs one triangle group and one complementary field");
    const auto left = analyzeRegion(mixed.pix,0,128,240,384).greenPx;
    const auto right = analyzeRegion(mixed.pix,272,128,512,384).greenPx;
    const auto strip = analyzeRegion(strips.pix,0,128,240,384).greenPx;
    std::cout << "GPU shoot transition: left=" << left << " right=" << right << " full strip=" << strip << "\n";
    require(std::min(left,right)<strip/2 && std::max(left,right)>strip*9/10,
            "residual field must remove the switched strip only");
    if(shadow)
      require(mixed.vsmVoxelPairs>0 && mixed.nearSunTriangles>0, "both complementary parts must cast shadows");
    const auto complete = shoot(20.f);
    require(complete.shootPayload.size()==ShootGroups && complete.voxelCount==0, "full detail must drop the field");

    proto = Resources::loadMesh("own_vox_surface.3ds");
    require(proto && proto->attach.size()==1 && proto->attach[0].pagedAsset, "surface field must load");
    const auto surface = shoot(37.f);
    const auto painted = analyzeRegion(surface.pix,0,128,512,384);
    require(surface.shootPayload.size()==2 && surface.voxelCount==1 &&
            painted.redPx>strip/2 && painted.greenPx>500, "shade the residual twig and keep the green triangle");
    proto = Resources::loadMesh("own_vox_detail.3ds");
    require(proto && proto->attach.size()==1 && proto->attach[0].pagedAsset, "subcell field must load");
    // Compare depth and ownership before lighting, including both Metal passes.
    auto readVisibility = [&]() {
      const auto& v = renderer.visibility();
      const auto& z = v.depthSsbo();
      const auto& ids = v.idSsbo32();
      const size_t bytes = z.byteSize();
      const bool split = !VisBuffer::uses64BitAtomics();
      require(bytes>=256u*256u*4u && (!split || ids.byteSize()==bytes), "invalid visibility buffers");
      std::vector<uint32_t> result((split ? 2 : 1)*bytes/4);
      device.readBytes(z,result.data(),bytes);
      if(split)
        device.readBytes(ids,result.data()+bytes/4,bytes);
      return result;
      };
    const auto startTicks = services.game.ticks;
    const auto detail = shoot(37.f,true);
    const auto detailVisibility = readVisibility();
    const auto split = analyzeRegion(detail.pix,0,128,512,384);
    require(detail.shootPayload.size()==2 && detail.voxelCount==1 && split.greenPx>500 &&
            split.redPx>0 && split.redPx<painted.redPx, "subcell gaps must survive the residual lookup");
    proto = Resources::loadMesh("own_vox_masked.3ds");
    require(proto && proto->attach.size()==1 && proto->attach[0].pagedAsset, "masked field must load");
    services.game.ticks = startTicks;
    const auto masked = shoot(37.f,true);
    const auto maskedVisibility = readVisibility();
    const auto packed = analyzeRegion(masked.pix,0,128,512,384);
    std::cout << "GPU shoot profiles: v6=" << split.redPx << "/" << split.greenPx
              << " v7=" << packed.redPx << "/" << packed.greenPx << " voxels=" << detail.voxelCount
              << "/" << masked.voxelCount << " pairs=" << detail.vsmVoxelPairs << "/" << masked.vsmVoxelPairs << std::endl;
    require(detailVisibility==maskedVisibility, "profile masks changed visibility depth or ownership");
    require(masked.voxelCount==detail.voxelCount && packed.redPx==split.redPx && packed.greenPx==split.greenPx,
            "profile masks must preserve twig gaps and needle coverage");
    if(shadow)
      require(masked.vsmVoxelPairs>0 && masked.vsmVoxelPairs==detail.vsmVoxelPairs,
              "profile masks must preserve sun page coverage");
    }
  }

} // namespace

int main(int argc, char** argv) {
  try {
    std::string mode = "default";
    for(int i = 1; i < argc; ++i) {
      const std::string_view arg(argv[i]);
      if(arg == "--check-switch" && i + 1 < argc)
        mode = argv[++i];
      }
    Fixture fx;
    platform::Arguments arguments(fx.root / "game");
    runGpuContract(fx, mode);
    std::cout << "gothic-vis-voxel-gpu-test PASS (mode=" << mode << ", " << assertions << " assertions)\n";
    return 0;
    }
  catch(const std::exception& e) {
    std::cerr << "gothic-vis-voxel-gpu-test FAIL: " << e.what() << "\n";
    return 1;
    }
  }
