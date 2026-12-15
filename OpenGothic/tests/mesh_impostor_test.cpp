// Standalone GLB & Cluster-LOD (.clod) mesh impostor contract (Step D6, task 6:
// reports/engine/2026-12-06-mesh-impostors/README.md).
//
// Asset-free CPU contract (default) verifies:
//   1. Standalone GLB with top-level "impostor" loads without "levels" and switches via pickLevel() with hysteresis;
//   2. Rigid .clod mesh with top-level "impostor" loads both clusterLevels and impostor, keeps level-0 rtSlice;
//   3. Validation rejects "levels" + top-level "impostor" conflict, bad px, path escape, bad DDS size, window material;
//   4. Orthogonal switches: OPENGOTHIC_IMPOSTORS=0 keeps .clod; OPENGOTHIC_MESH_LEVELS=0 keeps top-level impostor;
//      OPENGOTHIC_CLUSTER_LOD=0 keeps top-level impostor as standalone GLB.
//
// Optional --gpu flag renders a .clod + top-level impostor static object through the real WorldView + Renderer
// (Apple Metal / Vulkan, no Gothic base) and verifies VisualObjects transitions between .clod and impostor card.

#include "platform_services.h"

#include "camera.h"
#include "gltfmesh.h"
#include "meshclusterlod.h"
#include "resources.h"
#include "worldchunkbinary.h"
#include "worldchunksruntime.h"
#include "graphics/clusterpagepool.h"
#include "graphics/displacement.h"
#include "graphics/drawbuckets.h"
#include "graphics/encodebatch.h"
#include "graphics/giambienthalfres.h"
#include "graphics/giopt.h"
#include "graphics/globalsopt.h"
#include "graphics/hair/hairasset.h"
#include "graphics/hair/hairformat.h"
#include "graphics/hair/hairrenderer.h"
#include "graphics/mesh/protomesh.h"
#include "graphics/mesh/submesh/packedmesh.h"
#include "graphics/mesh/submesh/staticmesh.h"
#include "graphics/meshlevels.h"
#include "graphics/motionblur.h"
#include "graphics/phase7opt.h"
#include "graphics/pfx/particlefx.h"
#include "graphics/pfx/pfxobjects.h"
#include "graphics/pfx/pfxslot.h"
#include "graphics/reflections.h"
#include "graphics/renderer.h"
#include "graphics/rtscene.h"
#include "graphics/sceneglobals.h"
#include "graphics/shaders.h"
#include "graphics/visbuffer.h"
#include "graphics/visualobjects.h"
#include "graphics/vsmcache.h"
#include "graphics/worldview.h"
#include "shader.h"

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
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <limits>
#include <stdexcept>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

#include <unistd.h>

namespace {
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
  for(int i=0; i<4; ++i)
    out.push_back(uint8_t(value >> (8*i)));
  }

void real(std::vector<uint8_t>& out, float value) {
  uint32_t bits = 0;
  std::memcpy(&bits, &value, sizeof(bits));
  word(out, bits);
  }

void writeDxt5Dds(const std::filesystem::path& path, uint32_t width, uint32_t height, uint32_t mipCount,
                  uint8_t r, uint8_t g, uint8_t b, uint8_t a) {
  std::filesystem::create_directories(path.parent_path());
  const uint16_t c = uint16_t(((r >> 3) << 11) | ((g >> 2) << 5) | (b >> 3));
  std::array<uint8_t,16> blk{};
  blk[0]  = a;
  blk[1]  = a;
  blk[8]  = uint8_t(c & 0xFFu);
  blk[9]  = uint8_t(c >> 8u);
  blk[10] = blk[8];
  blk[11] = blk[9];

  size_t payloadBytes = 0;
  uint32_t mw = width, mh = height;
  for(uint32_t m=0; m<mipCount; ++m) {
    payloadBytes += size_t((mw + 3u) / 4u) * size_t((mh + 3u) / 4u) * 16u;
    mw = std::max(1u, mw / 2u);
    mh = std::max(1u, mh / 2u);
    }

  std::vector<uint8_t> bytes(128 + payloadBytes, 0);
  auto putWord = [&](size_t at, uint32_t v) {
    for(size_t i=0; i<4; ++i)
      bytes[at*4 + i] = uint8_t(v >> (i*8));
    };
  putWord(0,  0x20534444u); // "DDS "
  putWord(1,  124u);
  putWord(2,  0xA1007u);    // CAPS | HEIGHT | WIDTH | PIXELFORMAT | MIPMAPCOUNT | LINEARSIZE
  putWord(3,  height);
  putWord(4,  width);
  putWord(5,  ((width + 3u) / 4u) * ((height + 3u) / 4u) * 16u);
  putWord(7,  mipCount);
  putWord(19, 32u);
  putWord(20, 4u);          // DDPF_FOURCC
  putWord(21, 0x35545844u); // "DXT5"
  putWord(27, 0x401008u);   // COMPLEX | TEXTURE | MIPMAP

  for(size_t off=128; off<bytes.size(); off+=16)
    std::memcpy(bytes.data() + off, blk.data(), 16);

  std::ofstream out(path, std::ios::binary);
  out.write(reinterpret_cast<const char*>(bytes.data()), std::streamsize(bytes.size()));
  require(bool(out), "unable to write DDS " + path.string());
  }

void writeDxt1Dds(const std::filesystem::path& path, uint32_t width, uint32_t height,
                  uint8_t r, uint8_t g, uint8_t b) {
  std::filesystem::create_directories(path.parent_path());
  const uint16_t c0 = uint16_t(((r >> 3) << 11) | ((g >> 2) << 5) | (b >> 3));
  const uint16_t c1 = c0 > 0 ? uint16_t(c0 - 1u) : uint16_t(1u); // c0 > c1 => 4-color opaque DXT1
  std::array<uint8_t, 8> blk {};
  blk[0] = uint8_t(c0 & 0xFFu); blk[1] = uint8_t(c0 >> 8u);
  blk[2] = uint8_t(c1 & 0xFFu); blk[3] = uint8_t(c1 >> 8u);
  const size_t payloadBytes = size_t((width + 3u) / 4u) * size_t((height + 3u) / 4u) * 8u;
  std::vector<uint8_t> bytes(128 + payloadBytes, 0);
  auto putWord = [&](size_t at, uint32_t v) {
    for(size_t i = 0; i < 4; ++i)
      bytes[at * 4 + i] = uint8_t(v >> (i * 8));
    };
  putWord(0,  0x20534444u);
  putWord(1,  124u);
  putWord(2,  0x81007u);
  putWord(3,  height);
  putWord(4,  width);
  putWord(5,  uint32_t(payloadBytes));
  putWord(7,  1u);
  putWord(19, 32u);
  putWord(20, 4u);
  putWord(21, 0x31545844u); // "DXT1"
  putWord(27, 0x1000u);
  for(size_t off = 128; off < bytes.size(); off += 8)
    std::memcpy(bytes.data() + off, blk.data(), 8);
  std::ofstream out(path, std::ios::binary);
  out.write(reinterpret_cast<const char*>(bytes.data()), std::streamsize(bytes.size()));
  require(bool(out), "unable to write DXT1 DDS " + path.string());
  }

// Patterned DXT5 ORM DDS with high-contrast cobblestone height in alpha (4x4 blocks: 255 ridges, 20 grout)
// and full mip chain so trilinear height sampling + mip selection are exercised on real GPU hardware.
void writePatternedHeightOrmDds(const std::filesystem::path& path, uint32_t size) {
  std::filesystem::create_directories(path.parent_path());
  uint32_t mipCount = 1u;
  for(uint32_t s = size; s > 1u; s >>= 1u)
    ++mipCount;

  auto makeBlock = [](uint8_t r, uint8_t g, uint8_t b, uint8_t a) {
    std::array<uint8_t, 16> blk {};
    blk[0] = a;
    blk[1] = a;
    const uint16_t c565 = uint16_t(((r >> 3) << 11) | ((g >> 2) << 5) | (b >> 3));
    blk[8] = uint8_t(c565 & 0xFFu);
    blk[9] = uint8_t(c565 >> 8u);
    blk[10] = blk[8];
    blk[11] = blk[9];
    return blk;
    };

  size_t payloadBytes = 0;
  uint32_t mw = size, mh = size;
  for(uint32_t m = 0; m < mipCount; ++m) {
    payloadBytes += size_t((mw + 3u) / 4u) * size_t((mh + 3u) / 4u) * 16u;
    mw = std::max(1u, mw / 2u);
    mh = std::max(1u, mh / 2u);
    }

  std::vector<uint8_t> bytes(128 + payloadBytes, 0);
  auto putWord = [&](size_t at, uint32_t v) {
    for(size_t i = 0; i < 4; ++i)
      bytes[at * 4 + i] = uint8_t(v >> (i * 8));
    };
  putWord(0,  0x20534444u);
  putWord(1,  124u);
  putWord(2,  0xA1007u);
  putWord(3,  size);
  putWord(4,  size);
  putWord(5,  ((size + 3u) / 4u) * ((size + 3u) / 4u) * 16u);
  putWord(7,  mipCount);
  putWord(19, 32u);
  putWord(20, 4u);
  putWord(21, 0x35545844u);
  putWord(27, 0x401008u);

  size_t off = 128;
  mw = size;
  mh = size;
  for(uint32_t m = 0; m < mipCount; ++m) {
    const uint32_t bxCount = (mw + 3u) / 4u;
    const uint32_t byCount = (mh + 3u) / 4u;
    for(uint32_t by = 0; by < byCount; ++by) {
      for(uint32_t bx = 0; bx < bxCount; ++bx) {
        const float u = (float(bx) + 0.5f) / float(bxCount);
        const float v = (float(by) + 0.5f) / float(byCount);
        const float wave = 0.5f + 0.5f * std::sin(u * 4.f * 3.14159265f) * std::sin(v * 4.f * 3.14159265f);
        const float hNorm = (m >= mipCount - 2u) ? 0.65f : std::clamp(0.15f + 0.85f * wave, 0.f, 1.f);
        const uint8_t hByte = uint8_t(std::lround(hNorm * 255.f));
        const auto blk = makeBlock(245, 195, 0, hByte);
        std::memcpy(bytes.data() + off, blk.data(), 16);
        off += 16;
        }
      }
    mw = std::max(1u, mw / 2u);
    mh = std::max(1u, mh / 2u);
    }

  std::ofstream out(path, std::ios::binary);
  out.write(reinterpret_cast<const char*>(bytes.data()), std::streamsize(bytes.size()));
  require(bool(out), "unable to write patterned DDS " + path.string());
  }

// Patterned DXT5 albedo+alpha DDS for Phase 5.3 AlphaTest / BK_HASHED_ALPHA parity:
//   - left half (bx < blocks/2):      opaque green (alpha=255)
//   - third quarter (bx < 3*blocks/4): transparent hole (alpha=0) revealing geometry behind
//   - right quarter:                  semi-transparent (alpha=90) for BK_HASHED_ALPHA dither
void writePatternedAlphaDds(const std::filesystem::path& path, uint32_t size) {
  std::filesystem::create_directories(path.parent_path());
  auto makeBlock = [](uint8_t r, uint8_t g, uint8_t b, uint8_t a) {
    std::array<uint8_t, 16> blk {};
    blk[0] = a;
    blk[1] = a;
    const uint16_t c565 = uint16_t(((r >> 3) << 11) | ((g >> 2) << 5) | (b >> 3));
    blk[8]  = uint8_t(c565 & 0xFFu);
    blk[9]  = uint8_t(c565 >> 8u);
    blk[10] = blk[8];
    blk[11] = blk[9];
    return blk;
    };
  const uint32_t bw = std::max(1u, (size + 3u) / 4u);
  const size_t payloadBytes = size_t(bw) * size_t(bw) * 16u;
  std::vector<uint8_t> bytes(128 + payloadBytes, 0);
  auto putWord = [&](size_t at, uint32_t v) {
    for(size_t i = 0; i < 4; ++i)
      bytes[at * 4 + i] = uint8_t(v >> (i * 8));
    };
  putWord(0,  0x20534444u);
  putWord(1,  124u);
  putWord(2,  0xA1007u);
  putWord(3,  size);
  putWord(4,  size);
  putWord(5,  uint32_t(payloadBytes));
  putWord(7,  1u);
  putWord(19, 32u);
  putWord(20, 4u);
  putWord(21, 0x35545844u); // "DXT5"
  putWord(27, 0x1000u);
  size_t off = 128;
  for(uint32_t by = 0; by < bw; ++by) {
    for(uint32_t bx = 0; bx < bw; ++bx) {
      const auto blk = (bx * 2u < bw)       ? makeBlock(45, 195, 65, 255)
                     : (bx * 4u < bw * 3u)  ? makeBlock(255, 0, 255, 0)
                                            : makeBlock(220, 200, 50, 90);
      std::memcpy(bytes.data() + off, blk.data(), 16);
      off += 16;
      }
    }
  std::ofstream out(path, std::ios::binary);
  out.write(reinterpret_cast<const char*>(bytes.data()), std::streamsize(bytes.size()));
  require(bool(out), "unable to write patterned alpha DDS " + path.string());
  }

// Multi-mip DXT5 AlphaTest DDS (64x64 with full mip chain) where mip 0..1 is opaque green (alpha=255)
// on the left/right checkerboard and mip 2..6 transitions to alpha=0 on one quadrant so oblique/foreshortened
// triangles strongly exercise textureGrad() mip selection parity vs HW texture(..., mipBias).
void writeMultiMipAlphaDds(const std::filesystem::path& path, uint32_t size) {
  std::filesystem::create_directories(path.parent_path());
  uint32_t mipCount = 1u;
  for(uint32_t s = size; s > 1u; s >>= 1u)
    ++mipCount;

  auto makeBlock = [](uint8_t r, uint8_t g, uint8_t b, uint8_t a) {
    std::array<uint8_t, 16> blk {};
    blk[0] = a;
    blk[1] = a;
    const uint16_t c565 = uint16_t(((r >> 3) << 11) | ((g >> 2) << 5) | (b >> 3));
    blk[8]  = uint8_t(c565 & 0xFFu);
    blk[9]  = uint8_t(c565 >> 8u);
    blk[10] = blk[8];
    blk[11] = blk[9];
    return blk;
    };

  size_t payloadBytes = 0;
  uint32_t mw = size, mh = size;
  for(uint32_t m = 0; m < mipCount; ++m) {
    payloadBytes += size_t((mw + 3u) / 4u) * size_t((mh + 3u) / 4u) * 16u;
    mw = std::max(1u, mw / 2u);
    mh = std::max(1u, mh / 2u);
    }

  std::vector<uint8_t> bytes(128 + payloadBytes, 0);
  auto putWord = [&](size_t at, uint32_t v) {
    for(size_t i = 0; i < 4; ++i)
      bytes[at * 4 + i] = uint8_t(v >> (i * 8));
    };
  putWord(0,  0x20534444u);
  putWord(1,  124u);
  putWord(2,  0xA1007u);
  putWord(3,  size);
  putWord(4,  size);
  putWord(5,  ((size + 3u) / 4u) * ((size + 3u) / 4u) * 16u);
  putWord(7,  mipCount);
  putWord(19, 32u);
  putWord(20, 4u);
  putWord(21, 0x35545844u); // "DXT5"
  putWord(27, 0x401008u);

  size_t off = 128;
  mw = size;
  mh = size;
  for(uint32_t m = 0; m < mipCount; ++m) {
    const uint32_t bxCount = (mw + 3u) / 4u;
    const uint32_t byCount = (mh + 3u) / 4u;
    for(uint32_t by = 0; by < byCount; ++by) {
      for(uint32_t bx = 0; bx < bxCount; ++bx) {
        const bool leftHalf = (bx * 2u < bxCount);
        const uint8_t alpha = (m <= 1u) ? (leftHalf ? 255u : 0u)
                            : (m == 2u) ? (leftHalf ? 180u : 60u)
                                        : 0u;
        const auto blk = (alpha >= 128u) ? makeBlock(45, 195, 65, alpha) : makeBlock(255, 0, 255, alpha);
        std::memcpy(bytes.data() + off, blk.data(), 16);
        off += 16;
        }
      }
    mw = std::max(1u, mw / 2u);
    mh = std::max(1u, mh / 2u);
    }

  std::ofstream out(path, std::ios::binary);
  out.write(reinterpret_cast<const char*>(bytes.data()), std::streamsize(bytes.size()));
  require(bool(out), "unable to write multi-mip alpha DDS " + path.string());
  }

// Builds a hard-edge 90-degree subdivided stone cube GLB (6 faces x side x side) in metres
// so ClusterPages encodes ClusterFlagSmoothNormal on edges/corners for Step 3.2 GPU crack testing.
void writeHardCubeGlb(const std::filesystem::path& path, std::string_view matName, uint16_t gridN) {
  std::filesystem::create_directories(path.parent_path());
  struct Face { float o[3], u[3], v[3], n[3]; };
  constexpr float H = 0.65f; // 1.3 m cube centered at (0, 1.0, 0) m -> (0, 100, 0) cm
  const std::array<Face, 6> faces = {{
    {{-H, 1.f - H,  H}, { 2*H, 0, 0}, {0,  2*H, 0}, { 0,  0,  1}},
    {{ H, 1.f - H, -H}, {-2*H, 0, 0}, {0,  2*H, 0}, { 0,  0, -1}},
    {{ H, 1.f - H,  H}, {0, 0, -2*H}, {0,  2*H, 0}, { 1,  0,  0}},
    {{-H, 1.f - H, -H}, {0, 0,  2*H}, {0,  2*H, 0}, {-1,  0,  0}},
    {{-H, 1.f + H,  H}, { 2*H, 0, 0}, {0, 0, -2*H}, { 0,  1,  0}},
    {{-H, 1.f - H, -H}, { 2*H, 0, 0}, {0, 0,  2*H}, { 0, -1,  0}},
    }};

  std::vector<float> pos, nrm, uv;
  std::vector<uint16_t> idx;
  for(const auto& f : faces) {
    const uint16_t base = uint16_t(pos.size() / 3u);
    for(uint16_t y = 0; y <= gridN; ++y) {
      const float tv = float(y) / float(gridN);
      for(uint16_t x = 0; x <= gridN; ++x) {
        const float tu = float(x) / float(gridN);
        pos.push_back(f.o[0] + f.u[0] * tu + f.v[0] * tv);
        pos.push_back(f.o[1] + f.u[1] * tu + f.v[1] * tv);
        pos.push_back(f.o[2] + f.u[2] * tu + f.v[2] * tv);
        nrm.push_back(f.n[0]); nrm.push_back(f.n[1]); nrm.push_back(f.n[2]);
        uv.push_back(tu); uv.push_back(tv);
        }
      }
    const uint16_t stride = uint16_t(gridN + 1u);
    for(uint16_t y = 0; y < gridN; ++y) {
      for(uint16_t x = 0; x < gridN; ++x) {
        const uint16_t i00 = uint16_t(base + y * stride + x);
        const uint16_t i10 = uint16_t(i00 + 1u);
        const uint16_t i01 = uint16_t(i00 + stride);
        const uint16_t i11 = uint16_t(i01 + 1u);
        idx.push_back(i00); idx.push_back(i10); idx.push_back(i11);
        idx.push_back(i00); idx.push_back(i11); idx.push_back(i01);
        }
      }
    }

  std::vector<uint8_t> bin;
  for(float v : pos) real(bin, v);
  const size_t normOff = bin.size();
  for(float v : nrm) real(bin, v);
  const size_t uvOff = bin.size();
  for(float v : uv) real(bin, v);
  const size_t idxOff = bin.size();
  for(uint16_t i : idx) {
    bin.push_back(uint8_t(i & 0xFFu));
    bin.push_back(uint8_t(i >> 8u));
    }
  const size_t idxLen = idx.size() * 2u;
  const size_t binLen = bin.size();
  while(bin.size() % 4 != 0)
    bin.push_back(0);

  const uint32_t vCount = uint32_t(pos.size() / 3u);
  std::string json =
    "{\"asset\":{\"version\":\"2.0\"},\"scene\":0,\"scenes\":[{\"nodes\":[0]}],\"nodes\":[{\"mesh\":0}],"
    "\"buffers\":[{\"byteLength\":" + std::to_string(binLen) + "}],"
    "\"bufferViews\":["
      "{\"buffer\":0,\"byteOffset\":0,\"byteLength\":" + std::to_string(normOff) + "},"
      "{\"buffer\":0,\"byteOffset\":" + std::to_string(normOff) + ",\"byteLength\":" + std::to_string(uvOff - normOff) + "},"
      "{\"buffer\":0,\"byteOffset\":" + std::to_string(uvOff) + ",\"byteLength\":" + std::to_string(idxOff - uvOff) + "},"
      "{\"buffer\":0,\"byteOffset\":" + std::to_string(idxOff) + ",\"byteLength\":" + std::to_string(idxLen) + "}"
    "],"
    "\"accessors\":["
      "{\"bufferView\":0,\"componentType\":5126,\"count\":" + std::to_string(vCount) + ",\"type\":\"VEC3\","
        "\"min\":[-0.65,0.35,-0.65],\"max\":[0.65,1.65,0.65]},"
      "{\"bufferView\":1,\"componentType\":5126,\"count\":" + std::to_string(vCount) + ",\"type\":\"VEC3\"},"
      "{\"bufferView\":2,\"componentType\":5126,\"count\":" + std::to_string(vCount) + ",\"type\":\"VEC2\"},"
      "{\"bufferView\":3,\"componentType\":5123,\"count\":" + std::to_string(idx.size()) + ",\"type\":\"SCALAR\"}"
    "],"
    "\"materials\":[{\"name\":\"" + std::string(matName) + "\",\"alphaMode\":\"OPAQUE\"}],"
    "\"meshes\":[{\"primitives\":[{\"attributes\":{\"POSITION\":0,\"NORMAL\":1,\"TEXCOORD_0\":2},"
      "\"indices\":3,\"material\":0,\"mode\":4}]}]}";
  while(json.size() % 4 != 0)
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
  require(bool(file), "unable to write cube GLB " + path.string());
  }

// Builds a simplifiable vertical grid GLB (side x side vertices) in metres so MeshClusterLod produces >= 2 levels.
void writeGridGlb(const std::filesystem::path& path, std::string_view matName, uint16_t side,
                  std::string_view alphaMode = "OPAQUE") {
  std::filesystem::create_directories(path.parent_path());
  std::vector<uint8_t> bin;
  const uint32_t vCount = uint32_t(side) * uint32_t(side);
  const float span = 2.0f; // 2 metres = 200 cm tall
  for(uint16_t y=0; y<side; ++y)
    for(uint16_t x=0; x<side; ++x) {
      real(bin, (float(x) / float(side - 1) - 0.5f) * span);
      real(bin, (float(y) / float(side - 1)) * span);
      real(bin, 0.f);
      }
  const size_t normOff = bin.size();
  for(uint32_t i=0; i<vCount; ++i) {
    real(bin, 0.f); real(bin, 0.f); real(bin, 1.f);
    }
  const size_t uvOff = bin.size();
  for(uint16_t y=0; y<side; ++y)
    for(uint16_t x=0; x<side; ++x) {
      real(bin, float(x) / float(side - 1));
      real(bin, float(y) / float(side - 1));
      }
  const size_t idxOff = bin.size();
  std::vector<uint16_t> idx;
  for(uint16_t y=1; y<side; ++y)
    for(uint16_t x=1; x<side; ++x) {
      const uint16_t v = uint16_t(y * side + x);
      const uint16_t l = uint16_t(v - 1);
      const uint16_t b = uint16_t(v - side);
      const uint16_t c = uint16_t(b - 1);
      idx.push_back(c); idx.push_back(v); idx.push_back(l);
      idx.push_back(c); idx.push_back(b); idx.push_back(v);
      }
  for(uint16_t i:idx) {
    bin.push_back(uint8_t(i & 0xFFu));
    bin.push_back(uint8_t(i >> 8u));
    }
  const size_t idxLen = idx.size() * 2u;
  const size_t binLen = bin.size();
  while(bin.size()%4!=0)
    bin.push_back(0);

  const std::string matExtra = alphaMode=="BLEND" ? ",\"extras\":{\"group\":\"WATER\"}" : "";
  std::string json =
    "{\"asset\":{\"version\":\"2.0\"},\"scene\":0,\"scenes\":[{\"nodes\":[0]}],\"nodes\":[{\"mesh\":0}],"
    "\"buffers\":[{\"byteLength\":" + std::to_string(binLen) + "}],"
    "\"bufferViews\":["
      "{\"buffer\":0,\"byteOffset\":0,\"byteLength\":" + std::to_string(normOff) + "},"
      "{\"buffer\":0,\"byteOffset\":" + std::to_string(normOff) + ",\"byteLength\":" + std::to_string(uvOff - normOff) + "},"
      "{\"buffer\":0,\"byteOffset\":" + std::to_string(uvOff) + ",\"byteLength\":" + std::to_string(idxOff - uvOff) + "},"
      "{\"buffer\":0,\"byteOffset\":" + std::to_string(idxOff) + ",\"byteLength\":" + std::to_string(idxLen) + "}"
    "],"
    "\"accessors\":["
      "{\"bufferView\":0,\"componentType\":5126,\"count\":" + std::to_string(vCount) + ",\"type\":\"VEC3\","
        "\"min\":[-1.0,0.0,0.0],\"max\":[1.0,2.0,0.0]},"
      "{\"bufferView\":1,\"componentType\":5126,\"count\":" + std::to_string(vCount) + ",\"type\":\"VEC3\"},"
      "{\"bufferView\":2,\"componentType\":5126,\"count\":" + std::to_string(vCount) + ",\"type\":\"VEC2\"},"
      "{\"bufferView\":3,\"componentType\":5123,\"count\":" + std::to_string(idx.size()) + ",\"type\":\"SCALAR\"}"
    "],"
    "\"materials\":[{\"name\":\"" + std::string(matName) + "\",\"alphaMode\":\"" + std::string(alphaMode) + "\"" + matExtra + "}],"
    "\"meshes\":[{\"primitives\":[{\"attributes\":{\"POSITION\":0,\"NORMAL\":1,\"TEXCOORD_0\":2},"
      "\"indices\":3,\"material\":0,\"mode\":4}]}]}";
  while(json.size()%4!=0)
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

struct Fixture {
  std::filesystem::path root;
  std::filesystem::path content;
  std::filesystem::path glb;
  std::filesystem::path standaloneGlb;
  std::filesystem::path winGlb;
  std::filesystem::path blendGlb;
  std::filesystem::path dispBlockGlb;
  std::filesystem::path treeRigGlb;
  std::filesystem::path atest1sGlb;
  std::filesystem::path atest2sGlb;
  std::filesystem::path atestMipGlb;
  std::filesystem::path treeAtestImpGlb;
  std::filesystem::path clod;
  std::filesystem::path winClod;
  std::filesystem::path dispBlockClod;
  std::filesystem::path treeRigClod;
  std::filesystem::path atest1sClod;
  std::filesystem::path atest2sClod;
  std::filesystem::path atestMipClod;
  std::filesystem::path treeAtestImpClod;
  std::filesystem::path lodGlb;
  std::filesystem::path atlasAlbedo;
  std::filesystem::path atlasSurface;
  std::filesystem::path atlasOrm;
  std::filesystem::path atlasBad;

  Fixture() {
    root = std::filesystem::temp_directory_path() / ("gothic-mesh-impostor-" + std::to_string(::getpid()));
    std::filesystem::remove_all(root);
    content = root / "content";
    glb = content / "meshes/prop/grid.glb";
    standaloneGlb = content / "meshes/prop/standalone.glb";
    winGlb = content / "meshes/prop/grid-win.glb";
    blendGlb = content / "meshes/prop/grid-blend.glb";
    dispBlockGlb = content / "meshes/prop/disp-block.glb";
    treeRigGlb = content / "meshes/prop/tree-rig.glb";
    atest1sGlb = content / "meshes/prop/atest-1s.glb";
    atest2sGlb = content / "meshes/prop/atest-2s.glb";
    atestMipGlb = content / "meshes/prop/atest-mip.glb";
    treeAtestImpGlb = content / "meshes/prop/tree-atest-imp.glb";
    clod = content / "meshes/prop/grid.clod";
    winClod = content / "meshes/prop/grid-win.clod";
    dispBlockClod = content / "meshes/prop/disp-block.clod";
    treeRigClod = content / "meshes/prop/tree-rig.clod";
    atest1sClod = content / "meshes/prop/atest-1s.clod";
    atest2sClod = content / "meshes/prop/atest-2s.clod";
    atestMipClod = content / "meshes/prop/atest-mip.clod";
    treeAtestImpClod = content / "meshes/prop/tree-atest-imp.clod";
    lodGlb = content / "meshes/prop/lod1.glb";
    atlasAlbedo = content / "meshes/prop/atlas-albedo.dds";
    atlasSurface = content / "meshes/prop/atlas-surface.dds";
    atlasOrm = content / "meshes/prop/atlas-orm.dds";
    atlasBad = content / "meshes/prop/atlas-bad.dds";

    std::filesystem::create_directories(root / "game");
    writeDxt5Dds(content / "materials/wood.dds", 8, 8, 1, 180, 120, 70, 255);
    writeDxt5Dds(content / "materials/orm.dds", 8, 8, 1, 255, 190, 0, 255);
    writeDxt5Dds(content / "materials/disp-stone.dds", 16, 16, 1, 205, 130, 65, 255);
    writeDxt5Dds(content / "materials/tree-needles.dds", 16, 16, 1, 52, 132, 56, 255);
    writePatternedAlphaDds(content / "materials/atest-card.dds", 16);
    writeMultiMipAlphaDds(content / "materials/atest-mip.dds", 64);
    writeDxt1Dds(content / "materials/ls-ground.dds", 16, 16, 92, 138, 66);
    writeDxt1Dds(content / "materials/ls-stone.dds", 16, 16, 148, 136, 122);
    writePatternedHeightOrmDds(content / "materials/disp-orm.dds", 64);
    writeDxt5Dds(atlasAlbedo, MeshLevels::ImpostorAtlasSize, MeshLevels::ImpostorAtlasSize,
                 MeshLevels::ImpostorMipCount, 40, 210, 80, 255);
    // Surface: octahedral normal (0, 1, 0) -> (128, 128), zero flags, mid-plane depth (a=128 -> 0.0).
    writeDxt5Dds(atlasSurface, MeshLevels::ImpostorAtlasSize, MeshLevels::ImpostorAtlasSize,
                 MeshLevels::ImpostorMipCount, 128, 128, 0, 128);
    // ORM: ao=1.0, roughness=0.78, metallic=0.0, class_code=1 (solid PBR, a=85 -> 1/3).
    writeDxt5Dds(atlasOrm, MeshLevels::ImpostorAtlasSize, MeshLevels::ImpostorAtlasSize,
                 MeshLevels::ImpostorMipCount, 255, 200, 0, 85);
    writeDxt5Dds(atlasBad, 64, 64, 1, 40, 210, 80, 255);

    writeGridGlb(glb, "OWN_IMPOSTOR_WOOD", 21);
    writeGridGlb(standaloneGlb, "OWN_IMPOSTOR_WOOD", 6);
    writeGridGlb(winGlb, "OWN_IMPOSTOR_WIN", 21);
    writeGridGlb(blendGlb, "OWN_IMPOSTOR_WOOD", 6, "BLEND");
    writeGridGlb(lodGlb, "OWN_IMPOSTOR_WOOD", 4);
    writeHardCubeGlb(dispBlockGlb, "OWN_DISP_STONE", 8);
    writeGridGlb(treeRigGlb, "OWN_TREE_NEEDLES", 21);
    writeGridGlb(atest1sGlb, "OWN_ATEST_1S_MAT", 21, "MASK");
    writeGridGlb(atest2sGlb, "OWN_ATEST_2S_MAT", 21, "MASK");
    writeGridGlb(atestMipGlb, "OWN_ATEST_MIP_MAT", 21, "MASK");
    writeGridGlb(treeAtestImpGlb, "OWN_TREE_ATEST_MAT", 21, "MASK");

    // Build real .clod cluster hierarchies beside grid.glb and grid-win.glb.
    auto buildClod = [](const std::filesystem::path& src, const std::filesystem::path& dst) {
      std::vector<uint8_t> bytes;
      const auto mesh = loadGltfMesh(src, &bytes);
      const auto crc = uint32_t(mz_crc32(0, bytes.data(), bytes.size()));
      const std::array<uint8_t,1> locked = {0};
      const auto graph = MeshClusterLod::build(mesh, locked);
      require(std::ranges::any_of(graph.clusters, [](const auto& c) { return c.level > 0; }),
              "grid fixture must simplify into >= 2 cluster LOD levels");
      // Verify backward-compatible .clod v2 read + readPaged, then write current v3.
      MeshClusterLod::write(src, bytes.size(), crc, graph, MeshClusterLod::LegacyVersion);
      const auto v2Size = std::filesystem::file_size(dst);
      const auto v2Graph = MeshClusterLod::read(src, bytes.size(), crc, mesh, locked);
      const auto v2Paged = MeshClusterLod::readPaged(src, bytes.size(), crc);
      require(v2Graph && v2Graph->clusters.size() == graph.clusters.size() &&
              v2Paged && v2Paged->version == MeshClusterLod::LegacyVersion && ClusterPages::validate(v2Paged->asset),
              "legacy .clod v2 must remain readable and upgradable via readPaged");
      MeshClusterLod::write(src, bytes.size(), crc, graph, MeshClusterLod::CurrentVersion);
      const auto v3Size = std::filesystem::file_size(dst);
      const auto v3Graph = MeshClusterLod::read(src, bytes.size(), crc, mesh, locked);
      const auto v3Paged = MeshClusterLod::readPaged(src, bytes.size(), crc);
      require(v3Graph && v3Graph->clusters.size() == graph.clusters.size() &&
              v3Paged && v3Paged->version == MeshClusterLod::CurrentVersion && ClusterPages::validate(v3Paged->asset) &&
              v3Size < v2Size,
              ".clod v3 must validate, round-trip and shrink disk size vs v2");
      require(std::filesystem::is_regular_file(dst), ".clod sidecar must be written");
      };
    buildClod(glb, clod);
    buildClod(winGlb, winClod);
    buildClod(dispBlockGlb, dispBlockClod);
    // Build multi-level paged .clod v3 for AlphaTest (MASK) meshes using ClusterLod::build
    // (mirrors cook-tree-clod / foliage simplification without collapsing card bounds).
    auto buildAtestClod = [](const std::filesystem::path& src, const std::filesystem::path& dst) {
      std::vector<uint8_t> bytes;
      const auto mesh = loadGltfMesh(src, &bytes);
      const auto crc = uint32_t(mz_crc32(0, bytes.data(), bytes.size()));
      const auto& sub = mesh.sub_meshes[0];
      std::vector<ClusterLod::Vertex> verts;
      std::vector<ClusterLod::Triangle> tris;
      verts.reserve(sub.wedges.size());
      for(const auto& w : sub.wedges) {
        const auto& p = mesh.positions[w.index];
        ClusterLod::Vertex v {};
        v.position = {p.x, p.y, p.z};
        v.normal   = {w.normal.x, w.normal.y, w.normal.z};
        v.uv       = {w.texture.x, w.texture.y};
        v.color    = 0xFFFFFFFFu;
        verts.push_back(v);
        }
      for(const auto& tri : sub.triangles)
        tris.push_back({{tri.wedges[0], tri.wedges[1], tri.wedges[2]}, 0u, false});
      std::vector<uint8_t> locks(verts.size(), 0u);
      const auto graph = ClusterLod::build(verts, tris, locks);
      require(std::ranges::any_of(graph.clusters, [](const auto& c) { return c.level > 0; }),
              "AlphaTest parity mesh must simplify into >= 2 cluster LOD levels");
      MeshClusterLod::write(src, bytes.size(), crc, graph, MeshClusterLod::CurrentVersion);
      require(std::filesystem::is_regular_file(dst), "AlphaTest .clod sidecar must be written");
      };
    buildAtestClod(atest1sGlb, atest1sClod);
    buildAtestClod(atest2sGlb, atest2sClod);
    buildAtestClod(atestMipGlb, atestMipClod);

    // Phase 4.1: build a rigged wind tree .clod v4 sidecar and verify full v4 roundtrip.
    {
      std::vector<uint8_t> bytes;
      const auto mesh = loadGltfMesh(treeRigGlb, &bytes);
      const auto crc  = uint32_t(mz_crc32(0, bytes.data(), bytes.size()));
      std::vector<ClusterLod::Vertex> verts;
      std::vector<ClusterLod::Triangle> tris;
      std::vector<ClusterLod::Skin> skin;
      std::vector<ClusterPages::TreeBone> rig = {
        {{0.f,   0.f, 0.f}, ClusterPages::InvalidIndex, {0.f, 1.f, 0.f}, 0u}, // root
        {{0.f,  40.f, 0.f}, 0u,                         {0.f, 1.f, 0.f}, 1u}, // trunk
        {{0.f, 110.f, 0.f}, 1u,                         {1.f, 0.f, 0.f}, 2u}, // whorl
        {{0.f, 160.f, 0.f}, 2u,                         {0.f, 0.f, 1.f}, 3u}, // shoot
        };
      require(ClusterPages::validateTreeRig(rig), "GPU tree rig fixture must be valid");
      const auto& sub = mesh.sub_meshes[0];
      verts.reserve(sub.wedges.size());
      skin.reserve(sub.wedges.size());
      for(size_t i = 0; i < sub.wedges.size(); ++i) {
        const auto& w = sub.wedges[i];
        const auto& p = mesh.positions[w.index];
        ClusterLod::Vertex v {};
        v.position = {p.x, p.y, p.z};
        v.normal   = {w.normal.x, w.normal.y, w.normal.z};
        v.uv       = {w.texture.x, w.texture.y};
        v.color    = 0xFFFFFFFFu;
        verts.push_back(v);
        const float h = std::clamp(p.y / 200.f, 0.f, 1.f);
        if(h < 0.35f)
          skin.push_back({0u, 1u, uint8_t(std::lround((h / 0.35f) * 255.f))});
        else if(h < 0.70f)
          skin.push_back({1u, 2u, uint8_t(std::lround(((h - 0.35f) / 0.35f) * 255.f))});
        else
          skin.push_back({2u, 3u, uint8_t(std::lround(((h - 0.70f) / 0.30f) * 255.f))});
        }
      for(const auto& tri : sub.triangles)
        tris.push_back({{tri.wedges[0], tri.wedges[1], tri.wedges[2]}, 0u, false});
      std::vector<uint8_t> locks(verts.size(), 0u);
      ClusterLod::BuildStats bStats;
      const auto graph = ClusterLod::buildFoliage(verts, tris, locks, bStats, false, skin);
      std::vector<float> windPad(graph.vertices.size(), 0.f);
      float maxTravel = 0.f;
      for(size_t i = 0; i < graph.vertices.size(); ++i) {
        windPad[i] = ClusterPages::computeTreeWindTravel(rig, graph.vertices[i].position, graph.skin[i]);
        maxTravel  = std::max(maxTravel, windPad[i]);
        }
      ClusterPages::BuildOptions opts {};
      opts.vertexSkin         = graph.skin;
      opts.vertexWindPadCm    = windPad;
      opts.rigBones           = rig;
      opts.rigHeightCm        = 200.f;
      opts.rigMaxWindTravelCm = maxTravel;
      const auto built = ClusterPages::build(graph, opts);
      require(ClusterPages::validate(built), "built rigged tree ClusterPages::Asset must validate");
      MeshClusterLod::writePagedAsset(treeRigGlb, bytes.size(), crc, built, MeshClusterLod::PagedFlagOfflineWindBounds);
      auto rPaged = MeshClusterLod::readPaged(treeRigGlb, bytes.size(), crc);
      auto rMeta  = MeshClusterLod::readPagedMetadata(treeRigGlb, bytes.size(), crc);
      require(rPaged && rPaged->version == MeshClusterLod::SkinnedVersion &&
              ClusterPages::digest64(rPaged->asset) == ClusterPages::digest64(built),
              ".clod v4 readPaged must roundtrip digest bit-for-bit");
      require(rMeta && rMeta->hasTreeRig() && rMeta->hasOfflineWindBounds() &&
              rMeta->rigBones.size() == rig.size() && rMeta->rigHeightCm == 200.f,
              ".clod v4 readPagedMetadata must preserve rig bones and wind bounds");
      // Also write .clod v4 for the AlphaTest rigged tree + impostor fixture (Phase 5.3).
      {
        std::vector<uint8_t> atBytes;
        (void)loadGltfMesh(treeAtestImpGlb, &atBytes);
        const auto atCrc = uint32_t(mz_crc32(0, atBytes.data(), atBytes.size()));
        MeshClusterLod::writePagedAsset(treeAtestImpGlb, atBytes.size(), atCrc, built, MeshClusterLod::PagedFlagOfflineWindBounds);
      }
    }

    textFile(content / "materials/materials.json",
             R"({"OWN_IMPOSTOR_WOOD.TGA":{"albedo":"wood.dds","orm":"orm.dds"},)"
             R"("OWN_IMPOSTOR_WIN.TGA":{"albedo":"wood.dds","orm":"orm.dds","emissive":0.5,"window":{}},)"
             R"("OWN_DISP_STONE.TGA":{"albedo":"disp-stone.dds","orm":"disp-orm.dds",)"
             R"("parallax":{"scale":0.04,"source":"alpha"},)"
             R"("displacement":{"scale_cm":18.0,"center":0.15,"max_subdiv":8,"fade_start_cm":800,"fade_end_cm":1600}},)"
             R"("OWN_TREE_NEEDLES.TGA":{"albedo":"tree-needles.dds","orm":"orm.dds","two_sided":"flip",)"
             R"("foliage":{"anchor":"tree","wind":1.0,"flutter":1.0,"translucency":0.35}},)"
             R"("OWN_ATEST_1S_MAT.TGA":{"albedo":"atest-card.dds","orm":"orm.dds"},)"
             R"("OWN_ATEST_2S_MAT.TGA":{"albedo":"atest-card.dds","orm":"orm.dds","two_sided":"flip"},)"
             R"("OWN_ATEST_MIP_MAT.TGA":{"albedo":"atest-mip.dds","orm":"orm.dds","two_sided":"flip"},)"
             R"("OWN_TREE_ATEST_MAT.TGA":{"albedo":"atest-card.dds","orm":"orm.dds","two_sided":"flip",)"
             R"("foliage":{"anchor":"tree","wind":1.0,"flutter":1.0,"translucency":0.35}},)"
             R"("OWN_LS_GROUND.TGA":{"albedo":"ls-ground.dds","orm":"orm.dds"},)"
             R"("OWN_LS_STONE.TGA":{"albedo":"ls-stone.dds","orm":"orm.dds"},)"
             R"("OWN_HAIR_RAMP.TGA":{"albedo":"wood.dds","hair":true,"strand":true}})");

    // Minimal GRM2 hair asset for Stage 6.5b Reactive-clear + HairOIT parity.
    {
      HairAssetCpu hairCpu;
      hairCpu.sourceVersion = HairAssetCpu::Version2;
      hairCpu.materialName  = "OWN_HAIR_RAMP.TGA";
      hairCpu.bboxMin       = {-20.f, -20.f, -20.f};
      hairCpu.bboxMax       = { 20.f,  20.f,  20.f};
      hairCpu.bboxCenter    = {  0.f,   0.f,   0.f};
      hairCpu.bboxRadius    = 35.f;
      HairGroupDesc grp;
      grp.kind            = HairGroupKind::HairCrown;
      grp.attach          = HairAttachMode::Rigid;
      grp.firstStrand     = 0u;
      grp.strandCount     = 24u;
      grp.firstPoint      = 0u;
      grp.pointsPerStrand = 6u;
      grp.meanWidthCm     = 0.35f;
      grp.meanLengthCm    = 24.f;
      HairAssetCpu::defaultFadeRange(grp.kind, grp.lodFadeStartM, grp.lodFadeEndM);
      hairCpu.groups.push_back(grp);
      for(uint32_t s = 0u; s < grp.strandCount; ++s) {
        HairStrandMetaGpu meta;
        meta.randId = uint8_t((s * 37u) & 0xFFu);
        hairCpu.strands.push_back(meta);
        const float xOff = (float(s) / float(grp.strandCount - 1u) - 0.5f) * 28.f;
        for(uint32_t j = 0u; j < grp.pointsPerStrand; ++j) {
          const float t = float(j) / float(grp.pointsPerStrand - 1u);
          const float y = (0.5f - t) * grp.meanLengthCm;
          HairPointGpu pt;
          pt.posXY   = HairAssetCpu::packHalf2x16(xOff, y);
          pt.posZW   = HairAssetCpu::packHalf2x16(0.f, 0.25f);
          pt.tanVis  = uint32_t(HairAssetCpu::packOct16({0.f, -1.f, 0.f})) | (255u << 16u) | (uint32_t(t * 255.f) << 24u);
          pt.nrmTint = uint32_t(HairAssetCpu::packOct16({0.f, 0.f, 1.f}))  | (200u << 16u);
          hairCpu.points.push_back(pt);
          }
        }
      std::filesystem::create_directories(content / "hair");
      HairAssetCpu::saveGrm2(content / "hair/stage65b.groom", hairCpu);
    }
    }

  ~Fixture() {
    std::error_code ec;
    std::filesystem::remove_all(root, ec);
    }

  void setMeshes(std::string_view json) const {
    textFile(content / "meshes/meshes.json", json);
    }

  void mount() const {
    ::setenv("OPENGOTHIC_CONTENT", content.c_str(), 1);
    }
  };

void runCpuTests(const Fixture& fx) {
  fx.mount();
  const auto topImpostor = [](int px, std::string_view albedo = "prop/atlas-albedo.dds") {
    return R"(,"impostor":{"albedo":")" + std::string(albedo) +
           R"(","surface":"prop/atlas-surface.dds","orm":"prop/atlas-orm.dds","px":)" + std::to_string(px) + "}";
    };
  const auto load = [&]() {
    Resources resources;
    const auto* proto = Resources::loadMesh("own_prop.3ds");
    require(proto!=nullptr && proto->attach.size()==1, "own_prop.3ds must load");
    return std::tuple{!proto->attach[0].clusterLevels.empty() || proto->attach[0].pagedAsset!=nullptr,
                      proto->attach[0].levels.size(), proto->attach[0].impostor.px};
    };

  // 1. Rigid .clod mesh + top-level impostor: both active, level-0 rtSlice preserved, pickLevel hysteresis works.
  fx.setMeshes(R"({"OWN_PROP":{"glb":"prop/grid.glb")" + topImpostor(48) + "}}");
  {
    Resources resources;
    const auto* proto = Resources::loadMesh("own_prop.3ds");
    require(proto!=nullptr && proto->attach.size()==1, ".clod mesh with top-level impostor must load");
    const auto& mesh = proto->attach[0];
    require((!mesh.clusterLevels.empty() || mesh.pagedAsset!=nullptr) && mesh.levels.empty() && mesh.impostor.px==48.f,
            "top-level impostor must load alongside .clod hierarchy");
    require(mesh.sub[0].rtLength > 0 &&
            (mesh.pagedAsset!=nullptr ? mesh.sub[0].rtLength <= mesh.sub[0].iboLength
                                      : mesh.sub[0].rtLength < mesh.sub[0].iboLength),
            ".clod mesh with impostor must keep rtSlice");
    const auto before   = mesh.pickLevel(0, 48.f, true);
    const auto entered  = mesh.pickLevel(before.stage, 47.9f, true);
    const auto held     = mesh.pickLevel(entered.stage, 52.7f, true);
    const auto returned = mesh.pickLevel(held.stage, 48.f * MeshLevels::Hysteresis, true);
    require(before==MeshLevels::Selection{0,0} && !before.impostor() &&
            entered==MeshLevels::Selection{1,0} && entered.impostor() &&
            held==entered && returned==before,
            "top-level impostor must enter below px and return after hysteresis");
    require(mesh.pickLevel(held.stage, 47.9f, false)==before,
            "disabled top-level impostor must stay in 3D");
  }

  // 2. Standalone GLB (no .clod) + top-level impostor.
  std::filesystem::rename(fx.clod, fx.clod.string() + ".bak");
  fx.setMeshes(R"({"OWN_PROP":{"glb":"prop/grid.glb")" + topImpostor(36) + "}}");
  {
    const auto [clustered, levels, px] = load();
    require(!clustered && levels==0 && px==36.f, "standalone GLB must load top-level impostor without .clod or levels");
  }
  std::filesystem::rename(fx.clod.string() + ".bak", fx.clod);

  // 3. Invalid top-level impostors (bad px, path escape, bad DDS size) must be rejected without breaking .clod.
  for(int badPx : {0, -10}) {
    fx.setMeshes(R"({"OWN_PROP":{"glb":"prop/grid.glb")" + topImpostor(badPx) + "}}");
    const auto [clustered, levels, px] = load();
    require(clustered && levels==0 && px==0.f, "non-positive top-level impostor px must be rejected");
    }
  fx.setMeshes(R"({"OWN_PROP":{"glb":"prop/grid.glb","impostor":{"albedo":"../atlas.dds","surface":"prop/atlas-surface.dds","orm":"prop/atlas-orm.dds","px":48}}})");
  {
    const auto [clustered, levels, px] = load();
    require(clustered && levels==0 && px==0.f, "escaping DDS path must be rejected");
  }
  fx.setMeshes(R"({"OWN_PROP":{"glb":"prop/grid.glb")" + topImpostor(48, "prop/atlas-bad.dds") + "}}");
  {
    const auto [clustered, levels, px] = load();
    require(clustered && levels==0 && px==0.f, "wrong atlas dimensions must be rejected");
  }

  // 4. Conflict with discrete "levels": top-level impostor rejected, discrete levels preserved.
  fx.setMeshes(R"({"OWN_PROP":{"glb":"prop/grid.glb","levels":[{"glb":"prop/lod1.glb","px":80}])" + topImpostor(48) + "}}");
  {
    const auto [clustered, levels, px] = load();
    require(!clustered && levels==1 && px==0.f, "top-level impostor combined with levels must be rejected while keeping levels");
  }

  // 5. Transparent (BLEND) material must be rejected by implLoadMeshImpostor.
  fx.setMeshes(R"({"OWN_PROP":{"glb":"prop/grid-blend.glb")" + topImpostor(48) + "}}");
  {
    const auto [clustered, levels, px] = load();
    require(!clustered && levels==0 && px==0.f, "transparent BLEND material must reject top-level impostor");
  }

  // 6. Orthogonal switch: OPENGOTHIC_CLUSTER_LOD=0 keeps top-level impostor as standalone GLB.
  ::setenv("OPENGOTHIC_CLUSTER_LOD", "0", 1);
  fx.setMeshes(R"({"OWN_PROP":{"glb":"prop/grid.glb")" + topImpostor(48) + "}}");
  {
    const auto [clustered, levels, px] = load();
    require(!clustered && levels==0 && px==48.f, "disabling cluster LOD must keep top-level impostor");
  }
  ::unsetenv("OPENGOTHIC_CLUSTER_LOD");

  // 7. Stage 6.2 GiAmbientHalfRes toggle parsing & override > env > ini precedence contract.
  {
    bool out = false;
    require(GiAmbientHalfRes::parseSwitch("1",    out) &&  out, "parseSwitch('1') must yield true");
    require(GiAmbientHalfRes::parseSwitch("on",   out) &&  out, "parseSwitch('on') must yield true");
    require(GiAmbientHalfRes::parseSwitch("true", out) &&  out, "parseSwitch('true') must yield true");
    require(GiAmbientHalfRes::parseSwitch("yes",  out) &&  out, "parseSwitch('yes') must yield true");
    require(GiAmbientHalfRes::parseSwitch("0",    out) && !out, "parseSwitch('0') must yield false");
    require(GiAmbientHalfRes::parseSwitch("off",  out) && !out, "parseSwitch('off') must yield false");
    require(GiAmbientHalfRes::parseSwitch("false",out) && !out, "parseSwitch('false') must yield false");
    require(GiAmbientHalfRes::parseSwitch("no",   out) && !out, "parseSwitch('no') must yield false");

    out = true;
    require(!GiAmbientHalfRes::parseSwitch("",     out) &&  out, "parseSwitch('') must reject without mutating out");
    require(!GiAmbientHalfRes::parseSwitch("2",    out) &&  out, "parseSwitch('2') must reject without mutating out");
    require(!GiAmbientHalfRes::parseSwitch("auto", out) &&  out, "parseSwitch('auto') must reject without mutating out");
    out = false;
    require(!GiAmbientHalfRes::parseSwitch("invalid", out) && !out, "parseSwitch('invalid') must reject without mutating out");

    const std::array<const char*, 5> envCases = {nullptr, "", "0", "1", "invalid"};
    const std::array<std::optional<bool>, 3> ovCases = {std::nullopt, false, true};
    for(bool iniVal : {false, true}) {
      for(const char* envVal : envCases) {
        const bool expectedNoOv =
          (envVal != nullptr && std::string_view(envVal) == "0") ? false :
          (envVal != nullptr && std::string_view(envVal) == "1") ? true : iniVal;
        for(const auto& ov : ovCases) {
          GiAmbientHalfRes::setEnabledOverride(ov);
          const bool got = GiAmbientHalfRes::resolve(iniVal, envVal);
          const bool expected = ov.has_value() ? *ov : expectedNoOv;
          require(got == expected,
                  "GiAmbientHalfRes::resolve must enforce override > env > ini precedence");
          }
        }
      }
    GiAmbientHalfRes::setEnabledOverride(std::nullopt);
    require(GiAmbientHalfRes::isEnabled(true) && !GiAmbientHalfRes::isEnabled(false),
            "GiAmbientHalfRes::isEnabled must pass through settingsValue when override is nullopt");
    GiAmbientHalfRes::setEnabledOverride(true);
    require(GiAmbientHalfRes::isEnabled(false), "GiAmbientHalfRes::isEnabled must respect override(true)");
    GiAmbientHalfRes::setEnabledOverride(false);
    require(!GiAmbientHalfRes::isEnabled(true), "GiAmbientHalfRes::isEnabled must respect override(false)");
    GiAmbientHalfRes::setEnabledOverride(std::nullopt);
  }

  // 8. Stage 6.3 GiOpt toggles, env > ini > default precedence, and CPU math contracts.
  {
    bool swOut = false;
    require(GiOpt::parseSwitch("1", swOut) && swOut &&
            GiOpt::parseSwitch("on", swOut) && swOut &&
            GiOpt::parseSwitch("true", swOut) && swOut &&
            GiOpt::parseSwitch("yes", swOut) && swOut,
            "GiOpt::parseSwitch must accept true values");
    require(GiOpt::parseSwitch("0", swOut) && !swOut &&
            GiOpt::parseSwitch("off", swOut) && !swOut &&
            GiOpt::parseSwitch("false", swOut) && !swOut &&
            GiOpt::parseSwitch("no", swOut) && !swOut,
            "GiOpt::parseSwitch must accept false values");
    swOut = true;
    require(!GiOpt::parseSwitch("", swOut) && swOut &&
            !GiOpt::parseSwitch("2", swOut) && swOut &&
            !GiOpt::parseSwitch("auto", swOut) && swOut,
            "GiOpt::parseSwitch must reject invalid strings without mutating out");

    uint32_t stOut = 0u;
    require(GiOpt::parseStride("1", stOut) && stOut == 1u, "GiOpt::parseStride('1') must yield 1");
    require(GiOpt::parseStride("2", stOut) && stOut == 2u, "GiOpt::parseStride('2') must yield 2");
    stOut = 2u;
    require(!GiOpt::parseStride("", stOut) && stOut == 2u &&
            !GiOpt::parseStride("0", stOut) && stOut == 2u &&
            !GiOpt::parseStride("3", stOut) && stOut == 2u &&
            !GiOpt::parseStride("auto", stOut) && stOut == 2u,
            "GiOpt::parseStride must reject invalid strings without mutating out");

    // Precedence: env > [INTERNAL] ini > default (tested with real ::Settings instance).
    ::unsetenv("OPENGOTHIC_GI_ALLOC_STRIDE");
    ::unsetenv("OPENGOTHIC_GI_ACTIVE_DISPATCH");
    ::unsetenv("OPENGOTHIC_GI_STABLE_RELIT");
    {
      platform::Options optScope(fx.root / "game");
      bool fromEnv = true;
      require(GiOpt::envOrIniAllocStride(fromEnv) == 2u && !fromEnv, "giAllocStride default must be 2");
      require(GiOpt::envOrIniActiveDispatch(fromEnv) && !fromEnv, "giActiveDispatch default must be true");
      require(GiOpt::envOrIniStableRelit(fromEnv) && !fromEnv, "giStableRelit default must be true");

      ::Settings::setS("INTERNAL", "giAllocStride",    "1");
      ::Settings::setS("INTERNAL", "giActiveDispatch", "0");
      ::Settings::setS("INTERNAL", "giStableRelit",    "0");
      require(GiOpt::envOrIniAllocStride(fromEnv) == 1u && !fromEnv, "giAllocStride ini=1 must override default");
      require(!GiOpt::envOrIniActiveDispatch(fromEnv) && !fromEnv, "giActiveDispatch ini=0 must override default");
      require(!GiOpt::envOrIniStableRelit(fromEnv) && !fromEnv, "giStableRelit ini=0 must override default");

      ::setenv("OPENGOTHIC_GI_ALLOC_STRIDE",    "2", 1);
      ::setenv("OPENGOTHIC_GI_ACTIVE_DISPATCH", "1", 1);
      ::setenv("OPENGOTHIC_GI_STABLE_RELIT",    "1", 1);
      require(GiOpt::envOrIniAllocStride(fromEnv) == 2u && fromEnv, "OPENGOTHIC_GI_ALLOC_STRIDE env must override ini");
      require(GiOpt::envOrIniActiveDispatch(fromEnv) && fromEnv, "OPENGOTHIC_GI_ACTIVE_DISPATCH env must override ini");
      require(GiOpt::envOrIniStableRelit(fromEnv) && fromEnv, "OPENGOTHIC_GI_STABLE_RELIT env must override ini");

      ::setenv("OPENGOTHIC_GI_ALLOC_STRIDE",    "invalid", 1);
      ::setenv("OPENGOTHIC_GI_ACTIVE_DISPATCH", "invalid", 1);
      ::setenv("OPENGOTHIC_GI_STABLE_RELIT",    "invalid", 1);
      require(GiOpt::envOrIniAllocStride(fromEnv) == 1u && !fromEnv, "invalid allocStride env must fall back to ini");
      require(!GiOpt::envOrIniActiveDispatch(fromEnv) && !fromEnv, "invalid activeDispatch env must fall back to ini");
      require(!GiOpt::envOrIniStableRelit(fromEnv) && !fromEnv, "invalid stableRelit env must fall back to ini");

      ::unsetenv("OPENGOTHIC_GI_ALLOC_STRIDE");
      ::unsetenv("OPENGOTHIC_GI_ACTIVE_DISPATCH");
      ::unsetenv("OPENGOTHIC_GI_STABLE_RELIT");
      ::Settings::setS("INTERNAL", "giAllocStride",    "9");
      ::Settings::setS("INTERNAL", "giActiveDispatch", "9");
      ::Settings::setS("INTERNAL", "giStableRelit",    "9");
      require(GiOpt::envOrIniAllocStride(fromEnv) == 2u && !fromEnv, "invalid allocStride ini must fall back to default 2");
      require(GiOpt::envOrIniActiveDispatch(fromEnv) && !fromEnv, "invalid activeDispatch ini must fall back to default true");
      require(GiOpt::envOrIniStableRelit(fromEnv) && !fromEnv, "invalid stableRelit ini must fall back to default true");
    }

    // Runtime overrides.
    GiOpt::setAllocStrideOverride(std::nullopt);
    GiOpt::setActiveDispatchOverride(std::nullopt);
    GiOpt::setStableRelitOverride(std::nullopt);
    require(GiOpt::effectiveAllocStride(1u) == 1u && GiOpt::effectiveAllocStride(2u) == 2u &&
            GiOpt::effectiveAllocStride(99u) == 2u && GiOpt::effectiveAllocStride(0u) == 1u,
            "effectiveAllocStride must normalize to 1 or 2");
    GiOpt::setAllocStrideOverride(1u);
    require(GiOpt::effectiveAllocStride(2u) == 1u, "setAllocStrideOverride(1) must override settings");
    GiOpt::setAllocStrideOverride(2u);
    require(GiOpt::effectiveAllocStride(1u) == 2u, "setAllocStrideOverride(2) must override settings");
    GiOpt::setAllocStrideOverride(std::nullopt);

    GiOpt::setActiveDispatchOverride(false);
    require(!GiOpt::isActiveDispatchEnabled(true), "setActiveDispatchOverride(false) must override settings");
    GiOpt::setActiveDispatchOverride(true);
    require(GiOpt::isActiveDispatchEnabled(false), "setActiveDispatchOverride(true) must override settings");
    GiOpt::setActiveDispatchOverride(std::nullopt);

    GiOpt::setStableRelitOverride(false);
    require(!GiOpt::isStableRelitEnabled(true), "setStableRelitOverride(false) must override settings");
    GiOpt::setStableRelitOverride(true);
    require(GiOpt::isStableRelitEnabled(false), "setStableRelitOverride(true) must override settings");
    GiOpt::setStableRelitOverride(std::nullopt);

    // allocDispatchSize even/odd & stride=1/2.
    const auto d1440 = GiOpt::allocDispatchSize(2560u, 1440u, 2u);
    const auto dOdd  = GiOpt::allocDispatchSize(255u,  127u,  2u);
    const auto dOne  = GiOpt::allocDispatchSize(1u,    1u,    2u);
    const auto dFull = GiOpt::allocDispatchSize(255u,  127u,  1u);
    require(d1440.w == 1280u && d1440.h == 720u, "allocDispatchSize(2560,1440,2) must be 1280x720");
    require(dOdd.w  == 128u  && dOdd.h  == 64u,  "allocDispatchSize(255,127,2) must ceil-divide to 128x64");
    require(dOne.w  == 1u    && dOne.h  == 1u,   "allocDispatchSize(1,1,2) must be 1x1");
    require(dFull.w == 255u  && dFull.h == 127u, "allocDispatchSize(...,1) must preserve resolution");

    // allocJitter 4-frame cycle & stride=1.
    const std::array<GiOpt::Jitter2, 4> expectedJitter = {{{0u,0u}, {1u,0u}, {0u,1u}, {1u,1u}}};
    for(uint32_t f = 0u; f < 8u; ++f) {
      const auto j2 = GiOpt::allocJitter(f, 2u);
      const auto j1 = GiOpt::allocJitter(f, 1u);
      require(j2.x == expectedJitter[f % 4u].x && j2.y == expectedJitter[f % 4u].y,
              "allocJitter stride=2 must cycle (0,0)->(1,0)->(0,1)->(1,1)");
      require(j1.x == 0u && j1.y == 0u, "allocJitter stride=1 must always be (0,0)");
      }

    // computeRelitPeriod across 250/120/60/45/30 FPS + frameTime=0.f.
    require(GiOpt::computeRelitPeriod(1.f / 250.f, true)  == 32u &&
            GiOpt::computeRelitPeriod(1.f / 250.f, false) == 32u, "250 FPS relitPeriod must be 32");
    require(GiOpt::computeRelitPeriod(1.f / 120.f, true)  == 16u &&
            GiOpt::computeRelitPeriod(1.f / 120.f, false) == 16u, "120 FPS relitPeriod must be 16");
    require(GiOpt::computeRelitPeriod(1.f / 60.f,  true)  == 8u  &&
            GiOpt::computeRelitPeriod(1.f / 60.f,  false) == 8u,  "60 FPS relitPeriod must be 8");
    require(GiOpt::computeRelitPeriod(1.f / 45.f,  true)  == 8u  &&
            GiOpt::computeRelitPeriod(1.f / 45.f,  false) == 8u,  "45 FPS relitPeriod must be 8");
    require(GiOpt::computeRelitPeriod(1.f / 30.f,  true)  == 8u,  "30 FPS stableRelit=true must keep floor 8");
    require(GiOpt::computeRelitPeriod(1.f / 30.f,  false) == 4u,  "30 FPS stableRelit=false must drop to 4");
    require(GiOpt::computeRelitPeriod(0.f,         true)  == 8u  &&
            GiOpt::computeRelitPeriod(0.f,         false) == 8u,  "frameTime=0 must default to 1/60s -> period 8");

    // computeBlendAlpha & relightWorkgroups.
    require(GiOpt::computeBlendAlpha(0.f) == 0.f, "computeBlendAlpha(0) must be 0");
    require(std::abs(GiOpt::computeBlendAlpha(0.1f, 0.1f) - (1.f - std::exp(-1.f))) < 1e-6f,
            "computeBlendAlpha(0.1,0.1) must equal 1-exp(-1)");
    require(std::abs(GiOpt::computeBlendAlpha(1.f/60.f, 0.1f) - (1.f - std::exp(-1.f/6.f))) < 1e-6f,
            "computeBlendAlpha(1/60,0.1) must match exponential decay");
    require(GiOpt::relightWorkgroups(0u, 8u) == 0u, "relightWorkgroups(0) must be 0");
    require(GiOpt::relightWorkgroups(1u, 8u) == 1u, "relightWorkgroups(1, 8) must be 1 (32 threads)");
    require(GiOpt::relightWorkgroups(2u, 8u) == 1u, "relightWorkgroups(2, 8) must be 1 (64 threads)");
    require(GiOpt::relightWorkgroups(3u, 8u) == 2u, "relightWorkgroups(3, 8) must be 2 (96 threads)");
    require(GiOpt::relightWorkgroups(65536u, 4u) == 65535u, "relightWorkgroups must clamp at 65535");
  }

  // 9. Stage 6.4a Reflections half-res + Stage 6.4c GlobalsOpt toggles & math contracts.
  {
    bool sw = false;
    require(Reflections::parseSwitch("1", sw) && sw &&
            Reflections::parseSwitch("on", sw) && sw &&
            Reflections::parseSwitch("true", sw) && sw &&
            Reflections::parseSwitch("yes", sw) && sw,
            "Reflections::parseSwitch must accept true values");
    require(Reflections::parseSwitch("0", sw) && !sw &&
            Reflections::parseSwitch("off", sw) && !sw &&
            Reflections::parseSwitch("false", sw) && !sw &&
            Reflections::parseSwitch("no", sw) && !sw,
            "Reflections::parseSwitch must accept false values");
    sw = true;
    require(!Reflections::parseSwitch("", sw) && sw &&
            !Reflections::parseSwitch("2", sw) && sw &&
            !Reflections::parseSwitch("auto", sw) && sw,
            "Reflections::parseSwitch must reject invalid inputs without mutating out");

    const auto hr1440 = Reflections::halfResolution(2560u, 1440u);
    const auto hrOdd  = Reflections::halfResolution(65u, 33u);
    const auto hrOne  = Reflections::halfResolution(1u, 1u);
    const auto hrZero = Reflections::halfResolution(0u, 0u);
    require(hr1440.w == 1280u && hr1440.h == 720u, "halfResolution(2560,1440) must be 1280x720");
    require(hrOdd.w  == 33u   && hrOdd.h  == 17u,  "halfResolution(65,33) must ceil-divide to 33x17");
    require(hrOne.w  == 1u    && hrOne.h  == 1u,   "halfResolution(1,1) must be 1x1");
    require(hrZero.w == 1u    && hrZero.h == 1u,   "halfResolution(0,0) must clamp to 1x1");

    const std::array<std::array<uint32_t, 2>, 4> expectedPh = {{{0u,0u}, {1u,0u}, {0u,1u}, {1u,1u}}};
    for(uint32_t ph = 0u; ph < 4u; ++ph) {
      uint32_t ox = 99u, oy = 99u;
      Reflections::phaseOffset(ph, ox, oy);
      require(ox == expectedPh[ph][0] && oy == expectedPh[ph][1],
              "Reflections::phaseOffset must map 0..3 to 2x2 offsets");
      }

    const std::array<const char*, 5> envCases = {nullptr, "", "0", "1", "invalid"};
    const std::array<std::optional<bool>, 3> ovCases = {std::nullopt, false, true};
    for(bool iniVal : {false, true}) {
      for(const char* envVal : envCases) {
        const bool expectedNoOv =
          (envVal != nullptr && std::string_view(envVal) == "0") ? false :
          (envVal != nullptr && std::string_view(envVal) == "1") ? true : iniVal;
        for(const auto& ov : ovCases) {
          Reflections::setHalfResOverride(ov);
          require(Reflections::resolveHalfRes(iniVal, envVal) == (ov.has_value() ? *ov : expectedNoOv),
                  "Reflections::resolveHalfRes must enforce override > env > ini precedence");

          GlobalsOpt::setBatchOverride(ov);
          require(GlobalsOpt::resolveBatch(iniVal, envVal) == (ov.has_value() ? *ov : expectedNoOv),
                  "GlobalsOpt::resolveBatch must enforce override > env > ini precedence");

          GlobalsOpt::setProfileMarkersOverride(ov);
          require(GlobalsOpt::resolveProfileMarkers(iniVal, envVal) == (ov.has_value() ? *ov : expectedNoOv),
                  "GlobalsOpt::resolveProfileMarkers must enforce override > env > ini precedence");
          }
        }
      }
    Reflections::setHalfResOverride(std::nullopt);
    GlobalsOpt::setBatchOverride(std::nullopt);
    GlobalsOpt::setProfileMarkersOverride(std::nullopt);

    ::unsetenv("OPENGOTHIC_REFL_HALF_RES");
    ::unsetenv("OPENGOTHIC_GLOBALS_BATCH");
    ::unsetenv("OPENGOTHIC_GLOBALS_PROFILE_MARKERS");
    {
      platform::Options opt64(fx.root / "game");
      bool fromEnv = true;
      require(Reflections::envOrIniHalfRes(fromEnv) && !fromEnv, "reflectionsHalfRes default must be true");
      require(GlobalsOpt::envOrIniBatch(fromEnv) && !fromEnv, "globalsBatch default must be true");
      require(!GlobalsOpt::envOrIniProfileMarkers(fromEnv) && !fromEnv, "globalsProfileMarkers default must be false");

      ::Settings::setS("INTERNAL", "reflectionsHalfRes", "0");
      ::Settings::setS("INTERNAL", "globalsBatch", "0");
      ::Settings::setS("INTERNAL", "globalsProfileMarkers", "1");
      require(!Reflections::envOrIniHalfRes(fromEnv) && !fromEnv, "reflectionsHalfRes ini=0 must override default");
      require(!GlobalsOpt::envOrIniBatch(fromEnv) && !fromEnv, "globalsBatch ini=0 must override default");
      require(GlobalsOpt::envOrIniProfileMarkers(fromEnv) && !fromEnv, "globalsProfileMarkers ini=1 must override default");

      ::setenv("OPENGOTHIC_REFL_HALF_RES", "1", 1);
      ::setenv("OPENGOTHIC_GLOBALS_BATCH", "1", 1);
      ::setenv("OPENGOTHIC_GLOBALS_PROFILE_MARKERS", "0", 1);
      require(Reflections::envOrIniHalfRes(fromEnv) && fromEnv, "OPENGOTHIC_REFL_HALF_RES env must override ini");
      require(GlobalsOpt::envOrIniBatch(fromEnv) && fromEnv, "OPENGOTHIC_GLOBALS_BATCH env must override ini");
      require(!GlobalsOpt::envOrIniProfileMarkers(fromEnv) && fromEnv,
              "OPENGOTHIC_GLOBALS_PROFILE_MARKERS env must override ini");

      ::setenv("OPENGOTHIC_REFL_HALF_RES", "invalid", 1);
      ::setenv("OPENGOTHIC_GLOBALS_BATCH", "invalid", 1);
      ::setenv("OPENGOTHIC_GLOBALS_PROFILE_MARKERS", "invalid", 1);
      require(!Reflections::envOrIniHalfRes(fromEnv) && !fromEnv, "invalid reflectionsHalfRes env must fall back to ini");
      require(!GlobalsOpt::envOrIniBatch(fromEnv) && !fromEnv, "invalid globalsBatch env must fall back to ini");
      require(GlobalsOpt::envOrIniProfileMarkers(fromEnv) && !fromEnv,
              "invalid globalsProfileMarkers env must fall back to ini");

      ::unsetenv("OPENGOTHIC_REFL_HALF_RES");
      ::unsetenv("OPENGOTHIC_GLOBALS_BATCH");
      ::unsetenv("OPENGOTHIC_GLOBALS_PROFILE_MARKERS");
    }

    require(sizeof(SceneGlobals::UboGlobal) % 16u == 0u, "SceneGlobals::UboGlobal must be 16-byte aligned");
    require(GlobalsOpt::uboVec4Count(sizeof(SceneGlobals::UboGlobal)) == sizeof(SceneGlobals::UboGlobal) / 16u,
            "GlobalsOpt::uboVec4Count must divide by 16");
    require(GlobalsOpt::uboCopyGroupsX(16u) == 1u &&
            GlobalsOpt::uboCopyGroupsX(1024u) == 1u &&
            GlobalsOpt::uboCopyGroupsX(1040u) == 2u,
            "GlobalsOpt::uboCopyGroupsX must ceil-divide vec4Count by 64");
    require(GlobalsOpt::alignedClearBytes(13u, 4u) == 64u && GlobalsOpt::clearVec4Count(64u) == 4u &&
            GlobalsOpt::alignedClearBytes(1u, 4u)  == 16u && GlobalsOpt::clearVec4Count(16u) == 1u &&
            GlobalsOpt::alignedClearBytes(0u, 4u)  == 0u  && GlobalsOpt::clearVec4Count(0u)  == 0u,
            "GlobalsOpt::alignedClearBytes/clearVec4Count must round up to 16-byte vec4 blocks");
  }

  // 10. Stage 6.5 EncodeBatchOpt switches, PipeSortKey/BakedDrawTable, DrawBindStateModel,
  //     and PfxPassMask/PfxBindStateModel contracts.
  {
    bool sw = false;
    require(EncodeBatchOpt::parseSwitch("1", sw) && sw &&
            EncodeBatchOpt::parseSwitch("on", sw) && sw &&
            EncodeBatchOpt::parseSwitch("true", sw) && sw &&
            EncodeBatchOpt::parseSwitch("yes", sw) && sw,
            "EncodeBatchOpt::parseSwitch must accept true values");
    require(EncodeBatchOpt::parseSwitch("0", sw) && !sw &&
            EncodeBatchOpt::parseSwitch("off", sw) && !sw &&
            EncodeBatchOpt::parseSwitch("false", sw) && !sw &&
            EncodeBatchOpt::parseSwitch("no", sw) && !sw,
            "EncodeBatchOpt::parseSwitch must accept false values");
    sw = true;
    require(!EncodeBatchOpt::parseSwitch("", sw) && sw &&
            !EncodeBatchOpt::parseSwitch("2", sw) && sw &&
            !EncodeBatchOpt::parseSwitch("auto", sw) && sw &&
            !EncodeBatchOpt::parseSwitch("invalid", sw) && sw,
            "EncodeBatchOpt::parseSwitch must reject invalid strings without mutating out");

    const std::array<const char*, 5> envCases = {nullptr, "", "0", "1", "invalid"};
    const std::array<std::optional<bool>, 3> ovCases = {std::nullopt, false, true};
    for(bool iniVal : {false, true}) {
      for(const char* envVal : envCases) {
        const bool expectedNoOv =
          (envVal != nullptr && std::string_view(envVal) == "0") ? false :
          (envVal != nullptr && std::string_view(envVal) == "1") ? true : iniVal;
        for(const auto& ov : ovCases) {
          EncodeBatchOpt::setBatchOverride(ov);
          require(EncodeBatchOpt::resolveBatch(iniVal, envVal) == (ov.has_value() ? *ov : expectedNoOv),
                  "EncodeBatchOpt::resolveBatch must enforce override > env > ini precedence");
          EncodeBatchOpt::setProfileMarkersOverride(ov);
          require(EncodeBatchOpt::resolveProfileMarkers(iniVal, envVal) == (ov.has_value() ? *ov : expectedNoOv),
                  "EncodeBatchOpt::resolveProfileMarkers must enforce override > env > ini precedence");
          }
        }
      }
    EncodeBatchOpt::setBatchOverride(std::nullopt);
    EncodeBatchOpt::setProfileMarkersOverride(std::nullopt);

    EncodeBatchOpt::resetBatchEnabled();
    EncodeBatchOpt::resetProfileMarkersEnabled();
    require(EncodeBatchOpt::isBatchEnabled(true) && !EncodeBatchOpt::isBatchEnabled(false),
            "isBatchEnabled(bool) must pass through settingsValue when override is nullopt");
    require(EncodeBatchOpt::isProfileMarkersEnabled(true) && !EncodeBatchOpt::isProfileMarkersEnabled(false),
            "isProfileMarkersEnabled(bool) must pass through settingsValue when override is nullopt");
    EncodeBatchOpt::setBatchEnabled(false);
    require(!EncodeBatchOpt::isBatchEnabled(), "isBatchEnabled() must return cached false");
    EncodeBatchOpt::setBatchOverride(true);
    require(EncodeBatchOpt::isBatchEnabled(false) && EncodeBatchOpt::isBatchEnabled(),
            "setBatchOverride(true) must beat cached & settingsValue");
    EncodeBatchOpt::setBatchOverride(std::nullopt);
    EncodeBatchOpt::resetBatchEnabled();

    EncodeBatchOpt::setProfileMarkersEnabled(true);
    require(EncodeBatchOpt::isProfileMarkersEnabled(), "isProfileMarkersEnabled() must return cached true");
    EncodeBatchOpt::setProfileMarkersOverride(false);
    require(!EncodeBatchOpt::isProfileMarkersEnabled(true) && !EncodeBatchOpt::isProfileMarkersEnabled(),
            "setProfileMarkersOverride(false) must beat cached & settingsValue");
    EncodeBatchOpt::setProfileMarkersOverride(std::nullopt);
    EncodeBatchOpt::resetProfileMarkersEnabled();

    ::unsetenv("OPENGOTHIC_ENCODE_BATCH");
    ::unsetenv("OPENGOTHIC_ENCODE_PROFILE_MARKERS");
    {
      platform::Options opt65(fx.root / "game");
      bool fromEnv = true;
      require(EncodeBatchOpt::envOrIniBatch(fromEnv) && !fromEnv, "encodeBatch default must be true");
      require(!EncodeBatchOpt::envOrIniProfileMarkers(fromEnv) && !fromEnv, "encodeProfileMarkers default must be false");

      ::Settings::setS("INTERNAL", "encodeBatch", "0");
      ::Settings::setS("INTERNAL", "encodeProfileMarkers", "1");
      require(!EncodeBatchOpt::envOrIniBatch(fromEnv) && !fromEnv, "encodeBatch ini=0 must override default");
      require(EncodeBatchOpt::envOrIniProfileMarkers(fromEnv) && !fromEnv, "encodeProfileMarkers ini=1 must override default");

      ::setenv("OPENGOTHIC_ENCODE_BATCH", "1", 1);
      ::setenv("OPENGOTHIC_ENCODE_PROFILE_MARKERS", "0", 1);
      require(EncodeBatchOpt::envOrIniBatch(fromEnv) && fromEnv, "OPENGOTHIC_ENCODE_BATCH env must override ini");
      require(!EncodeBatchOpt::envOrIniProfileMarkers(fromEnv) && fromEnv,
              "OPENGOTHIC_ENCODE_PROFILE_MARKERS env must override ini");

      ::setenv("OPENGOTHIC_ENCODE_BATCH", "invalid", 1);
      ::setenv("OPENGOTHIC_ENCODE_PROFILE_MARKERS", "invalid", 1);
      require(!EncodeBatchOpt::envOrIniBatch(fromEnv) && !fromEnv,
              "invalid OPENGOTHIC_ENCODE_BATCH env must fall back to ini");
      require(EncodeBatchOpt::envOrIniProfileMarkers(fromEnv) && !fromEnv,
              "invalid OPENGOTHIC_ENCODE_PROFILE_MARKERS env must fall back to ini");

      ::unsetenv("OPENGOTHIC_ENCODE_BATCH");
      ::unsetenv("OPENGOTHIC_ENCODE_PROFILE_MARKERS");
      ::Settings::setS("INTERNAL", "encodeBatch", "invalid");
      ::Settings::setS("INTERNAL", "encodeProfileMarkers", "invalid");
      require(EncodeBatchOpt::envOrIniBatch(fromEnv) && !fromEnv, "invalid encodeBatch ini must fall back to default true");
      require(!EncodeBatchOpt::envOrIniProfileMarkers(fromEnv) && !fromEnv,
              "invalid encodeProfileMarkers ini must fall back to default false");
    }

    // PipeSortKey & effAlpha contracts.
    require(EncodeBatchOpt::effAlpha(EncodeBatchOpt::AlphaSolid, true) == EncodeBatchOpt::AlphaGhost &&
            EncodeBatchOpt::effAlpha(EncodeBatchOpt::AlphaTransparent, true) == EncodeBatchOpt::AlphaGhost &&
            EncodeBatchOpt::effAlpha(EncodeBatchOpt::AlphaAlphaTest, false) == EncodeBatchOpt::AlphaAlphaTest,
            "effAlpha must prioritize isGhost -> AlphaGhost");
    require(EncodeBatchOpt::normalizeDrawType(EncodeBatchOpt::DrawTypeStatic) == EncodeBatchOpt::DrawTypeMovable &&
            EncodeBatchOpt::normalizeDrawType(EncodeBatchOpt::DrawTypeLandscape) == EncodeBatchOpt::DrawTypeLandscape,
            "normalizeDrawType must fold Static into Movable");

    const uint32_t kStaticBl = EncodeBatchOpt::pipeSortKey(
      EncodeBatchOpt::AlphaSolid, true, EncodeBatchOpt::normalizeDrawType(EncodeBatchOpt::DrawTypeStatic),
      EncodeBatchOpt::BoughNone, false, false, false);
    const uint32_t kMovableBl = EncodeBatchOpt::pipeSortKey(
      EncodeBatchOpt::AlphaSolid, true, EncodeBatchOpt::normalizeDrawType(EncodeBatchOpt::DrawTypeMovable),
      EncodeBatchOpt::BoughNone, false, false, false);
    const uint32_t kMovableNonBl = EncodeBatchOpt::pipeSortKey(
      EncodeBatchOpt::AlphaSolid, false, EncodeBatchOpt::normalizeDrawType(EncodeBatchOpt::DrawTypeMovable),
      EncodeBatchOpt::BoughNone, false, false, false);
    const uint32_t kGhostFromSolid = EncodeBatchOpt::pipeSortKey(
      EncodeBatchOpt::effAlpha(EncodeBatchOpt::AlphaSolid, true), true, EncodeBatchOpt::DrawTypeMovable,
      EncodeBatchOpt::BoughNone, false, false, false);
    require(kStaticBl == kMovableBl, "Static and Movable with matching traits must share pipeSortKey");
    require(kStaticBl < kMovableNonBl, "bindless pipeSortKey must sort before !bindless");
    require((kGhostFromSolid >> 24u) == EncodeBatchOpt::AlphaGhost,
            "pipeSortKey for ghosted Solid must carry AlphaGhost effective alpha");

    // buildBakedDrawTable contract.
    auto makeInput = [&](uint32_t cmdId, uint8_t alpha, uint8_t type, bool bindless, uint32_t bucketId,
                         uint32_t key, uint32_t maxPayload, uintptr_t pMain, uintptr_t pShadow = 0,
                         uintptr_t pVsm = 0, uintptr_t pHiZ = 0, uintptr_t pHistG = 0,
                         uintptr_t pHistD = 0, uintptr_t pHistV = 0) {
      EncodeBatchOpt::BakedDrawInput in {};
      in.pMain           = pMain;
      in.pShadow         = pShadow;
      in.pVsm            = pVsm;
      in.pHiZ            = pHiZ;
      in.pHistoryGBuffer = pHistG;
      in.pHistoryDepth   = pHistD;
      in.pHistoryVerify  = pHistV;
      in.cmdId           = cmdId;
      in.firstPayload    = cmdId * 10u;
      in.maxPayload      = maxPayload;
      in.bucketId        = bindless ? 0xFFFFFFFFu : bucketId;
      in.pipeSortKey     = key;
      in.type            = type;
      in.alpha           = alpha;
      in.flags           = bindless ? EncodeBatchOpt::FlagBindless : 0u;
      return in;
      };

    const std::vector<EncodeBatchOpt::BakedDrawInput> inputs = {
      // Excluded everywhere because maxPayload == 0:
      makeInput(0u, EncodeBatchOpt::AlphaSolid, EncodeBatchOpt::DrawTypeStatic, true, 0u, 100u, 0u,
                0x1001u, 0x2001u, 0x3001u, 0x4001u, 0x5001u, 0x6001u, 0x7001u),
      // Excluded from main/hiZ where pso == 0, included in shadow/vsm:
      makeInput(1u, EncodeBatchOpt::AlphaSolid, EncodeBatchOpt::DrawTypeMovable, true, 0u, 110u, 4u,
                0u, 0x2002u, 0x3002u, 0x4002u /*Movable excluded from HiZ!*/, 0x5002u, 0u, 0x7002u),
      // !bindless Solid (bucket 5, then bucket 2) interleaved with bindless Solid:
      makeInput(2u, EncodeBatchOpt::AlphaSolid, EncodeBatchOpt::DrawTypeStatic, false, 5u, 300u, 8u,
                0x1003u, 0x2003u, 0x3003u, 0x4003u, 0x5003u, 0x6003u, 0x7003u),
      makeInput(3u, EncodeBatchOpt::AlphaSolid, EncodeBatchOpt::DrawTypeLandscape, true, 0u, 200u, 6u,
                0x1004u, 0x2004u, 0x3004u, 0x4004u, 0x5004u, 0x6004u, 0u),
      makeInput(4u, EncodeBatchOpt::AlphaSolid, EncodeBatchOpt::DrawTypeStatic, false, 2u, 300u, 5u,
                0x1005u, 0x2005u, 0x3005u, 0x4005u, 0x5005u, 0x6005u, 0x7005u),
      makeInput(5u, EncodeBatchOpt::AlphaSolid, EncodeBatchOpt::DrawTypeStatic, true, 0u, 150u, 3u,
                0x1006u, 0u, 0x3006u, 0x4006u, 0u, 0x6006u, 0x7006u),
      // AlphaTest interleaved bindless + !bindless:
      makeInput(6u, EncodeBatchOpt::AlphaAlphaTest, EncodeBatchOpt::DrawTypeStatic, false, 7u, 500u, 2u,
                0x1007u, 0x2007u, 0x3007u, 0x4007u, 0x5007u, 0x6007u, 0x7007u),
      makeInput(7u, EncodeBatchOpt::AlphaAlphaTest, EncodeBatchOpt::DrawTypeStatic, true, 0u, 400u, 9u,
                0x1008u, 0x2008u, 0x3008u, 0x4008u, 0x5008u, 0x6008u, 0x7008u),
      // Water, Multiply, Multiply2 (grouped by (!bindless, pipeSortKey, bucketId, cmdId)):
      makeInput(8u,  EncodeBatchOpt::AlphaWater,     EncodeBatchOpt::DrawTypeStatic, false, 3u, 610u, 1u, 0x1009u, 0u, 0u, 0x4009u),
      makeInput(9u,  EncodeBatchOpt::AlphaWater,     EncodeBatchOpt::DrawTypeStatic, true,  0u, 600u, 1u, 0x100Au),
      makeInput(10u, EncodeBatchOpt::AlphaMultiply,  EncodeBatchOpt::DrawTypeStatic, false, 9u, 710u, 1u, 0x100Bu),
      makeInput(11u, EncodeBatchOpt::AlphaMultiply,  EncodeBatchOpt::DrawTypeStatic, true,  0u, 700u, 1u, 0x100Cu),
      makeInput(12u, EncodeBatchOpt::AlphaMultiply2, EncodeBatchOpt::DrawTypeStatic, false, 4u, 810u, 1u, 0x100Du),
      makeInput(13u, EncodeBatchOpt::AlphaMultiply2, EncodeBatchOpt::DrawTypeStatic, true,  0u, 800u, 1u, 0x100Eu),
      // Transparent, AdditiveLight, Ghost MUST strictly preserve relative cmdId order even when keys/bindless invert!
      makeInput(14u, EncodeBatchOpt::AlphaTransparent,   EncodeBatchOpt::DrawTypeStatic, false, 9u, 999u, 1u, 0x100Fu),
      makeInput(15u, EncodeBatchOpt::AlphaTransparent,   EncodeBatchOpt::DrawTypeStatic, true,  0u, 100u, 1u, 0x1010u),
      makeInput(16u, EncodeBatchOpt::AlphaTransparent,   EncodeBatchOpt::DrawTypeStatic, false, 1u, 500u, 1u, 0x1011u),
      makeInput(17u, EncodeBatchOpt::AlphaAdditiveLight, EncodeBatchOpt::DrawTypeStatic, false, 8u, 999u, 1u, 0x1012u),
      makeInput(18u, EncodeBatchOpt::AlphaAdditiveLight, EncodeBatchOpt::DrawTypeStatic, true,  0u, 100u, 1u, 0x1013u),
      makeInput(19u, EncodeBatchOpt::AlphaGhost,         EncodeBatchOpt::DrawTypeStatic, false, 6u, 999u, 1u, 0x1014u),
      makeInput(20u, EncodeBatchOpt::AlphaGhost,         EncodeBatchOpt::DrawTypeStatic, true,  0u, 100u, 1u, 0x1015u),
      };

    const auto tblNoHist = EncodeBatchOpt::buildBakedDrawTable(inputs, false);
    require(tblNoHist.historyDraws.empty(), "includeHistory=false must keep historyDraws empty");

    const auto tbl = EncodeBatchOpt::buildBakedDrawTable(inputs, true);
    for(const auto& e : tbl.vsmDraws)     require(e.maxPayload > 0u && e.psoId != 0, "vsmDraws excludes 0 payload/pso");
    for(const auto& e : tbl.hiZDraws)     require(e.maxPayload > 0u && e.psoId != 0, "hiZDraws excludes 0 payload/pso");
    for(const auto& e : tbl.shadowDraws)  require(e.maxPayload > 0u && e.psoId != 0, "shadowDraws excludes 0 payload/pso");
    for(const auto& e : tbl.mainDraws)    require(e.maxPayload > 0u && e.psoId != 0, "mainDraws excludes 0 payload/pso");
    for(const auto& e : tbl.historyDraws) require(e.maxPayload > 0u && e.psoId != 0, "historyDraws excludes 0 payload/pso");

    auto checkSliceCmds = [&](const std::vector<EncodeBatchOpt::BakedDrawEntry>& vec, EncodeBatchOpt::BakedSlice sl,
                              std::initializer_list<uint32_t> expected) {
      std::vector<uint32_t> got;
      for(uint32_t i = 0u; i < sl.count; ++i)
        got.push_back(vec[sl.begin + i].cmdId);
      require(got == std::vector<uint32_t>(expected), "BakedDrawTable slice cmdId ordering mismatch");
      };
    // Solid: bindless key 150 (5), bindless key 200 (3), !bindless key 300 bucket 2 (4), !bindless key 300 bucket 5 (2); cmd 0 & 1 excluded.
    checkSliceCmds(tbl.mainDraws, tbl.mainSlices[EncodeBatchOpt::AlphaSolid],         {5u, 3u, 4u, 2u});
    checkSliceCmds(tbl.mainDraws, tbl.mainSlices[EncodeBatchOpt::AlphaAlphaTest],     {7u, 6u});
    checkSliceCmds(tbl.mainDraws, tbl.mainSlices[EncodeBatchOpt::AlphaWater],         {9u, 8u});
    checkSliceCmds(tbl.mainDraws, tbl.mainSlices[EncodeBatchOpt::AlphaMultiply],      {11u, 10u});
    checkSliceCmds(tbl.mainDraws, tbl.mainSlices[EncodeBatchOpt::AlphaMultiply2],     {13u, 12u});
    // Order-preserving blended passes:
    checkSliceCmds(tbl.mainDraws, tbl.mainSlices[EncodeBatchOpt::AlphaTransparent],   {14u, 15u, 16u});
    checkSliceCmds(tbl.mainDraws, tbl.mainSlices[EncodeBatchOpt::AlphaAdditiveLight], {17u, 18u});
    checkSliceCmds(tbl.mainDraws, tbl.mainSlices[EncodeBatchOpt::AlphaGhost],         {19u, 20u});

    // HiZ: only Landscape/Static + Solid/AlphaTest (excludes cmd 0 maxPayload==0, cmd 1 Movable, cmd 8 Water).
    {
      std::vector<uint32_t> hiZCmds;
      for(const auto& e : tbl.hiZDraws)
        hiZCmds.push_back(e.cmdId);
      require((hiZCmds == std::vector<uint32_t>{5u, 3u, 4u, 2u, 7u, 6u}),
              "hiZDraws must filter to Landscape/Static Solid/AlphaTest and group cleanly");
    }

    // historySlices[3][2]: (HistoryGBuffer, HistoryDepth, HistoryDepthVerify) x (Solid, AlphaTest).
    checkSliceCmds(tbl.historyDraws, tbl.historySlices[0][0], {1u, 3u, 4u, 2u}); // GBuffer Solid (cmd 5 has pHistG==0)
    checkSliceCmds(tbl.historyDraws, tbl.historySlices[0][1], {7u, 6u});         // GBuffer AlphaTest
    checkSliceCmds(tbl.historyDraws, tbl.historySlices[1][0], {5u, 3u, 4u, 2u}); // Depth Solid (cmd 1 has pHistD==0)
    checkSliceCmds(tbl.historyDraws, tbl.historySlices[1][1], {7u, 6u});         // Depth AlphaTest
    checkSliceCmds(tbl.historyDraws, tbl.historySlices[2][0], {1u, 5u, 4u, 2u}); // Verify Solid (cmd 3 has pHistV==0)
    checkSliceCmds(tbl.historyDraws, tbl.historySlices[2][1], {7u, 6u});         // Verify AlphaTest

    // DrawBindStateModel !bindless <-> bindless transition & pipeline dedup contract.
    {
      EncodeBatchOpt::DrawBindStateModel st;
      require(st.bindPipeline(0x100u) && !st.bindPipeline(0x100u) && st.bindPipeline(0x200u) && st.bindPipeline(0u),
              "DrawBindStateModel::bindPipeline must deduplicate non-zero pipelines only");

      st.bindlessGeoBound = true;
      st.bindlessTexBound = true;
      st.bindlessMapsBound = true;
      st.enterBindfull();
      require(!st.bindlessGeoBound && !st.bindlessTexBound && !st.bindlessMapsBound,
              "entering !bindless must reset all bindless bound flags");

      require(st.bindBucketGeo(7u) && !st.bindBucketGeo(7u) && st.bindBucketGeo(8u),
              "bindBucketGeo must deduplicate consecutive identical bucketId");
      require(st.bindDiffuse(0xAAu) && !st.bindDiffuse(0xAAu) && st.bindDiffuse(0u) && st.bindDiffuse(0xAAu),
              "bindDiffuse must deduplicate identical non-zero textures");
      require(st.bindSampler(false) && !st.bindSampler(false) && st.bindSampler(true),
              "bindSampler must deduplicate matching shadow/main sampler state");

      st.enterBindless();
      require(st.boundBucketId == 0xFFFFFFFFu && st.boundDiffuseId == 0u && st.boundSamplerIsShadow == -1,
              "entering bindless must reset !bindless bucket/diffuse/sampler cache");
      require(st.bindBucketGeo(8u) && st.bindDiffuse(0xAAu) && st.bindSampler(true),
              "returning to !bindless after bindless must rebind bucket, diffuse, and sampler");

      st.markWaterfallBound();
      st.markTreePoseBound();
      require(st.treePoseBound && !st.landscapeBound && !st.bindlessMorphBound,
              "markTreePoseBound must clear aliased slots");
      st.markLandscapeBound();
      require(st.landscapeBound && !st.waterfallBound && !st.treePoseBound,
              "markLandscapeBound must clear waterfallBound and treePoseBound");
      st.bindlessMapsBound = true;
      st.riverBound = true;
      st.markBindfullMapsBound();
      require(!st.bindlessMapsBound && !st.riverBound,
              "markBindfullMapsBound must clear bindlessMapsBound and aliased riverBound");
    }

    // PfxPassMask & PfxBindStateModel / evaluatePfxBind contract.
    {
      using M = EncodeBatchOpt::PfxPassMask;
      M mask = M::None;
      require(!EncodeBatchOpt::hasPfxPass(mask, M::Gbuf) && !EncodeBatchOpt::hasPfxPass(mask, M::Translucent),
              "empty PfxPassMask must report no active passes");
      mask |= M::Gbuf;
      mask |= M::Haze;
      require(EncodeBatchOpt::hasPfxPass(mask, M::Gbuf) && EncodeBatchOpt::hasPfxPass(mask, M::Haze) &&
              !EncodeBatchOpt::hasPfxPass(mask, M::Multiply),
              "PfxPassMask bitwise flags must isolate active passes cleanly");

      EncodeBatchOpt::PfxBindStateModel pst;
      const auto s1 = EncodeBatchOpt::evaluatePfxBind(pst, 0x11u, EncodeBatchOpt::AlphaSolid, true, false, 1u, false);
      require(s1.bindCommon && s1.bindDiffuse && s1.bindSampler && s1.bindPso && s1.bindPfx && !s1.pushData &&
              !s1.bindShadow && !s1.bindSceneClr && !s1.bindGDepthMirror && !s1.bindGDepthClamp && !s1.bindFog,
              "first PFX Solid draw must bind common/diffuse/sampler/pso/L_Pfx");

      const auto s2 = EncodeBatchOpt::evaluatePfxBind(pst, 0x11u, EncodeBatchOpt::AlphaSolid, true, false, 1u, false);
      require(!s2.bindCommon && !s2.bindDiffuse && !s2.bindSampler && !s2.bindPso && s2.bindPfx && !s2.pushData,
              "second identical PFX Solid draw must skip common/diffuse/sampler/pso while ALWAYS binding L_Pfx");

      const auto sSh = EncodeBatchOpt::evaluatePfxBind(pst, 0x22u, EncodeBatchOpt::AlphaAlphaTest, false, true, 1u, false);
      require(!sSh.bindDiffuse && sSh.bindSampler && sSh.bindPso && sSh.bindPfx && !sSh.pushData,
              "shadow AlphaTest draw must switch sampler while reusing identical diffuseId");

      const auto sGh1 = EncodeBatchOpt::evaluatePfxBind(pst, 0x33u, EncodeBatchOpt::AlphaGhost, true, false, 2u, false);
      require(sGh1.bindSceneClr && pst.sceneClrKind == 1u && sGh1.bindGDepthMirror && !sGh1.bindGDepthClamp &&
              sGh1.bindFog && sGh1.bindDiffuse && sGh1.bindSampler && sGh1.bindPso && sGh1.bindPfx && sGh1.pushData,
              "PFX Ghost non-haze must bind sceneColor (slot 12), GDepth MirroredRepeat, fog, L_Pfx, and pushData");

      const auto sGh2 = EncodeBatchOpt::evaluatePfxBind(pst, 0x33u, EncodeBatchOpt::AlphaGhost, true, false, 2u, false);
      require(!sGh2.bindSceneClr && !sGh2.bindGDepthMirror && !sGh2.bindFog && !sGh2.bindDiffuse && !sGh2.bindPso &&
              sGh2.bindPfx && sGh2.pushData,
              "repeated PFX Ghost must never cache L_Pfx or pushData");

      const auto sHz = EncodeBatchOpt::evaluatePfxBind(pst, 0x34u, EncodeBatchOpt::AlphaGhost, true, false, 2u, true);
      require(sHz.bindSceneClr && pst.sceneClrKind == 2u && !sHz.bindGDepthMirror && sHz.bindPso && sHz.bindPfx && sHz.pushData,
              "PFX Haze must switch slot 12 from sceneColor (1) to sceneHaze (2)");

      const auto sGh3 = EncodeBatchOpt::evaluatePfxBind(pst, 0x33u, EncodeBatchOpt::AlphaGhost, true, false, 2u, false);
      require(sGh3.bindSceneClr && pst.sceneClrKind == 1u && sGh3.bindPfx && sGh3.pushData,
              "returning from PFX Haze to Ghost must rebind sceneColor on slot 12");

      const auto sTr = EncodeBatchOpt::evaluatePfxBind(pst, 0x44u, EncodeBatchOpt::AlphaTransparent, true, false, 3u, false);
      require(sTr.bindShadow && sTr.bindIrradiance && pst.irradianceBound && sTr.bindGDepthClamp && !sTr.bindGDepthMirror &&
              pst.gDepthClampKind == 2u && !sTr.bindFog && sTr.bindDiffuse && sTr.bindPso && sTr.bindPfx && sTr.pushData,
              "PFX Transparent after Ghost must switch L_GDepth to ClampToEdge and bind shadow + irradiance");

      const auto sTr2 = EncodeBatchOpt::evaluatePfxBind(pst, 0x44u, EncodeBatchOpt::AlphaTransparent, true, false, 3u, false);
      require(!sTr2.bindShadow && !sTr2.bindIrradiance && !sTr2.bindGDepthClamp && !sTr2.bindDiffuse && !sTr2.bindPso &&
              sTr2.bindPfx && sTr2.pushData,
              "second identical PFX Transparent draw must reuse shadow and irradiance bindings");

      const auto sAdd = EncodeBatchOpt::evaluatePfxBind(pst, 0x55u, EncodeBatchOpt::AlphaAdditiveLight, true, false, 3u, false);
      require(!sAdd.bindGDepthClamp && !sAdd.bindShadow && !sAdd.bindIrradiance && !sAdd.bindDiffuse &&
              sAdd.bindPso && sAdd.bindPfx && sAdd.pushData,
              "PFX AdditiveLight after Transparent reuses ClampToEdge GDepth and diffuseId while keeping L_Pfx + pushData");

      const auto sGh4 = EncodeBatchOpt::evaluatePfxBind(pst, 0x33u, EncodeBatchOpt::AlphaGhost, true, false, 0u, false);
      require(sGh4.bindGDepthMirror && pst.gDepthClampKind == 1u && sGh4.bindDiffuse && sGh4.bindPfx && sGh4.pushData,
              "returning to Ghost after Transparent/AdditiveLight must rebind L_GDepth MirroredRepeat and zero diffuseId");
    }
  }

  // 11. Stage 6.5b ClusterPagePool assetPageRanges_ upper_bound lookup & 64-bit feedback word scan contracts.
  {
    // 11a. assetPageRanges_ std::upper_bound lookup edge cases (0-page asset, unregistered hole, valid pages) vs linear scan.
    struct MockAsset {
      bool     alive           = false;
      uint32_t pageTableOffset = 0u;
      uint32_t pageCount       = 0u;
      };
    struct MockRange {
      uint32_t globalEnd = 0u;
      uint32_t assetId   = 0u;
      };
    std::vector<MockAsset> assets;
    std::vector<MockRange> ranges;
    uint32_t nextOffset = 0u;
    auto regMock = [&](uint32_t pageCount) -> uint32_t {
      const uint32_t id = uint32_t(assets.size());
      assets.push_back({true, nextOffset, pageCount});
      if(pageCount > 0u)
        ranges.push_back({nextOffset + pageCount, id});
      nextOffset += pageCount;
      return id;
      };
    auto unregMock = [&](uint32_t id) {
      if(id < assets.size())
        assets[id].alive = false;
      };

    auto lookupLinear = [&](uint32_t gid, uint32_t& outLocal) -> const MockAsset* {
      for(const auto& a : assets) {
        if(!a.alive)
          continue;
        if(gid >= a.pageTableOffset && gid < a.pageTableOffset + a.pageCount) {
          outLocal = gid - a.pageTableOffset;
          return &a;
          }
        }
      return nullptr;
      };
    auto lookupUpperBound = [&](uint32_t gid, uint32_t& outLocal) -> const MockAsset* {
      const auto it = std::upper_bound(ranges.begin(), ranges.end(), gid,
                                       [](uint32_t val, const MockRange& r) { return val < r.globalEnd; });
      if(it == ranges.end())
        return nullptr;
      const auto& a = assets[it->assetId];
      if(!a.alive || gid < a.pageTableOffset)
        return nullptr;
      outLocal = gid - a.pageTableOffset;
      return &a;
      };

    // Empty ranges + 0-page-only registration must cleanly return nullptr.
    {
      uint32_t lLin = 0u, lUb = 0u;
      require(lookupUpperBound(0u, lUb) == nullptr && lookupLinear(0u, lLin) == nullptr,
              "empty assetPageRanges_ must return nullptr");
      (void)regMock(0u); // 0-page asset only
      require(ranges.empty() && lookupUpperBound(0u, lUb) == nullptr && lookupLinear(0u, lLin) == nullptr,
              "0-page asset must be skipped from assetPageRanges_ and return nullptr");
    }

    const uint32_t a0 = regMock(3u); // [0..3)
    const uint32_t a1 = regMock(0u); // 0-page at offset 3
    const uint32_t a2 = regMock(4u); // [3..7) -> will unregister (hole)
    const uint32_t a3 = regMock(2u); // [7..9)
    const uint32_t a4 = regMock(0u); // 0-page at offset 9
    const uint32_t a5 = regMock(1u); // [9..10)
    const uint32_t a6 = regMock(3u); // [10..13) -> will unregister (trailing hole)
    (void)a1; (void)a4;
    unregMock(a2);
    unregMock(a6);

    for(uint32_t gid : {0u, 1u, 2u, 3u, 4u, 5u, 6u, 7u, 8u, 9u, 10u, 11u, 12u, 13u, 64u, 0xFFFFFFFFu}) {
      uint32_t locLin = 0xDEADu, locUb = 0xBEEFu;
      const auto* rLin = lookupLinear(gid, locLin);
      const auto* rUb  = lookupUpperBound(gid, locUb);
      require(rUb == rLin, "assetPageRanges_ upper_bound must match linear scan across 0-page assets and unregistered holes");
      if(rLin != nullptr)
        require(locUb == locLin, "local page offset from upper_bound must match linear scan");
      if(gid < 3u)
        require(rUb == &assets[a0] && locUb == gid, "gid [0..2] must resolve to asset 0");
      else if(gid < 7u)
        require(rUb == nullptr, "unregistered hole [3..6] must return nullptr, never match asset 3");
      else if(gid < 9u)
        require(rUb == &assets[a3] && locUb == gid - 7u, "gid [7..8] must resolve to asset 3");
      else if(gid == 9u)
        require(rUb == &assets[a5] && locUb == 0u, "gid 9 after 0-page asset 4 must resolve to asset 5");
      else
        require(rUb == nullptr, "trailing unregistered hole / out-of-bounds gid must return nullptr");
      }

    // Real ClusterPagePool 0-page asset registration + release must keep stats clean.
    {
      auto& pool = ClusterPagePool::inst();
      const auto before = pool.stats();
      MeshClusterLod::PagedMetadata emptyMeta;
      emptyMeta.clusterCount = 0u;
      auto hZero = pool.registerAsset(std::move(emptyMeta), {});
      require(hZero != nullptr && hZero->pageCount == 0u,
              "ClusterPagePool::registerAsset must handle 0-page metadata cleanly");
      const auto after = pool.stats();
      require(after.residentPages == before.residentPages && after.rootPages == before.rootPages,
              "0-page asset registration must not alter resident/root page counts");
    }

    // 11b. 64-bit word scan parity over feedback buffer with odd readCount tail.
    {
      auto runScanCompare = [&](const std::vector<uint32_t>& words, const std::vector<bool>& resident) {
        std::vector<uint32_t> touchScalar, touchChunked;
        std::vector<std::pair<uint32_t, uint32_t>> reqScalar, reqChunked;

        auto proc = [&](uint32_t gid, uint32_t w,
                        std::vector<uint32_t>& touches, std::vector<std::pair<uint32_t, uint32_t>>& reqs) {
          if((w & 0x80000000u) != 0u)
            touches.push_back(gid);
          const uint32_t prio = w & 0x7FFFFFFFu;
          if(prio > 0u && (gid >= resident.size() || !resident[gid]))
            reqs.emplace_back(prio, gid);
          };

        const uint32_t readCount = uint32_t(words.size());
        for(uint32_t gid = 0u; gid < readCount; ++gid) {
          const uint32_t w = words[gid];
          if(w != 0u)
            proc(gid, w, touchScalar, reqScalar);
          }

        uint32_t gid = 0u;
        for(; gid + 1u < readCount; gid += 2u) {
          uint64_t w64 = 0u;
          std::memcpy(&w64, &words[gid], sizeof(w64));
          if(w64 == 0u)
            continue;
          if(words[gid] != 0u)
            proc(gid, words[gid], touchChunked, reqChunked);
          if(words[gid + 1u] != 0u)
            proc(gid + 1u, words[gid + 1u], touchChunked, reqChunked);
          }
        for(; gid < readCount; ++gid) {
          const uint32_t w = words[gid];
          if(w != 0u)
            proc(gid, w, touchChunked, reqChunked);
          }

        require(touchChunked == touchScalar && reqChunked == reqScalar,
                "64-bit chunked feedback scan with odd tail must match scalar scan bit-for-bit");
        };

      for(uint32_t n : {0u, 1u, 2u, 3u, 4u, 7u, 8u, 13u, 15u}) {
        // Case A: all zero
        runScanCompare(std::vector<uint32_t>(n, 0u), std::vector<bool>(n, false));
        // Case B: only odd tail non-zero (touch + prio)
        if(n > 0u) {
          std::vector<uint32_t> tailOnly(n, 0u);
          tailOnly[n - 1u] = 0x8000002Au;
          runScanCompare(tailOnly, std::vector<bool>(n, false));
          }
        // Case C: mixed low-only, high-only, both-words, touch-only, resident, and odd tail
        std::vector<uint32_t> mixed(n, 0u);
        std::vector<bool>     res(n, false);
        for(uint32_t i = 0u; i < n; ++i) {
          res[i] = (i % 5u == 0u);
          if(i % 4u == 1u)
            mixed[i] = 0x80000000u; // touch only (prio=0)
          else if(i % 3u == 2u || i + 1u == n)
            mixed[i] = ((i & 1u) ? 0x80000000u : 0u) | (100u + i);
          }
        runScanCompare(mixed, res);
        }
    }
  }

  // 12. Stage 7.1 Phase7Opt switches, Grass Gauss-Legendre quadrature & MotionBlur tapPairs contracts.
  {
    require(Phase7Opt::grassOptEnabled() &&
            Phase7Opt::vsmSunEarlyOutEnabled() && Phase7Opt::motionBlurAdaptiveEnabled(),
            "Stage 7.1 optimizations must default ON");
    Phase7Opt::setGrassOptOverride(false);
    Phase7Opt::setVsmSunEarlyOutOverride(false);
    Phase7Opt::setMotionBlurAdaptiveOverride(false);
    require(!Phase7Opt::grassOptEnabled() &&
            !Phase7Opt::vsmSunEarlyOutEnabled() && !Phase7Opt::motionBlurAdaptiveEnabled(),
            "Stage 7.1 overrides must disable each flag independently");
    Phase7Opt::setGrassOptOverride(std::nullopt);
    Phase7Opt::setVsmSunEarlyOutOverride(std::nullopt);
    Phase7Opt::setMotionBlurAdaptiveOverride(std::nullopt);

    // 7.1b Grass 3-point Gauss-Legendre quadrature vs 12-step midpoint Riemann sum for k=5..12 (height=30 cm).
    auto bladeDirCpu = [](float ax, float bx, float cx, float droop, float u) -> Tempest::Vec3 {
      const float vx = ax + (bx + cx * u) * u;
      const float r  = std::abs(vx);
      const float ang = std::min(std::atan(r) + droop * u * (0.45f + 0.55f * u), 1.66f);
      const float hd  = (vx >= 0.f) ? 1.f : -1.f;
      return {hd * std::sin(ang), std::cos(ang), 0.f};
      };
    float maxSmoothErrCm = 0.f, maxDroopErrCm = 0.f;
    for(float droop : {0.15f, 0.55f, 0.93f}) {
      for(int k = 5; k <= 12; ++k) {
        const int n = 12;
        const float h = 30.f;
        Tempest::Vec3 ref(0.f, 0.f, 0.f);
        const float step = 1.f / float(n);
        for(int i = 0; i < k; ++i)
          ref += bladeDirCpu(0.18f, 0.55f, 0.42f, droop, (float(i) + 0.5f) * step);
        ref *= (h * step);

        const float tEnd  = float(k) / float(n);
        const float halfT = 0.5f * tEnd;
        const float off   = halfT * 0.7745966692f;
        const Tempest::Vec3 gl3 = (bladeDirCpu(0.18f, 0.55f, 0.42f, droop, halfT - off) * 5.f +
                                   bladeDirCpu(0.18f, 0.55f, 0.42f, droop, halfT)       * 8.f +
                                   bladeDirCpu(0.18f, 0.55f, 0.42f, droop, halfT + off) * 5.f) *
                                  (h * tEnd * (1.f / 18.f));
        const float err = (gl3 - ref).length();
        if(droop <= 0.55f)
          maxSmoothErrCm = std::max(maxSmoothErrCm, err);
        maxDroopErrCm = std::max(maxDroopErrCm, err);
        }
      }
    require(maxSmoothErrCm < 0.02f && maxDroopErrCm < 0.15f,
            "Stage 7.1b 3-point Gauss-Legendre bladePoint error must be < 0.02 cm (smooth) and < 0.15 cm (max droop)");

    // 7.1d Adaptive MotionBlur tapPairs scaling contract.
    auto tapPairsOf = [](float spd) {
      return std::clamp(int(std::ceil(spd * 0.5f)), 2, 8);
      };
    require(tapPairsOf(0.6f) == 2 && tapPairsOf(4.0f) == 2 &&
            tapPairsOf(6.0f) == 3 && tapPairsOf(10.0f) == 5 &&
            tapPairsOf(16.0f) == 8 && tapPairsOf(40.0f) == 8,
            "Stage 7.1d adaptive MotionBlur tapPairs scaling must match Nyquist curve");
  }
  }

void runSwitchCheck(const Fixture& fx, std::string_view mode) {
  fx.mount();
  fx.setMeshes(R"({"OWN_PROP":{"glb":"prop/grid.glb","impostor":{)"
               R"("albedo":"prop/atlas-albedo.dds","surface":"prop/atlas-surface.dds","orm":"prop/atlas-orm.dds","px":48}}})");
  if(mode=="impostors-off") {
    ::setenv("OPENGOTHIC_IMPOSTORS", "0", 1);
    Resources resources;
    const auto* proto = Resources::loadMesh("own_prop.3ds");
    require(proto!=nullptr && proto->attach.size()==1, "own_prop.3ds must load with OPENGOTHIC_IMPOSTORS=0");
    const auto& mesh = proto->attach[0];
    require((!mesh.clusterLevels.empty() || mesh.pagedAsset!=nullptr) && mesh.impostor.px==0.f,
            "OPENGOTHIC_IMPOSTORS=0 must disable top-level impostor while keeping .clod");
    return;
    }
  if(mode=="levels-off") {
    ::setenv("OPENGOTHIC_MESH_LEVELS", "0", 1);
    Resources resources;
    const auto* proto = Resources::loadMesh("own_prop.3ds");
    require(proto!=nullptr && proto->attach.size()==1, "own_prop.3ds must load with OPENGOTHIC_MESH_LEVELS=0");
    const auto& mesh = proto->attach[0];
    require((!mesh.clusterLevels.empty() || mesh.pagedAsset!=nullptr) && mesh.impostor.px==48.f,
            "OPENGOTHIC_MESH_LEVELS=0 must keep top-level impostor and .clod active");
    return;
    }
  throw std::runtime_error("unknown --check-switch mode: " + std::string(mode));
  }

void runGpuTest(const Fixture& fx) {
  fx.mount();
  fx.setMeshes(R"({"OWN_PROP":{"glb":"prop/grid.glb","impostor":{)"
               R"("albedo":"prop/atlas-albedo.dds","surface":"prop/atlas-surface.dds","orm":"prop/atlas-orm.dds","px":48}},)"
               R"("OWN_STANDALONE":{"glb":"prop/standalone.glb","impostor":{)"
               R"("albedo":"prop/atlas-albedo.dds","surface":"prop/atlas-surface.dds","orm":"prop/atlas-orm.dds","px":48}},)"
               R"("OWN_WIN_PROP":{"glb":"prop/grid-win.glb","impostor":{)"
               R"("albedo":"prop/atlas-albedo.dds","surface":"prop/atlas-surface.dds","orm":"prop/atlas-orm.dds","px":48}},)"
               R"("OWN_DISP_BLOCK":{"glb":"prop/disp-block.glb"},)"
               R"("OWN_TREE_RIG":{"glb":"prop/tree-rig.glb"},)"
               R"("OWN_ATEST_1S":{"glb":"prop/atest-1s.glb"},)"
               R"("OWN_ATEST_2S":{"glb":"prop/atest-2s.glb"},)"
               R"("OWN_ATEST_MIP":{"glb":"prop/atest-mip.glb"},)"
               R"("OWN_TREE_ATEST_IMP":{"glb":"prop/tree-atest-imp.glb","impostor":{)"
               R"("albedo":"prop/atlas-albedo.dds","surface":"prop/atlas-surface.dds","orm":"prop/atlas-orm.dds","px":48}}})");

#if defined(__APPLE__)
  Tempest::MetalApi api;
#else
  Tempest::VulkanApi api;
#endif
  Tempest::Device device(api);
  Resources resources(device, Resources::Audio::Off);
  platform::Services services(fx.root / "game");

  // Verify GPU-side material rejection for emissive/window materials while preserving .clod.
  {
    const auto* winProto = Resources::loadMesh("own_win_prop.3ds");
    require(winProto!=nullptr && winProto->attach.size()==1, "own_win_prop.3ds must load with window material");
    const auto& winMesh = winProto->attach[0];
    require((!winMesh.clusterLevels.empty() || winMesh.pagedAsset!=nullptr) && winMesh.impostor.px==0.f,
            "emissive/window material must reject top-level impostor while keeping .clod");
  }

  {
  WorldView view(std::pair{Tempest::Vec3{-1000, -100, -1000}, Tempest::Vec3{1000, 500, 1000}}, "IMPOSTOR.ZEN");
  auto item = view.addStaticView("OWN_PROP.3DS");
  item.setObjMatrix(Tempest::Matrix4x4::mkIdentity());

  Camera camera;
  camera.setViewport(256, 256);
  camera.setPosition({0.f, 100.f, 400.f});
  camera.setAngles({0.f, -90.f});
  {
    auto ndc = Tempest::Vec3{0.f, 100.f, 0.f};
    camera.viewProj().project(ndc);
    require(std::abs(ndc.x) < 0.05f && std::abs(ndc.y) < 0.05f && ndc.z > 0.f && ndc.z < 1.f,
            "camera must point directly at OWN_PROP center");
  }

  services.game.view = &view;
  services.game.cam  = &camera;

  Renderer renderer;
  renderer.onWorldChanged();
  auto frame = device.attachment(Tempest::TextureFormat::RGBA8, 256, 256);

  uint32_t step = 0;
  auto drawFrames = [&](VisualObjects::BenchImpostors mode, Tempest::Vec3 camPos) {
    VisualObjects::benchImpostors = mode;
    camera.setPosition(camPos);
    renderer.onWorldChanged();
    for(int i=0; i<4; ++i) {
      const auto fId = uint8_t((step++) % Resources::MaxFramesInFlight);
      Resources::resetRecycled(fId);
      Resources::updateTextures(nullptr);
      services.game.ticks += 16;
      Tempest::CommandBuffer cmd;
      {
        auto enc = cmd.startEncoding(device);
        renderer.draw(frame, enc, fId, view, camera);
      }
      device.submit(cmd).wait();
      }
    auto pix = device.readPixels(frame);
    if(pix.format()!=Tempest::TextureFormat::RGBA8)
      pix = Tempest::Pixmap(pix, Tempest::TextureFormat::RGBA8);
    return pix;
    };

  // Close camera: Off draws 3D .clod (wood brown); Force switches the .clod object to the green impostor atlas.
  const auto img3d    = drawFrames(VisualObjects::BenchImpostors::Off,   {0.f, 100.f, 400.f});
  const auto imgForce = drawFrames(VisualObjects::BenchImpostors::Force, {0.f, 100.f, 400.f});
  // Far camera (z=1600 -> ~34 px < 48 px): Auto transitions automatically to green impostor, then back to 3D close up.
  const auto imgFar   = drawFrames(VisualObjects::BenchImpostors::Auto, {0.f, 100.f, 1600.f});
  const auto imgBack  = drawFrames(VisualObjects::BenchImpostors::Auto, {0.f, 100.f, 400.f});

  // Check green dominance inside the central 96x96 window covering the prop (wood 180,120,70 vs atlas 40,210,80).
  auto greenExcess = [](const Tempest::Pixmap& p, uint32_t lo, uint32_t hi) {
    const auto* d = reinterpret_cast<const uint8_t*>(p.data());
    int count = 0;
    for(uint32_t y=lo; y<hi; ++y)
      for(uint32_t x=lo; x<hi; ++x) {
        const size_t o = (size_t(y) * p.w() + x) * 4u;
        if(int(d[o+1]) - int(d[o+0]) > 25)
          ++count;
        }
    return count;
    };
  auto centerRgb = [](const Tempest::Pixmap& p) {
    const auto* d = reinterpret_cast<const uint8_t*>(p.data());
    const size_t o = (size_t(128) * p.w() + 128) * 4u;
    return std::array<int,3>{d[o], d[o+1], d[o+2]};
    };
  const int g3d = greenExcess(img3d, 80, 176);
  const int gForce = greenExcess(imgForce, 80, 176);
  const int gFar = greenExcess(imgFar, 112, 144);
  const int gBack = greenExcess(imgBack, 80, 176);
  const auto c3d = centerRgb(img3d);
  const auto cForce = centerRgb(imgForce);
  const auto cFar = centerRgb(imgFar);
  const auto cBack = centerRgb(imgBack);
  std::cout << "GPU .clod center rgb: 3d=(" << c3d[0] << "," << c3d[1] << "," << c3d[2] << ") "
            << "force=(" << cForce[0] << "," << cForce[1] << "," << cForce[2] << ") "
            << "far_auto=(" << cFar[0] << "," << cFar[1] << "," << cFar[2] << ") "
            << "back=(" << cBack[0] << "," << cBack[1] << "," << cBack[2] << ")\n";
  std::cout << "GPU .clod green-excess: 3d=" << g3d << " force=" << gForce
            << " far_auto=" << gFar << " back=" << gBack << "\n";
  require(c3d[0] > c3d[2] + 15, "3D .clod frame must show the warm brown wood mesh, not background sky");
  require(cBack[0] > cBack[2] + 15, "returned 3D .clod frame must restore the warm brown wood mesh");
  require(g3d < 50 && gForce > 4000, "forcing impostor on a .clod object must draw the green impostor atlas card");
  require(gFar > 100 && cFar[1] > cFar[0] + 25, "Auto mode at far distance must switch .clod to the impostor card");
  require(gBack < 50, "returning close from far impostor must restore the 3D .clod mesh");

  // Step 2.1 contract: Visibility Buffer (OPENGOTHIC_VISBUFFER=1) vs ordinary G-Buffer path (0)
  // pixel parity + clean interaction with impostor shadowOnly toggle on live GPU hardware.
  {
    auto imageMae = [](const Tempest::Pixmap& a, const Tempest::Pixmap& b,
                       uint32_t x0, uint32_t y0, uint32_t x1, uint32_t y1, int& maxDiffOut) {
      const auto* da = reinterpret_cast<const uint8_t*>(a.data());
      const auto* db = reinterpret_cast<const uint8_t*>(b.data());
      double sum = 0.0;
      size_t count = 0;
      int maxD = 0;
      for(uint32_t y = y0; y < y1; ++y)
        for(uint32_t x = x0; x < x1; ++x) {
          const size_t o = (size_t(y) * a.w() + x) * 4u;
          for(size_t c = 0; c < 3u; ++c) {
            const int d = std::abs(int(da[o + c]) - int(db[o + c]));
            sum += double(d);
            maxD = std::max(maxD, d);
            ++count;
            }
          }
      maxDiffOut = maxD;
      return count > 0 ? (sum / double(count)) : 0.0;
      };

    const uint64_t savedTicks = services.game.ticks;
    VisBuffer::setEnabledOverride(false);
    VisBuffer::setSwThresholdOverride(0.f);
    services.game.ticks = savedTicks;
    renderer.resetTemporal();
    const auto imgVisOff = drawFrames(VisualObjects::BenchImpostors::Off, {0.f, 100.f, 400.f});
    VisBuffer::setEnabledOverride(true);
    VisBuffer::setSwThresholdOverride(0.f);
    services.game.ticks = savedTicks;
    renderer.resetTemporal();
    const auto imgVisHw  = drawFrames(VisualObjects::BenchImpostors::Off, {0.f, 100.f, 400.f});
    VisBuffer::setSwThresholdOverride(64.f);
    services.game.ticks = savedTicks;
    renderer.resetTemporal();
    const auto imgVisSw  = drawFrames(VisualObjects::BenchImpostors::Off, {0.f, 100.f, 400.f});
    const auto imgVisImp = drawFrames(VisualObjects::BenchImpostors::Force, {0.f, 100.f, 400.f});
    VisBuffer::setSwThresholdOverride(std::nullopt);
    VisBuffer::setEnabledOverride(std::nullopt);

    int maxDiffAll = 0, maxDiffObj = 0, maxDiffSw = 0, maxDiffSwObj = 0;
    const double maeAll   = imageMae(imgVisOff, imgVisHw, 0, 0, imgVisOff.w(), imgVisOff.h(), maxDiffAll);
    const double maeObj   = imageMae(imgVisOff, imgVisHw, 80, 80, 176, 176, maxDiffObj);
    const double maeSw    = imageMae(imgVisOff, imgVisSw, 0, 0, imgVisOff.w(), imgVisOff.h(), maxDiffSw);
    const double maeSwObj = imageMae(imgVisOff, imgVisSw, 80, 80, 176, 176, maxDiffSwObj);
    const auto cVisOn = centerRgb(imgVisSw);
    const int gVisImp = greenExcess(imgVisImp, 80, 176);
    std::cout << "GPU VisBuffer parity (" << (VisBuffer::uses64BitAtomics() ? "64bit-ssbo" : "r32u-att+sw32")
              << "): hw maeAll=" << maeAll << " (max=" << maxDiffAll << "), maeObj=" << maeObj
              << " (max=" << maxDiffObj << "); sw64 maeAll=" << maeSw << " (max=" << maxDiffSw
              << "), maeObj=" << maeSwObj << " (max=" << maxDiffSwObj << "), center=("
              << cVisOn[0] << "," << cVisOn[1] << "," << cVisOn[2]
              << "), forceImpGreen=" << gVisImp << "\n";
    require(cVisOn[0] > cVisOn[2] + 15, "VisBuffer=1 SW frame must render the warm brown .clod mesh");
    require(maeAll <= 0.5 && maeObj <= 0.5,
            "VisBuffer=1 HW must match VisBuffer=0 pixel output within 0.5/255 MAE");
    require(maeSw <= 0.5 && maeSwObj <= 0.5,
            "VisBuffer=1 SW (32/64-bit) must match VisBuffer=0 pixel output within 0.5/255 MAE");
    require(gVisImp > 4000, "VisBuffer=1 must still respect shadowOnly impostor override");

    // Step 3.2 GPU contract: Watertight Micro-Tessellation (SW + HW) & vis_resolve on hard-edge 90-deg cube.
    {
      Displacement::setEnabled(true);
      Displacement::setTargetPx(1.75f);
      WorldView dispView(std::pair{Tempest::Vec3{-1000, -100, -1000}, Tempest::Vec3{1000, 500, 1000}}, "DISP.ZEN");
      auto dispItem = dispView.addStaticView("OWN_DISP_BLOCK.3DS");
      Tempest::Matrix4x4 rot = Tempest::Matrix4x4::mkIdentity();
      rot.translate(0.f, 100.f, 0.f);
      rot.rotateOY(35.f);
      rot.rotateOX(14.f);
      rot.translate(0.f, -100.f, 0.f);
      dispItem.setObjMatrix(rot);

      services.game.view = &dispView;
      auto drawDispFrames = [&](Tempest::Vec3 camPos, float yawDeg = -90.f, bool resetWorld = true) {
        camera.setPosition(camPos);
        camera.setAngles({0.f, yawDeg});
        if(resetWorld)
          renderer.onWorldChanged();
        renderer.resetTemporal();
        for(int i = 0; i < 4; ++i) {
          const auto fId = uint8_t((step++) % Resources::MaxFramesInFlight);
          Resources::resetRecycled(fId);
          Resources::updateTextures(nullptr);
          services.game.ticks += 16;
          Tempest::CommandBuffer cmd;
          {
            auto enc = cmd.startEncoding(device);
            renderer.draw(frame, enc, fId, dispView, camera);
          }
          device.submit(cmd).wait();
          }
        auto pix = device.readPixels(frame);
        if(pix.format() != Tempest::TextureFormat::RGBA8)
          pix = Tempest::Pixmap(pix, Tempest::TextureFormat::RGBA8);
        return pix;
        };

      // Sky is blue-dominant (B >= R), warm stone cube is red/orange-dominant (R > B + 8).
      auto isStonePix = [](const Tempest::Pixmap& p, uint32_t x, uint32_t y) {
        const auto* d = reinterpret_cast<const uint8_t*>(p.data());
        const size_t o = (size_t(y) * p.w() + x) * 4u;
        return int(d[o + 0]) > int(d[o + 2]) + 8;
        };
      auto analyzeStone = [&](const Tempest::Pixmap& p, int& stoneCount, int& interiorHoles, double& lumaVar) {
        stoneCount = 0;
        interiorHoles = 0;
        const auto* d = reinterpret_cast<const uint8_t*>(p.data());
        std::vector<int> rowMin(p.h(), int(p.w())), rowMax(p.h(), -1);
        for(uint32_t y = 0; y < p.h(); ++y) {
          for(uint32_t x = 0; x < p.w(); ++x) {
            if(isStonePix(p, x, y)) {
              ++stoneCount;
              rowMin[y] = std::min(rowMin[y], int(x));
              rowMax[y] = std::max(rowMax[y], int(x));
              }
            }
          }
        // Check interior scanlines of the rotated cube (2-pixel inset from silhouette edge) for 0 sky-hole cracks.
        double sumL = 0.0, sumL2 = 0.0;
        int interiorN = 0;
        for(uint32_t y = 4; y + 4 < p.h(); ++y) {
          if(rowMax[y] - rowMin[y] < 16)
            continue;
          for(int x = rowMin[y] + 4; x <= rowMax[y] - 4; ++x) {
            if(!isStonePix(p, uint32_t(x), y)) {
              // Confirm all 4 directions within 6 px have stone (true interior crack, not outer silhouette concavity).
              bool nL = false, nR = false, nU = false, nD = false;
              for(int k = 1; k <= 6; ++k) {
                if(x - k >= 0 && isStonePix(p, uint32_t(x - k), y)) nL = true;
                if(x + k < int(p.w()) && isStonePix(p, uint32_t(x + k), y)) nR = true;
                if(int(y) - k >= 0 && isStonePix(p, uint32_t(x), y - uint32_t(k))) nU = true;
                if(y + uint32_t(k) < p.h() && isStonePix(p, uint32_t(x), y + uint32_t(k))) nD = true;
                }
              if(nL && nR && nU && nD)
                ++interiorHoles;
              } else {
              const size_t o = (size_t(y) * p.w() + uint32_t(x)) * 4u;
              const double l = 0.299 * d[o] + 0.587 * d[o + 1] + 0.114 * d[o + 2];
              sumL += l;
              sumL2 += l * l;
              ++interiorN;
              }
            }
          }
        const double mean = interiorN > 0 ? (sumL / double(interiorN)) : 0.0;
        lumaVar = interiorN > 0 ? std::max(0.0, sumL2 / double(interiorN) - mean * mean) : 0.0;
        };

      VisBuffer::setEnabledOverride(true);
      // 1. Displaced HW first so DrawBuckets::commit() sees Displacement::enabled() == true and sets BK2_DISPLACEMENT.
      Displacement::setEnabled(true);
      Displacement::setMultiPatchEnabled(true);
      VisBuffer::setSwThresholdOverride(0.f);
      services.game.ticks = savedTicks;
      const auto imgDispHw = drawDispFrames({0.f, 100.f, 360.f});
      services.game.ticks = savedTicks;
      const auto imgDispHwMidMp4 = drawDispFrames({0.f, 100.f, 650.f});

      // 1b. Phase 5.1 Multi-Patch 4x parity: mp4=1 vs mp4=0 on both 3.6 m (mixed N) and 6.5 m (N <= 4).
      Displacement::setMultiPatchEnabled(false);
      services.game.ticks = savedTicks;
      const auto imgDispHwSingle = drawDispFrames({0.f, 100.f, 360.f});
      services.game.ticks = savedTicks;
      const auto imgDispHwMidSingle = drawDispFrames({0.f, 100.f, 650.f});
      Displacement::setMultiPatchEnabled(true);

      // 2. Displaced SW (DISPLACEMENT=1, SW_PX=64 -> 100% vis_disp_sw_raster)
      VisBuffer::setSwThresholdOverride(64.f);
      services.game.ticks = savedTicks;
      const auto imgDispSw = drawDispFrames({0.f, 100.f, 360.f});

      // 3. Slight camera rotation stability probe (no cracks on yaw change)
      services.game.ticks = savedTicks;
      const auto imgDispRot = drawDispFrames({0.f, 100.f, 360.f}, -89.f);

      // 4. Distance fade past fade_end_cm (2000 cm > 1600 cm): displaced must match flat baseline
      services.game.ticks = savedTicks;
      const auto imgDispFar = drawDispFrames({0.f, 100.f, 2000.f});

      // 4b. Phase 3.3 GPU handoff contract: at 360 cm (< 8 m fade_start_cm), POM must be strictly 0
      //     (benchParallax=1 vs benchParallax=0 must be bit-identical -> zero double-relief).
      Renderer::benchParallax = 1;
      services.game.ticks = savedTicks;
      const auto imgDispNearPomOn = drawDispFrames({0.f, 100.f, 360.f});
      Renderer::benchParallax = 0;
      services.game.ticks = savedTicks;
      const auto imgDispNearPomOff = drawDispFrames({0.f, 100.f, 360.f});
      Renderer::benchParallax = 1;
      // 4c. Phase 3.3 GPU camera-zoom sweep across 3.6 m -> 22 m (0 interior cracks at every distance).
      int sweepMaxHoles = 0;
      for(float distCm : {600.f, 800.f, 1000.f, 1200.f, 1400.f, 1600.f, 1800.f}) {
        services.game.ticks = savedTicks;
        const auto sweepImg = drawDispFrames({0.f, 100.f, distCm});
        int sp = 0, sh = 0;
        double sv = 0.0;
        analyzeStone(sweepImg, sp, sh, sv);
        sweepMaxHoles = std::max(sweepMaxHoles, sh);
        }

      // 4d. Phase 3.3 GPU VSM Static Page Cache parity (VsmCache=1 warm frames vs VsmCache=0 uncached)
      //     with real VSM enabled (`render: vsm = 1`) and displaced near VSM shadows active!
      if(Shaders::isVsmSupported())
        GameServices::inst().toggleVsm();
      // toggleVsm() calls setupSettings(), so re-enable displacement explicitly for the VSM displacement path.
      Displacement::setEnabled(true);
      VsmCache::setEnabled(true);
      services.game.ticks = savedTicks;
      const auto imgVsmCached = drawDispFrames({0.f, 100.f, 360.f});
      // Camera walk while sun stays stationary (no onWorldChanged -> exercises warm cache + border-dirty clear).
      services.game.ticks = savedTicks;
      const auto imgVsmCachedMoved = drawDispFrames({32.f, 100.f, 360.f}, -90.f, false);
      VsmCache::setEnabled(false);
      Displacement::setMultiPatchEnabled(true);
      services.game.ticks = savedTicks;
      const auto imgVsmUncached = drawDispFrames({0.f, 100.f, 360.f});
      services.game.ticks = savedTicks;
      const auto imgVsmUncachedMoved = drawDispFrames({32.f, 100.f, 360.f}, -90.f, false);
      Displacement::setMultiPatchEnabled(false);
      services.game.ticks = savedTicks;
      const auto imgVsmUncachedSingle = drawDispFrames({0.f, 100.f, 360.f});
      Displacement::setMultiPatchEnabled(std::nullopt);
      VsmCache::setEnabled(std::nullopt);
      if(Shaders::isVsmSupported())
        GameServices::inst().toggleVsm();
      Renderer::benchParallax = -1;

      // 5. Flat baseline (DISPLACEMENT=0 runtime toggle on the same committed bucket)
      Displacement::setEnabled(false);
      VisBuffer::setSwThresholdOverride(32.f);
      services.game.ticks = savedTicks;
      const auto imgFlat = drawDispFrames({0.f, 100.f, 360.f});
      services.game.ticks = savedTicks;
      const auto imgFlatFar = drawDispFrames({0.f, 100.f, 2000.f});

      VisBuffer::setSwThresholdOverride(std::nullopt);
      VisBuffer::setEnabledOverride(std::nullopt);
      Displacement::setTargetPx(std::nullopt);
      Displacement::setEnabled(false);
      services.game.view = &view;
      camera.setAngles({0.f, -90.f});
      renderer.onWorldChanged();

      int pixFlat = 0, holesFlat = 0, pixHw = 0, holesHw = 0, pixSw = 0, holesSw = 0, pixRot = 0, holesRot = 0;
      double varFlat = 0.0, varHw = 0.0, varSw = 0.0, varRot = 0.0;
      analyzeStone(imgFlat,   pixFlat, holesFlat, varFlat);
      analyzeStone(imgDispHw, pixHw,   holesHw,   varHw);
      analyzeStone(imgDispSw, pixSw,   holesSw,   varSw);
      analyzeStone(imgDispRot, pixRot, holesRot,  varRot);

      int maxHwSw = 0, maxFar = 0, maxNearPom = 0, maxVsmCache = 0, maxVsmMoved = 0;
      int maxMp4Near = 0, maxMp4Mid = 0, maxVsmMp4 = 0;
      const double maeHwSw     = imageMae(imgDispHw, imgDispSw, 0, 0, imgDispHw.w(), imgDispHw.h(), maxHwSw);
      const double maeFar      = imageMae(imgDispFar, imgFlatFar, 0, 0, imgDispFar.w(), imgDispFar.h(), maxFar);
      const double maeNearPom  = imageMae(imgDispNearPomOn, imgDispNearPomOff, 0, 0, imgDispHw.w(), imgDispHw.h(), maxNearPom);
      const double maeVsmCache = imageMae(imgVsmCached, imgVsmUncached, 0, 0, imgDispHw.w(), imgDispHw.h(), maxVsmCache);
      const double maeVsmMoved = imageMae(imgVsmCachedMoved, imgVsmUncachedMoved, 0, 0, imgDispHw.w(), imgDispHw.h(), maxVsmMoved);
      const double maeMp4Near  = imageMae(imgDispHw, imgDispHwSingle, 0, 0, imgDispHw.w(), imgDispHw.h(), maxMp4Near);
      const double maeMp4Mid   = imageMae(imgDispHwMidMp4, imgDispHwMidSingle, 0, 0, imgDispHw.w(), imgDispHw.h(), maxMp4Mid);
      const double maeVsmMp4   = imageMae(imgVsmUncached, imgVsmUncachedSingle, 0, 0, imgDispHw.w(), imgDispHw.h(), maxVsmMp4);
      std::cout << "GPU displacement micro-tess (90-deg cube, scale=18 cm): flatPix=" << pixFlat
                << " hwPix=" << pixHw << " (holes=" << holesHw << ", lumaVar=" << varHw
                << ") swPix=" << pixSw << " (holes=" << holesSw << ", lumaVar=" << varSw
                << ") rotHoles=" << holesRot
                << " hwVsSwMae=" << maeHwSw << " (max=" << maxHwSw
                << ") mp4NearMae=" << maeMp4Near << " (max=" << maxMp4Near
                << ") mp4MidMae=" << maeMp4Mid << " (max=" << maxMp4Mid
                << ") vsmMp4Mae=" << maeVsmMp4 << " (max=" << maxVsmMp4
                << ") farFadeMae=" << maeFar << " (max=" << maxFar
                << ") nearPomHandoffMae=" << maeNearPom << " (max=" << maxNearPom
                << ") sweepMaxHoles=" << sweepMaxHoles
                << " vsmCacheMae=" << maeVsmCache << " (max=" << maxVsmCache
                << ") vsmCacheMovedMae=" << maeVsmMoved << " (max=" << maxVsmMoved << ")\n";
      require(pixFlat > 4000, "flat baseline cube must cover central viewport");
      require(pixHw > pixFlat + 400 && pixSw > pixFlat + 400,
              "18 cm outward displacement must visibly expand 3D silhouette on both HW and SW");
      require(holesHw == 0 && holesSw == 0 && holesRot == 0 && sweepMaxHoles == 0,
              "displaced 90-degree hard-edge cube must have 0 interior crack/sky-hole pixels on HW, SW, motion, and zoom sweep");
      require(maeHwSw <= 0.5,
              "displaced micro-tessellation HW vs SW must match within 0.5/255 MAE");
      require(maeMp4Near <= 0.001 && maeMp4Mid <= 0.001 && maeVsmMp4 <= 0.001,
              "4x multi-patch displacement (VisBuffer near/mid + VSM) must match single-patch within 0.001/255 MAE");
      require(varHw > varFlat + 2.0 && varSw > varFlat + 2.0,
              "displaced height-only surface must exhibit real micro-triangle relief shading");
      require(maeFar <= 0.1,
              "displacement past fade_end_cm (20 m > 16 m) must fade cleanly to undisplaced baseline");
      require(maeNearPom <= 0.05,
              "in 0..8 m near zone POM must be suppressed to 0 (no double-relief)");
      require(maeVsmCache <= 0.5 && maeVsmMoved <= 0.5,
              "VSM static page cache (vsmCache=1, stationary + walk) with displaced shadows must match uncached VSM within 0.5/255 MAE");
    }

    // Phase 4.1 contract: rigged wind tree (.clod v4 + two_sided="flip" + foliage) on VisBuffer
    // (HW + SW + vis_resolve + tree_pose.comp) vs direct DrawCommands (treeVisBuffer=0), front & back views,
    // plus active wind animation and VSM static page cache parity.
    {
      const auto* treeProto = Resources::loadMesh("own_tree_rig.3ds");
      require(treeProto != nullptr && !treeProto->attach.empty(), "own_tree_rig.3ds must load");
      const auto& treeMesh = treeProto->attach[0];
      require(treeMesh.pagedAsset != nullptr && treeMesh.pagedAsset->hasTreeRig &&
              treeMesh.pagedAsset->offlineWindBounds && treeMesh.pagedAsset->rigBoneCount == 4u,
              "own_tree_rig.3ds must register a rigged .clod v4 ClusterPageAsset");

      auto renderRigTree = [&](bool treeVisOn, float swPx, Tempest::Vec3 camPos, float yawDeg, uint64_t ticksBase,
                               bool withVsm = false, bool vsmCacheOn = true) {
        VisBuffer::setEnabledOverride(true);
        VisBuffer::setTreeVisBufferOverride(treeVisOn);
        VisBuffer::setSwThresholdOverride(swPx);
        WorldView treeView(std::pair{Tempest::Vec3{-1000, -100, -1000}, Tempest::Vec3{1000, 500, 1000}}, "TREE_RIG.ZEN");
        auto treeItem = treeView.addStaticView("OWN_TREE_RIG.3DS");
        treeItem.setObjMatrix(Tempest::Matrix4x4::mkIdentity());
        services.game.view = &treeView;
        camera.setPosition(camPos);
        camera.setAngles({0.f, yawDeg});
        const bool toggledVsm = withVsm && Shaders::isVsmSupported();
        if(toggledVsm)
          GameServices::inst().toggleVsm();
        VsmCache::setEnabled(vsmCacheOn);
        renderer.onWorldChanged();
        renderer.resetTemporal();
        services.game.ticks = ticksBase;
        for(int i = 0; i < 6; ++i) {
          const auto fId = uint8_t((step++) % Resources::MaxFramesInFlight);
          Resources::resetRecycled(fId);
          Resources::updateTextures(nullptr);
          services.game.ticks = ticksBase + uint64_t(i) * 16u;
          Tempest::CommandBuffer cmd;
          {
            auto enc = cmd.startEncoding(device);
            renderer.draw(frame, enc, fId, treeView, camera);
          }
          device.submit(cmd).wait();
          }
        auto pix = device.readPixels(frame);
        if(pix.format() != Tempest::TextureFormat::RGBA8)
          pix = Tempest::Pixmap(pix, Tempest::TextureFormat::RGBA8);
        VsmCache::setEnabled(std::nullopt);
        if(toggledVsm)
          GameServices::inst().toggleVsm();
        device.waitIdle();
        return pix;
        };

      const uint64_t tWind0 = 12000u;
      const uint64_t tWind1 = 13800u;
      // Warm up streaming pages once so all comparisons evaluate the identical resident cut.
      (void)renderRigTree(true, 0.f, {0.f, 100.f, 400.f}, -90.f, tWind0);
      ::usleep(50000);
      (void)renderRigTree(true, 0.f, {0.f, 100.f, 400.f}, -90.f, tWind0);
      const auto frontVisHw = renderRigTree(true,  0.f,  {0.f, 100.f,  400.f}, -90.f, tWind0);
      const auto frontVisSw = renderRigTree(true,  64.f, {0.f, 100.f,  400.f}, -90.f, tWind0);
      const auto frontDir   = renderRigTree(false, 0.f,  {0.f, 100.f,  400.f}, -90.f, tWind0);
      const auto backVisHw  = renderRigTree(true,  0.f,  {0.f, 100.f, -400.f},  90.f, tWind0);
      const auto backVisSw  = renderRigTree(true,  64.f, {0.f, 100.f, -400.f},  90.f, tWind0);
      const auto backDir    = renderRigTree(false, 0.f,  {0.f, 100.f, -400.f},  90.f, tWind0);
      const auto frontWind1 = renderRigTree(true,  0.f,  {0.f, 100.f,  400.f}, -90.f, tWind1);

      int maxF = 0, maxFSw = 0, maxB = 0, maxBSw = 0, maxWind = 0;
      const double maeFront   = imageMae(frontVisHw, frontDir,   0, 0, 256, 256, maxF);
      const double maeFrontSw = imageMae(frontVisHw, frontVisSw, 0, 0, 256, 256, maxFSw);
      const double maeBack    = imageMae(backVisHw,  backDir,    0, 0, 256, 256, maxB);
      const double maeBackSw  = imageMae(backVisHw,  backVisSw,  0, 0, 256, 256, maxBSw);
      const double maeWind    = imageMae(frontVisHw, frontWind1, 0, 0, 256, 256, maxWind);
      const int gFront = greenExcess(frontVisHw, 64, 192);
      const int gBack  = greenExcess(backVisHw,  64, 192);

      double maeVsmTree = 0.0;
      int maxVsmTree = 0;
      if(Shaders::isVsmSupported()) {
        const auto vsmOn  = renderRigTree(true, 32.f, {0.f, 100.f, 400.f}, -90.f, tWind0, true, true);
        const auto vsmOff = renderRigTree(true, 32.f, {0.f, 100.f, 400.f}, -90.f, tWind0, true, false);
        maeVsmTree = imageMae(vsmOn, vsmOff, 0, 0, 256, 256, maxVsmTree);
        }

      VisBuffer::setTreeVisBufferOverride(std::nullopt);
      VisBuffer::setSwThresholdOverride(std::nullopt);
      VisBuffer::setEnabledOverride(std::nullopt);
      services.game.view = &view;
      camera.setAngles({0.f, -90.f});
      renderer.onWorldChanged();

      std::cout << "GPU rigged tree VisBuffer parity: frontPix=" << gFront << " backPix=" << gBack
                << " frontMae=" << maeFront << " (max=" << maxF << ")"
                << " frontHwSwMae=" << maeFrontSw << " (max=" << maxFSw << ")"
                << " backMae=" << maeBack << " (max=" << maxB << ")"
                << " backHwSwMae=" << maeBackSw << " (max=" << maxBSw << ")"
                << " windDeltaMae=" << maeWind << " (max=" << maxWind << ")"
                << " vsmCacheMae=" << maeVsmTree << " (max=" << maxVsmTree << ")\n";
      require(gFront > 3000 && gBack > 3000,
              "two-sided rigged foliage tree must render visibly from both front and back views");
      require(maeFront <= 0.5 && maeBack <= 0.5,
              "rigged tree VisBuffer (front & two-sided back) must match direct DrawCommands within 0.5/255 MAE");
      require(maeFrontSw <= 0.5 && maeBackSw <= 0.5,
              "rigged tree VisBuffer HW vs SW must match within 0.5/255 MAE on both front and back faces");
      require(maeWind > 0.15 && maxWind > 5,
              "tree_pose.comp wind deformation must visibly animate the rigged tree over time");
      require(maeVsmTree <= 0.5,
              "rigged wind tree VsmCache=1 must match VsmCache=0 within 0.5/255 MAE");
    }

    // Phase 5.1b contract: VSM static omni-lamp cache + persistent pageData copy/clear skip.
    // Exercises: stationary + color-flickering omni lamp (100% cache hit), moving lamp invalidation,
    // dynamic blocker entering and leaving the lamp's shadow cone (clean static restore, 0 ghost shadows).
    if(Shaders::isVsmSupported()) {
      struct OmniSeq {
        Tempest::Pixmap flicker;
        Tempest::Pixmap moved;
        Tempest::Pixmap dynIn;
        Tempest::Pixmap dynOut;
        };

      auto renderOmniSeq = [&](bool vsmCacheOn, bool omniCacheOn) -> OmniSeq {
        VisBuffer::setEnabledOverride(true);
        Displacement::setEnabled(false);
        WorldView oView(std::pair{Tempest::Vec3{-1000, -200, -1000}, Tempest::Vec3{1000, 600, 1000}}, "OMNI_VSM.ZEN");

        // Large receiver wall at z = -80 cm, static blocker pillar at z = +20 cm, dynamic blocker initially parked off-screen.
        auto wall = oView.addStaticView("OWN_DISP_BLOCK.3DS");
        Tempest::Matrix4x4 mWall = Tempest::Matrix4x4::mkIdentity();
        mWall.translate(0.f, 0.f, -80.f);
        mWall.scale(4.5f, 3.0f, 0.35f);
        wall.setObjMatrix(mWall);

        auto pillar = oView.addStaticView("OWN_DISP_BLOCK.3DS");
        Tempest::Matrix4x4 mPillar = Tempest::Matrix4x4::mkIdentity();
        mPillar.translate(-55.f, 45.f, 20.f);
        mPillar.scale(0.45f, 0.9f, 0.45f);
        pillar.setObjMatrix(mPillar);

        auto dynBox = oView.addView(Resources::loadMesh("own_disp_block.3ds"), 0);
        Tempest::Matrix4x4 mParked = Tempest::Matrix4x4::mkIdentity();
        mParked.translate(0.f, -500.f, 0.f);
        mParked.scale(0.45f, 0.9f, 0.45f);
        dynBox.setObjMatrix(mParked);

        asset::LightPreset lp{};
        lp.range = 900.f;
        lp.color = {255, 220, 175, 255};
        auto lamp = oView.addLight(lp, 0u);
        lamp.setPosition(-15.f, 95.f, 140.f);
        lamp.setColor({3.5f, 2.8f, 1.9f});

        services.game.view = &oView;
        camera.setPosition({0.f, 105.f, 340.f});
        camera.setAngles({0.f, -90.f});
        GameServices::inst().toggleVsm();
        VsmCache::setEnabled(vsmCacheOn);
        VsmCache::setOmniCacheEnabled(omniCacheOn);
        renderer.onWorldChanged();
        renderer.resetTemporal();
        const uint64_t savedTicks = services.game.ticks;
        const int64_t  savedTime  = services.game.time;
        services.game.ticks = 50000u;
        services.game.time  = 0; // midnight (sunActive == false -> exercises night omni-only static cache path)

        auto drawN = [&](int count) -> Tempest::Pixmap {
          for(int i = 0; i < count; ++i) {
            const auto fId = uint8_t((step++) % Resources::MaxFramesInFlight);
            Resources::resetRecycled(fId);
            Resources::updateTextures(nullptr);
            services.game.ticks += 16u;
            Tempest::CommandBuffer cmd;
            {
              auto enc = cmd.startEncoding(device);
              renderer.draw(frame, enc, fId, oView, camera);
            }
            device.submit(cmd).wait();
            }
          auto pix = device.readPixels(frame);
          if(pix.format() != Tempest::TextureFormat::RGBA8)
            pix = Tempest::Pixmap(pix, Tempest::TextureFormat::RGBA8);
          return pix;
          };

        OmniSeq seq;
        // 1. Warm up + color flicker (spatialEpoch unchanged -> 100% omni cache hit + persistent pageData skip).
        (void)drawN(3);
        lamp.setColor({2.4f, 1.8f, 1.2f});
        (void)drawN(2);
        lamp.setColor({3.5f, 2.8f, 1.9f});
        seq.flicker = drawN(2);

        // 2. Move lamp laterally -> invalidates only this lamp's faces and refreshes shadow cleanly.
        lamp.setPosition(95.f, 100.f, 140.f);
        seq.moved = drawN(2);

        // 3. Dynamic blocker enters lamp cone -> dynamic shadow overlaid onto cached static face.
        Tempest::Matrix4x4 mIn = Tempest::Matrix4x4::mkIdentity();
        mIn.translate(55.f, 55.f, 35.f);
        mIn.scale(0.55f, 0.9f, 0.55f);
        dynBox.setObjMatrix(mIn);
        seq.dynIn = drawN(2);

        // 4. Dynamic blocker leaves -> pageData restores clean static face with zero ghost shadow.
        dynBox.setObjMatrix(mParked);
        seq.dynOut = drawN(2);

        services.game.ticks = savedTicks;
        services.game.time  = savedTime;
        VsmCache::setOmniCacheEnabled(std::nullopt);
        VsmCache::setEnabled(std::nullopt);
        GameServices::inst().toggleVsm();
        device.waitIdle();
        return seq;
        };

      const auto omniCached   = renderOmniSeq(true,  true);
      const auto omniUncached = renderOmniSeq(false, false);

      int maxFlicker = 0, maxMoved = 0, maxDynIn = 0, maxDynOut = 0, maxDynSignal = 0, maxMoveSignal = 0;
      const double maeFlicker    = imageMae(omniCached.flicker, omniUncached.flicker, 0, 0, 256, 256, maxFlicker);
      const double maeMoved      = imageMae(omniCached.moved,   omniUncached.moved,   0, 0, 256, 256, maxMoved);
      const double maeDynIn      = imageMae(omniCached.dynIn,   omniUncached.dynIn,   0, 0, 256, 256, maxDynIn);
      const double maeDynOut     = imageMae(omniCached.dynOut,  omniUncached.dynOut,  0, 0, 256, 256, maxDynOut);
      const double maeDynSignal  = imageMae(omniCached.dynIn,   omniCached.dynOut,    0, 0, 256, 256, maxDynSignal);
      const double maeMoveSignal = imageMae(omniCached.flicker, omniCached.moved,     0, 0, 256, 256, maxMoveSignal);

      VisBuffer::setEnabledOverride(std::nullopt);
      services.game.view = &view;
      camera.setAngles({0.f, -90.f});
      renderer.onWorldChanged();

      std::cout << "GPU VSM omni cache parity: flickerMae=" << maeFlicker << " (max=" << maxFlicker
                << ") movedMae=" << maeMoved << " (max=" << maxMoved
                << ") dynInMae=" << maeDynIn << " (max=" << maxDynIn
                << ") dynOutMae=" << maeDynOut << " (max=" << maxDynOut
                << ") moveSignal=" << maeMoveSignal << " dynSignal=" << maeDynSignal << "\n";
      require(maeMoveSignal > 1.0 && maeDynSignal > 1.0,
              "omni lamp shadow test scene must produce visible moving-lamp and dynamic-blocker shadow deltas");
      require(maeFlicker <= 0.5 && maeMoved <= 0.5 && maeDynIn <= 0.5 && maeDynOut <= 0.5,
              "VSM static omni cache + persistent pageData must match uncached VSM within 0.5/255 MAE across flicker, move, and dynamic overlay");
    }

    // Phase 5.2 contract: T_LANDSCAPE (.wcb v7 ClusterPages) rendered through VisBuffer
    // (zero legacy DrawClusters, zero-RAM disk streaming from .wcb, dedicated TILE_LANDSCAPE bin,
    // Per-Chunk Material LUT, analytical flatBit & derivatives).
    {
      constexpr uint32_t GN = 24u;
      CookedChunkData cdata {};
      std::vector<ClusterLod::Vertex> clVerts;
      std::vector<ClusterLod::Triangle> clTris;
      cdata.positions.reserve((GN + 1u) * (GN + 1u));
      cdata.features.reserve((GN + 1u) * (GN + 1u));
      clVerts.reserve((GN + 1u) * (GN + 1u));
      for(uint32_t iz = 0; iz <= GN; ++iz) {
        for(uint32_t ix = 0; ix <= GN; ++ix) {
          const float u = float(ix) / float(GN);
          const float v = float(iz) / float(GN);
          const float wx = (u - 0.5f) * 900.f;
          const float wz = (v - 0.5f) * 900.f;
          const float wy = 45.f * std::sin(u * 4.5f) * std::cos(v * 3.5f) + 18.f * u;
          const float dwdx = (45.f * 4.5f * std::cos(u * 4.5f) * std::cos(v * 3.5f) + 18.f) / 900.f;
          const float dwdz = (-45.f * 3.5f * std::sin(u * 4.5f) * std::sin(v * 3.5f)) / 900.f;
          Tempest::Vec3 n = Tempest::Vec3(-dwdx, 1.f, -dwdz);
          n = Tempest::Vec3::normalize(n);
          cdata.positions.push_back({wx, wy, wz, 0u});
          cdata.features.push_back({u * 3.f, v * 3.f, 0xFFFFFFFFu, n.x, n.y, n.z, 0u});
          ClusterLod::Vertex cv {};
          cv.position = {wx, wy, wz};
          cv.normal   = {n.x, n.y, n.z};
          cv.uv       = {u * 3.f, v * 3.f};
          cv.color    = 0xFFFFFFFFu;
          clVerts.push_back(cv);
          }
        }
      for(uint32_t iz = 0; iz < GN; ++iz) {
        for(uint32_t ix = 0; ix < GN; ++ix) {
          const uint32_t i00 = iz * (GN + 1u) + ix;
          const uint32_t i10 = i00 + 1u;
          const uint32_t i01 = i00 + (GN + 1u);
          const uint32_t i11 = i01 + 1u;
          const uint32_t matId = (ix < GN / 2u) ? 0u : 1u;
          auto addTri = [&](uint32_t a, uint32_t b, uint32_t c) {
            wcb::Triangle t {};
            t.vertex[0] = a; t.vertex[1] = b; t.vertex[2] = c;
            t.feature[0] = a; t.feature[1] = b; t.feature[2] = c;
            t.material = matId;
            t.order = uint32_t(cdata.triangles.size());
            t.lightmap = -1;
            cdata.triangles.push_back(t);
            clTris.push_back({{a, b, c}, matId, false});
            };
          addTri(i00, i01, i10);
          addTri(i10, i01, i11);
          }
        }

      asset::Material mat0 {};
      mat0.name = "LS_GROUND";
      mat0.texture = "OWN_LS_GROUND.TGA";
      mat0.color = {255, 255, 255, 255};
      mat0.alpha_func = asset::AlphaFunction::NONE;
      asset::Material mat1 {};
      mat1.name = "LS_STONE";
      mat1.texture = "OWN_LS_STONE.TGA";
      mat1.color = {255, 255, 255, 255};
      mat1.alpha_func = asset::AlphaFunction::NONE;
      cdata.materials.push_back({0u, mat0});
      cdata.materials.push_back({1u, mat1});
      cdata.textureInput.materialCount = 2u;

      std::vector<uint8_t> boundary(clVerts.size(), 0u);
      const auto clGraph = ClusterLod::build(clVerts, clTris, boundary);
      require(clGraph.clusters.size() >= 16u, "landscape parity mesh must build cluster hierarchy");

      std::vector<wcb::VertexRef> wRefs;
      wRefs.reserve(clGraph.vertices.size());
      for(uint32_t vi = 0; vi < uint32_t(clGraph.vertices.size()); ++vi) {
        if(vi < cdata.positions.size()) {
          wRefs.push_back({vi, vi});
          } else {
          const auto& gv = clGraph.vertices[vi];
          const uint32_t pIdx = uint32_t(cdata.positions.size());
          const uint32_t fIdx = uint32_t(cdata.features.size());
          cdata.positions.push_back({gv.position[0], gv.position[1], gv.position[2], wcb::None});
          cdata.features.push_back({gv.uv[0], gv.uv[1], gv.color, gv.normal[0], gv.normal[1], gv.normal[2], wcb::None});
          wRefs.push_back({pIdx, fIdx});
          }
        }
      cdata.hierarchy.vertices      = wRefs;
      cdata.hierarchy.clusters      = clGraph.clusters;
      cdata.hierarchy.groups        = clGraph.groups;
      cdata.hierarchy.vertexIndices = clGraph.vertexIndices;
      cdata.hierarchy.indices       = clGraph.indices;

      const auto wcbBytes = encodeCookedChunk(cdata, wcb::Version);
      const auto wcbPath = fx.root / "landscape_visbuf_parity.wcb";
      {
        std::ofstream out(wcbPath, std::ios::binary);
        out.write(reinterpret_cast<const char*>(wcbBytes.data()), std::streamsize(wcbBytes.size()));
      }
      auto cooked = std::make_shared<CookedChunk>(CookedChunk::read(wcbPath, /*readHierarchy=*/true));
      require(cooked->hasClusterPages() && !cooked->filePath().empty() && cooked->pageBlobFileOffset() > 0u,
              "landscape parity .wcb v7 must roundtrip with ClusterPages and disk offset");

      WorldChunkMesh chunkMesh {};
      chunkMesh.mesh.vertices.reserve(cooked->positions().size());
      for(const auto& p : cooked->positions())
        chunkMesh.mesh.vertices.push_back({p.x, p.y, p.z});
      chunkMesh.mesh.features.reserve(cooked->features().size());
      for(const auto& f : cooked->features())
        chunkMesh.mesh.features.push_back({{f.u, f.v}, f.light, {f.nx, f.ny, f.nz}});
      chunkMesh.mesh.materials = {mat0, mat1};
      chunkMesh.mesh.polygons.material_indices.reserve(cooked->triangles().size());
      for(const auto& t : cooked->triangles())
        chunkMesh.mesh.polygons.material_indices.push_back(t.material);
      chunkMesh.clusterHierarchy = cooked;
      chunkMesh.clusterMaterialIds = {0u, 1u};
      const std::vector<uint32_t> matMap = {0u, 1u};

      PackedMesh packed(chunkMesh, matMap);
      require(packed.cookedChunk != nullptr && packed.subMeshes.size() == 2u &&
              packed.subMeshes[0].pagedMaterial != uint32_t(-1) &&
              packed.subMeshes[1].pagedMaterial != uint32_t(-1),
              "PackedMesh(WorldChunkMesh) must expose cookedChunk and pagedMaterial per submesh");

      auto renderLandscape = [&](bool lsVisOn, float swPx) -> Tempest::Pixmap {
        VisBuffer::setEnabledOverride(true);
        VisBuffer::setLandscapeVisBufferOverride(lsVisOn);
        VisBuffer::setSwThresholdOverride(swPx);
        Displacement::setEnabled(false);

        WorldView lsView(packed, "LANDSCAPE_VISBUF.ZEN");
        require(lsView.hasPagedVisBufferInstances() == lsVisOn,
                "WorldView::hasPagedVisBufferInstances must reflect landscapeVisBufferEnabled for landscape-only worlds");
        require(!lsView.hasPagedVisBufferInstances(1u << DrawCommands::Landscape),
                "hiding DrawCommands::Landscape must filter out paged landscape VisBuffer instances");

        services.game.view = &lsView;
        camera.setPosition({0.f, 220.f, 520.f});
        camera.setAngles({22.f, -90.f});
        renderer.onWorldChanged();
        renderer.resetTemporal();
        for(int i = 0; i < 6; ++i) {
          const auto fId = uint8_t((step++) % Resources::MaxFramesInFlight);
          Resources::resetRecycled(fId);
          Resources::updateTextures(nullptr);
          services.game.ticks += 16u;
          Tempest::CommandBuffer cmd;
          {
            auto enc = cmd.startEncoding(device);
            renderer.draw(frame, enc, fId, lsView, camera);
          }
          device.submit(cmd).wait();
          }
        auto pix = device.readPixels(frame);
        if(pix.format() != Tempest::TextureFormat::RGBA8)
          pix = Tempest::Pixmap(pix, Tempest::TextureFormat::RGBA8);
        device.waitIdle();
        return pix;
        };

      const auto lsVisHw = renderLandscape(true,  0.f);
      const auto lsVisSw = renderLandscape(true,  64.f);
      const auto lsLeg   = renderLandscape(false, 0.f);
      VisBuffer::setLandscapeVisBufferOverride(std::nullopt);
      VisBuffer::setSwThresholdOverride(std::nullopt);
      VisBuffer::setEnabledOverride(std::nullopt);
      services.game.view = &view;
      camera.setAngles({0.f, -90.f});
      renderer.onWorldChanged();

      int maxHwLeg = 0, maxHwSw = 0;
      const double maeHwLeg = imageMae(lsVisHw, lsLeg,   0, 0, 256, 256, maxHwLeg);
      const double maeHwSw  = imageMae(lsVisHw, lsVisSw, 0, 0, 256, 256, maxHwSw);
      std::cout << "GPU landscape VisBuffer parity: hwVsLegacyMae=" << maeHwLeg << " (max=" << maxHwLeg
                << ") hwVsSwMae=" << maeHwSw << " (max=" << maxHwSw << ")\n";
      require(maeHwLeg <= 0.5,
              "landscape VisBuffer (HW) must match legacy T_LANDSCAPE DrawCommands within 0.5/255 MAE");
      require(maeHwSw <= 0.5,
              "landscape VisBuffer HW vs SW must match within 0.5/255 MAE");
    }

    // Phase 5.4 contract: hierarchical tile-based material binning for VisBuffer resolve (LIGHT / HEAVY / LANDSCAPE / EMPTY).
    // Exercises pure-LIGHT (heavyCount==0), pure-HEAVY (lightCount==0), and mixed LIGHT+HEAVY scenes
    // (including Metal drawIndirect with instanceCount==0 and 2x2 SpecularAA quad boundary invariance).
    {
      auto renderBinnedPair = [&](bool withLight, bool withHeavy, float swPx) -> std::pair<double, int> {
        const uint64_t ticksBase = services.game.ticks;
        auto captureOne = [&](bool binningOn) -> Tempest::Pixmap {
          VisBuffer::setEnabledOverride(true);
          VisBuffer::setTileBinningOverride(binningOn);
          VisBuffer::setSwThresholdOverride(swPx);
          Displacement::setEnabled(withHeavy);

          WorldView bView(std::pair{Tempest::Vec3{-1000, -200, -1000}, Tempest::Vec3{1000, 600, 1000}}, "TILE_BIN.ZEN");
          MeshObjects::Mesh lightObj, heavyObj;
          if(withLight) {
            lightObj = bView.addStaticView("OWN_PROP.3DS");
            Tempest::Matrix4x4 mL = Tempest::Matrix4x4::mkIdentity();
            mL.translate(withHeavy ? -95.f : 0.f, 20.f, 0.f);
            lightObj.setObjMatrix(mL);
            }
          if(withHeavy) {
            heavyObj = bView.addStaticView("OWN_DISP_BLOCK.3DS");
            Tempest::Matrix4x4 mH = Tempest::Matrix4x4::mkIdentity();
            mH.translate(withLight ? 95.f : 0.f, 0.f, 0.f);
            heavyObj.setObjMatrix(mH);
            }

          services.game.view = &bView;
          camera.setPosition({0.f, 110.f, 360.f});
          camera.setAngles({0.f, -90.f});
          renderer.onWorldChanged();
          renderer.resetTemporal();
          services.game.ticks = ticksBase;
          for(int i = 0; i < 6; ++i) {
            const auto fId = uint8_t((step++) % Resources::MaxFramesInFlight);
            Resources::resetRecycled(fId);
            Resources::updateTextures(nullptr);
            services.game.ticks += 16u;
            Tempest::CommandBuffer cmd;
            {
              auto enc = cmd.startEncoding(device);
              renderer.draw(frame, enc, fId, bView, camera);
            }
            device.submit(cmd).wait();
            }
          auto pix = device.readPixels(frame);
          if(pix.format() != Tempest::TextureFormat::RGBA8)
            pix = Tempest::Pixmap(pix, Tempest::TextureFormat::RGBA8);
          device.waitIdle();
          return pix;
          };

        const auto binned   = captureOne(true);
        const auto unbinned = captureOne(false);
        int maxDiff = 0;
        const double mae = imageMae(binned, unbinned, 0, 0, 256, 256, maxDiff);
        return {mae, maxDiff};
        };

      const auto [lightMae, lightMax] = renderBinnedPair(true,  false, 0.f);
      const auto [heavyMae, heavyMax] = renderBinnedPair(false, true,  0.f);
      const auto [mixedMae, mixedMax] = renderBinnedPair(true,  true,  64.f);

      VisBuffer::setTileBinningOverride(std::nullopt);
      VisBuffer::setSwThresholdOverride(std::nullopt);
      VisBuffer::setEnabledOverride(std::nullopt);
      Displacement::setEnabled(false);
      services.game.view = &view;
      camera.setAngles({0.f, -90.f});
      renderer.onWorldChanged();

      std::cout << "GPU VisBuffer tile binning parity: pureLightMae=" << lightMae << " (max=" << lightMax
                << ") pureHeavyMae=" << heavyMae << " (max=" << heavyMax
                << ") mixedSwMae=" << mixedMae << " (max=" << mixedMax << ")\n";
      require(lightMae <= 0.05 && heavyMae <= 0.05 && mixedMae <= 0.05,
              "8x8 tile-binned vis_resolve must match fullscreen resolve within 0.05/255 MAE across pure-LIGHT, pure-HEAVY, and mixed HW+SW scenes");
    }

    // Phase 5.3 contract: AlphaTest + BK_HASHED_ALPHA in VisBuffer (1-sided + 2-sided, opaque SW behind AT,
    // Hi-Z non-occlusion through alpha holes) + .clod v4 rigged AlphaTest tree <-> Impostor D6.6 handoff.
    {
      auto renderAtestScene = [&](const char* atMesh, bool atVisOn, float swPx,
                                  Tempest::Vec3 camPos, float yawDeg, float propZ, bool withBg = true) -> Tempest::Pixmap {
        VisBuffer::setEnabledOverride(true);
        VisBuffer::setAlphaTestVisBufferOverride(atVisOn);
        VisBuffer::setSwThresholdOverride(swPx);
        Displacement::setEnabled(false);

        WorldView aView(std::pair{Tempest::Vec3{-1000, -200, -1000}, Tempest::Vec3{1000, 600, 1000}}, "ATEST_VIS.ZEN");
        MeshObjects::Mesh bg;
        if(withBg) {
          bg = aView.addStaticView("OWN_PROP.3DS");
          Tempest::Matrix4x4 mBg = Tempest::Matrix4x4::mkIdentity();
          mBg.translate(0.f, 0.f, propZ);
          bg.setObjMatrix(mBg);
          }
        auto card = aView.addStaticView(atMesh);
        card.setObjMatrix(Tempest::Matrix4x4::mkIdentity());

        services.game.view = &aView;
        camera.setPosition(camPos);
        camera.setAngles({0.f, yawDeg});
        renderer.onWorldChanged();
        renderer.resetTemporal();
        const uint64_t ticksBase = 5000u;
        for(int i = 0; i < 6; ++i) {
          const auto fId = uint8_t((step++) % Resources::MaxFramesInFlight);
          Resources::resetRecycled(fId);
          Resources::updateTextures(nullptr);
          services.game.ticks = ticksBase + uint64_t(i) * 16u;
          Tempest::CommandBuffer cmd;
          {
            auto enc = cmd.startEncoding(device);
            renderer.draw(frame, enc, fId, aView, camera);
          }
          device.submit(cmd).wait();
          }
        auto pix = device.readPixels(frame);
        if(pix.format() != Tempest::TextureFormat::RGBA8)
          pix = Tempest::Pixmap(pix, Tempest::TextureFormat::RGBA8);
        device.waitIdle();
        return pix;
        };

      // Warm up paged assets so both ON and OFF evaluate the identical resident cut.
      (void)renderAtestScene("OWN_ATEST_1S.3DS", true, 0.f, {0.f, 100.f, 380.f}, -90.f, -80.f);
      (void)renderAtestScene("OWN_ATEST_2S.3DS", true, 0.f, {0.f, 100.f, 380.f}, -90.f, -80.f);
      ::usleep(40000);

      const auto at1HwOn  = renderAtestScene("OWN_ATEST_1S.3DS", true,  0.f,  {0.f, 100.f,  380.f}, -90.f, -80.f);
      const auto at1HwOff = renderAtestScene("OWN_ATEST_1S.3DS", false, 0.f,  {0.f, 100.f,  380.f}, -90.f, -80.f);
      const auto at1SwOn  = renderAtestScene("OWN_ATEST_1S.3DS", true,  64.f, {0.f, 100.f,  380.f}, -90.f, -80.f);
      const auto at1SwOff = renderAtestScene("OWN_ATEST_1S.3DS", false, 64.f, {0.f, 100.f,  380.f}, -90.f, -80.f);
      const auto at1NoBg  = renderAtestScene("OWN_ATEST_1S.3DS", true,  64.f, {0.f, 100.f,  380.f}, -90.f, -80.f, false);
      const auto at2FrOn  = renderAtestScene("OWN_ATEST_2S.3DS", true,  64.f, {0.f, 100.f,  380.f}, -90.f, -80.f);
      const auto at2FrOff = renderAtestScene("OWN_ATEST_2S.3DS", false, 64.f, {0.f, 100.f,  380.f}, -90.f, -80.f);
      const auto at2BkOn  = renderAtestScene("OWN_ATEST_2S.3DS", true,  64.f, {0.f, 100.f, -380.f},  90.f,  80.f);
      const auto at2BkOff = renderAtestScene("OWN_ATEST_2S.3DS", false, 64.f, {0.f, 100.f, -380.f},  90.f,  80.f);

      int max1Hw = 0, max1Sw = 0, max2Fr = 0, max2Bk = 0, maxHoleSig = 0;
      const double mae1Hw   = imageMae(at1HwOn, at1HwOff, 0, 0, 256, 256, max1Hw);
      const double mae1Sw   = imageMae(at1SwOn, at1SwOff, 0, 0, 256, 256, max1Sw);
      const double mae2Fr   = imageMae(at2FrOn, at2FrOff, 0, 0, 256, 256, max2Fr);
      const double mae2Bk   = imageMae(at2BkOn, at2BkOff, 0, 0, 256, 256, max2Bk);
      const double holeSig  = imageMae(at1SwOn, at1NoBg,  64, 64, 192, 192, maxHoleSig);

      int greenCardPix = 0;
      const auto* atPx = reinterpret_cast<const uint8_t*>(at1SwOn.data());
      for(int y = 64; y < 192; ++y) {
        for(int x = 64; x < 192; ++x) {
          const uint8_t* p = atPx + (size_t(y) * 256u + size_t(x)) * 4u;
          if(int(p[1]) > int(p[0]) + 25 && int(p[1]) > int(p[2]) + 25)
            ++greenCardPix;
          }
        }
      std::cout << "GPU AlphaTest VisBuffer parity: 1sHwMae=" << mae1Hw << " (max=" << max1Hw
                << ") 1sSwMae=" << mae1Sw << " (max=" << max1Sw
                << ") 2sFrontSwMae=" << mae2Fr << " (max=" << max2Fr
                << ") 2sBackSwMae=" << mae2Bk << " (max=" << max2Bk
                << ") greenCardPix=" << greenCardPix << " holeBgSignal=" << holeSig << " (max=" << maxHoleSig << ")\n";
      require(greenCardPix > 1500 && holeSig > 3.0,
              "AlphaTest card must draw opaque green strip and expose opaque SW wood block through alpha-discarded hole");
      require(mae1Hw <= 0.5 && mae1Sw <= 0.5 && mae2Fr <= 0.5 && mae2Bk <= 0.5,
              "AlphaTest VisBuffer (1-sided + 2-sided front/back, HW & SW background) must match legacy GBuffer within 0.5/255 MAE");

      // Part B: .clod v4 rigged AlphaTest tree + top-level D6.6 octahedral impostor handoff.
      const auto* tImpProto = Resources::loadMesh("own_tree_atest_imp.3ds");
      require(tImpProto != nullptr && !tImpProto->attach.empty(), "own_tree_atest_imp.3ds must load");
      const auto& tImpMesh = tImpProto->attach[0];
      require(tImpMesh.pagedAsset != nullptr && tImpMesh.pagedAsset->hasTreeRig &&
              tImpMesh.impostor.px == 48.f && !tImpMesh.sub.empty() &&
              tImpMesh.sub[0].material.alpha == Material::AlphaTest,
              ".clod v4 AlphaTest rigged tree must load with top-level impostor px=48");

      VisBuffer::setAlphaTestVisBufferOverride(true);
      VisBuffer::setSwThresholdOverride(0.f);
      WorldView tImpView(std::pair{Tempest::Vec3{-1000, -100, -1000}, Tempest::Vec3{1000, 500, 1000}}, "TREE_IMP.ZEN");
      auto tImpItem = tImpView.addStaticView("OWN_TREE_ATEST_IMP.3DS");
      tImpItem.setObjMatrix(Tempest::Matrix4x4::mkIdentity());
      services.game.view = &tImpView;

      auto drawTreeImp = [&](VisualObjects::BenchImpostors mode, Tempest::Vec3 camPos) {
        VisualObjects::benchImpostors = mode;
        camera.setPosition(camPos);
        camera.setAngles({0.f, -90.f});
        renderer.onWorldChanged();
        renderer.resetTemporal();
        const uint64_t impTicksBase = 9000u;
        for(int i = 0; i < 6; ++i) {
          const auto fId = uint8_t((step++) % Resources::MaxFramesInFlight);
          Resources::resetRecycled(fId);
          Resources::updateTextures(nullptr);
          services.game.ticks = impTicksBase + uint64_t(i) * 16u;
          Tempest::CommandBuffer cmd;
          {
            auto enc = cmd.startEncoding(device);
            renderer.draw(frame, enc, fId, tImpView, camera);
          }
          device.submit(cmd).wait();
          }
        auto pix = device.readPixels(frame);
        if(pix.format() != Tempest::TextureFormat::RGBA8)
          pix = Tempest::Pixmap(pix, Tempest::TextureFormat::RGBA8);
        return pix;
        };

      (void)drawTreeImp(VisualObjects::BenchImpostors::Off, {0.f, 100.f, 400.f});
      ::usleep(40000);
      const auto t3d    = drawTreeImp(VisualObjects::BenchImpostors::Off,   {0.f, 100.f, 400.f});
      const auto tForce = drawTreeImp(VisualObjects::BenchImpostors::Force, {0.f, 100.f, 400.f});
      const auto tFar   = drawTreeImp(VisualObjects::BenchImpostors::Auto,  {0.f, 100.f, 1600.f});
      const auto tBack  = drawTreeImp(VisualObjects::BenchImpostors::Auto,  {0.f, 100.f, 400.f});
      // Compare 3D near vs forced impostor (impostor atlas is uniform solid green without the alpha hole!).
      int maxImpDiff = 0;
      const double maeNearVsForce = imageMae(t3d, tForce, 64, 64, 192, 192, maxImpDiff);
      const double maeNearVsBack  = imageMae(t3d, tBack,  64, 64, 192, 192, maxImpDiff);
      const int farGreen = greenExcess(tFar, 112, 144);
      std::cout << "GPU .clod v4 AlphaTest tree <-> impostor: nearVsForceMae=" << maeNearVsForce
                << " nearVsBackMae=" << maeNearVsBack << " farGreen=" << farGreen << "\n";
      require(maeNearVsForce > 5.0 && farGreen > 100 && maeNearVsBack <= 1.0,
              ".clod v4 AlphaTest tree must switch to impostor far away and return cleanly to 3D near");

      VisualObjects::benchImpostors = VisualObjects::BenchImpostors::Auto;
      VisBuffer::setAlphaTestVisBufferOverride(std::nullopt);
      VisBuffer::setSwThresholdOverride(std::nullopt);
      VisBuffer::setEnabledOverride(std::nullopt);
      services.game.view = &view;
      camera.setAngles({0.f, -90.f});
      renderer.onWorldChanged();
      device.waitIdle();
    }

    // Phase 6.1 contract:
    //   6.1a: Pre-texture occluder reject parity (earlyReject=1 vs 0) with opaque occluder in front + bg through alpha-0 hole.
    //   6.1b: SW Compute AlphaTest parity (vis_sw_raster_at* vs HW-AT and legacy GBuffer) + visPayloadCapacity >= 1048576.
    //   6.1c: VIS_RESOLVE_FOLIAGE 4th tile bin parity (foliageBin=1 vs unbinned and vs 3-bin fallback).
    {
      // 6.1a + 6.1b: AlphaTest early reject & SW Compute AlphaTest.
      auto renderStage61At = [&](const char* atMesh, bool atVisOn, bool earlyRejectOn, bool atSwOn,
                                 float swPx, float atSwPx, bool withFrontOcc,
                                 Tempest::Vec3 camPos, float yawDeg, float bgZ, float occZ) -> Tempest::Pixmap {
        VisBuffer::setEnabledOverride(true);
        VisBuffer::setAlphaTestVisBufferOverride(atVisOn);
        VisBuffer::setAlphaTestEarlyRejectOverride(earlyRejectOn);
        VisBuffer::setAlphaTestSwOverride(atSwOn);
        VisBuffer::setAlphaTestSwThresholdOverride(atSwPx);
        VisBuffer::setSwThresholdOverride(swPx);
        Displacement::setEnabled(false);
        VisualObjects::benchImpostors = VisualObjects::BenchImpostors::Off;

        WorldView sView(std::pair{Tempest::Vec3{-1000, -200, -1000}, Tempest::Vec3{1000, 600, 1000}}, "ATEST_61.ZEN");
        auto bg = sView.addStaticView("OWN_PROP.3DS");
        Tempest::Matrix4x4 mBg = Tempest::Matrix4x4::mkIdentity();
        mBg.translate(0.f, 0.f, bgZ);
        bg.setObjMatrix(mBg);

        MeshObjects::Mesh occ;
        if(withFrontOcc) {
          occ = sView.addStaticView("OWN_PROP.3DS");
          Tempest::Matrix4x4 mOcc = Tempest::Matrix4x4::mkIdentity();
          mOcc.translate(-40.f, -50.f, occZ);
          occ.setObjMatrix(mOcc);
          }

        auto card = sView.addStaticView(atMesh);
        card.setObjMatrix(Tempest::Matrix4x4::mkIdentity());

        services.game.view = &sView;
        camera.setPosition(camPos);
        camera.setAngles({0.f, yawDeg});
        renderer.onWorldChanged();
        renderer.resetTemporal();
        const uint64_t ticksBase = 5000u;
        for(int i = 0; i < 6; ++i) {
          const auto fId = uint8_t((step++) % Resources::MaxFramesInFlight);
          Resources::resetRecycled(fId);
          Resources::updateTextures(nullptr);
          services.game.ticks = ticksBase + uint64_t(i) * 16u;
          Tempest::CommandBuffer cmd;
          {
            auto enc = cmd.startEncoding(device);
            renderer.draw(frame, enc, fId, sView, camera);
          }
          device.submit(cmd).wait();
          }
        auto pix = device.readPixels(frame);
        if(pix.format() != Tempest::TextureFormat::RGBA8)
          pix = Tempest::Pixmap(pix, Tempest::TextureFormat::RGBA8);
        device.waitIdle();
        return pix;
        };

      // Warm up paged assets so all comparisons evaluate the identical resident cut.
      (void)renderStage61At("OWN_ATEST_1S.3DS", true, true, true, 64.f, 64.f, true, {0.f, 100.f,  420.f}, -90.f, -80.f, 60.f);
      (void)renderStage61At("OWN_ATEST_2S.3DS", true, true, true, 64.f, 64.f, true, {0.f, 100.f,  420.f}, -90.f, -80.f, 60.f);
      (void)renderStage61At("OWN_TREE_ATEST_IMP.3DS", true, true, true, 64.f, 64.f, false, {0.f, 100.f, 420.f}, -90.f, -80.f, 60.f);
      ::usleep(40000);

      // 6.1a: Pre-texture occluder reject parity (earlyReject=true vs false) under both swPx=0 and swPx=64.
      const auto er1HwOn  = renderStage61At("OWN_ATEST_1S.3DS", true, true,  false,  0.f, 0.f, true, {0.f, 100.f, 420.f}, -90.f, -80.f, 60.f);
      const auto er1HwOff = renderStage61At("OWN_ATEST_1S.3DS", true, false, false,  0.f, 0.f, true, {0.f, 100.f, 420.f}, -90.f, -80.f, 60.f);
      const auto er1SwOn  = renderStage61At("OWN_ATEST_1S.3DS", true, true,  false, 64.f, 0.f, true, {0.f, 100.f, 420.f}, -90.f, -80.f, 60.f);
      const auto er1SwOff = renderStage61At("OWN_ATEST_1S.3DS", true, false, false, 64.f, 0.f, true, {0.f, 100.f, 420.f}, -90.f, -80.f, 60.f);
      const auto er2HwOn  = renderStage61At("OWN_ATEST_2S.3DS", true, true,  false,  0.f, 0.f, true, {0.f, 100.f, 420.f}, -90.f, -80.f, 60.f);
      const auto er2HwOff = renderStage61At("OWN_ATEST_2S.3DS", true, false, false,  0.f, 0.f, true, {0.f, 100.f, 420.f}, -90.f, -80.f, 60.f);
      const auto er2SwOn  = renderStage61At("OWN_ATEST_2S.3DS", true, true,  false, 64.f, 0.f, true, {0.f, 100.f, 420.f}, -90.f, -80.f, 60.f);
      const auto er2SwOff = renderStage61At("OWN_ATEST_2S.3DS", true, false, false, 64.f, 0.f, true, {0.f, 100.f, 420.f}, -90.f, -80.f, 60.f);

      int maxEr1Hw = 0, maxEr1Sw = 0, maxEr2Hw = 0, maxEr2Sw = 0;
      const double maeEr1Hw = imageMae(er1HwOn, er1HwOff, 0, 0, 256, 256, maxEr1Hw);
      const double maeEr1Sw = imageMae(er1SwOn, er1SwOff, 0, 0, 256, 256, maxEr1Sw);
      const double maeEr2Hw = imageMae(er2HwOn, er2HwOff, 0, 0, 256, 256, maxEr2Hw);
      const double maeEr2Sw = imageMae(er2SwOn, er2SwOff, 0, 0, 256, 256, maxEr2Sw);

      std::cout << "GPU Stage 6.1a early-reject parity: 1sHwMae=" << maeEr1Hw << " (max=" << maxEr1Hw
                << ") 1sSwMae=" << maeEr1Sw << " (max=" << maxEr1Sw
                << ") 2sHwMae=" << maeEr2Hw << " (max=" << maxEr2Hw
                << ") 2sSwMae=" << maeEr2Sw << " (max=" << maxEr2Sw << ")\n";
      require(maeEr1Hw <= 0.01 && maxEr1Hw == 0 &&
              maeEr1Sw <= 0.01 && maxEr1Sw == 0 &&
              maeEr2Hw <= 0.01 && maxEr2Hw == 0 &&
              maeEr2Sw <= 0.01 && maxEr2Sw == 0,
              "Stage 6.1a earlyReject=1 must match earlyReject=0 bit-for-bit across 1S/2S and HW/SW occluders");

      // 6.1b: SW Compute AlphaTest parity vs HW-AT and legacy GBuffer, plus visPayloadCapacity >= 1048576.
      if(ClusterPagePool::poolBudgetMb() >= 256u) {
        require(ClusterPagePool::inst().visPayloadCapacity() >= 1048576u,
                "Stage 6.1a ClusterPagePool::visPayloadCapacity must be >= 1048576 when poolBudgetMb >= 256");
        }

      const auto sw1AtSw  = renderStage61At("OWN_ATEST_1S.3DS", true,  true, true,  64.f, 64.f, true,  {0.f, 100.f,  420.f}, -90.f, -80.f,  60.f);
      const auto sw1AtHw  = renderStage61At("OWN_ATEST_1S.3DS", true,  true, false, 64.f, 64.f, true,  {0.f, 100.f,  420.f}, -90.f, -80.f,  60.f);
      const auto sw1Leg   = renderStage61At("OWN_ATEST_1S.3DS", false, true, false, 64.f, 64.f, true,  {0.f, 100.f,  420.f}, -90.f, -80.f,  60.f);

      const auto sw2FrSw  = renderStage61At("OWN_ATEST_2S.3DS", true,  true, true,  64.f, 64.f, false, {0.f, 100.f,  420.f}, -90.f, -80.f,  60.f);
      const auto sw2FrHw  = renderStage61At("OWN_ATEST_2S.3DS", true,  true, false, 64.f, 64.f, false, {0.f, 100.f,  420.f}, -90.f, -80.f,  60.f);
      const auto sw2FrLeg = renderStage61At("OWN_ATEST_2S.3DS", false, true, false, 64.f, 64.f, false, {0.f, 100.f,  420.f}, -90.f, -80.f,  60.f);

      const auto sw2BkSw  = renderStage61At("OWN_ATEST_2S.3DS", true,  true, true,  64.f, 64.f, false, {0.f, 100.f, -420.f},  90.f,  80.f, -60.f);
      const auto sw2BkHw  = renderStage61At("OWN_ATEST_2S.3DS", true,  true, false, 64.f, 64.f, false, {0.f, 100.f, -420.f},  90.f,  80.f, -60.f);
      const auto sw2BkLeg = renderStage61At("OWN_ATEST_2S.3DS", false, true, false, 64.f, 64.f, false, {0.f, 100.f, -420.f},  90.f,  80.f, -60.f);

      const auto swTrSw   = renderStage61At("OWN_TREE_ATEST_IMP.3DS", true,  true, true,  64.f, 64.f, false, {0.f, 100.f, 420.f}, -90.f, -80.f, 60.f);
      const auto swTrHw   = renderStage61At("OWN_TREE_ATEST_IMP.3DS", true,  true, false, 64.f, 64.f, false, {0.f, 100.f, 420.f}, -90.f, -80.f, 60.f);
      const auto swTrLeg  = renderStage61At("OWN_TREE_ATEST_IMP.3DS", false, true, false, 64.f, 64.f, false, {0.f, 100.f, 420.f}, -90.f, -80.f, 60.f);

      int maxSw1Hw = 0, maxSw1Leg = 0, maxSw2FrHw = 0, maxSw2FrLeg = 0, maxSw2BkHw = 0, maxSw2BkLeg = 0, maxSwTrHw = 0, maxSwTrLeg = 0;
      const double maeSw1Hw    = imageMae(sw1AtSw, sw1AtHw,  0, 0, 256, 256, maxSw1Hw);
      const double maeSw1Leg   = imageMae(sw1AtSw, sw1Leg,   0, 0, 256, 256, maxSw1Leg);
      const double maeSw2FrHw  = imageMae(sw2FrSw, sw2FrHw,  0, 0, 256, 256, maxSw2FrHw);
      const double maeSw2FrLeg = imageMae(sw2FrSw, sw2FrLeg, 0, 0, 256, 256, maxSw2FrLeg);
      const double maeSw2BkHw  = imageMae(sw2BkSw, sw2BkHw,  0, 0, 256, 256, maxSw2BkHw);
      const double maeSw2BkLeg = imageMae(sw2BkSw, sw2BkLeg, 0, 0, 256, 256, maxSw2BkLeg);
      const double maeSwTrHw   = imageMae(swTrSw,  swTrHw,   0, 0, 256, 256, maxSwTrHw);
      const double maeSwTrLeg  = imageMae(swTrSw,  swTrLeg,  0, 0, 256, 256, maxSwTrLeg);

      auto woodPixCount = [](const Tempest::Pixmap& p, uint32_t lo, uint32_t hi) {
        const auto* d = reinterpret_cast<const uint8_t*>(p.data());
        int count = 0;
        for(uint32_t y = lo; y < hi; ++y)
          for(uint32_t x = lo; x < hi; ++x) {
            const size_t o = (size_t(y) * p.w() + x) * 4u;
            if(int(d[o + 0]) > int(d[o + 2]) + 15)
              ++count;
            }
        return count;
        };
      const int sw1Green = greenExcess(sw1AtSw, 64, 192);
      const int sw1Wood  = woodPixCount(sw1AtSw, 64, 192);
      const int swTrGreen = greenExcess(swTrSw, 64, 192);
      require(sw1Green > 400 && sw1Wood > 1500 && swTrGreen > 500,
              "Stage 6.1a/6.1b scene must visibly render green AlphaTest strips, brown wood occluder/bg, and rigged AT tree");

      std::cout << "GPU Stage 6.1b SW-AlphaTest parity (cap=" << ClusterPagePool::inst().visPayloadCapacity()
                << ", green=" << sw1Green << ", wood=" << sw1Wood << ", treeGreen=" << swTrGreen
                << "): 1sVsHw=" << maeSw1Hw << " (max=" << maxSw1Hw << ") 1sVsLeg=" << maeSw1Leg << " (max=" << maxSw1Leg
                << ") 2sFrVsHw=" << maeSw2FrHw << " (max=" << maxSw2FrHw << ") 2sFrVsLeg=" << maeSw2FrLeg << " (max=" << maxSw2FrLeg
                << ") 2sBkVsHw=" << maeSw2BkHw << " (max=" << maxSw2BkHw << ") 2sBkVsLeg=" << maeSw2BkLeg << " (max=" << maxSw2BkLeg
                << ") treeVsHw=" << maeSwTrHw << " (max=" << maxSwTrHw << ") treeVsLeg=" << maeSwTrLeg << " (max=" << maxSwTrLeg << ")\n";
      require(maeSw1Hw <= 0.5 && maeSw1Leg <= 0.5 &&
              maeSw2FrHw <= 0.5 && maeSw2FrLeg <= 0.5 &&
              maeSw2BkHw <= 0.5 && maeSw2BkLeg <= 0.5 &&
              maeSwTrHw <= 0.5 && maeSwTrLeg <= 0.5,
              "Stage 6.1b SW Compute AlphaTest must match both HW-AT and legacy GBuffer within 0.5/255 MAE");

      // 6.1c + Stage 2B: VIS_RESOLVE_FOLIAGE (Bin 3) + VIS_RESOLVE_SURFACE (Bin 4) 5-bin parity & fallback
      // (mixed LIGHT + SURFACE + FOLIAGE + HEAVY, including overlapping SURFACE+FOLIAGE tiles under swPx=0 and swPx=64).
      auto renderFoliageBinCase = [&](const char* foliageMesh, float swPx) {
        auto captureMixed = [&](bool binningOn, bool foliageBinOn, bool surfaceBinOn) -> Tempest::Pixmap {
          VisBuffer::setEnabledOverride(true);
          VisBuffer::setAlphaTestVisBufferOverride(true);
          VisBuffer::setAlphaTestEarlyRejectOverride(true);
          VisBuffer::setAlphaTestSwOverride(true);
          VisBuffer::setAlphaTestSwThresholdOverride(swPx);
          VisBuffer::setSwThresholdOverride(swPx);
          VisBuffer::setTileBinningOverride(binningOn);
          VisBuffer::setFoliageBinOverride(foliageBinOn);
          VisBuffer::setSurfaceBinOverride(surfaceBinOn);
          Displacement::setEnabled(true);
          VisualObjects::benchImpostors = VisualObjects::BenchImpostors::Off;

          WorldView mView(std::pair{Tempest::Vec3{-1000, -200, -1000}, Tempest::Vec3{1000, 600, 1000}}, "FOL_BIN_61.ZEN");
          auto lightObj = mView.addStaticView("OWN_PROP.3DS");
          Tempest::Matrix4x4 mL = Tempest::Matrix4x4::mkIdentity();
          mL.translate(-95.f, 20.f, 0.f);
          lightObj.setObjMatrix(mL);

          auto surfObj = mView.addStaticView("OWN_WIN_PROP.3DS");
          Tempest::Matrix4x4 mS = Tempest::Matrix4x4::mkIdentity();
          mS.translate(-15.f, 15.f, -35.f);
          surfObj.setObjMatrix(mS);

          auto heavyObj = mView.addStaticView("OWN_DISP_BLOCK.3DS");
          Tempest::Matrix4x4 mH = Tempest::Matrix4x4::mkIdentity();
          mH.translate(95.f, 0.f, 0.f);
          heavyObj.setObjMatrix(mH);

          auto folObj = mView.addStaticView(foliageMesh);
          Tempest::Matrix4x4 mF = Tempest::Matrix4x4::mkIdentity();
          mF.translate(0.f, 10.f, 20.f);
          folObj.setObjMatrix(mF);

          services.game.view = &mView;
          camera.setPosition({0.f, 110.f, 380.f});
          camera.setAngles({0.f, -90.f});
          renderer.onWorldChanged();
          renderer.resetTemporal();
          const uint64_t ticksBase = 7000u;
          for(int i = 0; i < 6; ++i) {
            const auto fId = uint8_t((step++) % Resources::MaxFramesInFlight);
            Resources::resetRecycled(fId);
            Resources::updateTextures(nullptr);
            services.game.ticks = ticksBase + uint64_t(i) * 16u;
            Tempest::CommandBuffer cmd;
            {
              auto enc = cmd.startEncoding(device);
              renderer.draw(frame, enc, fId, mView, camera);
            }
            device.submit(cmd).wait();
            }
          auto pix = device.readPixels(frame);
          if(pix.format() != Tempest::TextureFormat::RGBA8)
            pix = Tempest::Pixmap(pix, Tempest::TextureFormat::RGBA8);
          device.waitIdle();
          return pix;
          };

        // Warm up once so all captures use identical resident LOD pages.
        (void)captureMixed(true, true, true);
        ::usleep(30000);
        const auto bin5     = captureMixed(true,  true,  true);
        const auto bin4     = captureMixed(true,  true,  false);
        const auto bin3     = captureMixed(true,  false, false);
        const auto unbinned = captureMixed(false, true,  true);

        int maxVsUnb = 0, maxVs4 = 0, maxVs3 = 0;
        const double maeVsUnb = imageMae(bin5, unbinned, 0, 0, 256, 256, maxVsUnb);
        const double maeVs4   = imageMae(bin5, bin4,     0, 0, 256, 256, maxVs4);
        const double maeVs3   = imageMae(bin5, bin3,     0, 0, 256, 256, maxVs3);
        const int folGreen = greenExcess(bin5, 0, 256);
        const int folWarm  = woodPixCount(bin5, 0, 256);
        require(folGreen > 400 && folWarm > 2000,
                "Stage 6.1c/2B mixed scene must visibly render both green foliage and warm LIGHT/SURFACE/HEAVY geometry");
        return std::tuple{maeVsUnb, maxVsUnb, std::max(maeVs4, maeVs3), std::max(maxVs4, maxVs3)};
        };

      const auto [rigHwUnbMae, rigHwUnbMax, rigHw3Mae, rigHw3Max] = renderFoliageBinCase("OWN_TREE_RIG.3DS", 0.f);
      const auto [rigSwUnbMae, rigSwUnbMax, rigSw3Mae, rigSw3Max] = renderFoliageBinCase("OWN_TREE_RIG.3DS", 64.f);
      const auto [atHwUnbMae,  atHwUnbMax,  atHw3Mae,  atHw3Max]  = renderFoliageBinCase("OWN_TREE_ATEST_IMP.3DS", 0.f);
      const auto [atSwUnbMae,  atSwUnbMax,  atSw3Mae,  atSw3Max]  = renderFoliageBinCase("OWN_TREE_ATEST_IMP.3DS", 64.f);

      std::cout << "GPU Stage 6.1c VIS_RESOLVE_FOLIAGE parity: "
                << "rigHw(unb=" << rigHwUnbMae << "/" << rigHwUnbMax << ",3bin=" << rigHw3Mae << "/" << rigHw3Max << ") "
                << "rigSw(unb=" << rigSwUnbMae << "/" << rigSwUnbMax << ",3bin=" << rigSw3Mae << "/" << rigSw3Max << ") "
                << "atImpHw(unb=" << atHwUnbMae << "/" << atHwUnbMax << ",3bin=" << atHw3Mae << "/" << atHw3Max << ") "
                << "atImpSw(unb=" << atSwUnbMae << "/" << atSwUnbMax << ",3bin=" << atSw3Mae << "/" << atSw3Max << ")\n";
      require(rigHwUnbMae <= 0.05 && rigHwUnbMax <= 1 && rigHw3Mae <= 0.05 && rigHw3Max <= 1 &&
              rigSwUnbMae <= 0.05 && rigSwUnbMax <= 1 && rigSw3Mae <= 0.05 && rigSw3Max <= 1 &&
              atHwUnbMae  <= 0.05 && atHwUnbMax  <= 1 && atHw3Mae  <= 0.05 && atHw3Max  <= 1 &&
              atSwUnbMae  <= 0.05 && atSwUnbMax  <= 1 && atSw3Mae  <= 0.05 && atSw3Max  <= 1,
              "Stage 6.1c VIS_RESOLVE_FOLIAGE 4th bin must match both unbinned and 3-bin fallback within MAE <= 0.05/255 (maxDiff <= 1)");

      // Stage 6.1 adversarial regression checks:
      //   1. Toggle/clamp contracts (Metal <= 64 px cap, 0 when SW or AT-VisBuffer disabled, foliageBin gated by tileBinning).
      VisBuffer::setEnabledOverride(true);
      VisBuffer::setAlphaTestVisBufferOverride(true);
      VisBuffer::setAlphaTestSwOverride(true);
      VisBuffer::setSwThresholdOverride(128.f);
      VisBuffer::setAlphaTestSwThresholdOverride(128.f);
      const float expectedAtCap = VisBuffer::uses64BitAtomics() ? 128.f : 64.f;
      require(VisBuffer::effectiveAlphaTestSwThresholdPx() == expectedAtCap,
              "effectiveAlphaTestSwThresholdPx must clamp >64 px to 64 px on 32-bit Metal");
      VisBuffer::setAlphaTestSwOverride(false);
      require(VisBuffer::effectiveAlphaTestSwThresholdPx() == 0.f,
              "alphaTestSwOverride(false) must zero effectiveAlphaTestSwThresholdPx");
      VisBuffer::setAlphaTestSwOverride(true);
      VisBuffer::setSwThresholdOverride(0.f);
      require(VisBuffer::effectiveAlphaTestSwThresholdPx() == 0.f,
              "swThresholdOverride(0) must zero effectiveAlphaTestSwThresholdPx");
      VisBuffer::setSwThresholdOverride(64.f);
      VisBuffer::setAlphaTestVisBufferOverride(false);
      require(!VisBuffer::alphaTestEarlyRejectEnabled() && VisBuffer::effectiveAlphaTestSwThresholdPx() == 0.f,
              "alphaTestVisBufferOverride(false) must gate both earlyReject and SW AlphaTest");
      VisBuffer::setTileBinningOverride(false);
      require(!VisBuffer::foliageBinEnabled() && !VisBuffer::surfaceBinEnabled(),
              "tileBinningOverride(false) must gate both foliageBinEnabled and surfaceBinEnabled");
      VisBuffer::setTileBinningOverride(true);

      //   2. Multi-mip perspective-foreshortened / oblique AlphaTest SW vs HW parity (front + twoSided back-face).
      (void)renderStage61At("OWN_ATEST_MIP.3DS", true, true, true, 64.f, 64.f, false, {240.f, 100.f,  260.f}, -132.f, -120.f, 60.f);
      ::usleep(30000);
      const auto mipFrSw = renderStage61At("OWN_ATEST_MIP.3DS", true, true, true,  64.f, 64.f, false, {240.f, 100.f,  260.f}, -132.f, -120.f, 60.f);
      const auto mipFrHw = renderStage61At("OWN_ATEST_MIP.3DS", true, true, false, 64.f, 64.f, false, {240.f, 100.f,  260.f}, -132.f, -120.f, 60.f);
      const auto mipBkSw = renderStage61At("OWN_ATEST_MIP.3DS", true, true, true,  64.f, 64.f, false, {240.f, 100.f, -260.f},  132.f,  120.f, -60.f);
      const auto mipBkHw = renderStage61At("OWN_ATEST_MIP.3DS", true, true, false, 64.f, 64.f, false, {240.f, 100.f, -260.f},  132.f,  120.f, -60.f);
      int maxMipFr = 0, maxMipBk = 0;
      const double maeMipFr = imageMae(mipFrSw, mipFrHw, 0, 0, 256, 256, maxMipFr);
      const double maeMipBk = imageMae(mipBkSw, mipBkHw, 0, 0, 256, 256, maxMipBk);
      const int mipFrGreen = greenExcess(mipFrSw, 0, 256);
      const int mipBkGreen = greenExcess(mipBkSw, 0, 256);
      std::cout << "GPU Stage 6.1b oblique multi-mip SW-AlphaTest parity (green=" << mipFrGreen << "/" << mipBkGreen
                << "): frontMae=" << maeMipFr << " (max=" << maxMipFr << ") backMae=" << maeMipBk << " (max=" << maxMipBk << ")\n";
      require(mipFrGreen > 500 && mipBkGreen > 500,
              "oblique multi-mip AlphaTest card must visibly render green texels on front and back views");
      require(maeMipFr <= 0.5 && maeMipBk <= 0.5,
              "oblique multi-mip SW-AlphaTest (front & twoSided back) must match HW-AT within 0.5/255 MAE");

      // Cleanup all Stage 6.1 / 2B overrides cleanly.
      VisualObjects::benchImpostors = VisualObjects::BenchImpostors::Auto;
      Displacement::setEnabled(false);
      VisBuffer::setSurfaceBinOverride(std::nullopt);
      VisBuffer::setFoliageBinOverride(std::nullopt);
      VisBuffer::setTileBinningOverride(std::nullopt);
      VisBuffer::setAlphaTestSwThresholdOverride(std::nullopt);
      VisBuffer::setAlphaTestSwOverride(std::nullopt);
      VisBuffer::setAlphaTestEarlyRejectOverride(std::nullopt);
      VisBuffer::setAlphaTestVisBufferOverride(std::nullopt);
      VisBuffer::setSwThresholdOverride(std::nullopt);
      VisBuffer::setEnabledOverride(std::nullopt);
      services.game.view = &view;
      camera.setAngles({0.f, -90.f});
      renderer.onWorldChanged();
      device.waitIdle();
    }

    // Stage 6.2 contract: Half-Res probe_ambient + Depth/Normal Joint Bilateral Upsample.
    if(Shaders::isGi1Supported() && device.properties().hasStorageFormat(Tempest::TextureFormat::R32F)) {
      auto& shaders62 = Shaders::inst();
      require(!shaders62.probeAmbientHalf.isEmpty() && !shaders62.probeAmbientApply.isEmpty(),
              "Shaders::probeAmbientHalf and probeAmbientApply must compile cleanly");

      auto fp16FromFloat = [](float v) -> uint16_t {
        uint32_t f = 0;
        std::memcpy(&f, &v, sizeof(f));
        const uint32_t sign = (f >> 16u) & 0x8000u;
        const int32_t  exp  = int32_t((f >> 23u) & 0xFFu) - 127 + 15;
        const uint32_t mant = f & 0x7FFFFFu;
        if((f & 0x7FFFFFFFu) == 0u)
          return uint16_t(sign);
        if(exp >= 31)
          return uint16_t(sign | 0x7C00u);
        if(exp <= 0) {
          if(exp < -10)
            return uint16_t(sign);
          const uint32_t m = (mant | 0x800000u) >> uint32_t(14 - exp);
          return uint16_t(sign | (m & 0x3FFu));
          }
        return uint16_t(sign | (uint32_t(exp) << 10u) | (mant >> 13u));
        };
      auto fp16ToFloat = [](uint16_t h) -> float {
        const uint32_t sign = (uint32_t(h & 0x8000u)) << 16u;
        const uint32_t exp  = (h >> 10u) & 0x1Fu;
        const uint32_t mant = h & 0x3FFu;
        uint32_t f = 0;
        if(exp == 0u) {
          if(mant == 0u) {
            f = sign;
            } else {
            uint32_t e = 127u - 14u;
            uint32_t m = mant;
            while((m & 0x400u) == 0u) {
              m <<= 1u;
              --e;
              }
            m &= 0x3FFu;
            f = sign | (e << 23u) | (m << 13u);
            }
          } else if(exp == 31u) {
          f = sign | 0x7F800000u | (mant << 13u);
          } else {
          f = sign | ((exp + 127u - 15u) << 23u) | (mant << 13u);
          }
        float out = 0.f;
        std::memcpy(&out, &f, sizeof(out));
        return out;
        };
      auto fp16IsFinite = [](uint16_t h) -> bool {
        return (h & 0x7C00u) != 0x7C00u;
        };

      // Exact octahedral_32 normal encoder matching shader/common.glsl:431.
      auto encodeOctaNormal = [](Tempest::Vec3 n) -> uint32_t {
        const float l1 = std::abs(n.x) + std::abs(n.y) + std::abs(n.z);
        if(l1 > 0.f) {
          n.x /= l1;
          n.y /= l1;
          n.z /= l1;
          }
        if(n.z < 0.f) {
          const float ox = (1.f - std::abs(n.y)) * (n.x >= 0.f ? 1.f : -1.f);
          const float oy = (1.f - std::abs(n.x)) * (n.y >= 0.f ? 1.f : -1.f);
          n.x = ox;
          n.y = oy;
          }
        auto packSnorm16 = [](float v) -> uint32_t {
          const float c = std::clamp(v, -1.f, 1.f);
          const int32_t iv = int32_t(std::lround(c * 32767.f));
          return uint32_t(int16_t(iv)) & 0xFFFFu;
          };
        return packSnorm16(n.x) | (packSnorm16(n.y) << 16u);
        };

      auto packSkyVisBits = [](uint32_t baseBits, float negVis, float posVis) -> uint32_t {
        uint32_t ret = baseBits & 0xFFu;
        const uint32_t neg = uint32_t(std::clamp(negVis, 0.f, 1.f) * 15.f + 0.5f);
        const uint32_t pos = uint32_t(std::clamp(posVis, 0.f, 1.f) * 15.f + 0.5f);
        for(uint32_t axis = 0u; axis < 3u; ++axis) {
          ret |= neg << (8u + 8u * axis);
          ret |= pos << (12u + 8u * axis);
          }
        return ret;
        };

      constexpr uint32_t W = 65u, H = 65u;
      constexpr uint32_t HW = (W + 1u) / 2u, HH = (H + 1u) / 2u; // 33x33 odd-viewport check

      Camera cam62;
      cam62.setViewport(W, H);
      cam62.setPosition({0.f, 0.f, 0.f});
      cam62.setAngles({0.f, -90.f});

      SceneGlobals::UboGlobal uboCpu {};
      uboCpu.view              = cam62.view();
      uboCpu.project           = cam62.projective();
      uboCpu.projectInv        = uboCpu.project;
      uboCpu.projectInv.inverse();
      uboCpu.viewProject       = cam62.viewProj();
      uboCpu.viewProjectInv    = uboCpu.viewProject;
      uboCpu.viewProjectInv.inverse();
      uboCpu.viewProjectLwcInv = uboCpu.viewProjectInv;
      uboCpu.camPos            = cam62.originLwc();
      const float zN           = cam62.zNear();
      const float zF           = cam62.zFar();
      uboCpu.clipInfo          = {zN * zF, zN - zF, zF};
      uboCpu.screenRes         = {int32_t(W), int32_t(H)};
      uboCpu.screenResInv      = {1.f / float(W), 1.f / float(H)};
      uboCpu.probeLodScale     = 0.002f;
      uboCpu.exposure          = 1e-5f;
      uboCpu.GSunIntensity     = 1.f;
      uboCpu.sunDir            = {0.f, 0.8f, 0.6f};
      uboCpu.viewFlags         = SceneGlobals::VF_CONTACT_AO | SceneGlobals::VF_PROBE_SPECULAR | SceneGlobals::VF_CROWN_MASK;
      uboCpu.viewFlags2        = SceneGlobals::VF2_SKIN_SSS;
      const auto uboScene = device.ssbo(&uboCpu, sizeof(uboCpu));

      // Depth population UBO (viewProject = Identity so mesh vertices specify exact NDC coords and depths).
      SceneGlobals::UboGlobal uboDepthCpu = uboCpu;
      uboDepthCpu.viewProject = Tempest::Matrix4x4::mkIdentity();
      const auto uboDepth = device.ssbo(&uboDepthCpu, sizeof(uboDepthCpu));

      // Populate Temp ZBuffer (65x65 Depth32F) via main_obj_d_slot on 5 non-overlapping NDC quads:
      //   1. Top-left  [0..32)  x [0..32): z=0.90 (flat lit wall + spec/skin/hair)
      //   2a.Top-right [32..47) x [0..32): z=0.50 (foreground occluder)
      //   2b.Top-right [47..65) x [0..32): z=0.95 (background wall behind discontinuity at odd x=47)
      //   3a.Bot-left  [0..15)  x [32..65): z=1.0 (sky, untouched after clear)
      //   3b.Bot-left  [15..32) x [32..65): z=0.80 (BK_CROWN | BK_FOLIAGE leaf next to sky at odd x=15)
      //   4. Bot-right [32..65) x [32..65): z=0.85 (bright daytime probe > 65504.0 unscaled)
      auto zbuf = device.zbuffer(Tempest::TextureFormat::Depth32F, W, H);
      {
        std::vector<Resources::Vertex> verts;
        std::vector<uint32_t> inds;
        auto addQuad = [&](uint32_t x0, uint32_t y0, uint32_t x1, uint32_t y1, float zVal) {
          const float nx0 = (float(x0) / float(W)) * 2.f - 1.f;
          const float nx1 = (float(x1) / float(W)) * 2.f - 1.f;
          const float ny0 = (float(y0) / float(H)) * 2.f - 1.f;
          const float ny1 = (float(y1) / float(H)) * 2.f - 1.f;
          const uint32_t base = uint32_t(verts.size());
          verts.push_back({{nx0, ny0, zVal}, {0.f, 0.f, 1.f}, {0.f, 0.f}, 0xFFFFFFFFu});
          verts.push_back({{nx1, ny0, zVal}, {0.f, 0.f, 1.f}, {1.f, 0.f}, 0xFFFFFFFFu});
          verts.push_back({{nx1, ny1, zVal}, {0.f, 0.f, 1.f}, {1.f, 1.f}, 0xFFFFFFFFu});
          verts.push_back({{nx0, ny1, zVal}, {0.f, 0.f, 1.f}, {0.f, 1.f}, 0xFFFFFFFFu});
          inds.push_back(base + 0u); inds.push_back(base + 1u); inds.push_back(base + 2u);
          inds.push_back(base + 0u); inds.push_back(base + 2u); inds.push_back(base + 3u);
          };
        addQuad( 0u,  0u, 32u, 32u, 0.92f);
        addQuad(32u,  0u, 47u, 32u, 0.50f);
        addQuad(47u,  0u, 65u, 32u, 0.96f);
        addQuad(15u, 32u, 32u, 65u, 0.78f);
        addQuad(32u, 32u, 65u, 65u, 0.875f);

        Material dMat;
        dMat.alpha = Material::Solid;
        StaticMesh dMesh(dMat, std::move(verts), std::move(inds));
        DrawBuckets dBuckets;
        auto dBkt = dBuckets.alloc(dMat, dMesh);
        const uint32_t task[4] = {0u, 0u, dBkt.toInt(), 0u};
        const auto payloadBuf = device.ssbo(task, sizeof(task));
        const float identity[16] = {1.f,0.f,0.f, 0.f,1.f,0.f, 0.f,0.f,1.f, 0.f,0.f,0.f, 0.f,0.f,0.f,0.f};
        const auto instBuf = device.ssbo(identity, sizeof(identity));

        Tempest::RenderState dState;
        dState.setCullFaceMode(Tempest::RenderState::CullMode::NoCull);
        dState.setZTestMode(Tempest::RenderState::ZTestMode::Always);
        dState.setZWriteEnabled(true);
        const auto psoDepth = device.pipeline(
          Tempest::Topology::Triangles, dState,
          device.shader(GothicShader::main_obj_d_slot_vert_sprv.data, GothicShader::main_obj_d_slot_vert_sprv.len),
          device.shader(GothicShader::main_obj_d_slot_frag_sprv.data, GothicShader::main_obj_d_slot_frag_sprv.len));

        auto cmd = device.commandBuffer();
        {
          auto enc = cmd.startEncoding(device);
          dBuckets.commit(enc, 0u);
          enc.setFramebuffer({}, {zbuf, 1.f, Tempest::Preserve});
          enc.setBinding(0, uboDepth);
          enc.setBinding(1, payloadBuf);
          enc.setBinding(2, instBuf);
          enc.setBinding(3, dBuckets.ssbo());
          enc.setBinding(4, dBkt->iboBuffer());
          enc.setBinding(5, dBkt->vboBuffer());
          const uint32_t push[2] = {0u, 1u};
          enc.setPushData(push);
          enc.setPipeline(psoDepth);
          enc.draw(nullptr, 0u, uint32_t(dMesh.ibo.size()));
        }
        device.submit(cmd).wait();
      }

      // Build synthetic 65x65 G-buffer textures (gbufDiffuse, gbufNormal, gbufOrm, contactAo, skyViewLut).
      Tempest::Pixmap diffPm(W, H, Tempest::TextureFormat::RGBA8);
      Tempest::Pixmap normPm(W, H, Tempest::TextureFormat::R32U);
      Tempest::Pixmap ormPm (W, H, Tempest::TextureFormat::RGBA8);
      Tempest::Pixmap aoPm  (W, H, Tempest::TextureFormat::RGBA8);
      Tempest::Pixmap skyPm (16u, 16u, Tempest::TextureFormat::RGBA16F);

      const uint32_t normFront = encodeOctaNormal({0.f, 0.f, 1.f});
      const uint32_t normTilt  = encodeOctaNormal(Tempest::Vec3::normalize({0.25f, 0.25f, 0.93f}));
      auto* diffPx = static_cast<uint8_t*>(diffPm.data());
      auto* normPx = static_cast<uint32_t*>(normPm.data());
      auto* ormPx  = static_cast<uint8_t*>(ormPm.data());
      auto* aoPx   = static_cast<uint8_t*>(aoPm.data());

      for(uint32_t y = 0u; y < H; ++y) {
        for(uint32_t x = 0u; x < W; ++x) {
          const size_t idx = size_t(y) * W + x;
          const size_t o4  = idx * 4u;
          // Defaults: neutral grey albedo, front normal, matte ownMaterial ORM, ao=1.
          diffPx[o4 + 0] = 190u; diffPx[o4 + 1] = 190u; diffPx[o4 + 2] = 190u; diffPx[o4 + 3] = 0u;
          normPx[idx]    = normFront;
          ormPx[o4 + 0]  = 255u; ormPx[o4 + 1]  = 220u; ormPx[o4 + 2]  = 0u;   ormPx[o4 + 3]  = 255u;
          aoPx[o4 + 0]   = 255u; aoPx[o4 + 1]   = 255u; aoPx[o4 + 2]   = 255u; aoPx[o4 + 3]   = 255u;

          if(x < 32u && y < 32u) {
            // Region 1: flat lit wall; inner patch [20..28) exercises specular, skin, hair.
            if(x >= 20u && x < 24u && y >= 20u && y < 24u) {
              // Specular surface (probeSpecOn == true)
              diffPx[o4 + 0] = 210u; diffPx[o4 + 1] = 200u; diffPx[o4 + 2] = 180u; diffPx[o4 + 3] = 0u;
              ormPx[o4 + 1]  = 45u;  ormPx[o4 + 2]  = 230u; ormPx[o4 + 3]  = 255u;
              normPx[idx]    = normTilt;
              } else if(x >= 24u && x < 28u && y >= 20u && y < 24u) {
              // Skin (VF2_SKIN_SSS + GBufSkinBits = 0x30)
              diffPx[o4 + 0] = 220u; diffPx[o4 + 1] = 170u; diffPx[o4 + 2] = 145u; diffPx[o4 + 3] = 0x30u;
              ormPx[o4 + 1]  = 110u; ormPx[o4 + 2]  = 0u;   ormPx[o4 + 3]  = 255u;
              normPx[idx]    = normTilt;
              } else if(x >= 20u && x < 28u && y >= 24u && y < 28u) {
              // Hair (GBufHairBit = 0x10)
              diffPx[o4 + 0] = 110u; diffPx[o4 + 1] = 80u;  diffPx[o4 + 2] = 55u;  diffPx[o4 + 3] = 0x10u;
              ormPx[o4 + 1]  = 100u; ormPx[o4 + 2]  = 64u;  ormPx[o4 + 3]  = 255u;
              }
            } else if(x >= 32u && y < 32u) {
            // Region 2: sharp depth discontinuity at odd x=47 (fg z=0.50 vs bg z=0.95)
            diffPx[o4 + 0] = 200u; diffPx[o4 + 1] = 200u; diffPx[o4 + 2] = 200u; diffPx[o4 + 3] = 0u;
            } else if(x < 32u && y >= 32u) {
            if(x < 15u) {
              // Region 3a: Sky (z=1.0)
              diffPx[o4 + 0] = 255u; diffPx[o4 + 1] = 0u; diffPx[o4 + 2] = 255u; diffPx[o4 + 3] = 0u;
              normPx[idx]    = 0u;
              } else {
              // Region 3b: Foliage (BK_CROWN | BK_FOLIAGE -> hint = 0x41)
              diffPx[o4 + 0] = 65u;  diffPx[o4 + 1] = 185u; diffPx[o4 + 2] = 75u; diffPx[o4 + 3] = 0x41u;
              ormPx[o4 + 0]  = 230u; ormPx[o4 + 1]  = 200u; ormPx[o4 + 2] = 140u; ormPx[o4 + 3] = 255u;
              }
            } else {
            // Region 4: Bright daytime probe (> 65504.0 unscaled)
            diffPx[o4 + 0] = 220u; diffPx[o4 + 1] = 215u; diffPx[o4 + 2] = 210u; diffPx[o4 + 3] = 0u;
            }
          }
        }
      {
        auto* skyPx = static_cast<uint16_t*>(skyPm.data());
        for(size_t i = 0u; i < 16u * 16u; ++i) {
          skyPx[i * 4u + 0] = fp16FromFloat(0.4f);
          skyPx[i * 4u + 1] = fp16FromFloat(0.6f);
          skyPx[i * 4u + 2] = fp16FromFloat(1.0f);
          skyPx[i * 4u + 3] = fp16FromFloat(1.0f);
          }
      }

      const auto gbufDiffuseTex = device.texture(diffPm, false);
      const auto gbufNormalTex  = device.texture(normPm, false);
      const auto gbufOrmTex     = device.texture(ormPm,  false);
      const auto contactAoTex   = device.texture(aoPm,   false);
      const auto skyViewLutTex  = device.texture(skyPm,  false);

      // Build synthetic probe grid covering [-7..7] x [-7..7] x [-10..1] (25 cm step, lod=0).
      constexpr uint32_t HashLen = 65536u;
      std::vector<uint32_t> hashTableCpu(HashLen, 0xFFFFFFFFu);

      struct ProbeCpu {
        float    pos[3];
        uint32_t pNext;
        uint32_t normal;
        uint32_t lastUse;
        uint32_t turn;
        uint32_t bits;
        };
      static_assert(sizeof(ProbeCpu) == 32);

      std::vector<ProbeCpu> probesCpu;
      std::vector<std::array<float, 3>> probeDc;
      probesCpu.reserve(4096);
      probeDc.reserve(4096);

      const uint32_t tracedVisBits = packSkyVisBits(0x2u /*TRACED_BIT*/, 0.75f, 0.75f);
      for(int32_t gz = -11; gz <= 1; ++gz) {
        for(int32_t gy = -8; gy <= 8; ++gy) {
          for(int32_t gx = -8; gx <= 8; ++gx) {
            const uint32_t pid = uint32_t(probesCpu.size());
            uint32_t hv = uint32_t(gx) * 374761393u + uint32_t(gy) * 668265263u + uint32_t(gz) * 2147483647u;
            hv ^= hv >> 15u;
            hv *= 0x85EBCA6Bu;
            hv ^= hv >> 13u;
            hv *= 0xC2B2AE35u;
            hv ^= hv >> 16u;
            const uint32_t h = hv % HashLen;
            ProbeCpu p {};
            p.pos[0] = float(gx) * 25.f;
            p.pos[1] = float(gy) * 25.f;
            p.pos[2] = float(gz) * 25.f;
            p.pNext  = hashTableCpu[h];
            p.bits   = tracedVisBits;
            hashTableCpu[h] = pid;
            probesCpu.push_back(p);

            // Partition probe radiance into 5 disjoint Z-shells (in probeStoreScale = 1/256 units):
            //   - Region 2a (fg z=0.50, linZ=20 cm,  gz==0):      warm orange-red (600, 120, 40)
            //   - Region 3b (fol z=0.78, linZ=45 cm, gz==-1):     emerald foliage (120, 400, 140)
            //   - Region 4  (bright z=0.875, linZ=80 cm, gz in [-3,-2]): >65504 unscaled (1600, 1400, 1200)
            //   - Region 1  (wall z=0.92, linZ=125 cm, gz in [-5,-4]): green-gold (240, 320, 160)
            //   - Region 2b (bg z=0.96, linZ=250 cm, gz <= -6):   cool blue-cyan (40, 200, 700)
            std::array<float, 3> dc = {240.f, 320.f, 160.f};
            if(gz >= 0)
              dc = {600.f, 120.f, 40.f};
            else if(gz == -1)
              dc = {120.f, 400.f, 140.f};
            else if(gz >= -3)
              dc = {1600.f, 1400.f, 1200.f};
            else if(gz >= -5)
              dc = {240.f, 320.f, 160.f};
            else
              dc = {40.f, 200.f, 700.f};
            probeDc.push_back(dc);
            }
          }
        }

      // ProbesBuffer: 64-byte ProbesHeader + Probe[count]
      std::vector<uint8_t> probesBufCpu(64u + probesCpu.size() * sizeof(ProbeCpu), 0u);
      const uint32_t probeCount = uint32_t(probesCpu.size());
      std::memcpy(probesBufCpu.data(), &probeCount, sizeof(probeCount));
      std::memcpy(probesBufCpu.data() + 64u, probesCpu.data(), probesCpu.size() * sizeof(ProbeCpu));

      const auto hashSsbo   = device.ssbo(hashTableCpu.data(), hashTableCpu.size() * sizeof(uint32_t));
      const auto probesSsbo = device.ssbo(probesBufCpu.data(), probesBufCpu.size());

      Tempest::Pixmap probesLightPm(1024u, 512u, Tempest::TextureFormat::RGBA16F);
      std::memset(probesLightPm.data(), 0, probesLightPm.dataSize());
      {
        auto* pl = static_cast<uint16_t*>(probesLightPm.data());
        constexpr float invY0 = 1.f / 0.282095f;
        for(uint32_t pid = 0u; pid < probeCount; ++pid) {
          const uint32_t tx = (pid & 0xFFu) * 4u;
          const uint32_t ty = ((pid >> 8u) & 0xFFu) * 2u;
          const size_t off0 = (size_t(ty) * 1024u + tx) * 4u;
          pl[off0 + 0] = fp16FromFloat(probeDc[pid][0] * invY0);
          pl[off0 + 1] = fp16FromFloat(probeDc[pid][1] * invY0);
          pl[off0 + 2] = fp16FromFloat(probeDc[pid][2] * invY0);
          pl[off0 + 3] = fp16FromFloat(probeDc[pid][0] * 0.05f); // mild directional Y1 term
          }
      }
      const auto probesLightingTex = device.texture(probesLightPm, false);

      // Build explicit pipelines for BOTH MATERIAL_MAPS (_orm) and non-MATERIAL_MAPS.
      Tempest::RenderState ambState;
      ambState.setBlendSource  (Tempest::RenderState::BlendMode::One);
      ambState.setBlendDest    (Tempest::RenderState::BlendMode::SrcAlpha);
      ambState.setZTestMode    (Tempest::RenderState::ZTestMode::NoEqual);
      ambState.setZWriteEnabled(false);

      const auto psoHalfOrm = device.pipeline(device.shader(GothicShader::probe_ambient_half_orm_comp_sprv.data,
                                                            GothicShader::probe_ambient_half_orm_comp_sprv.len));
      const auto psoHalfPlain = device.pipeline(device.shader(GothicShader::probe_ambient_half_comp_sprv.data,
                                                              GothicShader::probe_ambient_half_comp_sprv.len));
      const auto psoApplyOrm = device.pipeline(
        Tempest::Topology::Triangles, ambState,
        device.shader(GothicShader::triangle_vert_sprv.data, GothicShader::triangle_vert_sprv.len),
        device.shader(GothicShader::probe_ambient_apply_orm_frag_sprv.data, GothicShader::probe_ambient_apply_orm_frag_sprv.len));
      const auto psoApplyPlain = device.pipeline(
        Tempest::Topology::Triangles, ambState,
        device.shader(GothicShader::triangle_vert_sprv.data, GothicShader::triangle_vert_sprv.len),
        device.shader(GothicShader::probe_ambient_apply_frag_sprv.data, GothicShader::probe_ambient_apply_frag_sprv.len));
      const auto psoLegacyOrm = device.pipeline(
        Tempest::Topology::Triangles, ambState,
        device.shader(GothicShader::probe_ambient_vert_sprv.data, GothicShader::probe_ambient_vert_sprv.len),
        device.shader(GothicShader::probe_ambient_orm_frag_sprv.data, GothicShader::probe_ambient_orm_frag_sprv.len));
      const auto psoLegacyPlain = device.pipeline(
        Tempest::Topology::Triangles, ambState,
        device.shader(GothicShader::probe_ambient_vert_sprv.data, GothicShader::probe_ambient_vert_sprv.len),
        device.shader(GothicShader::probe_ambient_frag_sprv.data, GothicShader::probe_ambient_frag_sprv.len));

      require(!psoHalfOrm.isEmpty() && !psoApplyOrm.isEmpty() && !psoLegacyOrm.isEmpty() &&
              !psoHalfPlain.isEmpty() && !psoApplyPlain.isEmpty() && !psoLegacyPlain.isEmpty(),
              "All Stage 6.2 _orm and non-MATERIAL_MAPS pipelines must load cleanly");

      auto halfDiffSky  = device.image2d(Tempest::TextureFormat::RGBA16F, HW, HH);
      auto halfFolCrown = device.image2d(Tempest::TextureFormat::RGBA16F, HW, HH);
      auto halfDepth    = device.image2d(Tempest::TextureFormat::R32F,    HW, HH);
      auto halfNormal   = device.image2d(Tempest::TextureFormat::R32U,    HW, HH);
      auto outRef       = device.attachment(Tempest::TextureFormat::RGBA16F, W, H);
      auto outHalf      = device.attachment(Tempest::TextureFormat::RGBA16F, W, H);

      const Tempest::Vec4 sentinelClear(0.25f, 0.5f, 0.75f, 0.5f);
      const auto nearestClamp = Tempest::Sampler::nearest(Tempest::ClampMode::ClampToEdge);

      auto runSyntheticMode = [&](bool withOrm, const char* label) {
        const auto& psoHalf   = withOrm ? psoHalfOrm   : psoHalfPlain;
        const auto& psoApply  = withOrm ? psoApplyOrm  : psoApplyPlain;
        const auto& psoLegacy = withOrm ? psoLegacyOrm : psoLegacyPlain;

        auto cmd = device.commandBuffer();
        {
          auto enc = cmd.startEncoding(device);
          // 1. Legacy full-res reference pass into outRef.
          enc.setFramebuffer({{outRef, sentinelClear, Tempest::Preserve}}, {zbuf, Tempest::Readonly});
          enc.setBinding(0, uboScene);
          enc.setBinding(1, gbufDiffuseTex, Tempest::Sampler::nearest());
          enc.setBinding(2, gbufNormalTex,  Tempest::Sampler::nearest());
          enc.setBinding(3, contactAoTex,   nearestClamp);
          enc.setBinding(4, zbuf,           Tempest::Sampler::nearest());
          enc.setBinding(5, hashSsbo);
          enc.setBinding(6, probesSsbo);
          enc.setBinding(7, probesLightingTex, Tempest::Sampler::nearest());
          if(withOrm) {
            enc.setBinding(12, gbufOrmTex,    Tempest::Sampler::nearest());
            enc.setBinding(13, skyViewLutTex, Tempest::Sampler::bilinear());
            }
          enc.setPipeline(psoLegacy);
          enc.draw(nullptr, 0u, 3u);

          // 2. Half-res compute gather into halfDiffSky / halfDepth / halfNormal / halfFolCrown.
          enc.setFramebuffer({});
          enc.setBinding(0, uboScene);
          enc.setBinding(1, gbufDiffuseTex, Tempest::Sampler::nearest());
          enc.setBinding(2, gbufNormalTex,  Tempest::Sampler::nearest());
          enc.setBinding(3, zbuf,           Tempest::Sampler::nearest());
          enc.setBinding(4, hashSsbo);
          enc.setBinding(5, probesSsbo);
          enc.setBinding(6, probesLightingTex, Tempest::Sampler::nearest());
          enc.setBinding(7, halfDiffSky);
          enc.setBinding(8, halfDepth);
          enc.setBinding(9, halfNormal);
          if(withOrm) {
            enc.setBinding(10, gbufOrmTex, Tempest::Sampler::nearest());
            enc.setBinding(11, halfFolCrown);
            }
          enc.setPipeline(psoHalf);
          enc.dispatchThreads(HW, HH);

          // 3. Full-res joint bilateral upsample + apply into outHalf.
          enc.setFramebuffer({{outHalf, sentinelClear, Tempest::Preserve}}, {zbuf, Tempest::Readonly});
          enc.setBinding(0, uboScene);
          enc.setBinding(1, gbufDiffuseTex, Tempest::Sampler::nearest());
          enc.setBinding(2, gbufNormalTex,  Tempest::Sampler::nearest());
          enc.setBinding(3, contactAoTex,   nearestClamp);
          enc.setBinding(4, zbuf,           Tempest::Sampler::nearest());
          enc.setBinding(5, halfDiffSky,    nearestClamp);
          enc.setBinding(6, halfDepth,      nearestClamp);
          enc.setBinding(7, halfNormal,     nearestClamp);
          if(withOrm) {
            enc.setBinding(8,  halfFolCrown,      nearestClamp);
            enc.setBinding(9,  probesLightingTex, Tempest::Sampler::nearest());
            enc.setBinding(12, gbufOrmTex,        Tempest::Sampler::nearest());
            enc.setBinding(13, skyViewLutTex,     Tempest::Sampler::bilinear());
            }
          enc.setPipeline(psoApply);
          enc.draw(nullptr, 0u, 3u);
        }
        device.submit(cmd).wait();

        const auto pmHalfDiff = device.readPixels(halfDiffSky);
        const auto pmHalfFol  = device.readPixels(halfFolCrown);
        const auto pmHalfDep  = device.readPixels(halfDepth);
        const auto pmRef      = device.readPixels(outRef);
        const auto pmHalf     = device.readPixels(outHalf);

        const auto* hDiffData = static_cast<const uint16_t*>(pmHalfDiff.data());
        const auto* hFolData  = static_cast<const uint16_t*>(pmHalfFol.data());
        const auto* hDepData  = static_cast<const float*>(pmHalfDep.data());
        const auto* refData   = static_cast<const uint16_t*>(pmRef.data());
        const auto* halfData  = static_cast<const uint16_t*>(pmHalf.data());

        // Check zero NaNs/Inf in half-res intermediates (including >65504 unscaled bright probe).
        float maxHalfDiffVal = 0.f;
        for(uint32_t i = 0u; i < HW * HH * 4u; ++i) {
          require(fp16IsFinite(hDiffData[i]), std::string(label) + ": halfDiffSky must not overflow FP16 to Inf/NaN");
          maxHalfDiffVal = std::max(maxHalfDiffVal, fp16ToFloat(hDiffData[i]));
          if(withOrm)
            require(fp16IsFinite(hFolData[i]), std::string(label) + ": halfFolCrown must not overflow FP16 to Inf/NaN");
          }
        require(maxHalfDiffVal > 260.f,
                std::string(label) + ": bright probe must store > 256 in probeStoreScale units (>65504 unscaled) without FP16 overflow");
        require(std::abs(hDepData[0] - 0.92f) < 1e-4f &&
                std::abs(hDepData[2u * HW + 20u] - 0.50f) < 1e-4f &&
                std::abs(hDepData[2u * HW + 26u] - 0.96f) < 1e-4f &&
                std::abs(hDepData[20u * HW + 2u] - 1.00f) < 1e-4f &&
                std::abs(hDepData[20u * HW + 10u] - 0.78f) < 1e-4f,
                std::string(label) + ": halfDepth must match expected 2x2 min-depth regions");

        // Verify zero NaNs/Inf, zero sky-pixel writes, flat interior parity, and zero edge bleeding.
        double flatMaeSum = 0.0;
        size_t flatCount  = 0u;
        double maxFlatErr = 0.0;
        double maxBgBleed = 0.0;
        double maxFolErr  = 0.0;

        for(uint32_t y = 0u; y < H; ++y) {
          for(uint32_t x = 0u; x < W; ++x) {
            const size_t o = (size_t(y) * W + x) * 4u;
            float r4[4] = {}, h4[4] = {};
            for(size_t c = 0u; c < 4u; ++c) {
              require(fp16IsFinite(refData[o + c]) && fp16IsFinite(halfData[o + c]),
                      std::string(label) + ": final RGBA16F output must contain zero NaNs/Inf");
              r4[c] = fp16ToFloat(refData[o + c]);
              h4[c] = fp16ToFloat(halfData[o + c]);
              }

            // Sky pixels (x < 15, y >= 32, z == 1.0): must stay untouched at sentinelClear!
            if(x < 15u && y >= 32u) {
              require(std::abs(h4[0] - sentinelClear.x) < 1e-3f &&
                      std::abs(h4[1] - sentinelClear.y) < 1e-3f &&
                      std::abs(h4[2] - sentinelClear.z) < 1e-3f &&
                      std::abs(h4[3] - sentinelClear.w) < 1e-3f,
                      std::string(label) + ": sky pixels (z==1.0) must not be written by probe_ambient_apply");
              continue;
              }

            // Flat interior region (4..18, 4..18): must match legacy full-res within MAE <= 1e-3 HDR.
            if(x >= 4u && x < 18u && y >= 4u && y < 18u) {
              for(size_t c = 0u; c < 3u; ++c) {
                const double e = std::abs(double(h4[c]) - double(r4[c]));
                flatMaeSum += e;
                maxFlatErr = std::max(maxFlatErr, e);
                ++flatCount;
                }
              }

            // Sharp depth discontinuity edge (background side x in [47..51], y in [4..28]): zero fg warm-red bleed!
            if(x >= 47u && x <= 51u && y >= 4u && y < 28u) {
              for(size_t c = 0u; c < 3u; ++c)
                maxBgBleed = std::max(maxBgBleed, std::abs(double(h4[c]) - double(r4[c])));
              require(h4[2] > h4[0] * 2.0f && h4[0] > 0.f,
                      std::string(label) + ": background edge next to foreground discontinuity must stay cool-blue (zero warm fg bleed)");
              }

            // Foliage edge adjacent to sky (x in [15..19], y in [34..60]): zero sky contamination!
            if(x >= 15u && x <= 19u && y >= 34u && y < 60u) {
              for(size_t c = 0u; c < 3u; ++c)
                maxFolErr = std::max(maxFolErr, std::abs(double(h4[c]) - double(r4[c])));
              require(h4[1] > h4[0] * 1.5f && h4[1] > h4[2] * 1.5f,
                      std::string(label) + ": foliage edge adjacent to sky must remain green (zero sky contamination)");
              }
            }
          }

        const double flatMae = flatCount > 0u ? (flatMaeSum / double(flatCount)) : 0.0;
        std::cout << "GPU Stage 6.2 synthetic 65x65 parity (" << label << "): flatMae=" << flatMae
                  << " (max=" << maxFlatErr << "), bgEdgeMaxErr=" << maxBgBleed
                  << ", foliageEdgeMaxErr=" << maxFolErr
                  << ", maxHalfDiffSky=" << maxHalfDiffVal << "\n";
        require(flatMae <= 1e-3,
                std::string(label) + ": flat interior region must match full-res probe_ambient within MAE <= 1e-3 HDR");
        require(maxBgBleed <= 5e-3 && maxFolErr <= 5e-3,
                std::string(label) + ": sharp depth and sky/foliage edges must match full-res without bleeding");
        };

      runSyntheticMode(true,  "MATERIAL_MAPS_orm");
      runSyntheticMode(false, "non_MATERIAL_MAPS");

      // If RT scene is supported, also run live Renderer parity (GiAmbientHalfRes=1 vs 0, MAE <= 0.5/255).
      if(Shaders::options().doRtScene && ::Settings::options().doGi != GiMethod::IrrC) {
        const int savedTaa  = ::Settings::getI("INTERNAL", "taa");
        const int savedSsao = ::Settings::getI("ENGINE",   "zCloudShadowScale");
        const bool giInitiallyActive =
          (::Settings::options().doGi != GiMethod::None) &&
          ((::Settings::options().doGi == GiMethod::Probes && Shaders::isGi1Supported()) ||
           (::Settings::options().doGi == GiMethod::IrrC   && Shaders::isGi2Supported()));
        bool giActive = giInitiallyActive;
        auto setGiActive = [&](bool want) {
          if(want != giActive) {
            GameServices::inst().toggleGi();
            giActive = want;
            }
          };

        ::Settings::setI("INTERNAL", "taa", 0);
        ::Settings::setI("ENGINE",   "zCloudShadowScale", 1);
        setGiActive(true);

        auto renderLiveGi = [&](bool halfOn) -> Tempest::Pixmap {
          GiAmbientHalfRes::setEnabledOverride(halfOn);
          renderer.onWorldChanged();
          renderer.resetTemporal();
          services.game.ticks = 45000u;
          for(int i = 0; i < 8; ++i) {
            const auto fId = uint8_t((step++) % Resources::MaxFramesInFlight);
            Resources::resetRecycled(fId);
            Resources::updateTextures(nullptr);
            services.game.ticks = 45000u + uint64_t(i) * 16u;
            Tempest::CommandBuffer cmd;
            {
              auto enc = cmd.startEncoding(device);
              renderer.draw(frame, enc, fId, view, camera);
            }
            device.submit(cmd).wait();
            }
          auto pix = device.readPixels(frame);
          if(pix.format() != Tempest::TextureFormat::RGBA8)
            pix = Tempest::Pixmap(pix, Tempest::TextureFormat::RGBA8);
          device.waitIdle();
          return pix;
          };

        (void)renderLiveGi(true);
        ::usleep(40000);
        const auto liveHalfOn  = renderLiveGi(true);
        const auto liveHalfOff = renderLiveGi(false);
        int maxLiveDiff = 0;
        const double liveMae = imageMae(liveHalfOn, liveHalfOff, 0, 0, 256, 256, maxLiveDiff);
        std::cout << "GPU Stage 6.2 live Renderer GI half-res parity: mae=" << liveMae << " (max=" << maxLiveDiff << ")\n";
        require(liveMae <= 0.5,
                "Stage 6.2 live Renderer GiAmbientHalfRes=1 must match full-res within 0.5/255 MAE");

        GiAmbientHalfRes::setEnabledOverride(std::nullopt);
        setGiActive(giInitiallyActive);
        ::Settings::setI("ENGINE",   "zCloudShadowScale", savedSsao);
        ::Settings::setI("INTERNAL", "taa", savedTaa);
        renderer.onWorldChanged();
        device.waitIdle();
        }
    }

    // Stage 6.3 contract: RT-GI 2x2 Jittered GI-Alloc, Active-Probe Indirect Compaction, Zero-Probe Dispatch & Renderer Parity.
    if(Shaders::isGi1Supported()) {
      auto& shaders63 = Shaders::inst();
      require(!shaders63.probeInit.isEmpty() && !shaders63.probeClear.isEmpty() &&
              !shaders63.probeVote.isEmpty() && !shaders63.probePrune.isEmpty() &&
              !shaders63.probeAlocation.isEmpty() && !shaders63.probeClearVotes.isEmpty() &&
              !shaders63.probeClearHash.isEmpty() && !shaders63.probeMakeHash.isEmpty() &&
              !shaders63.probeRelight.isEmpty() && !shaders63.probeRelightNew.isEmpty() &&
              !shaders63.probeLighting.isEmpty(),
              "All Stage 6.3 GI compute pipelines must compile cleanly under isGi1Supported()");
      shaders63.prepareOrderedProbes();
      require(!shaders63.probeMakeHashOrdered.isEmpty(),
              "probeMakeHashOrdered must compile cleanly via prepareOrderedProbes()");

      struct ProbesHeader63 {
        uint32_t count, iterator, iterator2, tracedCount;
        uint32_t watch, newCount, iterator3, frame;
        uint32_t evictAge, reqCount, hitCount, freedCount;
        uint32_t expireAge, lightReset, padd1[2];
        };
      struct Probe63 {
        float    pos[3];
        uint32_t pNext;
        uint32_t normal;
        uint32_t lastUse;
        uint32_t turn;
        uint32_t bits;
        };
      static_assert(sizeof(ProbesHeader63) == 64 && sizeof(Probe63) == 32);

      constexpr uint32_t HashLen   = 2'097'152u;
      constexpr uint32_t EmptySlot = 0xFFFFFFFFu;
      constexpr uint32_t MaxProbes = 1024u;
      constexpr uint32_t UnusedBit = 0x1u;
      constexpr uint32_t TracedBit = 0x2u;
      constexpr uint32_t NewBit    = 0x10u;
      constexpr uint32_t SeenBit   = 0x20u;

      auto voteTable    = device.ssbo(Tempest::Uninitialized, size_t(HashLen) * sizeof(uint32_t));
      auto hashTable    = device.ssbo(Tempest::Uninitialized, size_t(HashLen) * sizeof(uint32_t));
      auto probesSsbo   = device.ssbo(Tempest::Uninitialized, sizeof(ProbesHeader63) + size_t(MaxProbes) * sizeof(Probe63));
      auto freeList     = device.ssbo(Tempest::Uninitialized, sizeof(int32_t) + size_t(MaxProbes) * sizeof(uint32_t));
      auto newList      = device.ssbo(Tempest::Uninitialized, size_t(MaxProbes) * sizeof(uint32_t));
      auto voteTiles    = device.ssbo(Tempest::Uninitialized, 64u * sizeof(uint32_t));
      auto requests     = device.ssbo(Tempest::Uninitialized, (64u + 64u * 4u) * sizeof(uint32_t));
      auto activeProbes = device.ssbo(Tempest::Uninitialized, (12u + 2u * MaxProbes) * sizeof(uint32_t));

      // 1. 4-frame stride=2 GI-Alloc loop on synthetic 64x64 GBuffer + depth + 1x1 edge case (tidSh == 0xFFFFFFFFu).
      {
        constexpr uint32_t W = 64u, H = 64u;
        Camera cam63;
        cam63.setViewport(W, H);
        cam63.setPosition({0.f, 0.f, 0.f});
        cam63.setAngles({0.f, -90.f});

        SceneGlobals::UboGlobal uboCpu {};
        uboCpu.view              = cam63.view();
        uboCpu.project           = cam63.projective();
        uboCpu.projectInv        = uboCpu.project;
        uboCpu.projectInv.inverse();
        uboCpu.viewProject       = cam63.viewProj();
        uboCpu.viewProjectInv    = uboCpu.viewProject;
        uboCpu.viewProjectInv.inverse();
        uboCpu.viewProjectLwcInv = uboCpu.viewProjectInv;
        uboCpu.camPos            = cam63.originLwc();
        const float zN           = cam63.zNear();
        const float zF           = cam63.zFar();
        uboCpu.clipInfo          = {zN * zF, zN - zF, zF};
        uboCpu.screenRes         = {int32_t(W), int32_t(H)};
        uboCpu.screenResInv      = {1.f / float(W), 1.f / float(H)};
        uboCpu.probeLodScale     = 0.f; // force lod = 0 (25 cm)
        const auto uboScene = device.ssbo(&uboCpu, sizeof(uboCpu));

        auto depthForDist = [&](float distCm) {
          Tempest::Vec3 p{0.f, 0.f, -distCm};
          cam63.viewProj().project(p);
          return p.z;
          };
        const float tierDepth[2][2] = {
          {depthForDist(50.f),  depthForDist(100.f)},
          {depthForDist(150.f), depthForDist(200.f)},
          };

        Tempest::Pixmap diffPm(W, H, Tempest::TextureFormat::RGBA8);
        std::memset(diffPm.data(), 255, diffPm.dataSize());
        Tempest::Pixmap normPm(W, H, Tempest::TextureFormat::R32U);
        std::memset(normPm.data(), 0, normPm.dataSize());
        Tempest::Pixmap depthPm(W, H, Tempest::TextureFormat::R32F);
        auto* dPx = reinterpret_cast<float*>(depthPm.data());
        for(uint32_t y = 0u; y < H; ++y)
          for(uint32_t x = 0u; x < W; ++x)
            dPx[size_t(y) * W + x] = tierDepth[y & 1u][x & 1u];

        const auto diffTex  = device.texture(diffPm, false);
        const auto normTex  = device.texture(normPm, false);
        const auto depthTex = device.texture(depthPm, false);

        {
          auto cmd = device.commandBuffer();
          {
            auto enc = cmd.startEncoding(device);
            enc.setFramebuffer({});
            enc.setBinding(0, voteTable);
            enc.setBinding(1, hashTable);
            enc.setBinding(2, probesSsbo);
            enc.setBinding(3, freeList);
            enc.setBinding(5, newList);
            enc.setBinding(6, voteTiles);
            enc.setBinding(7, requests);
            enc.setPipeline(shaders63.probeInit);
            enc.dispatch(1);
            enc.setPipeline(shaders63.probeClearHash);
            enc.dispatchThreads(HashLen);
            enc.setPipeline(shaders63.probeClearVotes);
            enc.dispatchThreads(HashLen);
          }
          device.submit(cmd).wait();
        }

        uint32_t prevCount = 1u;
        const auto allocDims = GiOpt::allocDispatchSize(W, H, 2u);
        require(allocDims.w == 32u && allocDims.h == 32u, "64x64 stride=2 alloc dispatch must be 32x32");
        for(uint32_t f = 0u; f < 4u; ++f) {
          const auto jit = GiOpt::allocJitter(f, 2u);
          struct PushClear { uint32_t frame, expireAge, reserve, lightReset; } pushClear = {f, 100u, 8u, 0u};
          struct PushAlloc { uint32_t stride, jitterX, jitterY, pad; } pushAlloc = {2u, jit.x, jit.y, 0u};

          auto cmd = device.commandBuffer();
          {
            auto enc = cmd.startEncoding(device);
            enc.setFramebuffer({});
            enc.setBinding(0, voteTable);
            enc.setBinding(1, hashTable);
            enc.setBinding(2, probesSsbo);
            enc.setBinding(3, freeList);
            enc.setBinding(5, newList);
            enc.setBinding(6, voteTiles);
            enc.setBinding(7, requests);
            enc.setBinding(8, activeProbes);
            enc.setPushData(pushClear);
            enc.setPipeline(shaders63.probeClear);
            enc.dispatchThreads(64u);

            enc.setBinding(0, uboScene);
            enc.setBinding(1, diffTex,  Tempest::Sampler::nearest());
            enc.setBinding(2, normTex,  Tempest::Sampler::nearest());
            enc.setBinding(3, depthTex, Tempest::Sampler::nearest());
            enc.setBinding(4, voteTable);
            enc.setBinding(5, hashTable);
            enc.setBinding(6, probesSsbo);
            enc.setBinding(7, freeList);
            enc.setBinding(8, newList);
            enc.setBinding(9, voteTiles);
            enc.setPushData(pushAlloc);
            enc.setPipeline(shaders63.probeVote);
            enc.dispatchThreads(allocDims.w, allocDims.h);

            enc.setBinding(0, voteTable);
            enc.setBinding(1, hashTable);
            enc.setBinding(2, probesSsbo);
            enc.setBinding(3, freeList);
            enc.setBinding(5, newList);
            enc.setBinding(6, voteTiles);
            enc.setBinding(7, requests);
            enc.setPipeline(shaders63.probePrune);
            enc.dispatchThreads(MaxProbes);

            enc.setBinding(0, uboScene);
            enc.setBinding(1, diffTex,  Tempest::Sampler::nearest());
            enc.setBinding(2, normTex,  Tempest::Sampler::nearest());
            enc.setBinding(3, depthTex, Tempest::Sampler::nearest());
            enc.setBinding(4, voteTable);
            enc.setBinding(5, hashTable);
            enc.setBinding(6, probesSsbo);
            enc.setBinding(7, freeList);
            enc.setBinding(8, newList);
            enc.setBinding(9, voteTiles);
            enc.setPushData(pushAlloc);
            enc.setPipeline(shaders63.probeAlocation);
            enc.dispatchThreads(allocDims.w, allocDims.h);

            enc.setBinding(0, voteTable);
            enc.setBinding(1, hashTable);
            enc.setBinding(2, probesSsbo);
            enc.setBinding(3, freeList);
            enc.setBinding(5, newList);
            enc.setBinding(6, voteTiles);
            enc.setBinding(7, requests);
            enc.setPipeline(shaders63.probeClearVotes);
            enc.dispatchThreads(HashLen);
          }
          device.submit(cmd).wait();

          ProbesHeader63 hdrOut{};
          device.readBytes(probesSsbo, &hdrOut, sizeof(hdrOut));
          require(hdrOut.count > prevCount && hdrOut.count <= MaxProbes,
                  "4-frame stride=2 GI-Alloc loop must allocate new probes on every jitter phase within bounds");
          require(hdrOut.newCount > 0u, "stride=2 GI-Alloc jitter phase must emit new probes");
          prevCount = hdrOut.count;
          }

        std::vector<uint32_t> vtSample(1024u, 0u);
        device.readBytes(voteTable, vtSample.data(), vtSample.size() * sizeof(uint32_t));
        for(uint32_t w : vtSample)
          require(w == EmptySlot, "probeClearVotes must clear voteTable cleanly after stride=2 allocation");

        // 1x1 edge case with stride=2, jitter=(1,1): all lanes have valid == false -> tidSh == 0xFFFFFFFFu early return.
        Tempest::Pixmap diff1(1u, 1u, Tempest::TextureFormat::RGBA8);
        std::memset(diff1.data(), 255, diff1.dataSize());
        Tempest::Pixmap norm1(1u, 1u, Tempest::TextureFormat::R32U);
        std::memset(norm1.data(), 0, norm1.dataSize());
        Tempest::Pixmap depth1(1u, 1u, Tempest::TextureFormat::R32F);
        *reinterpret_cast<float*>(depth1.data()) = tierDepth[0][0];
        const auto diff1Tex  = device.texture(diff1, false);
        const auto norm1Tex  = device.texture(norm1, false);
        const auto depth1Tex = device.texture(depth1, false);

        SceneGlobals::UboGlobal ubo1Cpu = uboCpu;
        ubo1Cpu.screenRes    = {1, 1};
        ubo1Cpu.screenResInv = {1.f, 1.f};
        const auto ubo1Scene = device.ssbo(&ubo1Cpu, sizeof(ubo1Cpu));

        const uint32_t zeroTile = 0u;
        voteTiles.update(&zeroTile, 0, sizeof(zeroTile));
        ProbesHeader63 hdrBefore{};
        device.readBytes(probesSsbo, &hdrBefore, sizeof(hdrBefore));

        struct PushAlloc1 { uint32_t stride, jitterX, jitterY, pad; } push1 = {2u, 1u, 1u, 0u};
        {
          auto cmd = device.commandBuffer();
          {
            auto enc = cmd.startEncoding(device);
            enc.setFramebuffer({});
            enc.setBinding(0, ubo1Scene);
            enc.setBinding(1, diff1Tex,  Tempest::Sampler::nearest());
            enc.setBinding(2, norm1Tex,  Tempest::Sampler::nearest());
            enc.setBinding(3, depth1Tex, Tempest::Sampler::nearest());
            enc.setBinding(4, voteTable);
            enc.setBinding(5, hashTable);
            enc.setBinding(6, probesSsbo);
            enc.setBinding(7, freeList);
            enc.setBinding(8, newList);
            enc.setBinding(9, voteTiles);
            enc.setPushData(push1);
            enc.setPipeline(shaders63.probeVote);
            enc.dispatchThreads(1u, 1u);
          }
          device.submit(cmd).wait();
        }
        uint32_t tileAfterVote = 99u;
        device.readBytes(voteTiles, &tileAfterVote, sizeof(tileAfterVote));
        require(tileAfterVote == 0u, "1x1 stride=2 jitter=(1,1) probeVote must not set voteTiles[0]");

        // Force voteTiles[0]=1 so probeAlocation enters and specifically exercises `if(tidSh == 0xFFFFFFFFu) return;`.
        const uint32_t oneTile = 1u;
        voteTiles.update(&oneTile, 0, sizeof(oneTile));
        {
          auto cmd = device.commandBuffer();
          {
            auto enc = cmd.startEncoding(device);
            enc.setFramebuffer({});
            enc.setBinding(0, ubo1Scene);
            enc.setBinding(1, diff1Tex,  Tempest::Sampler::nearest());
            enc.setBinding(2, norm1Tex,  Tempest::Sampler::nearest());
            enc.setBinding(3, depth1Tex, Tempest::Sampler::nearest());
            enc.setBinding(4, voteTable);
            enc.setBinding(5, hashTable);
            enc.setBinding(6, probesSsbo);
            enc.setBinding(7, freeList);
            enc.setBinding(8, newList);
            enc.setBinding(9, voteTiles);
            enc.setPushData(push1);
            enc.setPipeline(shaders63.probeAlocation);
            enc.dispatchThreads(1u, 1u);
          }
          device.submit(cmd).wait();
        }
        ProbesHeader63 hdrAfter{};
        device.readBytes(probesSsbo, &hdrAfter, sizeof(hdrAfter));
        require(hdrAfter.count == hdrBefore.count && hdrAfter.newCount == hdrBefore.newCount,
                "1x1 stride=2 jitter=(1,1) probeAlocation tidSh guard must exit cleanly without allocating");
        std::cout << "GPU Stage 6.3a 4-frame stride=2 GI-Alloc + 1x1 edge guard: OK (probes=" << hdrAfter.count << ")\n";
      }

      // 2. Seeded probes compaction contract (probeClear + probeMakeHash + probeMakeHashOrdered) + hashTable invariant.
      {
        const auto hashBucket = [&](int32_t gx) -> uint32_t {
          uint32_t h = uint32_t(gx) * 374761393u;
          h ^= h >> 15u;
          h *= 0x85EBCA6Bu;
          h ^= h >> 13u;
          h *= 0xC2B2AE35u;
          h ^= h >> 16u;
          return h % HashLen;
          };

        auto uploadSeededProbes = [&]() {
          std::vector<uint8_t> buf(sizeof(ProbesHeader63) + size_t(MaxProbes) * sizeof(Probe63), 0);
          auto* hdr = reinterpret_cast<ProbesHeader63*>(buf.data());
          hdr->count    = 8u;
          hdr->newCount = 2u;
          hdr->frame    = 5u;
          auto* pr = reinterpret_cast<Probe63*>(buf.data() + sizeof(ProbesHeader63));
          for(uint32_t i = 0u; i < 8u; ++i) {
            pr[i].pos[0]  = float(i) * 25.f;
            pr[i].pNext   = EmptySlot;
            pr[i].lastUse = 100u + i;
            }
          pr[0].bits = TracedBit | NewBit;                  // sky, fresh -> lighting only
          pr[1].bits = TracedBit | SeenBit;                 // active seen -> both
          pr[2].bits = TracedBit | SeenBit;                 // active seen -> both
          pr[3].bits = TracedBit;                           // offscreen, frame 5 + id 3 = 8 % 2 == 0 -> on-turn
          pr[4].bits = TracedBit;                           // offscreen, frame 5 + id 4 = 9 % 2 == 1 -> off-turn (must still be in hashTable!)
          pr[5].bits = TracedBit | NewBit;                  // fresh traced -> lighting + hashTable only
          pr[6].bits = NewBit;                              // fresh untraced -> lighting only, NOT hashTable
          pr[7].bits = UnusedBit | TracedBit | SeenBit;     // dead -> excluded everywhere
          probesSsbo.update(buf.data(), 0, buf.size());
          };

        // Poison activeProbes first to prove probeClear resets all three headers to {0,1,1,0}.
        std::vector<uint32_t> poison(12u + 2u * MaxProbes, 99u);
        activeProbes.update(poison.data(), 0, poison.size() * sizeof(uint32_t));
        {
          struct PushClear { uint32_t frame, expireAge, reserve, lightReset; } pushClear = {5u, 100u, 8u, 0u};
          auto cmd = device.commandBuffer();
          {
            auto enc = cmd.startEncoding(device);
            enc.setFramebuffer({});
            enc.setBinding(0, voteTable);
            enc.setBinding(1, hashTable);
            enc.setBinding(2, probesSsbo);
            enc.setBinding(3, freeList);
            enc.setBinding(5, newList);
            enc.setBinding(6, voteTiles);
            enc.setBinding(7, requests);
            enc.setBinding(8, activeProbes);
            enc.setPushData(pushClear);
            enc.setPipeline(shaders63.probeClear);
            enc.dispatchThreads(64u);
          }
          device.submit(cmd).wait();
        }
        std::vector<uint32_t> clearedHdr(12u, 0u);
        device.readBytes(activeProbes, clearedHdr.data(), clearedHdr.size() * sizeof(uint32_t));
        require(clearedHdr[0] == 0u && clearedHdr[1] == 1u && clearedHdr[2] == 1u && clearedHdr[3] == 0u &&
                clearedHdr[4] == 0u && clearedHdr[5] == 1u && clearedHdr[6] == 1u && clearedHdr[7] == 0u &&
                clearedHdr[8] == 0u && clearedHdr[9] == 1u && clearedHdr[10] == 1u && clearedHdr[11] == 0u,
                "probeClear must reset all three activeProbes indirect command headers to {0,1,1,0}");

        uploadSeededProbes();
        {
          struct PushHash { uint32_t frameId, offPeriod, perProbe, maxProbes; } pushHash = {5u, 2u, 32u, MaxProbes};
          auto cmd = device.commandBuffer();
          {
            auto enc = cmd.startEncoding(device);
            enc.setFramebuffer({});
            enc.setBinding(0, voteTable);
            enc.setBinding(1, hashTable);
            enc.setBinding(2, probesSsbo);
            enc.setBinding(3, freeList);
            enc.setBinding(5, newList);
            enc.setBinding(6, voteTiles);
            enc.setPipeline(shaders63.probeClearHash);
            enc.dispatchThreads(HashLen);
            enc.setBinding(8, activeProbes);
            enc.setPushData(pushHash);
            enc.setPipeline(shaders63.probeMakeHash);
            enc.dispatchThreads(MaxProbes);
          }
          device.submit(cmd).wait();
        }

        std::vector<uint32_t> act(12u + 2u * MaxProbes, 0u);
        device.readBytes(activeProbes, act.data(), act.size() * sizeof(uint32_t));
        require(act[0] == 2u && act[1] == 1u && act[2] == 1u && act[3] == 3u,
                "probeMakeHash relightCmd must be {2,1,1,3} for seeded probes");
        require(act[4] == 2u && act[5] == 1u && act[6] == 1u && act[7] == 2u,
                "probeMakeHash relightNewCmd must be {2,1,1,2} when newCount==2");
        require(act[8] == 6u && act[9] == 1u && act[10] == 1u && act[11] == 6u,
                "probeMakeHash lightingCmd must be {6,1,1,6} for seeded probes");

        std::vector<uint32_t> rIds(act.begin() + 12u, act.begin() + 15u);
        std::vector<uint32_t> lIds(act.begin() + 12u + MaxProbes, act.begin() + 12u + MaxProbes + 6u);
        std::sort(rIds.begin(), rIds.end());
        std::sort(lIds.begin(), lIds.end());
        require((rIds == std::vector<uint32_t>{1u, 2u, 3u}),
                "relight ids[] must contain exactly {1,2,3} (zero dead, fresh, or off-turn probes)");
        require((lIds == std::vector<uint32_t>{0u, 1u, 2u, 3u, 5u, 6u}),
                "lighting ids[] must contain exactly {0,1,2,3,5,6} (zero dead or off-turn probes)");

        std::vector<uint32_t> htOut(HashLen, 0u);
        device.readBytes(hashTable, htOut.data(), htOut.size() * sizeof(uint32_t));
        for(uint32_t i = 1u; i <= 5u; ++i)
          require(htOut[hashBucket(int32_t(i))] == i,
                  "all live traced probes (including offscreen off-turn probe 4) must remain in hashTable");
        require(htOut[hashBucket(6)] == EmptySlot && htOut[hashBucket(7)] == EmptySlot,
                "untraced probe 6 and dead probe 7 must not be inserted into hashTable");

        // Also test probeMakeHashOrdered on the exact same seeded probes.
        uploadSeededProbes();
        {
          struct PushClear { uint32_t frame, expireAge, reserve, lightReset; } pushClear = {5u, 100u, 8u, 0u};
          struct PushHash  { uint32_t frameId, offPeriod, perProbe, maxProbes; } pushHash = {5u, 2u, 32u, MaxProbes};
          auto cmd = device.commandBuffer();
          {
            auto enc = cmd.startEncoding(device);
            enc.setFramebuffer({});
            enc.setBinding(0, voteTable);
            enc.setBinding(1, hashTable);
            enc.setBinding(2, probesSsbo);
            enc.setBinding(3, freeList);
            enc.setBinding(5, newList);
            enc.setBinding(6, voteTiles);
            enc.setBinding(7, requests);
            enc.setBinding(8, activeProbes);
            enc.setPushData(pushClear);
            enc.setPipeline(shaders63.probeClear);
            enc.dispatchThreads(64u);
          }
          device.submit(cmd).wait();
          uploadSeededProbes();
          cmd = device.commandBuffer();
          {
            auto enc = cmd.startEncoding(device);
            enc.setFramebuffer({});
            enc.setBinding(0, voteTable);
            enc.setBinding(1, hashTable);
            enc.setBinding(2, probesSsbo);
            enc.setBinding(3, freeList);
            enc.setBinding(5, newList);
            enc.setBinding(6, voteTiles);
            enc.setPipeline(shaders63.probeClearHash);
            enc.dispatchThreads(HashLen);
            enc.setBinding(8, activeProbes);
            enc.setPushData(pushHash);
            enc.setPipeline(shaders63.probeMakeHashOrdered);
            enc.dispatchThreads(MaxProbes);
          }
          device.submit(cmd).wait();
        }
        std::vector<uint32_t> actOrd(12u + 2u * MaxProbes, 0u);
        device.readBytes(activeProbes, actOrd.data(), actOrd.size() * sizeof(uint32_t));
        require(actOrd[4] == 2u && actOrd[5] == 1u && actOrd[6] == 1u && actOrd[7] == 2u,
                "probeMakeHashOrdered relightNewCmd must match {2,1,1,2}");
        require(actOrd[3] >= 2u && actOrd[3] <= 4u && actOrd[11] == actOrd[3] + 3u,
                "probeMakeHashOrdered active counts must include seen/fresh probes and subset of offscreen probes");
        require(actOrd[0] == GiOpt::relightWorkgroups(actOrd[3], 8u) && actOrd[8] == actOrd[11],
                "probeMakeHashOrdered workgroup counts must match compacted probe counts");
        std::vector<int32_t> freeOut(1u + 8u, 0);
        device.readBytes(freeList, freeOut.data(), freeOut.size() * sizeof(int32_t));
        for(uint32_t i = 0u; i < 7u; ++i)
          require(uint32_t(freeOut[1u + i]) == 100u + i,
                  "probeMakeHashOrdered must snapshot lastUse for all live probes");

        // 3. Zero-probe indirect dispatch on all three GI-Lighting pipelines (probeRelight, probeRelightNew, probeLighting).
        std::vector<uint8_t> zeroBuf(sizeof(ProbesHeader63) + sizeof(Probe63), 0);
        auto* zHdr = reinterpret_cast<ProbesHeader63*>(zeroBuf.data());
        zHdr->count    = 1u;
        zHdr->newCount = 0u;
        zHdr->frame    = 1u;
        auto* zPr = reinterpret_cast<Probe63*>(zeroBuf.data() + sizeof(ProbesHeader63));
        zPr[0].pNext = EmptySlot;
        zPr[0].bits  = TracedBit; // offscreen sky probe at frameId=1, offPeriod=2 -> (1+0)%2 != 0 -> zero active probes
        {
          struct PushClear { uint32_t frame, expireAge, reserve, lightReset; } pushClear = {1u, 100u, 8u, 0u};
          auto cmd = device.commandBuffer();
          {
            auto enc = cmd.startEncoding(device);
            enc.setFramebuffer({});
            enc.setBinding(0, voteTable);
            enc.setBinding(1, hashTable);
            enc.setBinding(2, probesSsbo);
            enc.setBinding(3, freeList);
            enc.setBinding(5, newList);
            enc.setBinding(6, voteTiles);
            enc.setBinding(7, requests);
            enc.setBinding(8, activeProbes);
            enc.setPushData(pushClear);
            enc.setPipeline(shaders63.probeClear);
            enc.dispatchThreads(64u);
          }
          device.submit(cmd).wait();
        }
        probesSsbo.update(zeroBuf.data(), 0, zeroBuf.size());
        {
          struct PushHash { uint32_t frameId, offPeriod, perProbe, maxProbes; } pushHash = {1u, 2u, 32u, MaxProbes};
          auto cmd = device.commandBuffer();
          {
            auto enc = cmd.startEncoding(device);
            enc.setFramebuffer({});
            enc.setBinding(0, voteTable);
            enc.setBinding(1, hashTable);
            enc.setBinding(2, probesSsbo);
            enc.setBinding(3, freeList);
            enc.setBinding(5, newList);
            enc.setBinding(6, voteTiles);
            enc.setPipeline(shaders63.probeClearHash);
            enc.dispatchThreads(HashLen);
            enc.setBinding(8, activeProbes);
            enc.setPushData(pushHash);
            enc.setPipeline(shaders63.probeMakeHash);
            enc.dispatchThreads(MaxProbes);
          }
          device.submit(cmd).wait();
        }
        std::vector<uint32_t> zeroCmd(12u, 99u);
        device.readBytes(activeProbes, zeroCmd.data(), zeroCmd.size() * sizeof(uint32_t));
        for(uint32_t base : {0u, 4u, 8u})
          require(zeroCmd[base + 0u] == 0u && zeroCmd[base + 1u] == 1u &&
                  zeroCmd[base + 2u] == 1u && zeroCmd[base + 3u] == 0u,
                  "zero-probe activeProbes header must be {0,1,1,0}");

        // Execute dispatchIndirect(0 / 16 / 32) on probeRelight, probeRelightNew, probeLighting.
        RtScene localRtScene;
        SceneGlobals::UboGlobal uboZero {};
        uboZero.exposure = 1.f;
        const auto uboZeroSsbo = device.ssbo(&uboZero, sizeof(uboZero));
        const std::vector<uint32_t> bvhDummy(64u, 0u);
        const auto lightsBvh = device.ssbo(bvhDummy);

        Tempest::Pixmap pDiff(16u, 16u, Tempest::TextureFormat::RGBA8);
        Tempest::Pixmap pNorm(16u, 16u, Tempest::TextureFormat::RGBA8);
        Tempest::Pixmap pRayT(16u, 16u, Tempest::TextureFormat::R16);
        Tempest::Pixmap pSky (16u, 16u, Tempest::TextureFormat::RGBA16F);
        std::memset(pDiff.data(), 0, pDiff.dataSize());
        std::memset(pNorm.data(), 0, pNorm.dataSize());
        std::memset(pRayT.data(), 0, pRayT.dataSize());
        std::memset(pSky.data(),  0, pSky.dataSize());
        const auto pDiffTex = device.texture(pDiff, false);
        const auto pNormTex = device.texture(pNorm, false);
        const auto pRayTTex = device.texture(pRayT, false);
        const auto pSkyTex  = device.texture(pSky,  false);

        auto pRadianceImg = device.image2d(Tempest::TextureFormat::R32U,    16u, 16u);
        auto pLightingImg = device.image2d(Tempest::TextureFormat::RGBA16F, 64u, 2u);
        const std::vector<uint16_t> sentinelIrr(64u * 2u * 4u, 0x3C00u); // 1.0f in FP16
        Tempest::Pixmap sentinelIrrPm(64u, 2u, Tempest::TextureFormat::RGBA16F);
        std::memcpy(sentinelIrrPm.data(), sentinelIrr.data(), sentinelIrr.size() * sizeof(uint16_t));
        const auto sentinelIrrTex = device.texture(sentinelIrrPm, false);

        struct PushLight63 {
          float    alpha;
          uint32_t frameId;
          uint32_t relitPeriod;
          uint32_t offPeriod;
          float    hitRadius;
          uint32_t maxRequests;
          uint32_t activeDispatch;
          uint32_t maxProbes;
          } pushLight = {0.15f, 1u, 8u, 2u, 100.f, 64u, 1u, MaxProbes};

        {
          auto cmd = device.commandBuffer();
          {
            auto enc = cmd.startEncoding(device);
            enc.setFramebuffer({});
            localRtScene.commit(enc, 0u);
            enc.setBinding(0, pLightingImg);
            enc.setBinding(1, sentinelIrrTex, Tempest::Sampler::nearest());
            enc.setPipeline(shaders63.copyImg);
            enc.dispatchThreads(64u, 2u);

            enc.setPushData(pushLight);
            enc.setBinding(0,  uboZeroSsbo);
            enc.setBinding(2,  pDiffTex, Tempest::Sampler::nearest());
            enc.setBinding(3,  pNormTex, Tempest::Sampler::nearest());
            enc.setBinding(4,  pRayTTex, Tempest::Sampler::nearest());
            enc.setBinding(5,  pSkyTex,  Tempest::Sampler::bilinear());
            enc.setBinding(6,  localRtScene.tlas);
            enc.setBinding(7,  Tempest::Sampler::bilinear());
            enc.setBinding(8,  localRtScene.textures());
            enc.setBinding(9,  localRtScene.vbo);
            enc.setBinding(10, localRtScene.ibo);
            enc.setBinding(11, localRtScene.rtDesc);
            enc.setBinding(12, sentinelIrrTex, Tempest::Sampler::nearest());
            enc.setBinding(13, hashTable);
            enc.setBinding(14, probesSsbo);
            enc.setBinding(15, lightsBvh);
            enc.setBinding(16, pRadianceImg);
            enc.setBinding(17, newList);
            enc.setBinding(18, voteTable);
            enc.setBinding(19, requests);
            enc.setBinding(21, activeProbes);

            enc.setPipeline(shaders63.probeRelight);
            enc.dispatchIndirect(activeProbes, 0u);
            enc.setPipeline(shaders63.probeRelightNew);
            enc.dispatchIndirect(activeProbes, 16u);
            enc.setBinding(1, pLightingImg);
            enc.setPipeline(shaders63.probeLighting);
            enc.dispatchIndirect(activeProbes, 32u);
          }
          device.submit(cmd).wait();
        }
        const auto irrAfterZero = device.readPixels(pLightingImg);
        const auto* irrWords = reinterpret_cast<const uint16_t*>(irrAfterZero.data());
        for(size_t i = 0u; i < 64u * 2u * 4u; ++i)
          require(irrWords[i] == 0x3C00u,
                  "zero-probe dispatchIndirect on probeRelight/New/Lighting must execute cleanly with zero writes");
        std::cout << "GPU Stage 6.3b compaction + ordered + zero-probe indirect dispatch: OK\n";
      }

      // 4. Full Renderer::draw() RT-GI parity, teleport warmup, and 60 FPS day->night convergence when doRtScene is active.
      if(Shaders::options().doRtScene && ::Settings::options().doGi != GiMethod::IrrC) {
        const int savedTaa  = ::Settings::getI("INTERNAL", "taa");
        const int savedSsao = ::Settings::getI("ENGINE",   "zCloudShadowScale");
        const int64_t savedTime = services.game.time;
        const bool giInitiallyActive =
          (::Settings::options().doGi != GiMethod::None) &&
          ((::Settings::options().doGi == GiMethod::Probes && Shaders::isGi1Supported()) ||
           (::Settings::options().doGi == GiMethod::IrrC   && Shaders::isGi2Supported()));
        bool giActive = giInitiallyActive;
        auto setGiActive = [&](bool want) {
          if(want != giActive) {
            GameServices::inst().toggleGi();
            giActive = want;
            }
          };

        ::Settings::setI("INTERNAL", "taa", 0);
        ::Settings::setI("ENGINE",   "zCloudShadowScale", 1);
        setGiActive(true);

        auto renderRtStep = [&](uint32_t dtMs) -> Tempest::Pixmap {
          const auto fId = uint8_t((step++) % Resources::MaxFramesInFlight);
          Resources::resetRecycled(fId);
          Resources::updateTextures(nullptr);
          services.game.ticks += dtMs;
          Tempest::CommandBuffer cmd;
          {
            auto enc = cmd.startEncoding(device);
            renderer.draw(frame, enc, fId, view, camera);
          }
          device.submit(cmd).wait();
          auto pix = device.readPixels(frame);
          if(pix.format() != Tempest::TextureFormat::RGBA8)
            pix = Tempest::Pixmap(pix, Tempest::TextureFormat::RGBA8);
          return pix;
          };

        auto meanLuma = [](const Tempest::Pixmap& p) -> double {
          const auto* d = reinterpret_cast<const uint8_t*>(p.data());
          double sum = 0.0;
          const size_t n = size_t(p.w()) * p.h();
          for(size_t i = 0u; i < n; ++i)
            sum += 0.2126 * double(d[i * 4u + 0u]) + 0.7152 * double(d[i * 4u + 1u]) + 0.0722 * double(d[i * 4u + 2u]);
          return sum / double(std::max<size_t>(n, 1u));
          };

        // 4a. Steady-camera parity (Stage 6.3 ON vs legacy OFF, MAE <= 0.3/255).
        auto runSteadyRt = [&](bool optOn) -> Tempest::Pixmap {
          GiOpt::setAllocStrideOverride(optOn ? 2u : 1u);
          GiOpt::setActiveDispatchOverride(optOn);
          GiOpt::setStableRelitOverride(optOn);
          camera.setPosition({0.f, 100.f, 400.f});
          services.game.time = 12 * 3600 * 1000;
          renderer.onWorldChanged();
          renderer.resetTemporal();
          Tempest::Pixmap last;
          for(int i = 0; i < 12; ++i)
            last = renderRtStep(16u);
          return last;
          };
        (void)runSteadyRt(true);
        ::usleep(30000);
        const auto rtOnImg  = runSteadyRt(true);
        const auto rtOffImg = runSteadyRt(false);
        int maxRtDiff = 0;
        const double rtMae = imageMae(rtOnImg, rtOffImg, 0, 0, 256, 256, maxRtDiff);
        std::cout << "GPU Stage 6.3 steady RT-GI parity: mae=" << rtMae << " (max=" << maxRtDiff << ")\n";
        require(rtMae <= 0.3, "Stage 6.3 steady-camera RT-GI must match legacy within 0.3/255 MAE");

        // 4b. Teleport warmup (>500 cm jump -> frame 1 matches stride=1).
        (void)runSteadyRt(true);
        camera.setPosition({0.f, 100.f, 950.f}); // +550 cm jump
        const auto jumpOnImg = renderRtStep(16u);

        GiOpt::setAllocStrideOverride(1u);
        GiOpt::setActiveDispatchOverride(false);
        GiOpt::setStableRelitOverride(false);
        camera.setPosition({0.f, 100.f, 400.f});
        renderer.onWorldChanged();
        renderer.resetTemporal();
        for(int i = 0; i < 12; ++i)
          (void)renderRtStep(16u);
        camera.setPosition({0.f, 100.f, 950.f});
        const auto jumpOffImg = renderRtStep(16u);
        int maxJumpDiff = 0;
        const double jumpMae = imageMae(jumpOnImg, jumpOffImg, 0, 0, 256, 256, maxJumpDiff);
        std::cout << "GPU Stage 6.3 teleport warmup parity: mae=" << jumpMae << " (max=" << maxJumpDiff << ")\n";
        require(jumpMae <= 0.3, "Stage 6.3 teleport warmup frame 1 must match full-res stride=1 within 0.3/255 MAE");

        // 4c. 60 FPS (dt = 16.67 ms) sunset->night convergence without lightReset (step < 10 min, <= 1.1 s = 66 frames).
        GiOpt::setAllocStrideOverride(2u);
        GiOpt::setActiveDispatchOverride(true);
        GiOpt::setStableRelitOverride(true);
        camera.setPosition({0.f, 100.f, 400.f});
        constexpr int64_t NightTimeMs = 20 * 3600 * 1000 + 10 * 60 * 1000;
        services.game.time = NightTimeMs;
        renderer.onWorldChanged();
        renderer.resetTemporal();
        for(int i = 0; i < 72; ++i)
          (void)renderRtStep((i % 3 == 0) ? 16u : 17u);
        const double steadyNightLuma = meanLuma(renderRtStep(17u));

        services.game.time = 19 * 3600 * 1000 + 52 * 60 * 1000; // before sunset (18 min before NightTimeMs)
        renderer.onWorldChanged();
        renderer.resetTemporal();
        for(int i = 0; i < 24; ++i)
          (void)renderRtStep((i % 3 == 0) ? 16u : 17u);
        // Step two gradual 9-minute increments (< giDayJump = 10 min) to reach NightTimeMs without lightReset,
        // then step 66 frames (1.1 s at 60 FPS).
        services.game.time += 9 * 60 * 1000;
        (void)renderRtStep(17u);
        services.game.time = NightTimeMs;
        double convLuma = 0.0;
        for(int i = 0; i < 66; ++i)
          convLuma = meanLuma(renderRtStep((i % 3 == 0) ? 16u : 17u));
        const double relErr = std::abs(convLuma - steadyNightLuma) / std::max(steadyNightLuma, 1.0);
        std::cout << "GPU Stage 6.3 60 FPS night convergence: conv=" << convLuma
                  << " steady=" << steadyNightLuma << " relErr=" << relErr << "\n";
        require(relErr <= 0.10, "Stage 6.3 60 FPS convergence must settle within 10% of steady night by 1.1 s");

        GiOpt::setAllocStrideOverride(std::nullopt);
        GiOpt::setActiveDispatchOverride(std::nullopt);
        GiOpt::setStableRelitOverride(std::nullopt);
        setGiActive(giInitiallyActive);
        services.game.time = savedTime;
        ::Settings::setI("ENGINE",   "zCloudShadowScale", savedSsao);
        ::Settings::setI("INTERNAL", "taa", savedTaa);
        renderer.onWorldChanged();
        device.waitIdle();
        }
    }

    // Stage 6.4 GPU contracts:
    //   6.4a Half-res water & PBR reflections parity (0 NaN/Inf, 0 shoreline/non-reflective bleed, MAE <= 0.5/255)
    //   6.4b VSM empty skip (dirty==0 -> indirect X==0 + 0-group dispatchIndirect on Metal/Vulkan, dirty>0 -> non-zero)
    //   6.4c Update globals batching (copy_globals.comp vs 5x copyBuf + visClear odd count -> 0-bit bitwise parity)
    {
      auto& shaders64 = Shaders::inst();
      auto fp16ToFloat64 = [](uint16_t h) -> float {
        const uint32_t sign = (uint32_t(h & 0x8000u)) << 16u;
        const uint32_t exp  = (h >> 10u) & 0x1Fu;
        const uint32_t mant = h & 0x3FFu;
        uint32_t f = 0;
        if(exp == 0u) {
          if(mant == 0u) {
            f = sign;
            } else {
            uint32_t e = 127u - 14u;
            uint32_t m = mant;
            while((m & 0x400u) == 0u) {
              m <<= 1u;
              --e;
              }
            m &= 0x3FFu;
            f = sign | (e << 23u) | (m << 13u);
            }
          } else if(exp == 31u) {
          f = sign | 0x7F800000u | (mant << 13u);
          } else {
          f = sign | ((exp + 127u - 15u) << 23u) | (mant << 13u);
          }
        float out = 0.f;
        std::memcpy(&out, &f, sizeof(out));
        return out;
        };
      auto fp16FromFloat64 = [](float v) -> uint16_t {
        uint32_t f = 0;
        std::memcpy(&f, &v, sizeof(f));
        const uint32_t sign = (f >> 16u) & 0x8000u;
        const int32_t  exp  = int32_t((f >> 23u) & 0xFFu) - 127 + 15;
        const uint32_t mant = f & 0x7FFFFFu;
        if((f & 0x7FFFFFFFu) == 0u)
          return uint16_t(sign);
        if(exp >= 31)
          return uint16_t(sign | 0x7C00u);
        if(exp <= 0) {
          if(exp < -10)
            return uint16_t(sign);
          const uint32_t m = (mant | 0x800000u) >> uint32_t(14 - exp);
          return uint16_t(sign | (m & 0x3FFu));
          }
        return uint16_t(sign | (uint32_t(exp) << 10u) | (mant >> 13u));
        };
      auto fp16IsFinite64 = [](uint16_t h) -> bool {
        return (h & 0x7C00u) != 0x7C00u;
        };
      auto encodeOctaNormal64 = [](Tempest::Vec3 n) -> uint32_t {
        const float l1 = std::abs(n.x) + std::abs(n.y) + std::abs(n.z);
        if(l1 > 0.f) {
          n.x /= l1;
          n.y /= l1;
          n.z /= l1;
          }
        if(n.z < 0.f) {
          const float ox = (1.f - std::abs(n.y)) * (n.x >= 0.f ? 1.f : -1.f);
          const float oy = (1.f - std::abs(n.x)) * (n.y >= 0.f ? 1.f : -1.f);
          n.x = ox;
          n.y = oy;
          }
        auto packSnorm16 = [](float v) -> uint32_t {
          const float c = std::clamp(v, -1.f, 1.f);
          const int32_t iv = int32_t(std::lround(c * 32767.f));
          return uint32_t(int16_t(iv)) & 0xFFFFu;
          };
        return packSnorm16(n.x) | (packSnorm16(n.y) << 16u);
        };

      // 6.4a Half-res water & PBR surface reflections parity (odd 65x33 -> 33x17, TAA=0).
      {
        require(!shaders64.waterReflectionHalf.isEmpty() && !shaders64.waterReflection.isEmpty() &&
                !shaders64.waterReflectionSSRHalf.isEmpty() && !shaders64.waterReflectionTaa.isEmpty() &&
                !shaders64.waterReflectionDown.isEmpty() && !shaders64.waterReflectionApply.isEmpty(),
                "Stage 6.4a water reflection half-res shaders must compile under both MS=1 and MS=0");

        constexpr uint32_t W = 65u, H = 33u;
        const auto hs = Reflections::halfResolution(W, H);
        require(hs.w == 33u && hs.h == 17u, "65x33 half-res reflection buffer must be 33x17");

        Camera cam64;
        cam64.setViewport(W, H);
        cam64.setPosition({0.f, 200.f, 0.f});
        cam64.setAngles({25.f, -90.f});

        SceneGlobals::UboGlobal uboCpu {};
        uboCpu.view              = cam64.view();
        uboCpu.project           = cam64.projective();
        uboCpu.projectInv        = uboCpu.project;
        uboCpu.projectInv.inverse();
        uboCpu.viewProject       = cam64.viewProj();
        uboCpu.viewProjectInv    = uboCpu.viewProject;
        uboCpu.viewProjectInv.inverse();
        uboCpu.viewProjectLwcInv = uboCpu.viewProjectInv;
        uboCpu.camPos            = cam64.originLwc();
        const float zN           = cam64.zNear();
        const float zF           = cam64.zFar();
        uboCpu.clipInfo          = {zN * zF, zN - zF, zF};
        uboCpu.screenRes         = {int32_t(W), int32_t(H)};
        uboCpu.screenResInv      = {1.f / float(W), 1.f / float(H)};
        uboCpu.sunDir            = {0.f, 0.6f, 0.8f};
        uboCpu.GSunIntensity     = 1.f;
        uboCpu.exposure          = 1.f;
        uboCpu.taaFrame          = 0u; // deterministic TAA=0
        const auto uboScene      = device.ssbo(&uboCpu, sizeof(uboCpu));

        // Synthetic 65x33 G-buffer with odd shoreline edges (x=39, y=17) inside 2x2 blocks:
        //   Water: x < 40 || y >= 17 (gbufDiffuse.a = 8/255 = WaterBit, norm = (0,1,0))
        //   Land:  x >= 40 && y < 17 (gbufDiffuse.a = 0, norm = (0,1,0))
        Tempest::Pixmap diffWaterPm(W, H, Tempest::TextureFormat::RGBA8);
        Tempest::Pixmap normPm(W, H, Tempest::TextureFormat::R32U);
        Tempest::Pixmap depthPm(W, H, Tempest::TextureFormat::R32F);
        Tempest::Pixmap sceneOpqPm(W, H, Tempest::TextureFormat::RGBA16F);
        Tempest::Pixmap motionPm(W, H, Tempest::TextureFormat::RG16F);
        Tempest::Pixmap aoPm(W, H, Tempest::TextureFormat::RGBA8);
        Tempest::Pixmap skyPm(16u, 16u, Tempest::TextureFormat::RGBA16F);
        Tempest::Pixmap irrPm(16u, 16u, Tempest::TextureFormat::RGBA16F);

        auto* dwPx   = static_cast<uint8_t*>(diffWaterPm.data());
        auto* nPx    = static_cast<uint32_t*>(normPm.data());
        auto* zPx    = static_cast<float*>(depthPm.data());
        auto* opqPx  = static_cast<uint16_t*>(sceneOpqPm.data());
        auto* motPx  = static_cast<uint16_t*>(motionPm.data());
        auto* skyPx  = static_cast<uint16_t*>(skyPm.data());
        auto* irrPx  = static_cast<uint16_t*>(irrPm.data());
        std::memset(aoPm.data(), 255, aoPm.dataSize());

        const uint32_t normUp = encodeOctaNormal64({0.f, 1.f, 0.f});
        auto isWaterPx = [](uint32_t x, uint32_t y) { return x < 40u || y >= 17u; };
        for(uint32_t y = 0u; y < H; ++y) {
          for(uint32_t x = 0u; x < W; ++x) {
            const size_t i  = size_t(y) * W + x;
            const size_t o4 = i * 4u;
            const bool water = isWaterPx(x, y);
            dwPx[o4 + 0] = water ? 70u : 190u;
            dwPx[o4 + 1] = water ? 95u : 110u;
            dwPx[o4 + 2] = water ? 120u : 75u;
            dwPx[o4 + 3] = water ? 8u : 0u; // bit 3 = isGBufWater
            nPx[i]       = normUp;
            zPx[i]       = water ? 0.85f : 0.70f;
            opqPx[o4 + 0] = fp16FromFloat64(0.15f);
            opqPx[o4 + 1] = fp16FromFloat64(0.20f);
            opqPx[o4 + 2] = fp16FromFloat64(0.25f);
            opqPx[o4 + 3] = fp16FromFloat64(1.0f);
            motPx[i * 2u + 0] = 0u;
            motPx[i * 2u + 1] = 0u;
            }
          }
        for(uint32_t y = 0u; y < 16u; ++y) {
          for(uint32_t x = 0u; x < 16u; ++x) {
            const size_t o4 = (size_t(y) * 16u + x) * 4u;
            skyPx[o4 + 0] = fp16FromFloat64(0.22f + 0.08f * (float(x) / 15.f));
            skyPx[o4 + 1] = fp16FromFloat64(0.42f + 0.12f * (float(y) / 15.f));
            skyPx[o4 + 2] = fp16FromFloat64(0.80f);
            skyPx[o4 + 3] = fp16FromFloat64(1.0f);
            irrPx[o4 + 0] = fp16FromFloat64(0.20f);
            irrPx[o4 + 1] = fp16FromFloat64(0.30f);
            irrPx[o4 + 2] = fp16FromFloat64(0.50f);
            irrPx[o4 + 3] = fp16FromFloat64(1.0f);
            }
          }

        const auto gDiffWaterTex = device.texture(diffWaterPm, false);
        const auto gNormTex      = device.texture(normPm,      false);
        const auto gDepthTex     = device.texture(depthPm,     false);
        const auto sceneOpqTex   = device.texture(sceneOpqPm,  false);
        const auto gMotionTex    = device.texture(motionPm,    false);
        const auto aoTex         = device.texture(aoPm,        false);
        const auto skyTex        = device.texture(skyPm,       false);
        const auto irrTex        = device.texture(irrPm,       false);
        const auto nearestClamp  = Tempest::Sampler::nearest(Tempest::ClampMode::ClampToEdge);
        const auto bilinearClamp = Tempest::Sampler::bilinear(Tempest::ClampMode::ClampToEdge);

        struct TaaPush64 {
          Tempest::Matrix4x4 reproject;
          uint32_t           reset     = 0;
          float              maxWeight = 16.f;
          } taaPush;

        const Tempest::Vec4 sentinel(0.125f, 0.25f, 0.375f, 1.0f);

        auto runWaterMode = [&](bool halfOn) -> Tempest::Pixmap {
          auto rawAtt  = device.attachment(Tempest::TextureFormat::RGBA16F, halfOn ? hs.w : W, halfOn ? hs.h : H);
          auto hist0   = device.attachment(Tempest::TextureFormat::RGBA16F, W, H);
          auto hist1   = device.attachment(Tempest::TextureFormat::RGBA16F, W, H);
          auto mip1    = device.attachment(Tempest::TextureFormat::RGBA16F, std::max(W / 2u, 1u), std::max(H / 2u, 1u));
          auto mip2    = device.attachment(Tempest::TextureFormat::RGBA16F, std::max(W / 4u, 1u), std::max(H / 4u, 1u));
          auto outAtt  = device.attachment(Tempest::TextureFormat::RGBA16F, W, H);

          uint32_t cur = 0u;
          const Tempest::Size rawSz(int(halfOn ? hs.w : W), int(halfOn ? hs.h : H));
          const Tempest::Size fullSz{int(W), int(H)};
          for(uint32_t f = 0u; f < 8u; ++f) {
            const uint32_t phase = f & 3u;
            Reflections::Push rPush{};
            rPush.flags = halfOn ? ((phase & 3u) << Reflections::FlagHalfResPhaseShift) : 0u;

            taaPush.reproject = Tempest::Matrix4x4::mkIdentity();
            taaPush.reset     = (f == 0u ? 1u : 0u) | (halfOn ? (2u | ((phase & 3u) << 2u)) : 0u);

            auto& nextHist = (cur == 0u) ? hist0 : hist1;
            auto& prevHist = (cur == 0u) ? hist1 : hist0;

            auto cmd = device.commandBuffer();
            {
              auto enc = cmd.startEncoding(device);
              enc.setFramebuffer({{rawAtt, Tempest::Vec4(0.f, 0.f, 0.f, 0.f), Tempest::Preserve}});
              enc.setBinding(0,  uboScene);
              enc.setBinding(1,  sceneOpqTex,   bilinearClamp);
              enc.setBinding(2,  gDiffWaterTex, nearestClamp);
              enc.setBinding(3,  gNormTex,      nearestClamp);
              enc.setBinding(4,  gDepthTex,     nearestClamp);
              enc.setBinding(5,  gDepthTex,     nearestClamp);
              enc.setBinding(12, skyTex,        bilinearClamp);
              if(halfOn)
                enc.setPushData(rPush);
              enc.setPipeline(halfOn ? shaders64.waterReflectionHalf : shaders64.waterReflection);
              if(Shaders::options().doMeshShading)
                enc.dispatchMeshThreads(rawSz);
              else
                enc.draw(nullptr, 0u, 3u);

              enc.setFramebuffer({{nextHist, Tempest::Vec4(0.f, 0.f, 0.f, 0.f), Tempest::Preserve}});
              enc.setPushData(taaPush);
              enc.setBinding(0, uboScene);
              enc.setBinding(1, rawAtt,        nearestClamp);
              enc.setBinding(2, gDiffWaterTex, nearestClamp);
              enc.setBinding(3, prevHist,      bilinearClamp);
              enc.setBinding(4, gDepthTex,     nearestClamp);
              enc.setPipeline(shaders64.waterReflectionTaa);
              if(Shaders::options().doMeshShading)
                enc.dispatchMeshThreads(fullSz);
              else
                enc.draw(nullptr, 0u, 3u);

              if(f == 7u) {
                enc.setFramebuffer({{mip1, Tempest::Discard, Tempest::Preserve}});
                enc.setBinding(0, nextHist, nearestClamp);
                enc.setPipeline(shaders64.waterReflectionDown);
                enc.draw(nullptr, 0u, 3u);

                enc.setFramebuffer({{mip2, Tempest::Discard, Tempest::Preserve}});
                enc.setBinding(0, mip1, nearestClamp);
                enc.setPipeline(shaders64.waterReflectionDown);
                enc.draw(nullptr, 0u, 3u);

                enc.setFramebuffer({{outAtt, sentinel, Tempest::Preserve}});
                enc.setBinding(0, uboScene);
                enc.setBinding(1, nextHist,      bilinearClamp);
                enc.setBinding(2, gDiffWaterTex, nearestClamp);
                enc.setBinding(3, gNormTex,      nearestClamp);
                enc.setBinding(4, gDepthTex,     nearestClamp);
                enc.setBinding(5, rawAtt,        nearestClamp);
                enc.setBinding(6, mip1,          bilinearClamp);
                enc.setBinding(7, mip2,          bilinearClamp);
                enc.setPipeline(shaders64.waterReflectionApply);
                if(Shaders::options().doMeshShading)
                  enc.dispatchMeshThreads(fullSz);
                else
                  enc.draw(nullptr, 0u, 3u);
                }
            }
            device.submit(cmd).wait();
            cur ^= 1u;
            }
          return device.readPixels(outAtt);
          };

        const auto wHalf = runWaterMode(true);
        const auto wFull = runWaterMode(false);
        const auto* whd  = static_cast<const uint16_t*>(wHalf.data());
        const auto* wfd  = static_cast<const uint16_t*>(wFull.data());
        double wMaeSum = 0.0, wMaxErr = 0.0;
        size_t wCnt = 0u;
        for(uint32_t y = 0u; y < H; ++y) {
          for(uint32_t x = 0u; x < W; ++x) {
            const size_t o = (size_t(y) * W + x) * 4u;
            float hf[4] = {}, ff[4] = {};
            for(size_t c = 0u; c < 4u; ++c) {
              require(fp16IsFinite64(whd[o + c]) && fp16IsFinite64(wfd[o + c]),
                      "Stage 6.4a water reflections must contain zero NaN/Inf");
              hf[c] = fp16ToFloat64(whd[o + c]);
              ff[c] = fp16ToFloat64(wfd[o + c]);
              }
            if(!isWaterPx(x, y)) {
              require(std::abs(hf[0] - sentinel.x) < 1e-3f &&
                      std::abs(hf[1] - sentinel.y) < 1e-3f &&
                      std::abs(hf[2] - sentinel.z) < 1e-3f,
                      "Stage 6.4a half-res water reflections must not bleed onto non-water shoreline pixels");
              } else {
              for(size_t c = 0u; c < 3u; ++c) {
                const double e = std::abs(double(hf[c]) - double(ff[c]));
                wMaeSum += e;
                wMaxErr = std::max(wMaxErr, e);
                ++wCnt;
                }
              }
            }
          }
        const double wMae = wCnt > 0u ? (wMaeSum / double(wCnt)) : 0.0;
        std::cout << "GPU Stage 6.4a water reflections half-res parity (65x33 -> 33x17): mae="
                  << (wMae * 255.0) << "/255 (max=" << (wMaxErr * 255.0) << "/255)\n";
        require(wMae <= 0.5 / 255.0,
                "Stage 6.4a half-res water reflections must converge within 0.5/255 MAE of full-res");

        // Also verify PBR SurfaceRefl half-res (roughness=0.05 mirror & roughness=0.25 glossy + non-reflective mask).
        const auto& devProps = device.properties();
        if(!shaders64.surfaceReflectionRTNoGiHalf.isEmpty() ||
           (devProps.raytracing.rayQuery && devProps.descriptors.nonUniformIndexing)) {
          auto makeReflPso = [&](const char* fsName, const char* msName, bool additive) {
            Tempest::RenderState st;
            st.setZTestMode(Tempest::RenderState::ZTestMode::LEqual);
            st.setZWriteEnabled(false);
            if(additive) {
              st.setBlendSource(Tempest::RenderState::BlendMode::One);
              st.setBlendDest  (Tempest::RenderState::BlendMode::One);
              }
            auto fsh = GothicShader::get(fsName);
            require(fsh.data != nullptr && fsh.len > 0, fsName);
            auto fs = device.shader(fsh.data, fsh.len);
            if(Shaders::options().doMeshShading) {
              auto msh = GothicShader::get(msName);
              require(msh.data != nullptr && msh.len > 0, msName);
              return device.pipeline(st, Tempest::Shader(), device.shader(msh.data, msh.len), fs);
              }
            auto vsh = GothicShader::get("triangle.vert.sprv");
            require(vsh.data != nullptr && vsh.len > 0, "triangle.vert.sprv");
            return device.pipeline(Tempest::Triangles, st, device.shader(vsh.data, vsh.len), fs);
            };
          Tempest::RenderPipeline ownHalf, ownFull, ownTaa, ownApply;
          const Tempest::RenderPipeline* pHalf  = &shaders64.surfaceReflectionRTNoGiHalf;
          const Tempest::RenderPipeline* pFull  = &shaders64.surfaceReflectionRTNoGi;
          const Tempest::RenderPipeline* pTaa   = &shaders64.surfaceReflectionTaa;
          const Tempest::RenderPipeline* pApply = &shaders64.surfaceReflectionApply;
          if(pHalf->isEmpty()) {
            ownHalf  = makeReflPso("surface_reflection_rt_nogi_half.frag.sprv", "surface_reflection_half.mesh.sprv", false);
            ownFull  = makeReflPso("surface_reflection_rt_nogi.frag.sprv",      "surface_reflection.mesh.sprv",      false);
            ownTaa   = makeReflPso("surface_reflection_taa.frag.sprv",          "surface_reflection.mesh.sprv",      false);
            ownApply = makeReflPso("surface_reflection_apply.frag.sprv",        "surface_reflection.mesh.sprv",      true);
            pHalf  = &ownHalf;
            pFull  = &ownFull;
            pTaa   = &ownTaa;
            pApply = &ownApply;
            }

          Tempest::Pixmap diffSurfPm(W, H, Tempest::TextureFormat::RGBA8);
          Tempest::Pixmap ormSurfPm(W, H, Tempest::TextureFormat::RGBA8);
          Tempest::Pixmap depthSurfPm(W, H, Tempest::TextureFormat::R32F);
          auto* dsPx = static_cast<uint8_t*>(diffSurfPm.data());
          auto* osPx = static_cast<uint8_t*>(ormSurfPm.data());
          auto* zsPx = static_cast<float*>(depthSurfPm.data());
          auto surfClass = [](uint32_t x) -> int {
            if(x < 21u) return 0; // mirror (r = 0.05)
            if(x < 43u) return 1; // glossy (r = 0.25)
            return 2;             // non-reflective matte / sky
            };
          for(uint32_t y = 0u; y < H; ++y) {
            for(uint32_t x = 0u; x < W; ++x) {
              const size_t i  = size_t(y) * W + x;
              const size_t o4 = i * 4u;
              const int cls   = surfClass(x);
              dsPx[o4 + 0] = 200u; dsPx[o4 + 1] = 200u; dsPx[o4 + 2] = 200u; dsPx[o4 + 3] = 0u;
              osPx[o4 + 0] = 255u;
              osPx[o4 + 1] = (cls == 0) ? 13u : ((cls == 1) ? 64u : 242u); // r=0.05, 0.25, 0.95
              osPx[o4 + 2] = (cls < 2) ? 255u : 0u;                         // metallic=1 vs 0
              osPx[o4 + 3] = 255u;                                          // own material
              zsPx[i]      = (x >= 55u) ? 1.0f : 0.85f;
              }
            }
          const auto gDiffSurfTex  = device.texture(diffSurfPm,  false);
          const auto gOrmSurfTex   = device.texture(ormSurfPm,   false);
          const auto gDepthSurfTex = device.texture(depthSurfPm, false);

          RtScene localRtScene;
          {
            auto initCmd = device.commandBuffer();
            {
              auto enc = initCmd.startEncoding(device);
              enc.setFramebuffer({});
              localRtScene.commit(enc, 0u);
            }
            device.submit(initCmd).wait();
          }

          auto runSurfMode = [&](bool halfOn) -> Tempest::Pixmap {
            auto rawAtt = device.attachment(Tempest::TextureFormat::RGBA16F, halfOn ? hs.w : W, halfOn ? hs.h : H);
            auto hist0  = device.attachment(Tempest::TextureFormat::RGBA16F, W, H);
            auto hist1  = device.attachment(Tempest::TextureFormat::RGBA16F, W, H);
            auto outAtt = device.attachment(Tempest::TextureFormat::RGBA16F, W, H);

            uint32_t cur = 0u;
            const Tempest::Size rawSz(int(halfOn ? hs.w : W), int(halfOn ? hs.h : H));
            const Tempest::Size fullSz{int(W), int(H)};
            for(uint32_t f = 0u; f < 8u; ++f) {
              const uint32_t phase = f & 3u;
              Reflections::Push rPush{};
              rPush.flags = halfOn ? ((phase & 3u) << Reflections::FlagHalfResPhaseShift) : 0u;
              taaPush.reproject = Tempest::Matrix4x4::mkIdentity();
              taaPush.reset     = (f == 0u ? 1u : 0u) | (halfOn ? (2u | ((phase & 3u) << 2u)) : 0u);

              auto& nextHist = (cur == 0u) ? hist0 : hist1;
              auto& prevHist = (cur == 0u) ? hist1 : hist0;

              auto cmd = device.commandBuffer();
              {
                auto enc = cmd.startEncoding(device);
                enc.setFramebuffer({{rawAtt, Tempest::Vec4(0.f, 0.f, 0.f, 0.f), Tempest::Preserve}});
                enc.setPushData(rPush);
                enc.setBinding(0,  uboScene);
                enc.setBinding(1,  sceneOpqTex,   bilinearClamp);
                enc.setBinding(2,  gDiffSurfTex,  nearestClamp);
                enc.setBinding(3,  gOrmSurfTex,   nearestClamp);
                enc.setBinding(4,  gNormTex,      nearestClamp);
                enc.setBinding(5,  gDepthSurfTex, nearestClamp);
                enc.setBinding(6,  localRtScene.tlas);
                enc.setBinding(7,  Tempest::Sampler::bilinear());
                enc.setBinding(8,  localRtScene.textures());
                enc.setBinding(9,  localRtScene.vbo);
                enc.setBinding(10, localRtScene.ibo);
                enc.setBinding(11, localRtScene.rtDesc);
                enc.setBinding(12, skyTex,        bilinearClamp);
                enc.setBinding(13, irrTex);
                enc.setBinding(18, gDepthSurfTex, nearestClamp);
                enc.setBinding(19, gDepthSurfTex, nearestClamp);
                enc.setPipeline(*(halfOn ? pHalf : pFull));
                if(Shaders::options().doMeshShading)
                  enc.dispatchMeshThreads(rawSz);
                else
                  enc.draw(nullptr, 0u, 3u);

                enc.setFramebuffer({{nextHist, Tempest::Vec4(0.f, 0.f, 0.f, 0.f), Tempest::Preserve}});
                enc.setPushData(taaPush);
                enc.setBinding(0, uboScene);
                enc.setBinding(1, rawAtt,        nearestClamp);
                enc.setBinding(2, gDiffSurfTex,  nearestClamp);
                enc.setBinding(3, gOrmSurfTex,   nearestClamp);
                enc.setBinding(4, gNormTex,      nearestClamp);
                enc.setBinding(5, gDepthSurfTex, nearestClamp);
                enc.setBinding(6, prevHist,      bilinearClamp);
                enc.setBinding(7, gMotionTex,    nearestClamp);
                enc.setPipeline(*pTaa);
                if(Shaders::options().doMeshShading)
                  enc.dispatchMeshThreads(fullSz);
                else
                  enc.draw(nullptr, 0u, 3u);

                if(f == 7u) {
                  enc.setFramebuffer({{outAtt, sentinel, Tempest::Preserve}});
                  enc.setBinding(0, uboScene);
                  enc.setBinding(1, nextHist,      nearestClamp);
                  enc.setBinding(2, gDiffSurfTex,  nearestClamp);
                  enc.setBinding(3, gOrmSurfTex,   nearestClamp);
                  enc.setBinding(4, gNormTex,      nearestClamp);
                  enc.setBinding(5, gDepthSurfTex, nearestClamp);
                  enc.setBinding(6, aoTex,         nearestClamp);
                  enc.setPipeline(*pApply);
                  if(Shaders::options().doMeshShading)
                    enc.dispatchMeshThreads(fullSz);
                  else
                    enc.draw(nullptr, 0u, 3u);
                  }
              }
              device.submit(cmd).wait();
              cur ^= 1u;
              }
            return device.readPixels(outAtt);
            };

          const auto sHalf = runSurfMode(true);
          const auto sFull = runSurfMode(false);
          const auto* shd  = static_cast<const uint16_t*>(sHalf.data());
          const auto* sfd  = static_cast<const uint16_t*>(sFull.data());
          double sMaeSum = 0.0, sMaxErr = 0.0;
          size_t sCnt = 0u;
          for(uint32_t y = 0u; y < H; ++y) {
            for(uint32_t x = 0u; x < W; ++x) {
              const size_t o = (size_t(y) * W + x) * 4u;
              float hf[4] = {}, ff[4] = {};
              for(size_t c = 0u; c < 4u; ++c) {
                require(fp16IsFinite64(shd[o + c]) && fp16IsFinite64(sfd[o + c]),
                        "Stage 6.4a surface reflections must contain zero NaN/Inf");
                hf[c] = fp16ToFloat64(shd[o + c]);
                ff[c] = fp16ToFloat64(sfd[o + c]);
                }
              if(surfClass(x) == 2) {
                require(std::abs(hf[0] - sentinel.x) < 1e-3f &&
                        std::abs(hf[1] - sentinel.y) < 1e-3f &&
                        std::abs(hf[2] - sentinel.z) < 1e-3f,
                        "Stage 6.4a half-res surface reflections must not bleed onto non-reflective/sky pixels");
                } else {
                for(size_t c = 0u; c < 3u; ++c) {
                  const double e = std::abs(double(hf[c]) - double(ff[c]));
                  sMaeSum += e;
                  sMaxErr = std::max(sMaxErr, e);
                  ++sCnt;
                  }
                }
              }
            }
          const double sMae = sCnt > 0u ? (sMaeSum / double(sCnt)) : 0.0;
          std::cout << "GPU Stage 6.4a PBR surface reflections half-res parity (r=0.05 & r=0.25): mae="
                    << (sMae * 255.0) << "/255 (max=" << (sMaxErr * 255.0) << "/255)\n";
          require(sMae <= 0.5 / 255.0,
                  "Stage 6.4a half-res PBR surface reflections must converge within 0.5/255 MAE of full-res");
          }

        // Stage 3B GPU contract: 5-mip conservative MIN-depth HZB + HZB-SSR water/surface pipelines + stochastic lamp PSO.
        {
          require(!shaders64.ssrHzbBuild.isEmpty() && !shaders64.ssrHzbMip4.isEmpty() &&
                  !shaders64.surfaceReflectionSSR.isEmpty() && !shaders64.surfaceReflectionSSRHalf.isEmpty() &&
                  !shaders64.surfaceReflectionTaa.isEmpty() && !shaders64.surfaceReflectionApply.isEmpty(),
                  "Stage 3B HZB-SSR compute and surface SSR pipelines must compile cleanly");
          if(Shaders::isVsmSupported()) {
            require(!shaders64.lightsVsmStochastic.isEmpty(),
                    "Stage 3B MegaLights stochastic VSM lamp pipeline must compile cleanly");
            }

          // Build 5-mip min-depth HZB from an odd 65x33 depth texture with one near occluder (z=0.25 at (47, 19)).
          Tempest::Pixmap hzbSrcPm(W, H, Tempest::TextureFormat::R32F);
          auto* hzbSrcPx = static_cast<float*>(hzbSrcPm.data());
          for(uint32_t i = 0u; i < W * H; ++i)
            hzbSrcPx[i] = 0.85f;
          const uint32_t occX = 47u, occY = 19u;
          hzbSrcPx[occY * W + occX] = 0.25f;
          const auto hzbSrcTex = device.texture(hzbSrcPm, false);

          const auto hzbSz = Reflections::hzbSize(W, H); // 48x32 for 65x33
          auto hzbImg = device.image2d(Tempest::TextureFormat::R32F, hzbSz.w, hzbSz.h, true);
          {
            auto cmd = device.commandBuffer();
            {
              auto enc = cmd.startEncoding(device);
              enc.setFramebuffer({});
              enc.setBinding(0, hzbSrcTex, nearestClamp);
              for(uint32_t m = 0u; m < 4u; ++m)
                enc.setBinding(1u + m, hzbImg, nearestClamp, m);
              enc.setPipeline(shaders64.ssrHzbBuild);
              enc.dispatch(size_t(hzbSz.w / 8u), size_t(hzbSz.h / 8u));

              const uint32_t m4W = hzbSz.w >> 4u;
              const uint32_t m4H = hzbSz.h >> 4u;
              enc.setBinding(0, hzbImg, nearestClamp, 3u);
              enc.setBinding(1, hzbImg, nearestClamp, 4u);
              enc.setPipeline(shaders64.ssrHzbMip4);
              enc.dispatch(size_t((m4W + 7u) / 8u), size_t((m4H + 7u) / 8u));
            }
            device.submit(cmd).wait();
          }

          for(uint32_t m = 0u; m <= 4u; ++m) {
            const auto mipPm = device.readPixels(hzbImg, m);
            const auto* mp   = static_cast<const float*>(mipPm.data());
            const uint32_t mw = hzbSz.w >> m;
            const uint32_t ax = occX >> (m + 1u);
            const uint32_t ay = occY >> (m + 1u);
            const float occVal = mp[ay * mw + ax];
            require(std::abs(occVal - 0.25f) < 1e-4f,
                    "Stage 3B min-depth HZB must propagate near occluder z=0.25 conservatively to all mips 0..4");
            const float bgVal = mp[0u]; // top-left cell (0,0) has no occluder
            require(std::abs(bgVal - 0.85f) < 1e-4f,
                    "Stage 3B min-depth HZB unaffected cells must stay at 0.85");
            // Right-most padded column (mip0 x >= 33 -> full-res x >= 66 > W=65) must hold 1.0 (far neutral).
            if(m == 0u) {
              const float padVal = mp[0u * mw + (mw - 1u)];
              require(std::abs(padVal - 1.0f) < 1e-4f,
                      "Stage 3B min-depth HZB padded out-of-bounds texels must be 1.0");
              }
            }

          // Execute waterReflectionSSR + surfaceReflectionSSR with FlagUseHzb and verify finite output.
          auto waterSsrRaw = device.attachment(Tempest::TextureFormat::RGBA16F, W, H);
          auto surfSsrRaw  = device.attachment(Tempest::TextureFormat::RGBA16F, W, H);
          Tempest::Pixmap sDiffPm(W, H, Tempest::TextureFormat::RGBA8);
          Tempest::Pixmap sOrmPm (W, H, Tempest::TextureFormat::RGBA8);
          auto* sdp = static_cast<uint8_t*>(sDiffPm.data());
          auto* sop = static_cast<uint8_t*>(sOrmPm.data());
          for(uint32_t i = 0u; i < W * H; ++i) {
            sdp[i*4+0] = 200u; sdp[i*4+1] = 200u; sdp[i*4+2] = 200u; sdp[i*4+3] = 0u;
            sop[i*4+0] = 255u; sop[i*4+1] = 20u;  sop[i*4+2] = 255u; sop[i*4+3] = 255u;
            }
          const auto sDiffTex = device.texture(sDiffPm, false);
          const auto sOrmTex  = device.texture(sOrmPm,  false);

          Reflections::Push hzbPush{};
          hzbPush.flags = Reflections::FlagUseSsr | Reflections::FlagUseHzb;
          const Tempest::Size fullSz{int(W), int(H)};
          {
            auto cmd = device.commandBuffer();
            {
              auto enc = cmd.startEncoding(device);
              enc.setFramebuffer({{waterSsrRaw, Tempest::Vec4(0.f, 0.f, 0.f, 0.f), Tempest::Preserve}});
              enc.setPushData(hzbPush);
              enc.setBinding(0,  uboScene);
              enc.setBinding(1,  sceneOpqTex,   bilinearClamp);
              enc.setBinding(2,  gDiffWaterTex, nearestClamp);
              enc.setBinding(3,  gNormTex,      nearestClamp);
              enc.setBinding(4,  gDepthTex,     nearestClamp);
              enc.setBinding(5,  hzbSrcTex,     nearestClamp);
              enc.setBinding(12, skyTex,        bilinearClamp);
              enc.setBinding(19, Tempest::textureCast<const Tempest::Texture2d&>(hzbImg), nearestClamp);
              enc.setPipeline(shaders64.waterReflectionSSR);
              if(Shaders::options().doMeshShading)
                enc.dispatchMeshThreads(fullSz);
              else
                enc.draw(nullptr, 0u, 3u);

              enc.setFramebuffer({{surfSsrRaw, Tempest::Vec4(0.f, 0.f, 0.f, 0.f), Tempest::Preserve}});
              enc.setPushData(hzbPush);
              enc.setBinding(0,  uboScene);
              enc.setBinding(1,  sceneOpqTex, bilinearClamp);
              enc.setBinding(2,  sDiffTex,    nearestClamp);
              enc.setBinding(3,  sOrmTex,     nearestClamp);
              enc.setBinding(4,  gNormTex,    nearestClamp);
              enc.setBinding(5,  hzbSrcTex,   nearestClamp);
              enc.setBinding(12, skyTex,      bilinearClamp);
              enc.setBinding(13, irrTex);
              enc.setBinding(18, hzbSrcTex,   nearestClamp);
              enc.setBinding(19, Tempest::textureCast<const Tempest::Texture2d&>(hzbImg), nearestClamp);
              enc.setPipeline(shaders64.surfaceReflectionSSR);
              if(Shaders::options().doMeshShading)
                enc.dispatchMeshThreads(fullSz);
              else
                enc.draw(nullptr, 0u, 3u);
            }
            device.submit(cmd).wait();
          }
          const auto wSsrPm = device.readPixels(waterSsrRaw);
          const auto sSsrPm = device.readPixels(surfSsrRaw);
          const auto* wd    = static_cast<const uint16_t*>(wSsrPm.data());
          const auto* sd    = static_cast<const uint16_t*>(sSsrPm.data());
          size_t surfValidPx = 0u;
          for(uint32_t i = 0u; i < W * H; ++i) {
            for(size_t c = 0u; c < 4u; ++c) {
              require(fp16IsFinite64(wd[i * 4u + c]) && fp16IsFinite64(sd[i * 4u + c]),
                      "Stage 3B HZB-SSR water and surface outputs must contain zero NaN/Inf");
              }
            if(fp16ToFloat64(sd[i * 4u + 3u]) >= 0.5f)
              ++surfValidPx;
            }
          require(surfValidPx == W * H,
                  "Stage 3B surfaceReflectionSSR must shade all reflective PBR pixels on non-RT/Metal GPUs");
          std::cout << "GPU Stage 3B HZB-SSR min-depth pyramid (mips 0..4) + water/surface SSR: PASSED\n";
        }
      }

      // 6.4b VSM Empty Skip GPU Contract (vsmClear -> vsmCacheSync -> vsmOmniCacheSync + 0-group dispatchIndirect).
      if(Shaders::isVsmSupported()) {
        require(!shaders64.vsmClear.isEmpty() && !shaders64.vsmCacheSync.isEmpty() &&
                !shaders64.vsmOmniCacheSync.isEmpty() && !shaders64.vsmVisibilityPass.isEmpty() &&
                !shaders64.vsmCullMeshlets.isEmpty() && !shaders64.clusterPageCullVsm.isEmpty(),
                "Stage 6.4b VSM compute pipelines must compile cleanly");

        const size_t rawVsmBytes     = shaders64.vsmClear.sizeofBuffer(0, VsmCache::MaxPhysicalPages);
        const size_t alignedVsmBytes = (rawVsmBytes + 15u) & ~size_t(15u);
        const uint32_t dirtyVec4     = uint32_t(alignedVsmBytes / 16u);

        auto pageTbl       = device.image3d(Tempest::TextureFormat::R32U, VsmCache::TableDim, VsmCache::TableDim, VsmCache::TableMips);
        auto pageTblDepth  = device.image3d(Tempest::TextureFormat::R32U, VsmCache::TableDim, VsmCache::TableDim, VsmCache::TableMips);
        auto dbgImg        = device.image2d(Tempest::TextureFormat::R32U, 1u, 1u);
        auto pageList      = device.ssbo(Tempest::Uninitialized, alignedVsmBytes);
        auto dirtyPageList = device.ssbo(Tempest::Uninitialized, alignedVsmBytes);

        const std::vector<uint32_t> tagZeros(size_t(VsmCache::ToroidalCells) * 4u, 0u);
        auto cacheTags     = device.ssbo(tagZeros);
        const std::array<uint32_t, 2> allocZeros = {0u, 0u};
        auto cacheAlloc    = device.ssbo(allocZeros.data(), sizeof(allocZeros));

        const uint32_t cacheZeroData[VsmCache::CacheDrawWords] = {
          6u, 0u, 0u, 0u,
          0u, 1u, 1u, 0u,
          0u, 0u, 0u, 0u,
          0u, 0u, 0u, 0u,
          0u, 1u, 1u, 0u,
          0u, 1u, 1u, 0u,
          0u, 1u, 1u, 0u,
          };
        auto cacheDrawZero = device.ssbo(cacheZeroData, sizeof(cacheZeroData));
        auto cacheDraw     = device.ssbo(Tempest::Uninitialized, sizeof(cacheZeroData));

        auto dirtySlots      = device.ssbo(Tempest::Uninitialized, size_t(VsmCache::MaxPhysicalPages) * sizeof(uint32_t));
        const std::vector<uint32_t> tileUnused(VsmCache::MaxPhysicalPages, 0xFFFFFFFFu);
        auto frameTileStatic = device.ssbo(tileUnused);
        const std::vector<uint32_t> genZeros(VsmCache::MaxPhysicalPages, 0u);
        auto staticTileGen   = device.ssbo(genZeros);

        const std::vector<uint32_t> omniFaceInit(6u, 0xFFFFFFFFu);
        auto omniFaceSlot    = device.ssbo(omniFaceInit);
        const std::vector<uint32_t> omniMetaInit(size_t(VsmCache::OmniTotalSlots) * 4u, 0u);
        auto omniCacheMeta   = device.ssbo(omniMetaInit);
        std::vector<uint32_t> lightEpochsCpu(4u, 0u);
        auto lightEpochs     = device.ssbo(lightEpochsCpu);

        SceneGlobals::UboGlobal uboVsmCpu {};
        const auto uboVsm    = device.ssbo(&uboVsmCpu, sizeof(uboVsmCpu));
        const std::vector<uint32_t> dummyData(1024u, 0u);
        const auto dummySsbo = device.ssbo(dummyData);

        struct OmniSyncPush64 {
          uint32_t omniWorldEpoch, frameNo, omniCacheOn, lightsTotal;
          uint32_t visGroupsX, visGroupsY, cullGroupsX, pagedGroupsX;
          };

        auto runVsmSync = [&](uint32_t sunEpoch, OmniSyncPush64 op, bool runClear) {
          auto cmd = device.commandBuffer();
          {
            auto enc = cmd.startEncoding(device);
            enc.setFramebuffer({});
            if(runClear) {
              enc.setBinding(0, pageList);
              enc.setBinding(1, pageTbl);
              enc.setBinding(2, pageTblDepth);
              enc.setPipeline(shaders64.vsmClear);
              enc.dispatchThreads(VsmCache::TableDim, VsmCache::TableDim, VsmCache::TableMips);
              }
            enc.setBinding(0, dirtyPageList);
            enc.setPushData(&dirtyVec4, sizeof(dirtyVec4));
            enc.setPipeline(shaders64.visClear);
            enc.dispatchThreads(dirtyVec4);

            enc.setBinding(0, cacheDraw);
            enc.setBinding(1, cacheDrawZero);
            enc.setPipeline(shaders64.copyBuf);
            enc.dispatchThreads(VsmCache::CacheDrawWords);

            struct SyncPush {
              uint32_t mipEpoch[VsmCache::TableMips];
              uint32_t resetEpoch, pad0, pad1, pad2;
              } sp = {};
            static_assert(sizeof(SyncPush) == 80u);
            for(uint32_t m = 0u; m < VsmCache::TableMips; ++m)
              sp.mipEpoch[m] = sunEpoch;
            sp.resetEpoch = sunEpoch;
            enc.setBinding(0, uboVsm);
            enc.setBinding(1, pageTbl);
            enc.setBinding(2, cacheTags);
            enc.setBinding(3, cacheAlloc);
            enc.setBinding(4, cacheDraw);
            enc.setBinding(5, dirtyPageList);
            enc.setBinding(6, dirtySlots);
            enc.setBinding(7, frameTileStatic);
            enc.setBinding(8, staticTileGen);
            enc.setPushData(sp);
            enc.setPipeline(shaders64.vsmCacheSync);
            enc.dispatchThreads(VsmCache::TableDim, VsmCache::TableDim, VsmCache::TableMips);

            enc.setBinding(0, pageList);
            enc.setBinding(1, dirtyPageList);
            enc.setBinding(2, lightEpochs);
            enc.setBinding(3, omniFaceSlot);
            enc.setBinding(4, omniCacheMeta);
            enc.setBinding(5, frameTileStatic);
            enc.setBinding(6, staticTileGen);
            enc.setBinding(7, cacheDraw);
            enc.setBinding(8, dirtySlots);
            enc.setPushData(op);
            enc.setPipeline(shaders64.vsmOmniCacheSync);
            enc.dispatch(1u);
          }
          device.submit(cmd).wait();
          std::vector<uint32_t> out(VsmCache::CacheDrawWords, 99u);
          device.readBytes(cacheDraw, out.data(), out.size() * sizeof(uint32_t));
          return out;
          };

        // Case 1: Empty page table (dirty == 0) -> all indirect X counts == 0, Y=1, Z=1, plus 0-group dispatchIndirect!
        const auto cdEmpty = runVsmSync(1u, {1u, 1u, 1u, 1u, 4u, 17u, 2048u, 9u}, true);
        require(cdEmpty[8] == 0u && cdEmpty[9] == 0u,
                "Stage 6.4b empty VSM sync must report dirty=0 and hasDirty=0");
        require(cdEmpty[4]  == 0u && cdEmpty[5]  == 1u && cdEmpty[6]  == 1u && cdEmpty[7]  == 0u &&
                cdEmpty[16] == 0u && cdEmpty[17] == 1u && cdEmpty[18] == 1u && cdEmpty[19] == 0u &&
                cdEmpty[20] == 0u && cdEmpty[21] == 1u && cdEmpty[22] == 1u && cdEmpty[23] == 0u &&
                cdEmpty[24] == 0u && cdEmpty[25] == 1u && cdEmpty[26] == 1u && cdEmpty[27] == 0u,
                "Stage 6.4b empty VSM sync must zero all indirect X counts while keeping Y=1,Z=1");

        // Execute 0-group dispatchIndirect on vsmVisibilityPass, vsmCullMeshlets, and clusterPageCullVsm cleanly!
        {
          DrawBuckets db64;
          struct VisPush  { uint32_t a, b, c, d; } vp = {0u, 1024u, 1u, 0u};
          struct CullPush { uint32_t a, b;       } cp = {1024u, 0u};
          uint8_t pagedPush[80] = {};
          auto cmd = device.commandBuffer();
          {
            auto enc = cmd.startEncoding(device);
            db64.commit(enc, 0u);
            enc.setFramebuffer({});
            enc.setBinding(0,  uboVsm);
            enc.setBinding(1,  dummySsbo);
            enc.setBinding(2,  dummySsbo);
            enc.setBinding(3,  db64.ssbo());
            enc.setBinding(4,  dummySsbo);
            enc.setBinding(5,  dummySsbo);
            enc.setBinding(6,  dummySsbo);
            enc.setBinding(7,  pageTblDepth);
            enc.setBinding(8,  dirtyPageList);
            enc.setBinding(9,  dbgImg);
            enc.setBinding(10, dummySsbo);
            enc.setBinding(12, dummySsbo);
            enc.setBinding(13, dummySsbo);
            enc.setPushData(vp);
            enc.setPipeline(shaders64.vsmVisibilityPass);
            enc.dispatchIndirect(cacheDraw, VsmCache::CacheDrawVisIndOffset);

            enc.setBinding(7, dummySsbo);
            enc.setBinding(8, dirtyPageList);
            enc.setBinding(9, dummySsbo);
            enc.setPushData(cp);
            enc.setPipeline(shaders64.vsmCullMeshlets);
            enc.dispatchIndirect(cacheDraw, VsmCache::CacheDrawCullIndOffset);

            for(uint32_t b = 0u; b <= 14u; ++b)
              enc.setBinding(b, (b == 0u) ? uboVsm : ((b == 3u) ? db64.ssbo() : ((b == 10u) ? dirtyPageList : dummySsbo)));
            enc.setPushData(pagedPush, sizeof(pagedPush));
            enc.setPipeline(shaders64.clusterPageCullVsm);
            enc.dispatchIndirect(cacheDraw, VsmCache::CacheDrawPagedIndOffset);
          }
          device.submit(cmd).wait();
        }

        // Case 2: Nudge omni light epoch (1x1 omni face miss) -> dirty > 0 -> cacheDraw[9] == 1 and exact group counts!
        std::vector<uint32_t> pageListCpu(alignedVsmBytes / sizeof(uint32_t), 0u);
        pageListCpu[0] = 1u; // VsmHeader::pageCount = 1
        // offset of pageList[0] = sizeof(VsmHeader) = alignedVsmBytes - MaxPhysicalPages * 4
        const size_t hdrWords = (rawVsmBytes / sizeof(uint32_t)) - VsmCache::MaxPhysicalPages;
        pageListCpu[hdrWords + 0u] = 0x11000001u; // lightId=0, face=0, 1x1 omni face
        pageList.update(pageListCpu.data(), 0, pageListCpu.size() * sizeof(uint32_t));
        lightEpochsCpu[0] = 7u;
        lightEpochs.update(lightEpochsCpu.data(), 0, lightEpochsCpu.size() * sizeof(uint32_t));

        const auto cdMiss = runVsmSync(1u, {2u, 2u, 1u, 1u, 4u, 17u, 2048u, 9u}, false);
        require(cdMiss[8] >= 1u && cdMiss[9] == 1u && cdMiss[13] == 1u,
                "Stage 6.4b omni cache miss must set dirty>=1, hasDirty=1, omniMisses=1");
        require(cdMiss[4]  == 4u    && cdMiss[5]  == 17u && cdMiss[6] == 1u &&
                cdMiss[16] == 2048u && cdMiss[17] == 1u  &&
                cdMiss[20] == 9u    && cdMiss[21] == 1u  &&
                cdMiss[24] == 1u    && cdMiss[25] == 1u,
                "Stage 6.4b dirty VSM sync must populate exact vis/cull/paged/pack0 indirect group counts");

        // Case 3: Subsequent stationary frame with same epoch -> 100% omni hit -> dirty == 0 again!
        const auto cdHit = runVsmSync(1u, {2u, 3u, 1u, 1u, 4u, 17u, 2048u, 9u}, false);
        require(cdHit[8] == 0u && cdHit[9] == 0u && cdHit[12] == 1u &&
                cdHit[4] == 0u && cdHit[16] == 0u && cdHit[20] == 0u && cdHit[24] == 0u,
                "Stage 6.4b stationary omni cache hit must re-zero indirect counts");
        std::cout << "GPU Stage 6.4b VSM empty skip (empty->0, miss->non-zero, hit->0 + 0-group indirect): OK\n";
      }

      // 6.4c Update globals batching GPU Contract: copy_globals.comp vs 5x copyBuf + visClear odd count (13).
      {
        require(!shaders64.copyGlobals.isEmpty(), "Stage 6.4c copy_globals.comp pipeline must compile");

        auto& sg = view.sceneGlobals();
        sg.setResolution(256u, 256u);
        std::array<Tempest::Matrix4x4, Resources::ShadowLayers> shInit;
        for(auto& m : shInit)
          m.identity();
        sg.setViewProject(camera.view(), camera.projective(), camera.zNear(), camera.zFar(), shInit.data());
        sg.setTime(45000u);
        sg.commitUbo(0u);

        constexpr size_t UboBytes = sizeof(SceneGlobals::UboGlobal);
        std::array<std::vector<uint32_t>, SceneGlobals::V_Count> legacyRead;
        std::array<std::vector<uint32_t>, SceneGlobals::V_Count> batchRead;

        auto captureGlobals = [&](bool batchOn, std::array<std::vector<uint32_t>, SceneGlobals::V_Count>& dstOut) {
          GlobalsOpt::setBatchOverride(batchOn);
          auto cmd = device.commandBuffer();
          {
            auto enc = cmd.startEncoding(device);
            sg.prepareGlobals(enc, 0u);
          }
          device.submit(cmd).wait();
          for(size_t v = 0u; v < SceneGlobals::V_Count; ++v) {
            dstOut[v].assign(UboBytes / sizeof(uint32_t), 0u);
            device.readBytes(sg.uboGlobal[v], dstOut[v].data(), UboBytes);
            }
          };

        captureGlobals(false, legacyRead);
        // Poison uboGlobal[0..4] on GPU via copyBuf so copyGlobals is proven to overwrite every byte.
        const std::vector<uint32_t> uboPoison(UboBytes / sizeof(uint32_t), 0xA55A5AA5u);
        const auto poisonSsbo = device.ssbo(uboPoison);
        {
          auto pCmd = device.commandBuffer();
          {
            auto enc = pCmd.startEncoding(device);
            enc.setFramebuffer({});
            for(size_t v = 0u; v < SceneGlobals::V_Count; ++v) {
              enc.setBinding(0, sg.uboGlobal[v]);
              enc.setBinding(1, poisonSsbo);
              enc.setPipeline(shaders64.copyBuf);
              enc.dispatchThreads(UboBytes / sizeof(uint32_t));
              }
          }
          device.submit(pCmd).wait();
        }
        captureGlobals(true, batchRead);
        GlobalsOpt::setBatchOverride(std::nullopt);

        for(size_t v = 0u; v < SceneGlobals::V_Count; ++v)
          require(batchRead[v] == legacyRead[v],
                  "Stage 6.4c copy_globals.comp must match 5x copyBuf bit-for-bit across all 5 UBO views");

        // Also verify visClear with odd totalGlobalPages = 13 -> alignedClearBytes(13, 4) = 64 B, vec4Count = 4.
        constexpr size_t OddPages = 13u;
        const size_t alignedBytes = GlobalsOpt::alignedClearBytes(OddPages, sizeof(uint32_t));
        const uint32_t vec4Count  = GlobalsOpt::clearVec4Count(alignedBytes);
        require(alignedBytes == 64u && vec4Count == 4u, "alignedClearBytes(13, 4) must be 64 B (4 vec4s)");

        const std::vector<uint32_t> dirtyWords(alignedBytes / sizeof(uint32_t), 0xDEADBEEFu);
        auto pagePriSsbo = device.ssbo(dirtyWords);
        {
          auto cmd = device.commandBuffer();
          {
            auto enc = cmd.startEncoding(device);
            enc.setFramebuffer({});
            enc.setBinding(0, pagePriSsbo);
            enc.setPushData(&vec4Count, sizeof(vec4Count));
            enc.setPipeline(shaders64.visClear);
            enc.dispatchThreads(vec4Count);
          }
          device.submit(cmd).wait();
        }
        std::vector<uint32_t> clearedWords(alignedBytes / sizeof(uint32_t), 1u);
        device.readBytes(pagePriSsbo, clearedWords.data(), alignedBytes);
        for(size_t i = 0u; i < clearedWords.size(); ++i)
          require(clearedWords[i] == 0u,
                  "Stage 6.4c visClear must zero all 13 active uint32s + alignment tail cleanly");

        std::cout << "GPU Stage 6.4c Update globals batching (5x UBO 0-bit parity + visClear n=13): OK\n";
      }
    }

    // Stage 6.5 GPU contract: OPENGOTHIC_ENCODE_BATCH=1 vs 0 exact pixel parity (MAE = 0, max = 0)
    // across mixed DrawCommands (bindless + !bindless frameAni, Solid/AlphaTest/Water/Multiply/
    // Transparent/AdditiveLight/Ghost, VisBuffer=0, VisBuffer=1, VSM) AND 5-pass PfxObjects.
    {
      struct Stage65Guard {
        int savedTaa = 1;
        ~Stage65Guard() {
          EncodeBatchOpt::setBatchOverride(std::nullopt);
          VisBuffer::setEnabledOverride(std::nullopt);
          Displacement::setEnabled(false);
          ::Settings::setI("INTERNAL", "taa", savedTaa);
          }
        } guard65{::Settings::getI("INTERNAL", "taa")};

      const auto* texWood   = Resources::loadMaterialAlbedo("OWN_IMPOSTOR_WOOD.TGA");
      const auto* texAtest  = Resources::loadMaterialAlbedo("OWN_ATEST_1S_MAT.TGA");
      const auto* texNeedle = Resources::loadMaterialAlbedo("OWN_TREE_NEEDLES.TGA");
      const auto* texStone  = Resources::loadMaterialAlbedo("OWN_DISP_STONE.TGA");
      require(texWood != nullptr && texAtest != nullptr && texNeedle != nullptr && texStone != nullptr,
              "Stage 6.5 fixture textures must load");

      auto makeQuadMesh = [&](const Material& mat, float x0, float y0, float x1, float y1, float z,
                              bool horizontal = false) -> std::unique_ptr<ProtoMesh> {
        std::vector<Resources::Vertex> v(4);
        if(!horizontal) {
          v[0] = {{x0, y0, z}, {0.f, 0.f, 1.f}, {0.f, 1.f}, 0xFFFFFFFFu};
          v[1] = {{x1, y0, z}, {0.f, 0.f, 1.f}, {1.f, 1.f}, 0xFFFFFFFFu};
          v[2] = {{x1, y1, z}, {0.f, 0.f, 1.f}, {1.f, 0.f}, 0xFFFFFFFFu};
          v[3] = {{x0, y1, z}, {0.f, 0.f, 1.f}, {0.f, 0.f}, 0xFFFFFFFFu};
          } else {
          v[0] = {{x0, y0, z - 45.f}, {0.f, 1.f, 0.f}, {0.f, 0.f}, 0xFFFFFFFFu};
          v[1] = {{x1, y0, z - 45.f}, {0.f, 1.f, 0.f}, {1.f, 0.f}, 0xFFFFFFFFu};
          v[2] = {{x1, y0, z + 45.f}, {0.f, 1.f, 0.f}, {1.f, 1.f}, 0xFFFFFFFFu};
          v[3] = {{x0, y0, z + 45.f}, {0.f, 1.f, 0.f}, {0.f, 1.f}, 0xFFFFFFFFu};
          }
        std::vector<uint32_t> ind = horizontal
          ? std::vector<uint32_t>{0u, 1u, 2u, 0u, 2u, 3u}
          : std::vector<uint32_t>{0u, 2u, 1u, 0u, 3u, 2u};
        return std::make_unique<ProtoMesh>(mat, std::move(v), std::move(ind));
        };

      std::vector<std::unique_ptr<ProtoMesh>> protoMeshes;
      auto makeMat = [&](Material::AlphaFunc a, const Tempest::Texture2d* t, bool frameAni, bool ghost) {
        Material m;
        m.alpha   = a;
        m.tex     = t;
        m.isGhost = ghost;
        if(frameAni) {
          m.frames = {t, texNeedle};
          m.texAniFPSInv = 250u;
          }
        return m;
        };

      // Build mixed bindless + !bindless ProtoMeshes spanning all alpha buckets & ordering cases.
      protoMeshes.push_back(makeQuadMesh(makeMat(Material::Solid, texWood, true, false),   -95.f,  40.f, -35.f, 125.f,  15.f)); // !bindless Solid
      protoMeshes.push_back(makeQuadMesh(makeMat(Material::AlphaTest, texAtest, true, false), 35.f,  40.f,  95.f, 125.f,  15.f)); // !bindless AlphaTest
      protoMeshes.push_back(makeQuadMesh(makeMat(Material::Solid, texStone, false, false), -95.f, 130.f, -35.f, 185.f,  20.f)); // bindless Movable Solid
      protoMeshes.push_back(makeQuadMesh(makeMat(Material::Water, texWood, false, false),  -85.f,  25.f,  85.f,  25.f,  25.f, true)); // Water
      protoMeshes.push_back(makeQuadMesh(makeMat(Material::Multiply, texWood, false, false), -35.f, 55.f, 35.f, 120.f, 30.f)); // Multiply
      // Overlapping Transparent quads (must preserve exact cmdId draw order, plus !bindless transition):
      protoMeshes.push_back(makeQuadMesh(makeMat(Material::Transparent, texAtest, false, false),  -30.f, 50.f, 30.f, 130.f, 35.f));
      protoMeshes.push_back(makeQuadMesh(makeMat(Material::Transparent, texNeedle, false, false), -15.f, 60.f, 45.f, 140.f, 45.f));
      protoMeshes.push_back(makeQuadMesh(makeMat(Material::Transparent, texAtest, true, false),   -45.f, 65.f, 15.f, 145.f, 55.f));
      protoMeshes.push_back(makeQuadMesh(makeMat(Material::AdditiveLight, texNeedle, false, false), 30.f, 120.f, 85.f, 175.f, 60.f));
      protoMeshes.push_back(makeQuadMesh(makeMat(Material::Solid, texWood, false, false),        -35.f, 125.f, 25.f, 180.f, 65.f)); // will call setAsGhost(true) -> AlphaGhost

      WorldView batchView(std::pair{Tempest::Vec3{-1000, -200, -1000}, Tempest::Vec3{1000, 600, 1000}}, "ENCODE_BATCH.ZEN");
      std::vector<MeshObjects::Mesh> sceneItems;
      sceneItems.push_back(batchView.addStaticView("OWN_PROP.3DS"));
      sceneItems.back().setObjMatrix(Tempest::Matrix4x4::mkIdentity());
      sceneItems.push_back(batchView.addStaticView("OWN_ATEST_1S.3DS"));
      {
        Tempest::Matrix4x4 m = Tempest::Matrix4x4::mkIdentity();
        m.translate(-25.f, 0.f, -20.f);
        sceneItems.back().setObjMatrix(m);
      }
      sceneItems.push_back(batchView.addStaticView("OWN_ATEST_2S.3DS"));
      {
        Tempest::Matrix4x4 m = Tempest::Matrix4x4::mkIdentity();
        m.translate(25.f, 0.f, -20.f);
        sceneItems.back().setObjMatrix(m);
      }
      sceneItems.push_back(batchView.addStaticView("OWN_STANDALONE.3DS"));
      {
        Tempest::Matrix4x4 m = Tempest::Matrix4x4::mkIdentity();
        m.translate(0.f, 0.f, -40.f);
        sceneItems.back().setObjMatrix(m);
      }

      for(size_t i = 0u; i < protoMeshes.size(); ++i) {
        if(i == 2u)
          sceneItems.push_back(batchView.addView(protoMeshes[i].get(), 0)); // Movable
        else
          sceneItems.push_back(batchView.addStaticView(protoMeshes[i].get(), true));
        sceneItems.back().setObjMatrix(Tempest::Matrix4x4::mkIdentity());
        if(i == 9u)
          sceneItems.back().setAsGhost(true);
        }

      services.game.view = &batchView;
      const int64_t savedTime65  = services.game.time;
      const uint64_t savedTicks65 = services.game.ticks;

      auto captureEncodeScene = [&](bool batchOn, bool visOn, bool useVsm) -> Tempest::Pixmap {
        EncodeBatchOpt::setBatchOverride(batchOn);
        VisBuffer::setEnabledOverride(visOn);
        Displacement::setEnabled(false);
        const bool toggledVsm = useVsm && Shaders::isVsmSupported();
        if(toggledVsm)
          GameServices::inst().toggleVsm();
        camera.setPosition({0.f, 110.f, 360.f});
        camera.setAngles({0.f, -90.f});
        services.game.time  = 12 * 3600 * 1000;
        services.game.ticks = 42000u;
        renderer.onWorldChanged();
        renderer.resetTemporal();
        for(int i = 0; i < 4; ++i) {
          const auto fId = uint8_t((step++) % Resources::MaxFramesInFlight);
          Resources::resetRecycled(fId);
          Resources::updateTextures(nullptr);
          services.game.ticks = 42000u + uint64_t(i) * 16u;
          Tempest::CommandBuffer cmd;
          {
            auto enc = cmd.startEncoding(device);
            renderer.draw(frame, enc, fId, batchView, camera);
          }
          device.submit(cmd).wait();
          }
        auto pix = device.readPixels(frame);
        if(pix.format() != Tempest::TextureFormat::RGBA8)
          pix = Tempest::Pixmap(pix, Tempest::TextureFormat::RGBA8);
        if(toggledVsm)
          GameServices::inst().toggleVsm();
        device.waitIdle();
        return pix;
        };

      // Warm up .clod streaming pages so batch=1 and batch=0 compare the identical resident LOD cut.
      (void)captureEncodeScene(false, true, false);
      ::usleep(30000);

      const auto visOffBatchOff = captureEncodeScene(false, false, false);
      const auto visOffBatchOn  = captureEncodeScene(true,  false, false);
      const auto visOnBatchOff  = captureEncodeScene(false, true,  false);
      const auto visOnBatchOn   = captureEncodeScene(true,  true,  false);

      int maxVisOff = 0, maxVisOn = 0, maxVsm = 0;
      const double maeVisOff = imageMae(visOffBatchOn, visOffBatchOff, 0, 0, 256, 256, maxVisOff);
      const double maeVisOn  = imageMae(visOnBatchOn,  visOnBatchOff,  0, 0, 256, 256, maxVisOn);
      double maeVsm = 0.0;
      if(Shaders::isVsmSupported()) {
        const auto vsmBatchOn  = captureEncodeScene(true,  true, true);
        const auto vsmBatchOff = captureEncodeScene(false, true, true);
        maeVsm = imageMae(vsmBatchOn, vsmBatchOff, 0, 0, 256, 256, maxVsm);
        }

      auto woodPixCount65 = [](const Tempest::Pixmap& p, uint32_t lo, uint32_t hi) {
        const auto* d = reinterpret_cast<const uint8_t*>(p.data());
        int count = 0;
        for(uint32_t y = lo; y < hi; ++y)
          for(uint32_t x = lo; x < hi; ++x) {
            const size_t o = (size_t(y) * p.w() + x) * 4u;
            if(int(d[o + 0]) > int(d[o + 2]) + 15)
              ++count;
            }
        return count;
        };
      const int visOffWood = woodPixCount65(visOffBatchOn, 0, 256);
      const int visOnGreen = greenExcess(visOnBatchOn, 0, 256);
      std::cout << "GPU Stage 6.5 Renderer encodeBatch parity: wood=" << visOffWood << " green=" << visOnGreen
                << " visOffMae=" << maeVisOff << " (max=" << maxVisOff << ")"
                << " visOnMae=" << maeVisOn << " (max=" << maxVisOn << ")"
                << " vsmMae=" << maeVsm << " (max=" << maxVsm << ")\n";
      require(visOffWood > 500 && visOnGreen > 200,
              "Stage 6.5 parity scene must visibly render opaque, alpha-tested, and blended geometry");
      require(maeVisOff == 0.0 && maxVisOff == 0 &&
              maeVisOn == 0.0  && maxVisOn == 0 &&
              maeVsm == 0.0    && maxVsm == 0,
              "OPENGOTHIC_ENCODE_BATCH=1 must match legacy =0 with exact MAE=0, max=0 across VisBuffer=0/1 and VSM");

      // Part B: Direct 5-pass PfxObjects GPU parity (drawGBuffer, drawShadow, drawMultiply, drawTranslucent, drawHaze),
      // exercising L_Diffuse dedup, slot 12 (sceneColor vs sceneHaze), L_GDepth wrap transitions, and L_Pfx/pushData.
      {
        constexpr uint32_t PW = 64u, PH = 64u;
        Camera pfxCam;
        pfxCam.setViewport(PW, PH);
        pfxCam.setPosition({0.f, 50.f, 220.f});
        pfxCam.setAngles({0.f, -90.f});

        SceneGlobals pfxScene;
        auto pfxZ   = device.zbuffer(Tempest::TextureFormat::Depth32F, PW, PH);
        auto pfxSh0 = device.zbuffer(Tempest::TextureFormat::Depth16,  PW, PH);
        auto pfxSh1 = device.zbuffer(Tempest::TextureFormat::Depth16,  PW, PH);
        const Tempest::Texture2d* shPtrs[Resources::ShadowLayers] = {
          &Tempest::textureCast<const Tempest::Texture2d&>(pfxSh0),
          &Tempest::textureCast<const Tempest::Texture2d&>(pfxSh1),
          };
        pfxScene.setShadowMap(shPtrs);

        Tempest::Pixmap clrPm(PW, PH, Tempest::TextureFormat::RGBA8);
        Tempest::Pixmap hazePm(PW, PH, Tempest::TextureFormat::RGBA8);
        Tempest::Pixmap depthPm(PW, PH, Tempest::TextureFormat::R32F);
        {
          auto* c = static_cast<uint8_t*>(clrPm.data());
          auto* h = static_cast<uint8_t*>(hazePm.data());
          auto* d = static_cast<float*>(depthPm.data());
          for(size_t i = 0u; i < size_t(PW) * PH; ++i) {
            c[i * 4u + 0] = 40u;  c[i * 4u + 1] = 120u; c[i * 4u + 2] = 160u; c[i * 4u + 3] = 255u;
            h[i * 4u + 0] = 220u; h[i * 4u + 1] = 110u; h[i * 4u + 2] = 30u;  h[i * 4u + 3] = 255u;
            d[i]          = 0.90f;
            }
        }
        const auto clrTex   = device.texture(clrPm, false);
        const auto hazeTex  = device.texture(hazePm, false);
        const auto depthTex = device.texture(depthPm, false);
        pfxScene.sceneColor = &clrTex;
        pfxScene.sceneHaze  = &hazeTex;
        pfxScene.sceneDepth = &depthTex;

        std::array<Tempest::Matrix4x4, Resources::ShadowLayers> shMats;
        for(auto& m : shMats)
          m = pfxCam.viewProj();
        pfxScene.setResolution(PW, PH);
        pfxScene.setViewProject(pfxCam.view(), pfxCam.projective(), pfxCam.zNear(), pfxCam.zFar(), shMats.data());
        pfxScene.setTime(45000u);
        pfxScene.commitUbo(0u);

        {
          auto cmd = device.commandBuffer();
          {
            auto enc = cmd.startEncoding(device);
            pfxScene.prepareGlobals(enc, 0u);
          }
          device.submit(cmd).wait();
        }

        VisualObjects pfxVis(pfxScene, {Tempest::Vec3{-500, -500, -500}, Tempest::Vec3{500, 500, 500}});
        PfxObjects    pfx(batchView, pfxScene, pfxVis);

        auto makeDecalFx = [&](const char* name, Material::AlphaFunc alpha, const Tempest::Texture2d* tex,
                               float hazeShift = 0.f) {
          asset::VirtualObject vob;
          auto vis = std::make_shared<asset::VisualDecal>();
          vis->name      = name;
          vis->dimension = {45.f, 45.f};
          vob.visual     = vis;
          Material m;
          m.alpha = alpha;
          m.tex   = tex;
          auto fxDecl = std::make_unique<ParticleFx>(m, vob);
          fxDecl->hazeShift = hazeShift;
          return fxDecl;
          };

        std::vector<std::unique_ptr<ParticleFx>> fxDecls;
        fxDecls.push_back(makeDecalFx("PFX_AT_A",   Material::AlphaTest,     texAtest));
        fxDecls.push_back(makeDecalFx("PFX_AT_B",   Material::AlphaTest,     texAtest)); // same tex -> L_Diffuse dedup
        fxDecls.push_back(makeDecalFx("PFX_AT_C",   Material::AlphaTest,     texNeedle));
        fxDecls.push_back(makeDecalFx("PFX_MUL_A",  Material::Multiply,      texWood));
        fxDecls.push_back(makeDecalFx("PFX_TR_A",   Material::Transparent,   texAtest));
        fxDecls.push_back(makeDecalFx("PFX_TR_B",   Material::Transparent,   texNeedle));
        fxDecls.push_back(makeDecalFx("PFX_ADD_A",  Material::AdditiveLight, texNeedle));
        fxDecls.push_back(makeDecalFx("PFX_GHOST",  Material::Ghost,         texWood));
        fxDecls.push_back(makeDecalFx("PFX_HAZE",   Material::Ghost,         texWood, 0.05f));

        const std::array<Tempest::Vec3, 9> positions = {{
          {-28.f, 50.f, 0.f}, {0.f, 50.f, -5.f}, {28.f, 50.f, 0.f},
          {-20.f, 35.f, 10.f}, {-10.f, 50.f, 20.f}, {10.f, 50.f, 25.f},
          {22.f, 65.f, 30.f}, {-22.f, 65.f, 35.f}, {0.f, 50.f, 40.f},
          }};
        std::vector<PfxSlot> slots;
        slots.reserve(fxDecls.size());
        for(size_t i = 0u; i < fxDecls.size(); ++i) {
          slots.emplace_back(pfx, fxDecls[i].get());
          slots.back().setPosition(positions[i]);
          slots.back().setLooped(true);
          slots.back().setActive(true);
          }

        pfx.tick(50000u);
        pfx.tick(50016u);
        pfx.preFrameUpdate(0u);

        EncodeBatchOpt::setBatchOverride(true);
        require(pfx.hasHaze(0u), "Stage 6.5 PfxObjects must report active haze when batch=1");
        EncodeBatchOpt::setBatchOverride(false);
        require(pfx.hasHaze(0u), "Stage 6.5 PfxObjects must report active haze when batch=0");

        auto gbufDiff  = device.attachment(Tempest::TextureFormat::RGBA8, PW, PH);
        auto gbufNorm  = device.attachment(Tempest::TextureFormat::R32U,  PW, PH);
        auto gbufOrm   = device.attachment(Tempest::TextureFormat::RGBA8, PW, PH);
        const bool rg16f = device.properties().hasAttachFormat(Tempest::TextureFormat::RG16F);
        auto gbufMot   = device.attachment(rg16f ? Tempest::TextureFormat::RG16F : Tempest::TextureFormat::RGBA16F, PW, PH);
        auto sceneLin  = device.attachment(Tempest::TextureFormat::R11G11B10UF, PW, PH);
        auto reactive  = device.attachment(Tempest::TextureFormat::R8, PW, PH);
        auto sceneOut8 = device.attachment(Tempest::TextureFormat::RGBA8, PW, PH);

        struct PfxCapture {
          Tempest::Pixmap gbufDiff;
          Tempest::Pixmap reactive;
          Tempest::Pixmap sceneRgb;
          };

        auto runPfxMode = [&](bool batchOn) -> PfxCapture {
          EncodeBatchOpt::setBatchOverride(batchOn);
          auto cmd = device.commandBuffer();
          {
            auto enc = cmd.startEncoding(device);
            if(Shaders::options().doMaterialMaps) {
              enc.setFramebuffer({{gbufDiff, Tempest::Vec4(0.f, 0.f, 0.f, 0.f), Tempest::Preserve},
                                  {gbufNorm, Tempest::Vec4(0.f, 0.f, 0.f, 0.f), Tempest::Preserve},
                                  {gbufOrm,  Tempest::Vec4(1.f, 1.f, 0.f, 0.f), Tempest::Preserve},
                                  {gbufMot,  Tempest::Vec4(0.f, 0.f, 0.f, 0.f), Tempest::Preserve}},
                                 {pfxZ, 1.f, Tempest::Preserve});
              } else {
              enc.setFramebuffer({{gbufDiff, Tempest::Vec4(0.f, 0.f, 0.f, 0.f), Tempest::Preserve},
                                  {gbufNorm, Tempest::Vec4(0.f, 0.f, 0.f, 0.f), Tempest::Preserve},
                                  {gbufMot,  Tempest::Vec4(0.f, 0.f, 0.f, 0.f), Tempest::Preserve}},
                                 {pfxZ, 1.f, Tempest::Preserve});
              }
            pfx.drawGBuffer(enc, 0u, false);

            enc.setFramebuffer({}, {pfxSh0, 0.f, Tempest::Preserve});
            pfx.drawShadow(enc, 0u, 0);

            enc.setFramebuffer({{sceneLin, Tempest::Vec4(0.2f, 0.3f, 0.4f, 1.f), Tempest::Preserve}},
                               {pfxZ, Tempest::Preserve, Tempest::Preserve});
            pfx.drawMultiply(enc, 0u);

            enc.setFramebuffer({{sceneLin, Tempest::Preserve, Tempest::Preserve},
                                {reactive, Tempest::Vec4(0.f, 0.f, 0.f, 0.f), Tempest::Preserve}},
                               {pfxZ, Tempest::Preserve, Tempest::Preserve});
            pfx.drawTranslucent(enc, 0u);

            enc.setFramebuffer({{sceneLin, Tempest::Preserve, Tempest::Preserve}},
                               {pfxZ, Tempest::Preserve, Tempest::Preserve});
            pfx.drawHaze(enc, 0u);

            enc.setFramebuffer({{sceneOut8, Tempest::Discard, Tempest::Preserve}});
            enc.setBinding(0, sceneLin, Tempest::Sampler::nearest());
            enc.setPipeline(Shaders::inst().copy);
            enc.draw(nullptr, 0u, 3u);
          }
          device.submit(cmd).wait();
          auto rPix = device.readPixels(reactive);
          if(rPix.format() != Tempest::TextureFormat::RGBA8)
            rPix = Tempest::Pixmap(rPix, Tempest::TextureFormat::RGBA8);
          return {device.readPixels(gbufDiff), std::move(rPix), device.readPixels(sceneOut8)};
          };

        const auto pfxOn  = runPfxMode(true);
        const auto pfxOff = runPfxMode(false);
        int maxPfxGb = 0, maxPfxReact = 0, maxPfxScene = 0;
        const double maePfxGb    = imageMae(pfxOn.gbufDiff, pfxOff.gbufDiff, 0, 0, PW, PH, maxPfxGb);
        const double maePfxReact = imageMae(pfxOn.reactive, pfxOff.reactive, 0, 0, PW, PH, maxPfxReact);
        const double maePfxScene = imageMae(pfxOn.sceneRgb, pfxOff.sceneRgb, 0, 0, PW, PH, maxPfxScene);
        const int pfxGreen = greenExcess(pfxOn.gbufDiff, 0, PW);
        std::cout << "GPU Stage 6.5 PfxObjects 5-pass parity: gbufGreen=" << pfxGreen
                  << " gbufMae=" << maePfxGb << " (max=" << maxPfxGb << ")"
                  << " reactMae=" << maePfxReact << " (max=" << maxPfxReact << ")"
                  << " sceneMae=" << maePfxScene << " (max=" << maxPfxScene << ")\n";
        require(pfxGreen > 50, "Stage 6.5 PfxObjects GBuffer must visibly render AlphaTest particle quads");
        require(maePfxGb == 0.0    && maxPfxGb == 0 &&
                maePfxReact == 0.0 && maxPfxReact == 0 &&
                maePfxScene == 0.0 && maxPfxScene == 0,
                "Stage 6.5 PfxObjects batch=1 must match legacy =0 with exact MAE=0, max=0");
      }

      services.game.time  = savedTime65;
      services.game.ticks = savedTicks65;
      services.game.view  = &view;
      camera.setAngles({0.f, -90.f});
      renderer.onWorldChanged();
      device.waitIdle();
    }

    // Stage 6.5b GPU parity contracts (OPENGOTHIC_ENCODE_BATCH=1 vs 0, MAE = 0, max = 0):
    //   6.5b-1: Reactive-clear elision parity (taa.reactive via OPENGOTHIC_TAA_REACTIVE_VIEW=1)
    //           for both hasOitHair == false and hasOitHair == true (with moving OIT hair strands).
    //   6.5b-2: VisBuffer-Disp-SW elision parity (dispActive=true with swThreshold=0 vs 64 px).
    //   6.5b-3: Fused vsm_cache_reset.comp bit-exact parity vs legacy visClear + copyBuf.
    {
      const int64_t  savedTime65b  = services.game.time;
      const uint64_t savedTicks65b = services.game.ticks;
      struct Stage65bGuard {
        int savedTaa      = 1;
        int savedReactive = 1;
        bool hadReactEnv  = false;
        std::string savedReactEnv;
        ~Stage65bGuard() {
          EncodeBatchOpt::setBatchOverride(std::nullopt);
          VisBuffer::setEnabledOverride(std::nullopt);
          VisBuffer::setSwThresholdOverride(std::nullopt);
          Displacement::setEnabled(false);
          if(hadReactEnv)
            ::setenv("OPENGOTHIC_TAA_REACTIVE_VIEW", savedReactEnv.c_str(), 1);
          else
            ::unsetenv("OPENGOTHIC_TAA_REACTIVE_VIEW");
          ::Settings::setI("INTERNAL", "taaReactive", savedReactive);
          ::Settings::setI("INTERNAL", "taa", savedTaa);
          }
        } guard65b{::Settings::getI("INTERNAL", "taa"), ::Settings::getI("INTERNAL", "taaReactive")};
      if(const char* e = std::getenv("OPENGOTHIC_TAA_REACTIVE_VIEW")) {
        guard65b.hadReactEnv   = true;
        guard65b.savedReactEnv = e;
        }

      const HairAsset* hairAsset = Resources::loadHairAsset(fx.content / "hair/stage65b.groom");
      require(hairAsset != nullptr, "Stage 6.5b GRM2 hair asset must load");

      const auto* texNeed = Resources::loadMaterialAlbedo("OWN_TREE_NEEDLES.TGA");
      const auto* texAt   = Resources::loadMaterialAlbedo("OWN_ATEST_1S_MAT.TGA");
      require(texNeed != nullptr && texAt != nullptr, "Stage 6.5b textures must load");

      std::vector<Resources::Vertex> trV = {
        {{-28.f, 75.f, 20.f}, {0.f, 0.f, 1.f}, {0.f, 1.f}, 0xFFFFFFFFu},
        {{ 28.f, 75.f, 20.f}, {0.f, 0.f, 1.f}, {1.f, 1.f}, 0xFFFFFFFFu},
        {{ 28.f, 130.f, 20.f},{0.f, 0.f, 1.f}, {1.f, 0.f}, 0xFFFFFFFFu},
        {{-28.f, 130.f, 20.f},{0.f, 0.f, 1.f}, {0.f, 0.f}, 0xFFFFFFFFu},
        };
      std::vector<uint32_t> trI = {0u, 2u, 1u, 0u, 3u, 2u};
      Material trMat;
      trMat.alpha        = Material::Transparent;
      trMat.tex          = texAt;
      trMat.frames       = {texAt, texAt};
      trMat.texAniFPSInv = 250u;
      ProtoMesh trMesh(trMat, std::move(trV), std::move(trI));

      auto runReactiveParity = [&](bool withHair, bool reactiveViewOn) -> std::pair<double, int> {
        ::setenv("OPENGOTHIC_TAA_REACTIVE_VIEW", reactiveViewOn ? "1" : "0", 1);
        ::Settings::setI("INTERNAL", "taaReactive", 1); // triggers Renderer::setupSettings()

        WorldView rView(std::pair{Tempest::Vec3{-1000, -200, -1000}, Tempest::Vec3{1000, 600, 1000}}, "REACTIVE65B.ZEN");
        auto bgProp = rView.addStaticView("OWN_STANDALONE.3DS");
        bgProp.setObjMatrix(Tempest::Matrix4x4::mkIdentity());
        auto trItem = rView.addStaticView(&trMesh, true);
        trItem.setObjMatrix(Tempest::Matrix4x4::mkIdentity());

        HairRenderer::Item hairItem;
        if(withHair) {
          hairItem = rView.addHair(hairAsset);
          require(!hairItem.isEmpty(), "Stage 6.5b addHair must succeed");
          }

        auto renderSeq = [&](bool batchOn) -> Tempest::Pixmap {
          EncodeBatchOpt::setBatchOverride(batchOn);
          VisBuffer::setEnabledOverride(true);
          Displacement::setEnabled(false);
          services.game.view  = &rView;
          services.game.time  = 12 * 3600 * 1000;
          services.game.ticks = 60000u;
          camera.setPosition({0.f, 100.f, 140.f});
          camera.setAngles({0.f, -90.f});
          renderer.onWorldChanged();
          renderer.resetTemporal();

          for(int f = 0; f < 4; ++f) {
            if(withHair) {
              Tempest::Matrix4x4 hm = Tempest::Matrix4x4::mkIdentity();
              hm.translate(float(f) * 2.5f, 100.f, 35.f);
              hairItem.setObjMatrix(hm);
              }
            const auto fId = uint8_t((step++) % Resources::MaxFramesInFlight);
            Resources::resetRecycled(fId);
            Resources::updateTextures(nullptr);
            services.game.ticks = 60000u + uint64_t(f) * 16u;
            Tempest::CommandBuffer cmd;
            {
              auto enc = cmd.startEncoding(device);
              renderer.draw(frame, enc, fId, rView, camera);
            }
            device.submit(cmd).wait();
            if(withHair && f == 0)
              require(rView.hasOitHair() == HairRenderer::oitEnabled(),
                      "WorldView::hasOitHair must reflect active HairOIT draws");
            }
          auto pix = device.readPixels(frame);
          if(pix.format() != Tempest::TextureFormat::RGBA8)
            pix = Tempest::Pixmap(pix, Tempest::TextureFormat::RGBA8);
          device.waitIdle();
          return pix;
          };

        const auto imgOn  = renderSeq(true);
        const auto imgOff = renderSeq(false);
        if(reactiveViewOn) {
          // Reactive view writes bright non-zero mask pixels from Transparent / moving OIT hair.
          const auto* px = reinterpret_cast<const uint8_t*>(imgOn.data());
          int nonZero = 0;
          for(size_t i = 0u; i < size_t(imgOn.w()) * imgOn.h(); ++i)
            if(px[i * 4u] > 4u || px[i * 4u + 1u] > 4u || px[i * 4u + 2u] > 4u)
              ++nonZero;
          require(nonZero > 50, "Stage 6.5b reactive view must render non-zero reactive mask pixels");
          }
        int maxD = 0;
        const double mae = imageMae(imgOn, imgOff, 0, 0, 256, 256, maxD);
        return {mae, maxD};
        };

      const auto [noHairColorMae, noHairColorMax] = runReactiveParity(false, false);
      const auto [noHairReactMae, noHairReactMax] = runReactiveParity(false, true);
      const auto [hairColorMae,   hairColorMax]   = runReactiveParity(true,  false);
      const auto [hairReactMae,   hairReactMax]   = runReactiveParity(true,  true);
      std::cout << "GPU Stage 6.5b Reactive-clear elision parity: "
                << "noHairColor=" << noHairColorMae << "/" << noHairColorMax
                << " noHairReact=" << noHairReactMae << "/" << noHairReactMax
                << " hairColor=" << hairColorMae << "/" << hairColorMax
                << " hairReact=" << hairReactMae << "/" << hairReactMax << "\n";
      require(noHairColorMae == 0.0 && noHairColorMax == 0 &&
              noHairReactMae == 0.0 && noHairReactMax == 0 &&
              hairColorMae   == 0.0 && hairColorMax   == 0 &&
              hairReactMae   == 0.0 && hairReactMax   == 0,
              "Stage 6.5b Reactive-clear elision (hasOitHair=false/true) must match legacy with MAE=0, max=0");

      ::unsetenv("OPENGOTHIC_TAA_REACTIVE_VIEW");
      ::Settings::setI("INTERNAL", "taaReactive", guard65b.savedReactive);

      // 6.5b-2: VisBuffer-Disp-SW elision parity (dispActive=true with swThreshold=0 vs 64 px).
      {
        WorldView dispView65(std::pair{Tempest::Vec3{-1000, -100, -1000}, Tempest::Vec3{1000, 500, 1000}}, "DISP65B.ZEN");
        auto dispItem = dispView65.addStaticView("OWN_DISP_BLOCK.3DS");
        dispItem.setObjMatrix(Tempest::Matrix4x4::mkIdentity());
        services.game.view = &dispView65;

        auto renderDispBatch = [&](bool batchOn, float swPx) -> Tempest::Pixmap {
          EncodeBatchOpt::setBatchOverride(batchOn);
          VisBuffer::setEnabledOverride(true);
          VisBuffer::setSwThresholdOverride(swPx);
          Displacement::setEnabled(true);
          Displacement::setTargetPx(1.75f);
          camera.setPosition({0.f, 100.f, 360.f});
          camera.setAngles({0.f, -90.f});
          services.game.time  = 12 * 3600 * 1000;
          services.game.ticks = 42000u;
          renderer.onWorldChanged();
          renderer.resetTemporal();
          for(int f = 0; f < 4; ++f) {
            const auto fId = uint8_t((step++) % Resources::MaxFramesInFlight);
            Resources::resetRecycled(fId);
            Resources::updateTextures(nullptr);
            services.game.ticks = 42000u + uint64_t(f) * 16u;
            Tempest::CommandBuffer cmd;
            {
              auto enc = cmd.startEncoding(device);
              renderer.draw(frame, enc, fId, dispView65, camera);
            }
            device.submit(cmd).wait();
            }
          auto pix = device.readPixels(frame);
          if(pix.format() != Tempest::TextureFormat::RGBA8)
            pix = Tempest::Pixmap(pix, Tempest::TextureFormat::RGBA8);
          device.waitIdle();
          return pix;
          };

        (void)renderDispBatch(true, 0.f);
        ::usleep(30000);
        const auto dHwOn  = renderDispBatch(true,  0.f);
        const auto dHwOff = renderDispBatch(false, 0.f);
        const auto dSwOn  = renderDispBatch(true,  64.f);
        const auto dSwOff = renderDispBatch(false, 64.f);
        int maxDispHw = 0, maxDispSw = 0;
        const double maeDispHw = imageMae(dHwOn, dHwOff, 0, 0, 256, 256, maxDispHw);
        const double maeDispSw = imageMae(dSwOn, dSwOff, 0, 0, 256, 256, maxDispSw);
        std::cout << "GPU Stage 6.5b VisBuffer-Disp-SW parity: sw0Mae=" << maeDispHw << "/" << maxDispHw
                  << " sw64Mae=" << maeDispSw << "/" << maxDispSw << "\n";
        require(maeDispHw == 0.0 && maxDispHw == 0 && maeDispSw == 0.0 && maxDispSw == 0,
                "Stage 6.5b VisBuffer-Disp-SW elision must match legacy with MAE=0, max=0");
        Displacement::setEnabled(false);
        VisBuffer::setSwThresholdOverride(std::nullopt);
        VisBuffer::setEnabledOverride(std::nullopt);
      }

      // 6.5b-3: Fused vsm_cache_reset.comp bit-exact parity vs legacy visClear + copyBuf.
      if(Shaders::isVsmSupported()) {
        const auto& shaders65 = Shaders::inst();
        require(!shaders65.vsmCacheReset.isEmpty(),
                "Stage 6.5b vsm_cache_reset.comp pipeline must compile cleanly");

        constexpr uint32_t PageCount    = 16u;
        constexpr uint32_t PageVec4     = PageCount / 4u;
        const size_t rawDirtyBytes      = shaders65.visClear.sizeofBuffer(0, VsmCache::MaxPhysicalPages);
        const size_t alignedDirtyBytes  = (rawDirtyBytes + 15u) & ~size_t(15u);
        const uint32_t dirtyVec4        = uint32_t(alignedDirtyBytes / 16u);
        const size_t omniMetaBytes      = size_t(VsmCache::OmniTotalSlots) * 4u * sizeof(uint32_t);
        const size_t cacheDrawBytes     = size_t(VsmCache::CacheDrawWords) * sizeof(uint32_t);
        const size_t frameTileBytes     = size_t(PageCount) * sizeof(uint32_t);
        const size_t cacheAllocBytes    = 2u * sizeof(uint32_t);

        const uint32_t cacheDrawDefaults[VsmCache::CacheDrawWords] = {
          6u, 0u, 0u, 0u,
          0u, 1u, 1u, 0u,
          0u, 0u, 0u, 0u,
          0u, 0u, 0u, 0u,
          0u, 1u, 1u, 0u,
          0u, 1u, 1u, 0u,
          0u, 1u, 1u, 0u,
          };
        const std::vector<uint32_t> frameTileDefaults(PageCount, 0xFFFFFFFFu);
        const uint32_t cacheAllocZero[2] = {0u, 0u};

        const auto cacheDrawZeroSrc = device.ssbo(cacheDrawDefaults, cacheDrawBytes);
        const auto frameTileZeroSrc = device.ssbo(frameTileDefaults.data(), frameTileBytes);
        const auto cacheAllocZeroSrc = device.ssbo(cacheAllocZero, cacheAllocBytes);

        for(bool clearConditional : {false, true}) {
          auto makePoisoned = [&](size_t bytes) {
            std::vector<uint32_t> p(bytes / sizeof(uint32_t), 0xA55A5AA5u);
            return device.ssbo(p.data(), bytes);
            };
          auto runReset = [&](bool fused) {
            auto bDirty = makePoisoned(alignedDirtyBytes);
            auto bOmni  = makePoisoned(omniMetaBytes);
            auto bDraw  = makePoisoned(cacheDrawBytes);
            auto bTile  = makePoisoned(frameTileBytes);
            auto bAlloc = makePoisoned(cacheAllocBytes);

            auto cmd = device.commandBuffer();
            {
              auto enc = cmd.startEncoding(device);
              enc.setFramebuffer({});
              if(fused) {
                struct CacheResetPush {
                  uint32_t dirtyVec4, pageVec4, omniMetaVec4, clearOmniMeta;
                  uint32_t clearCacheAlloc, pad0, pad1, pad2;
                  } push = {
                  dirtyVec4, PageVec4, VsmCache::OmniTotalSlots,
                  clearConditional ? 1u : 0u, clearConditional ? 1u : 0u, 0u, 0u, 0u,
                  };
                const uint32_t maxVec4 = std::max({dirtyVec4, PageVec4, clearConditional ? VsmCache::OmniTotalSlots : 0u, 1u});
                const uint32_t groups  = (maxVec4 + 63u) / 64u;
                enc.setBinding(0, bDirty);
                enc.setBinding(1, bOmni);
                enc.setBinding(2, bDraw);
                enc.setBinding(3, bTile);
                enc.setBinding(4, bAlloc);
                enc.setPushData(push);
                enc.setPipeline(shaders65.vsmCacheReset);
                enc.dispatch(groups);
                } else {
                enc.setBinding(0, bDirty);
                enc.setPushData(&dirtyVec4, sizeof(dirtyVec4));
                enc.setPipeline(shaders65.visClear);
                enc.dispatchThreads(dirtyVec4);
                if(clearConditional) {
                  const uint32_t metaVec4 = VsmCache::OmniTotalSlots;
                  enc.setBinding(0, bOmni);
                  enc.setPushData(&metaVec4, sizeof(metaVec4));
                  enc.setPipeline(shaders65.visClear);
                  enc.dispatchThreads(metaVec4);
                  }
                enc.setBinding(0, bDraw);
                enc.setBinding(1, cacheDrawZeroSrc);
                enc.setPipeline(shaders65.copyBuf);
                enc.dispatchThreads(VsmCache::CacheDrawWords);
                enc.setBinding(0, bTile);
                enc.setBinding(1, frameTileZeroSrc);
                enc.setPipeline(shaders65.copyBuf);
                enc.dispatchThreads(PageCount);
                if(clearConditional) {
                  enc.setBinding(0, bAlloc);
                  enc.setBinding(1, cacheAllocZeroSrc);
                  enc.setPipeline(shaders65.copyBuf);
                  enc.dispatchThreads(2u);
                  }
                }
            }
            device.submit(cmd).wait();

            auto readVec = [&](const Tempest::StorageBuffer& s, size_t bytes) {
              std::vector<uint32_t> out(bytes / sizeof(uint32_t), 0u);
              device.readBytes(s, out.data(), bytes);
              return out;
              };
            return std::tuple{
              readVec(bDirty, alignedDirtyBytes),
              readVec(bOmni,  omniMetaBytes),
              readVec(bDraw,  cacheDrawBytes),
              readVec(bTile,  frameTileBytes),
              readVec(bAlloc, cacheAllocBytes),
              };
            };

          const auto [fDirty, fOmni, fDraw, fTile, fAlloc] = runReset(true);
          const auto [lDirty, lOmni, lDraw, lTile, lAlloc] = runReset(false);
          require(fDirty == lDirty && fOmni == lOmni && fDraw == lDraw && fTile == lTile && fAlloc == lAlloc,
                  "Stage 6.5b fused vsm_cache_reset.comp must match legacy visClear+copyBuf bit-for-bit");
          }
        std::cout << "GPU Stage 6.5b fused vsm_cache_reset.comp parity (conditional off/on): OK\n";
      }

      // Stage 7.1c: DirectSunLight-VSM same-page fast-path + 5-tap penumbra early-out parity on live Renderer.
      {
        services.game.time  = 12 * 3600 * 1000;
        services.game.ticks = 5000u;
        WorldView vsmView(std::pair{Tempest::Vec3{-5000, -500, -5000}, Tempest::Vec3{5000, 5000, 5000}}, "P71C_VSM.ZEN");
        auto floorIt = vsmView.addStaticView("OWN_OCCLUDER_BOX.3DS");
        Tempest::Matrix4x4 floorM = Tempest::Matrix4x4::mkIdentity();
        floorM.translate(0.f, -120.f, 0.f);
        floorM.scale(14.f, 0.3f, 14.f);
        floorIt.setObjMatrix(floorM);
        auto pillarIt = vsmView.addStaticView("OWN_OCCLUDER_BOX.3DS");
        Tempest::Matrix4x4 pillarM = Tempest::Matrix4x4::mkIdentity();
        pillarM.translate(-40.f, 40.f, 20.f);
        pillarM.scale(0.8f, 3.0f, 0.8f);
        pillarIt.setObjMatrix(pillarM);
        auto treeIt = vsmView.addStaticView("OWN_ATEST_2S.3DS");
        Tempest::Matrix4x4 treeM = Tempest::Matrix4x4::mkIdentity();
        treeM.translate(60.f, 0.f, 0.f);
        treeIt.setObjMatrix(treeM);

        auto renderVsmSun = [&](bool earlyOut) -> Tempest::Pixmap {
          Phase7Opt::setVsmSunEarlyOutOverride(earlyOut);
          services.game.view = &vsmView;
          camera.setPosition({0.f, 240.f, 520.f});
          camera.setAngles({22.f, -90.f});
          renderer.onWorldChanged();
          renderer.resetTemporal();
          for(int i = 0; i < 6; ++i) {
            const auto fId = uint8_t((step++) % Resources::MaxFramesInFlight);
            Resources::resetRecycled(fId);
            Resources::updateTextures(nullptr);
            services.game.ticks = 5000u + uint64_t(i) * 16u;
            Tempest::CommandBuffer cmd;
            {
              auto enc = cmd.startEncoding(device);
              renderer.draw(frame, enc, fId, vsmView, camera);
            }
            device.submit(cmd).wait();
            }
          auto pix = device.readPixels(frame);
          if(pix.format() != Tempest::TextureFormat::RGBA8)
            pix = Tempest::Pixmap(pix, Tempest::TextureFormat::RGBA8);
          device.waitIdle();
          return pix;
          };

        const auto vsmOn  = renderVsmSun(true);
        const auto vsmOff = renderVsmSun(false);
        Phase7Opt::setVsmSunEarlyOutOverride(std::nullopt);
        int maxVsmDiff = 0;
        const double maeVsm = imageMae(vsmOn, vsmOff, 0, 0, 256, 256, maxVsmDiff);
        std::cout << "GPU Stage 7.1c DirectSunLight-VSM early-out parity: mae=" << maeVsm
                  << "/255 (max=" << maxVsmDiff << ")\n";
        require(maeVsm <= 0.15, "Stage 7.1c DirectSunLight-VSM early-out must match full 16-tap VSM within 0.15/255 MAE");
      }

      // Stage 7.1d: MotionBlur-gather adaptive tapPairs parity (still=exact, slow=smooth, fast=exact).
      {
        const auto& shaders71 = Shaders::inst();
        require(!shaders71.motionBlurGather.isEmpty(), "Stage 7.1d motion_blur_gather pipeline must compile");
        constexpr uint32_t MW = 64u, MH = 64u;
        Tempest::Pixmap hdrPm(MW, MH, Tempest::TextureFormat::RGBA16F);
        Tempest::Pixmap velPm(MW, MH, Tempest::TextureFormat::RG16F);
        Tempest::Pixmap tilePm(4u, 4u, Tempest::TextureFormat::RG16F);
        Tempest::Pixmap depthPm(MW, MH, Tempest::TextureFormat::R32F);
        auto f2h = [](float f) -> uint16_t {
          uint32_t x = 0u;
          std::memcpy(&x, &f, 4u);
          const uint32_t s = (x >> 16u) & 0x8000u;
          const int32_t  e = int32_t((x >> 23u) & 0xFFu) - 127 + 15;
          const uint32_t m = x & 0x7FFFFFu;
          if(e <= 0) return uint16_t(s);
          if(e >= 31) return uint16_t(s | 0x7C00u);
          return uint16_t(s | (uint32_t(e) << 10u) | (m >> 13u));
          };
        auto h2f = [](uint16_t h) -> float {
          const uint32_t s = uint32_t(h & 0x8000u) << 16u;
          const uint32_t e = (h >> 10u) & 0x1Fu;
          const uint32_t m = h & 0x3FFu;
          uint32_t x = 0u;
          if(e == 0u) x = s;
          else if(e == 31u) x = s | 0x7F800000u | (m << 13u);
          else x = s | ((e + 112u) << 23u) | (m << 13u);
          float f = 0.f;
          std::memcpy(&f, &x, 4u);
          return f;
          };
        auto* hd = static_cast<uint16_t*>(hdrPm.data());
        auto* vd = static_cast<uint16_t*>(velPm.data());
        auto* td = static_cast<uint16_t*>(tilePm.data());
        auto* zd = static_cast<float*>(depthPm.data());
        for(uint32_t y = 0u; y < MH; ++y) {
          for(uint32_t x = 0u; x < MW; ++x) {
            const size_t i = size_t(y) * MW + x;
            // Smooth horizontal gradient + gentle vertical stripe (low-frequency bandlimited signal)
            const float r = 0.2f + 0.6f * (float(x) / float(MW));
            const float g = 0.3f + 0.4f * (float(y) / float(MH));
            const float b = 0.4f + 0.2f * std::sin(float(x) * 0.25f);
            hd[i * 4u + 0u] = f2h(r); hd[i * 4u + 1u] = f2h(g);
            hd[i * 4u + 2u] = f2h(b); hd[i * 4u + 3u] = f2h(1.f);
            // 3 bands by row: y<16 still (0 px), 16<=y<48 slow pan (2.0 px), y>=48 fast pan (16.0 px)
            const float spd = (y < 16u) ? 0.f : ((y < 48u) ? 2.0f : 16.0f);
            vd[i * 2u + 0u] = f2h(spd); vd[i * 2u + 1u] = f2h(0.f);
            zd[i] = 0.5f;
            }
          }
        for(uint32_t ty = 0u; ty < 4u; ++ty) {
          const float spd = (ty == 0u) ? 0.f : ((ty < 3u) ? 2.0f : 16.0f);
          for(uint32_t tx = 0u; tx < 4u; ++tx) {
            const size_t ti = size_t(ty) * 4u + tx;
            td[ti * 2u + 0u] = f2h(spd); td[ti * 2u + 1u] = f2h(0.f);
            }
          }
        const auto hdrTex   = device.texture(hdrPm, false);
        const auto velTex   = device.texture(velPm, false);
        const auto tileTex  = device.texture(tilePm, false);
        const auto depthTex = device.texture(depthPm, false);
        auto mbOut = device.attachment(Tempest::TextureFormat::RGBA16F, MW, MH);

        SceneGlobals mbScene;
        mbScene.setResolution(MW, MH);
        {
          Tempest::Matrix4x4 sh[2] = {Tempest::Matrix4x4::mkIdentity(), Tempest::Matrix4x4::mkIdentity()};
          mbScene.setViewProject(Tempest::Matrix4x4::mkIdentity(), camera.projective(), 10.f, 10000.f, sh);
        }
        mbScene.commitUbo(0u);
        {
          auto prepCmd = device.commandBuffer();
          {
            auto enc = prepCmd.startEncoding(device);
            mbScene.prepareGlobals(enc, 0u);
          }
          device.submit(prepCmd).wait();
        }

        auto runMbGather = [&](bool adaptive) -> Tempest::Pixmap {
          MotionBlur::GatherPush gp;
          gp.invOutW       = 1.f / float(MW);
          gp.invOutH       = 1.f / float(MH);
          gp.rcasSharpness = 0.f;
          gp.maxRadiusPx   = 20.f;
          gp.tilePx        = 16;
          gp.flags         = adaptive ? 1 : 0;
          auto cmd = device.commandBuffer();
          {
            auto enc = cmd.startEncoding(device);
            enc.setFramebuffer({{mbOut, Tempest::Discard, Tempest::Preserve}});
            enc.setBinding(0, mbScene.uboGlobal[SceneGlobals::V_Main]);
            enc.setBinding(1, hdrTex,   Tempest::Sampler::bilinear(Tempest::ClampMode::ClampToEdge));
            enc.setBinding(2, velTex,   Tempest::Sampler::nearest(Tempest::ClampMode::ClampToEdge));
            enc.setBinding(3, tileTex,  Tempest::Sampler::nearest(Tempest::ClampMode::ClampToEdge));
            enc.setBinding(4, depthTex, Tempest::Sampler::nearest(Tempest::ClampMode::ClampToEdge));
            enc.setPushData(gp);
            enc.setPipeline(shaders71.motionBlurGather);
            enc.draw(nullptr, 0u, 3u);
          }
          device.submit(cmd).wait();
          return device.readPixels(mbOut);
          };

        const auto mbAdp = runMbGather(true);
        const auto mbFix = runMbGather(false);
        const auto* ad   = static_cast<const uint16_t*>(mbAdp.data());
        const auto* fd   = static_cast<const uint16_t*>(mbFix.data());
        double stillMax = 0.0, slowSum = 0.0, fastMax = 0.0;
        size_t slowCnt  = 0u;
        for(uint32_t y = 0u; y < MH; ++y) {
          for(uint32_t x = 0u; x < MW; ++x) {
            const size_t o = (size_t(y) * MW + x) * 4u;
            for(size_t c = 0u; c < 3u; ++c) {
              const float a = h2f(ad[o + c]);
              const float f = h2f(fd[o + c]);
              require(std::isfinite(a) && std::isfinite(f), "Stage 7.1d MotionBlur output must have zero NaN/Inf");
              const double d = std::abs(double(a) - double(f));
              if(y < 12u)
                stillMax = std::max(stillMax, d);
              else if(y >= 20u && y < 44u) {
                slowSum += d;
                ++slowCnt;
                } else if(y >= 52u)
                fastMax = std::max(fastMax, d);
              }
            }
          }
        const double slowMae = (slowCnt > 0u) ? (slowSum / double(slowCnt)) : 0.0;
        std::cout << "GPU Stage 7.1d MotionBlur adaptive parity: stillMax=" << (stillMax * 255.0)
                  << " slowMae=" << (slowMae * 255.0) << "/255 fastMax=" << (fastMax * 255.0) << "\n";
        require(stillMax == 0.0 && fastMax == 0.0 && slowMae <= 0.5 / 255.0,
                "Stage 7.1d MotionBlur adaptive must be exact on still/fast pixels and <= 0.5/255 MAE on slow pans");
      }

      services.game.time  = savedTime65b;
      services.game.ticks = savedTicks65b;
      services.game.view  = &view;
      camera.setAngles({0.f, -90.f});
      renderer.onWorldChanged();
      device.waitIdle();
    }
  }

  // Also verify standalone GLB (no .clod) switches cleanly between 3D and impostor on GPU.
  item = view.addStaticView("OWN_STANDALONE.3DS");
  item.setObjMatrix(Tempest::Matrix4x4::mkIdentity());
  const auto s3d    = drawFrames(VisualObjects::BenchImpostors::Off,   {0.f, 100.f, 400.f});
  const auto sForce = drawFrames(VisualObjects::BenchImpostors::Force, {0.f, 100.f, 400.f});
  const auto sFar   = drawFrames(VisualObjects::BenchImpostors::Auto,  {0.f, 100.f, 1600.f});
  const auto sBack  = drawFrames(VisualObjects::BenchImpostors::Auto,  {0.f, 100.f, 400.f});
  const int sg3d = greenExcess(s3d, 80, 176);
  const int sgForce = greenExcess(sForce, 80, 176);
  const int sgFar = greenExcess(sFar, 112, 144);
  const int sgBack = greenExcess(sBack, 80, 176);
  std::cout << "GPU standalone green-excess: 3d=" << sg3d << " force=" << sgForce
            << " far_auto=" << sgFar << " back=" << sgBack << "\n";
  require(sg3d < 50 && sgForce > 4000, "standalone GLB must draw impostor card when forced");
  require(sgFar > 100 && sgBack < 50, "standalone GLB must switch automatically to impostor far away and back close up");
  VisualObjects::benchImpostors = VisualObjects::BenchImpostors::Auto;
  device.waitIdle();
  }

  // Step 1.4 contract: bit-exact GPU BVH traversal (cluster_bvh_cull.comp) cut parity vs
  // GPU flat page-task traversal (cluster_page_cull.comp) AND CPU oracles
  // (ClusterPages::selectCutBvh & ClusterLod::selectCut) on real GPU hardware.
  {
  // Build a 40x40 displaced grid (3200 triangles) so ClusterPages::build produces multiple
  // 64 KiB pages (Root + Streaming) and a multi-level 4-way BVH.
  std::vector<ClusterLod::Vertex> verts;
  constexpr uint32_t N = 40u;
  verts.reserve((N + 1u) * (N + 1u));
  for(uint32_t y = 0; y <= N; ++y) {
    for(uint32_t x = 0; x <= N; ++x) {
      const float fx = (float(x) / float(N) - 0.5f) * 800.f;
      const float fy = (float(y) / float(N) - 0.5f) * 800.f;
      const float fz = 32.f * std::sin(fx * 0.025f) * std::cos(fy * 0.025f) +
                       10.f * std::sin((fx + fy) * 0.07f);
      ClusterLod::Vertex v {};
      v.position = {fx, fy, fz};
      v.normal   = {0.f, 0.f, 1.f};
      v.uv       = {float(x) / float(N), float(y) / float(N)};
      v.color    = 0xFFFFFFFFu;
      verts.push_back(v);
      }
    }
  std::vector<ClusterLod::Triangle> tris;
  tris.reserve(N * N * 2u);
  for(uint32_t y = 0; y < N; ++y) {
    for(uint32_t x = 0; x < N; ++x) {
      const uint32_t i0 = y * (N + 1u) + x;
      const uint32_t i1 = i0 + 1u;
      const uint32_t i2 = i0 + (N + 1u);
      const uint32_t i3 = i2 + 1u;
      tris.push_back({{i0, i1, i2}, 0u, false});
      tris.push_back({{i1, i3, i2}, 0u, false});
      }
    }
  std::vector<uint8_t> boundary(verts.size(), 0u);
  const auto graph = ClusterLod::build(verts, tris, boundary);
  require(graph.clusters.size() >= 64u, "BVH parity mesh must produce a multi-level cluster graph");

  const auto dummyGlb = fx.root / "bvh_parity.glb";
  const std::string dummyPayload = "bvh-parity-glb-placeholder";
  {
    std::ofstream out(dummyGlb, std::ios::binary);
    out.write(dummyPayload.data(), std::streamsize(dummyPayload.size()));
  }
  const uint32_t dummyCrc = uint32_t(mz_crc32(MZ_CRC32_INIT,
                                              reinterpret_cast<const unsigned char*>(dummyPayload.data()),
                                              dummyPayload.size()));
  MeshClusterLod::write(dummyGlb, dummyPayload.size(), dummyCrc, graph, MeshClusterLod::CurrentVersion);

  auto pagedFile = MeshClusterLod::readPaged(dummyGlb, dummyPayload.size(), dummyCrc);
  auto pagedMeta = MeshClusterLod::readPagedMetadata(dummyGlb, dummyPayload.size(), dummyCrc);
  require(pagedFile.has_value() && pagedMeta.has_value(), "BVH parity .clod v3 must load cleanly");
  const auto& cpuAsset = pagedFile->asset;
  require(cpuAsset.pages.size() >= 2u && cpuAsset.bvhNodes.size() >= 2u,
          "BVH parity asset must have >=2 pages and multi-node 4-way BVH");

  auto& pool = ClusterPagePool::inst();
  auto poolAsset = pool.registerAsset(std::move(*pagedMeta), {uint32_t(graph.clusters.size())});
  require(poolAsset != nullptr, "ClusterPagePool::registerAsset must succeed for BVH parity asset");

  const int parityOwnerTag = 0x50415249;
  const uint32_t pagedInstId = pool.addInstance(&parityOwnerTag, *poolAsset,
                                                ClusterPages::InvalidIndex, 0u, 0u,
                                                ClusterPages::InvalidIndex, false);
  require(pagedInstId != ClusterPagePool::InvalidInstance, "ClusterPagePool::addInstance must succeed");

  struct IndirectCmdCpu {
    uint32_t vertexCount   = 0;
    uint32_t instanceCount = 0;
    uint32_t firstVertex   = 0;
    uint32_t firstInstance = 0;
    uint32_t writeOffset   = 0;
    };
  const uint32_t maxClusters = uint32_t(graph.clusters.size()) + 16u;
  const uint32_t cmdCapVal = maxClusters;
  auto cmdCapsGpu   = device.ssbo(&cmdCapVal, sizeof(cmdCapVal));
  const uint32_t zeroPad[64] = {};
  auto dummyInstGpu = device.ssbo(zeroPad, sizeof(zeroPad));
  auto dummyBktGpu  = device.ssbo(zeroPad, sizeof(zeroPad));
  auto visGpu       = device.ssbo(Tempest::BufferHeap::Device, Tempest::Uninitialized, size_t(maxClusters) * 16u);
  auto visRead      = device.ssbo(Tempest::BufferHeap::Readback, Tempest::Uninitialized, size_t(maxClusters) * 16u);
  auto indGpu       = device.ssbo(Tempest::BufferHeap::Device, Tempest::Uninitialized, sizeof(IndirectCmdCpu));
  auto indRead      = device.ssbo(Tempest::BufferHeap::Readback, Tempest::Uninitialized, sizeof(IndirectCmdCpu));

  SceneGlobals scene;
  constexpr uint32_t W = 1280u, H = 720u;
  constexpr float zNear = 10.f, zFar = 50000.f;
  Camera parityCam;
  parityCam.setViewport(W, H);
  parityCam.setAngles({0.f, 0.f});

  uint32_t pStep = 0;
  auto setupScene = [&](Tempest::Vec3 camPos, float yawDeg) {
    parityCam.setPosition(camPos);
    parityCam.setAngles({0.f, yawDeg});
    const auto viewM = parityCam.view();
    const auto projM = parityCam.projective();
    Tempest::Matrix4x4 sh[2] = {Tempest::Matrix4x4::mkIdentity(), Tempest::Matrix4x4::mkIdentity()};
    scene.setViewProject(viewM, projM, zNear, zFar, sh);
    };

  // Stream all pages of our parity asset into residency (uses real async IO + GPU feedback).
  ::setenv("OPENGOTHIC_CLUSTER_BVH", "1", 1);
  setupScene({0.f, 0.f, -2000.f}, 0.f);
  for(int iter = 0; iter < 40; ++iter) {
    const uint8_t fId = uint8_t((pStep++) % Resources::MaxFramesInFlight);
    Resources::resetRecycled(fId);
    const IndirectCmdCpu clearInd {};
    auto clearSrc = device.ssbo(Tempest::BufferHeap::Upload, &clearInd, sizeof(clearInd));
    scene.commitUbo(fId);
    Tempest::CommandBuffer cmd;
    {
      auto enc = cmd.startEncoding(device);
      pool.prepareFrame(enc, fId);
      enc.setFramebuffer({});
      enc.setBinding(0, indGpu);
      enc.setBinding(1, clearSrc);
      enc.setPipeline(Shaders::inst().copyBuf);
      enc.dispatchThreads(sizeof(IndirectCmdCpu) / 4u);
      pool.cullView(&parityOwnerTag, enc, scene, SceneGlobals::V_Main,
                    visGpu, indGpu, cmdCapsGpu, dummyInstGpu, dummyBktGpu,
                    nullptr, false, true, 0.f, parityCam.projective().at(1, 1), float(H),
                    Tempest::Vec4(0.f, 0.f, -2000.f, 0.f), Tempest::Vec4(0.f, 0.f, 1.f, 0.f),
                    0u, false);
      pool.recordFeedbackReadback(enc, fId);
    }
    device.submit(cmd).wait();
    Resources::recycle(std::move(clearSrc));

    // Check if all pages of poolAsset are resident via pageTableSsbo readback.
    std::vector<uint32_t> pt(poolAsset->pageTableOffset + poolAsset->pageCount, ClusterPages::InvalidIndex);
    device.readBytes(pool.pageTableSsbo(), pt.data(), pt.size() * sizeof(uint32_t));
    bool allRes = true;
    for(uint32_t p = 0; p < poolAsset->pageCount; ++p)
      if(pt[poolAsset->pageTableOffset + p] == ClusterPages::InvalidIndex)
        allRes = false;
    if(allRes)
      break;
    ::usleep(10000);
    }

  std::vector<uint32_t> pageTableSnap(poolAsset->pageTableOffset + poolAsset->pageCount, ClusterPages::InvalidIndex);
  device.readBytes(pool.pageTableSsbo(), pageTableSnap.data(), pageTableSnap.size() * sizeof(uint32_t));
  std::unordered_map<uint32_t, uint32_t> slotToLocalPage;
  for(uint32_t lp = 0; lp < poolAsset->pageCount; ++lp) {
    const uint32_t sl = pageTableSnap[poolAsset->pageTableOffset + lp];
    require(sl != ClusterPages::InvalidIndex, "all parity asset pages must become resident on GPU");
    slotToLocalPage[sl] = lp;
    }

  auto runGpuCut = [&](bool useBvh, bool ordered, Tempest::Vec3 camPos, float yawDeg, float lodPx) -> std::vector<uint32_t> {
    ::setenv("OPENGOTHIC_CLUSTER_BVH", useBvh ? "1" : "0", 1);
    setupScene(camPos, yawDeg);
    const uint8_t fId = uint8_t((pStep++) % Resources::MaxFramesInFlight);
    Resources::resetRecycled(fId);
    const IndirectCmdCpu clearInd {};
    auto clearSrc = device.ssbo(Tempest::BufferHeap::Upload, &clearInd, sizeof(clearInd));
    scene.commitUbo(fId);
    Tempest::CommandBuffer cmd;
    {
      auto enc = cmd.startEncoding(device);
      pool.prepareFrame(enc, fId);
      enc.setFramebuffer({});
      enc.setBinding(0, indGpu);
      enc.setBinding(1, clearSrc);
      enc.setPipeline(Shaders::inst().copyBuf);
      enc.dispatchThreads(sizeof(IndirectCmdCpu) / 4u);
      pool.cullView(&parityOwnerTag, enc, scene, SceneGlobals::V_Main,
                    visGpu, indGpu, cmdCapsGpu, dummyInstGpu, dummyBktGpu,
                    nullptr, false, false, lodPx, parityCam.projective().at(1, 1), float(H),
                    Tempest::Vec4(camPos.x, camPos.y, camPos.z, 0.f), Tempest::Vec4(0.f, 0.f, 1.f, 0.f),
                    0u, ordered);
      enc.setFramebuffer({});
      enc.setBinding(0, indRead);
      enc.setBinding(1, indGpu);
      enc.setPipeline(Shaders::inst().copyBuf);
      enc.dispatchThreads(sizeof(IndirectCmdCpu) / 4u);
      enc.setBinding(0, visRead);
      enc.setBinding(1, visGpu);
      enc.setPipeline(Shaders::inst().copyBuf);
      enc.dispatchThreads(size_t(maxClusters) * 4u);
    }
    device.submit(cmd).wait();
    Resources::recycle(std::move(clearSrc));

    IndirectCmdCpu indOut {};
    device.readBytes(indRead, &indOut, sizeof(indOut));
    require(indOut.instanceCount <= maxClusters, "GPU emitted cluster count must fit capacity");
    std::vector<uint32_t> raw(size_t(indOut.instanceCount) * 4u);
    if(!raw.empty())
      device.readBytes(visRead, raw.data(), raw.size() * sizeof(uint32_t));

    std::vector<uint32_t> globalIds;
    globalIds.reserve(indOut.instanceCount);
    for(uint32_t i = 0; i < indOut.instanceCount; ++i) {
      const uint32_t packed = raw[size_t(i) * 4u + 1u];
      require((packed & 0x80000000u) != 0u, "emitted pagedMeshletId must have paged flag bit set");
      const uint32_t slot     = (packed >> 10u) & 0x1FFFFFu;
      const uint32_t localIdx = packed & 0x3FFu;
      const auto it = slotToLocalPage.find(slot);
      require(it != slotToLocalPage.end(), "emitted poolSlot must map to a parity asset page");
      const auto& ph = cpuAsset.pages[it->second];
      std::span<const uint8_t> pageBytes(cpuAsset.pageBlob.data() + ph.blobOffset, ph.byteSize);
      ClusterPages::InPageHeader hdr {};
      std::memcpy(&hdr, pageBytes.data(), sizeof(hdr));
      require(localIdx < hdr.clusterCount, "emitted localIdx must be in bounds");
      uint32_t gid = 0;
      std::memcpy(&gid, pageBytes.data() + size_t(hdr.clusterIdsWordOffset + localIdx) * 4u, 4u);
      globalIds.push_back(gid);
      }
    std::sort(globalIds.begin(), globalIds.end());
    const auto dupIt = std::adjacent_find(globalIds.begin(), globalIds.end());
    require(dupIt == globalIds.end(), "GPU cut must not emit duplicate clusters");
    return globalIds;
    };

  struct ParityCase {
    Tempest::Vec3 camPos;
    float         yawDeg;
    float         lodPx;
    bool          fullInFrustum;
    };
  const float kInf = std::numeric_limits<float>::infinity();
  const ParityCase cases[] = {
    {{0.f, 0.f, -2000.f},  0.f, 0.0f, true},  // forceL0
    {{0.f, 0.f, -2000.f},  0.f, 0.5f, true},  // fine cut
    {{0.f, 0.f, -2500.f},  0.f, 1.0f, true},  // mid cut
    {{0.f, 0.f, -3500.f},  0.f, 2.0f, true},  // coarse cut
    {{0.f, 0.f, -6000.f},  0.f, 4.0f, true},  // very coarse cut
    {{0.f, 0.f, -2500.f},  0.f, kInf, true},  // forceTop
    {{650.f, 0.f, -900.f}, 0.f, 1.0f, false}, // partial frustum culling
    {{-500.f, 300.f, -1100.f}, 25.f, 1.5f, false}, // angled frustum culling
    };

  for(const auto& tc : cases) {
    const auto gpuBvhPar = runGpuCut(true,  false, tc.camPos, tc.yawDeg, tc.lodPx);
    const auto gpuBvhOrd = runGpuCut(true,  true,  tc.camPos, tc.yawDeg, tc.lodPx);
    const auto gpuFlat   = runGpuCut(false, true,  tc.camPos, tc.yawDeg, tc.lodPx);
    require(gpuBvhPar == gpuBvhOrd, "GPU BVH parallel must match GPU BVH ordered bit-for-bit");
    require(gpuBvhPar == gpuFlat,   "GPU BVH must match GPU flat page-task culler bit-for-bit");
    if(tc.fullInFrustum) {
      ClusterLod::View lv {};
      lv.camera             = {tc.camPos.x, tc.camPos.y, tc.camPos.z};
      lv.verticalProjection = parityCam.projective().at(1, 1);
      lv.viewportHeight     = float(H);
      const auto cpuBvh  = ClusterPages::selectCutBvh(cpuAsset, lv, tc.lodPx);
      const auto cpuFlat = ClusterLod::selectCut(graph, lv, tc.lodPx);
      require(cpuBvh == cpuFlat,   "CPU selectCutBvh must match CPU ClusterLod::selectCut");
      require(gpuBvhPar == cpuBvh, "GPU cluster_bvh_cull.comp must match CPU selectCutBvh oracle bit-for-bit");
      }
    }
  std::cout << "GPU BVH cut parity: OK (8 views, pages=" << cpuAsset.pages.size()
            << ", bvhNodes=" << cpuAsset.bvhNodes.size()
            << ", clusters=" << graph.clusters.size() << ")\n";

  ::setenv("OPENGOTHIC_CLUSTER_BVH", "1", 1);
  pool.removeInstance(pagedInstId);

  // GPU Nanite Phase 3.1 contract:
  //   1. Frustum edge/corner bounds inflation with maxDisplacement = 10 cm (left/right/top/bottom + 4 corners).
  //   2. Hi-Z occlusion bounds inflation with maxDisplacement = 10 cm (occluder between undisplaced & displaced front).
  //   Both verified on GPU BVH (cluster_bvh_traverse + cluster_bvh_eval) and GPU Flat (cluster_page_cull).
  {
    ClusterLod::Graph quadGraph;
    constexpr float HalfQ = 5.f;
    quadGraph.vertices = {
      {{-HalfQ, -HalfQ, 0.f}, {0.f, 0.f, -1.f}, {0.f, 0.f}, 0xffffffffu},
      {{ HalfQ, -HalfQ, 0.f}, {0.f, 0.f, -1.f}, {1.f, 0.f}, 0xffffffffu},
      {{ HalfQ,  HalfQ, 0.f}, {0.f, 0.f, -1.f}, {1.f, 1.f}, 0xffffffffu},
      {{-HalfQ,  HalfQ, 0.f}, {0.f, 0.f, -1.f}, {0.f, 1.f}, 0xffffffffu},
      };
    quadGraph.vertexIndices = {0, 1, 2, 3};
    quadGraph.indices = {0, 1, 2, 0, 2, 3};
    const float quadR = std::sqrt(2.f) * HalfQ; // ~7.071 cm
    quadGraph.groups = {{{{0.f, 0.f, 0.f}, quadR}, kInf}};
    quadGraph.clusters = {{{{0.f, 0.f, 0.f}, quadR}, 0u, 0u, ClusterLod::NoGroup, 0u, 0u, 0u, 4u, 2u}};

    const auto dispGlb = fx.root / "disp_bounds_probe.glb";
    const std::string dispPayload = "disp-bounds-probe";
    textFile(dispGlb, dispPayload);
    const uint32_t dispCrc = uint32_t(mz_crc32(0, reinterpret_cast<const uint8_t*>(dispPayload.data()), dispPayload.size()));
    MeshClusterLod::write(dispGlb, dispPayload.size(), dispCrc, quadGraph, MeshClusterLod::CurrentVersion);
    auto dispMeta = MeshClusterLod::readPagedMetadata(dispGlb, dispPayload.size(), dispCrc);
    require(dispMeta.has_value(), "displacement bounds probe .clod v3 must load");
    const float bakedR = dispMeta->pages[0].bounds.radius;

    auto dispAsset = pool.registerAsset(std::move(*dispMeta), {1u});
    require(dispAsset != nullptr, "ClusterPagePool::registerAsset must succeed for displacement probe");
    const int dispOwnerTag = 0x44495350;
    const uint32_t dispInstId = pool.addInstance(&dispOwnerTag, *dispAsset, 0u, 0u, 0u, 0u, false, false);
    require(dispInstId != ClusterPagePool::InvalidInstance, "addInstance must succeed for displacement probe");

    struct InstanceGpu16 {
      float m[12] = {1,0,0, 0,1,0, 0,0,1, 0,0,0};
      float fatness = 0.f;
      uint32_t animPtr = 0u, deformPtr = 0u, deformCount = 0u;
      };
    static_assert(sizeof(InstanceGpu16) == 64);

    // Build a 16x16 R16 Hi-Z texture filled with a uniform occluder depth at viewZ = 388.0 cm.
    // Identity view (camera at exact origin looking along +Z): cluster at Z=400 cm has undisplaced front
    // at ~392.9 cm (behind 388 cm -> occluded) and +10 cm displaced front at ~382.9 cm (in front -> visible!).
    constexpr float HiZProbeZ = 400.f;
    constexpr float OccluderZ = 388.f;
    const auto viewIdM = Tempest::Matrix4x4::mkIdentity();
    const auto projM   = parityCam.projective();
    {
      Tempest::Matrix4x4 sh[2] = {Tempest::Matrix4x4::mkIdentity(), Tempest::Matrix4x4::mkIdentity()};
      scene.setViewProject(viewIdM, projM, zNear, zFar, sh);
    }
    scene.setResolution(W, H);
    scene.frustrum[SceneGlobals::V_Main].make(scene.viewProject(), int32_t(W), int32_t(H));
    const float occNdcZ = projM.at(3, 2) / OccluderZ + projM.at(2, 2);
    const float occPacked = std::clamp((occNdcZ - 0.95f) * 20.0f, 0.f, 1.f);
    const uint16_t occU16 = uint16_t(std::lround(occPacked * 65535.f));
    Tempest::Pixmap hiZPm(16u, 16u, Tempest::TextureFormat::R16);
    {
      auto* dst = reinterpret_cast<uint16_t*>(hiZPm.data());
      for(size_t i = 0; i < 16u * 16u; ++i)
        dst[i] = occU16;
    }
    auto hiZTex = device.texture(hiZPm, true);
    scene.setHiZ(hiZTex);

    auto probeDispCull = [&](bool useBvh, bool withHiZ, Tempest::Vec3 worldPos, float dispMaxCm) -> uint32_t {
      ::setenv("OPENGOTHIC_CLUSTER_BVH", useBvh ? "1" : "0", 1);
      InstanceGpu16 instCpu {};
      instCpu.m[9]  = worldPos.x;
      instCpu.m[10] = worldPos.y;
      instCpu.m[11] = worldPos.z;
      auto instBuf = device.ssbo(&instCpu, sizeof(instCpu));

      // Mirror DrawBuckets::BucketGpu (176 B) with dispMaxCm at word offset 41 (byte 164).
      uint32_t bktWords[44] = {};
      static_assert(sizeof(bktWords) == 176);
      std::memcpy(&bktWords[41], &dispMaxCm, sizeof(dispMaxCm));
      auto bktBuf = device.ssbo(bktWords, sizeof(bktWords));

      const uint8_t fId = uint8_t((pStep++) % Resources::MaxFramesInFlight);
      Resources::resetRecycled(fId);
      const IndirectCmdCpu clearInd {};
      auto clearSrc = device.ssbo(Tempest::BufferHeap::Upload, &clearInd, sizeof(clearInd));
      scene.commitUbo(fId);
      Tempest::CommandBuffer cmd;
      {
        auto enc = cmd.startEncoding(device);
        scene.prepareGlobals(enc, fId);
        pool.prepareFrame(enc, fId);
        enc.setFramebuffer({});
        enc.setBinding(0, indGpu);
        enc.setBinding(1, clearSrc);
        enc.setPipeline(Shaders::inst().copyBuf);
        enc.dispatchThreads(sizeof(IndirectCmdCpu) / 4u);
        pool.cullView(&dispOwnerTag, enc, scene, SceneGlobals::V_Main,
                      visGpu, indGpu, cmdCapsGpu, instBuf, bktBuf,
                      withHiZ ? &hiZTex : nullptr, withHiZ, false, 0.f,
                      parityCam.projective().at(1, 1), float(H),
                      Tempest::Vec4(0.f, 0.f, 0.f, 0.f), Tempest::Vec4(0.f, 0.f, 1.f, 0.f),
                      0u, false);
        enc.setFramebuffer({});
        enc.setBinding(0, indRead);
        enc.setBinding(1, indGpu);
        enc.setPipeline(Shaders::inst().copyBuf);
        enc.dispatchThreads(sizeof(IndirectCmdCpu) / 4u);
      }
      device.submit(cmd).wait();
      Resources::recycle(std::move(clearSrc));
      Resources::recycle(std::move(instBuf));
      Resources::recycle(std::move(bktBuf));

      IndirectCmdCpu out {};
      device.readBytes(indRead, &out, sizeof(out));
      return out.instanceCount;
      };

    // Derive exact world-space frustum half-extents at Z = 1000 cm from camera's own projection matrix.
    constexpr float EdgeZ = 1000.f;
    const float invP00 = 1.f / std::abs(projM.at(0, 0));
    const float invP11 = 1.f / std::abs(projM.at(1, 1));
    const float halfX  = EdgeZ * invP00;
    const float halfY  = EdgeZ * invP11;
    // Distance outside frustum plane by (bakedR + 4.0 cm) along plane normal -> undisplaced sphere is
    // strictly outside (-4 cm), while +10 cm displacement reaches +6 cm inside the frustum!
    const float outsideGap = bakedR + 4.0f;
    const float dxEdge = outsideGap * std::sqrt(1.f + invP00 * invP00);
    const float dyEdge = outsideGap * std::sqrt(1.f + invP11 * invP11);

    const std::array<Tempest::Vec3, 8> edgeAndCornerProbes = {{
      {-(halfX + dxEdge),  0.f,              EdgeZ}, // left edge
      {  halfX + dxEdge,   0.f,              EdgeZ}, // right edge
      {  0.f,              halfY + dyEdge,   EdgeZ}, // top edge
      {  0.f,            -(halfY + dyEdge),  EdgeZ}, // bottom edge
      {-(halfX + dxEdge),  halfY + dyEdge,   EdgeZ}, // top-left corner
      {  halfX + dxEdge,   halfY + dyEdge,   EdgeZ}, // top-right corner
      {-(halfX + dxEdge),-(halfY + dyEdge),  EdgeZ}, // bottom-left corner
      {  halfX + dxEdge, -(halfY + dyEdge),  EdgeZ}, // bottom-right corner
      }};

    for(bool useBvh : {true, false}) {
      for(const auto& p : edgeAndCornerProbes) {
        const uint32_t c0  = probeDispCull(useBvh, false, p, 0.f);
        const uint32_t c10 = probeDispCull(useBvh, false, p, 10.f);
        require(c0 == 0u,  "undisplaced sphere outside frustum edge/corner must be culled");
        require(c10 == 1u, "maxDisplacement=10 cm must prevent false frustum cull at screen edge/corner");
        }
      const uint32_t hiz0  = probeDispCull(useBvh, true, {0.f, 0.f, HiZProbeZ}, 0.f);
      const uint32_t hiz10 = probeDispCull(useBvh, true, {0.f, 0.f, HiZProbeZ}, 10.f);
      require(hiz0 == 0u,  "undisplaced cluster behind Hi-Z occluder must be culled");
      require(hiz10 == 1u, "maxDisplacement=10 cm protruding in front of Hi-Z occluder must not be culled");
      }
    std::cout << "GPU displacement bounds (maxDisp=10 cm): OK (8 frustum edges/corners + Hi-Z, BVH & flat)\n";

    ::setenv("OPENGOTHIC_CLUSTER_BVH", "1", 1);
    pool.removeInstance(dispInstId);
  }

  device.waitIdle();
  }

  // materials.json "displacement" parsing, strict validation & dedicated height map loading contract.
  {
    const auto dispMatRoot = fx.root / "disp-materials";
    std::filesystem::create_directories(dispMatRoot / "materials");
    writeDxt5Dds(dispMatRoot / "materials/albedo.dds", 16, 16, 1, 128, 128, 128, 255);
    writeDxt5Dds(dispMatRoot / "materials/orm.dds",    16, 16, 1, 255, 180, 0,   200);
    writeDxt5Dds(dispMatRoot / "materials/height.dds", 16, 16, 1, 160, 160, 160, 255);
    writeDxt5Dds(dispMatRoot / "materials/detail.dds", 16, 16, 1, 128, 128, 255, 255);
    textFile(dispMatRoot / "materials/materials.json", R"({
      "DISP_ORM_A.TGA": {
        "albedo": "albedo.dds",
        "orm": "orm.dds",
        "parallax": {"scale": 0.035, "source": "alpha"},
        "displacement": {"scale_cm": 10.0, "center": 0.5, "max_subdiv": 8, "fade_start_cm": 800, "fade_end_cm": 1600}
      },
      "DISP_AO.TGA": {
        "albedo": "albedo.dds",
        "orm": "orm.dds",
        "displacement": {"scale_cm": 6.0, "center": 0.25, "source": "ao", "max_subdiv": 4}
      },
      "DISP_HEIGHT.TGA": {
        "albedo": "albedo.dds",
        "orm": "orm.dds",
        "displacement": {"scale_cm": 8.0, "height": "height.dds"}
      },
      "DISP_SHORT.TGA": {
        "albedo": "albedo.dds",
        "orm": "orm.dds",
        "displacement": 5.0
      },
      "DISP_OFF.TGA": {
        "albedo": "albedo.dds",
        "orm": "orm.dds",
        "displacement": false
      },
      "DISP_BAD_SCALE.TGA":   {"albedo":"albedo.dds","orm":"orm.dds","displacement":{"scale_cm":99.0}},
      "DISP_BAD_CENTER.TGA":  {"albedo":"albedo.dds","orm":"orm.dds","displacement":{"scale_cm":4.0,"center":1.5}},
      "DISP_BAD_SUBDIV.TGA":  {"albedo":"albedo.dds","orm":"orm.dds","displacement":{"scale_cm":4.0,"max_subdiv":16}},
      "DISP_BAD_FADE.TGA":    {"albedo":"albedo.dds","orm":"orm.dds","displacement":{"scale_cm":4.0,"fade_start_cm":1600,"fade_end_cm":800}},
      "DISP_BAD_KEY.TGA":     {"albedo":"albedo.dds","orm":"orm.dds","displacement":{"scale_cm":4.0,"unknown":1}},
      "DISP_BAD_NO_ORM.TGA":  {"albedo":"albedo.dds","displacement":{"scale_cm":4.0}},
      "DISP_BAD_EMIS.TGA":    {"albedo":"albedo.dds","orm":"orm.dds","emissive":0.5,"displacement":{"scale_cm":4.0}},
      "DISP_BAD_SRC.TGA":     {"albedo":"albedo.dds","orm":"orm.dds","displacement":{"scale_cm":4.0,"source":"height"}},
      "DISP_BAD_CONFLICT.TGA":{"albedo":"albedo.dds","orm":"orm.dds","detail_normal":{"texture":"detail.dds"},"displacement":{"scale_cm":4.0,"height":"height.dds"}}
    })");

    ::setenv("OPENGOTHIC_CONTENT", dispMatRoot.c_str(), 1);
    Resources dispRes(device, Resources::Audio::Off);

    const auto mOrm = Resources::loadMaterialMaps("DISP_ORM_A.TGA");
    require(mOrm.present && mOrm.parallax.enabled() && mOrm.displacement.enabled() &&
            mOrm.displacement.params.source == Displacement::Source::OrmAlpha &&
            mOrm.displacement.params.scaleCm == 10.f && mOrm.displacement.maxAbsCm() == 5.f &&
            mOrm.displacement.params.maxSubdiv == 8u,
            "DISP_ORM_A.TGA must load both parallax and orm.a displacement");

    const auto mAo = Resources::loadMaterialMaps("DISP_AO.TGA");
    require(mAo.present && mAo.displacement.enabled() &&
            mAo.displacement.params.source == Displacement::Source::OrmAo &&
            std::abs(mAo.displacement.maxAbsCm() - 4.5f) < 1e-5f &&
            mAo.displacement.params.maxSubdiv == 4u,
            "DISP_AO.TGA must load orm.r AO displacement");

    const auto mHeight = Resources::loadMaterialMaps("DISP_HEIGHT.TGA");
    require(mHeight.present && mHeight.displacement.enabled() &&
            mHeight.displacement.params.source == Displacement::Source::HeightMap &&
            mHeight.displacement.height != nullptr &&
            mHeight.displacement.params.scaleCm == 8.f,
            "DISP_HEIGHT.TGA must load dedicated linear height texture");

    const auto mShort = Resources::loadMaterialMaps("DISP_SHORT.TGA");
    require(mShort.present && mShort.displacement.enabled() && mShort.displacement.params.scaleCm == 5.f,
            "DISP_SHORT.TGA shorthand number must enable displacement");

    const auto mOff = Resources::loadMaterialMaps("DISP_OFF.TGA");
    require(mOff.present && !mOff.displacement.enabled(),
            "DISP_OFF.TGA must cleanly disable displacement");

    for(const char* bad : {"DISP_BAD_SCALE.TGA", "DISP_BAD_CENTER.TGA", "DISP_BAD_SUBDIV.TGA",
                           "DISP_BAD_FADE.TGA", "DISP_BAD_KEY.TGA", "DISP_BAD_NO_ORM.TGA",
                           "DISP_BAD_EMIS.TGA", "DISP_BAD_SRC.TGA", "DISP_BAD_CONFLICT.TGA"}) {
      require(!Resources::loadMaterialMaps(bad).present,
              std::string("invalid displacement entry must be rejected: ") + bad);
      }
    std::cout << "materials.json displacement validation: OK (5 valid + 9 rejected)\n";
    device.waitIdle();
  }
  }

void renderPropPair(const std::filesystem::path& contentDir, const std::string& visual,
                    const std::filesystem::path& outPng, float distMult) {
  Fixture fx;
  ::setenv("OPENGOTHIC_CONTENT", std::filesystem::absolute(contentDir).c_str(), 1);
  platform::Arguments arguments(fx.root / "game");

#if defined(__APPLE__)
  Tempest::MetalApi api;
#else
  Tempest::VulkanApi api;
#endif
  Tempest::Device device(api);
  Resources resources(device, Resources::Audio::Off);
  platform::Services services(fx.root / "game");

  const auto* proto = Resources::loadMesh(visual + ".3DS");
  require(proto!=nullptr && !proto->attach.empty(), "unable to load " + visual);
  const auto& mesh = proto->attach[0];
  require(mesh.impostor.px > 0.f, visual + " must have a loaded impostor");
  const auto center = (mesh.bbox.bbox[0] + mesh.bbox.bbox[1]) * 0.5f;
  const auto radius = std::max(10.f, (mesh.bbox.bbox[1] - mesh.bbox.bbox[0]).length() * 0.5f);
  std::cout << "render-pair " << visual << ": submeshes=" << mesh.sub.size()
            << " clusterLod=" << (!mesh.clusterLevels.empty()) << " impostorPx=" << mesh.impostor.px
            << " radius=" << radius << "\n";

  {
  WorldView view(std::pair{Tempest::Vec3{-5000, -500, -5000}, Tempest::Vec3{5000, 5000, 5000}}, "PROP_PAIR.ZEN");
  auto item = view.addStaticView(visual + ".3DS");
  item.setObjMatrix(Tempest::Matrix4x4::mkIdentity());

  constexpr uint32_t W = 512, H = 512;
  Camera camera;
  camera.setViewport(W, H);
  // 3/4 elevated view looking directly at bbox center.
  const float dist = radius * distMult;
  camera.setPosition(center + Tempest::Vec3{dist * 0.65f, dist * 0.40f, dist * 0.65f});
  camera.setAngles({22.f, -135.f});

  services.game.view = &view;
  services.game.cam  = &camera;

  Renderer renderer;
  renderer.onWorldChanged();
  auto frame = device.attachment(Tempest::TextureFormat::RGBA8, W, H);
  uint32_t step = 0;

  auto capture = [&](VisualObjects::BenchImpostors mode) {
    VisualObjects::benchImpostors = mode;
    renderer.onWorldChanged();
    for(int i=0; i<6; ++i) {
      const auto fId = uint8_t((step++) % Resources::MaxFramesInFlight);
      Resources::resetRecycled(fId);
      Resources::updateTextures(nullptr);
      services.game.ticks += 16;
      Tempest::CommandBuffer cmd;
      {
        auto enc = cmd.startEncoding(device);
        renderer.draw(frame, enc, fId, view, camera);
      }
      device.submit(cmd).wait();
      }
    auto pix = device.readPixels(frame);
    if(pix.format()!=Tempest::TextureFormat::RGBA8)
      pix = Tempest::Pixmap(pix, Tempest::TextureFormat::RGBA8);
    return pix;
    };

  const auto shot3d = capture(VisualObjects::BenchImpostors::Off);
  const auto shotImp = capture(VisualObjects::BenchImpostors::Force);
  VisualObjects::benchImpostors = VisualObjects::BenchImpostors::Auto;

  Tempest::Pixmap pair(W * 2u, H, Tempest::TextureFormat::RGBA8);
  auto* dst = reinterpret_cast<uint8_t*>(pair.data());
  const auto* s0 = reinterpret_cast<const uint8_t*>(shot3d.data());
  const auto* s1 = reinterpret_cast<const uint8_t*>(shotImp.data());
  for(uint32_t y=0; y<H; ++y) {
    std::memcpy(dst + size_t(y) * W * 8u,          s0 + size_t(y) * W * 4u, W * 4u);
    std::memcpy(dst + size_t(y) * W * 8u + W * 4u, s1 + size_t(y) * W * 4u, W * 4u);
    }
  std::filesystem::create_directories(outPng.parent_path());
  pair.save(outPng.string().c_str());
  std::cout << "saved " << outPng.string() << "\n";
  device.waitIdle();
  }
  }

} // namespace

int main(int argc, const char** argv) {
  bool gpu = false;
  std::string switchMode;
  std::filesystem::path renderContent;
  std::string renderVisual;
  std::filesystem::path renderOut;
  float renderDist = 3.0f;
  for(int i=1; i<argc; ++i) {
    if(std::string_view(argv[i]) == "--gpu")
      gpu = true;
    else if(std::string_view(argv[i]) == "--check-switch" && i+1<argc)
      switchMode = argv[++i];
    else if(std::string_view(argv[i]) == "--render-pair" && i+3<argc) {
      renderContent = argv[++i];
      renderVisual  = argv[++i];
      renderOut     = argv[++i];
      if(i+1<argc && argv[i+1][0]!='-')
        renderDist = std::stof(argv[++i]);
      }
    else {
      std::cerr << "usage: " << argv[0]
                << " [--gpu] [--check-switch impostors-off|levels-off] [--render-pair <content> <visual> <out.png> [dist_mult]]\n";
      return 2;
      }
    }
  try {
    if(!renderVisual.empty()) {
      renderPropPair(renderContent, renderVisual, renderOut, renderDist);
      return 0;
      }
    Fixture fx;
    platform::Arguments arguments(fx.root / "game");
    if(!switchMode.empty()) {
      runSwitchCheck(fx, switchMode);
      std::cout << "gothic-mesh-impostor-test (" << switchMode << "): OK (" << assertions << " assertions)\n";
      return 0;
      }
    runCpuTests(fx);
    if(gpu)
      runGpuTest(fx);
    std::cout << "gothic-mesh-impostor-test: OK (" << assertions << " assertions"
              << (gpu ? ", +GPU" : "") << ")\n";
    return 0;
    }
  catch(const std::exception& error) {
    std::cerr << "gothic-mesh-impostor-test: FAILED: " << error.what() << "\n";
    return 1;
    }
  }
