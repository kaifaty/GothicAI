#include "mesh_impostor_test_common.h"

#include "camera.h"
#include "gltfmesh.h"
#include "meshclusterlod.h"
#include "platform_services.h"
#include "resources.h"
#include "graphics/hair/hairformat.h"
#include "graphics/mesh/clusterlod.h"
#include "graphics/mesh/clusterpages.h"
#include "graphics/meshlevels.h"
#include "graphics/renderer.h"
#include "graphics/visualobjects.h"

#include <Tempest/Attachment>
#include <Tempest/CommandBuffer>
#include <Tempest/Device>
#include <Tempest/Fence>
#include <Tempest/Pixmap>
#include <Tempest/Vec>

#include <miniz.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <ios>
#include <stdexcept>
#include <string>
#include <string_view>
#include <system_error>
#include <vector>

#include <unistd.h>

namespace mesh_impostor_test {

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
                  std::string_view alphaMode) {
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

Fixture::Fixture() {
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

Fixture::~Fixture() {
  std::error_code ec;
  std::filesystem::remove_all(root, ec);
  }

void Fixture::setMeshes(std::string_view json) const {
  textFile(content / "meshes/meshes.json", json);
  }

void Fixture::mount() const {
  ::setenv("OPENGOTHIC_CONTENT", content.c_str(), 1);
  }

Tempest::Pixmap drawFrames(GpuTestContext& ctx, VisualObjects::BenchImpostors mode, Tempest::Vec3 camPos) {
  VisualObjects::benchImpostors = mode;
  ctx.camera.setPosition(camPos);
  ctx.renderer.onWorldChanged();
  for(int i=0; i<4; ++i) {
    const auto fId = uint8_t((ctx.step++) % Resources::MaxFramesInFlight);
    Resources::resetRecycled(fId);
    Resources::updateTextures(nullptr);
    ctx.services.game.ticks += 16;
    Tempest::CommandBuffer cmd;
    {
      auto enc = cmd.startEncoding(ctx.device);
      ctx.renderer.draw(ctx.frame, enc, fId, ctx.view, ctx.camera);
    }
    ctx.device.submit(cmd).wait();
    }
  auto pix = ctx.device.readPixels(ctx.frame);
  if(pix.format()!=Tempest::TextureFormat::RGBA8)
    pix = Tempest::Pixmap(pix, Tempest::TextureFormat::RGBA8);
  return pix;
  }

int greenExcess(const Tempest::Pixmap& p, uint32_t lo, uint32_t hi) {
  const auto* d = reinterpret_cast<const uint8_t*>(p.data());
  int count = 0;
  for(uint32_t y=lo; y<hi; ++y)
    for(uint32_t x=lo; x<hi; ++x) {
      const size_t o = (size_t(y) * p.w() + x) * 4u;
      if(int(d[o+1]) - int(d[o+0]) > 25)
        ++count;
      }
  return count;
  }

int woodPixCount(const Tempest::Pixmap& p, uint32_t lo, uint32_t hi) {
  const auto* d = reinterpret_cast<const uint8_t*>(p.data());
  int count = 0;
  for(uint32_t y = lo; y < hi; ++y)
    for(uint32_t x = lo; x < hi; ++x) {
      const size_t o = (size_t(y) * p.w() + x) * 4u;
      if(int(d[o + 0]) > int(d[o + 2]) + 15)
        ++count;
      }
  return count;
  }

std::array<int, 3> centerRgb(const Tempest::Pixmap& p) {
  const auto* d = reinterpret_cast<const uint8_t*>(p.data());
  const size_t o = (size_t(128) * p.w() + 128) * 4u;
  return std::array<int,3>{d[o], d[o+1], d[o+2]};
  }

double imageMae(const Tempest::Pixmap& a, const Tempest::Pixmap& b,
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
  }

uint16_t fp16FromFloat(float v) {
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
  }

float fp16ToFloat(uint16_t h) {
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
  }

bool fp16IsFinite(uint16_t h) {
  return (h & 0x7C00u) != 0x7C00u;
  }

uint32_t encodeOctaNormal(Tempest::Vec3 n) {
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
  }

}
