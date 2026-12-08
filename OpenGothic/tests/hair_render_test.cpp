// Live GPU contract for GRM2 vertex-pulling SSBO hair strands, 2D-LOD, and LOD3 Cap Mesh
// (Phase H0: reports/render-features/2026-12-01-hair-next-gen/README.md).
// Runs through the real WorldView + Renderer (Metal on macOS, Vulkan on Linux) with zero Gothic files:
//   - 0.4 m: dense GRM2 strands render into G-buffer with Marschner lighting and color ramp; Cap hidden;
//   - 2.0 m: Stubble culled early, triangle count drops sharply via 2D-LOD;
//   - 5.0 m: Beard culled early, HairCrown switches to coarser segment stride;
//   - 12.0 m: 0 strand triangles drawn, Cap Mesh automatically enabled;
//   - Item::reset() cleanly releases slot and leaves HairRenderer empty.
//
//   gothic-hair-render-test [--out <dir>]   # optional: saves 4-distance strip PNG

#include "platform_services.h"

#include "camera.h"
#include "graphics/hair/hairasset.h"
#include "graphics/hair/hairformat.h"
#include "graphics/hair/hairrenderer.h"
#include "graphics/hair/hairskin.h"
#include "graphics/renderer.h"
#include "graphics/worldview.h"
#include "resources.h"

#include <Tempest/CommandBuffer>
#include <Tempest/Device>
#include <Tempest/Fence>
#include <Tempest/Pixmap>
#if defined(__APPLE__)
#include <Tempest/MetalApi>
#else
#include <Tempest/VulkanApi>
#endif

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <unistd.h>
#include <vector>

namespace {
size_t assertions = 0;

void require(bool condition, const std::string& message) {
  ++assertions;
  if(!condition)
    throw std::runtime_error(message);
  }

void textFile(const std::filesystem::path& path, std::string_view text) {
  std::ofstream out(path, std::ios::binary);
  out.write(text.data(), std::streamsize(text.size()));
  require(bool(out), "unable to write " + path.string());
  }

void word(std::vector<uint8_t>& out, uint32_t value) {
  for(int i = 0; i < 4; ++i)
    out.push_back(uint8_t(value >> (8 * i)));
  }

void real(std::vector<uint8_t>& out, float value) {
  uint32_t bits = 0;
  std::memcpy(&bits, &value, sizeof(bits));
  word(out, bits);
  }

std::array<uint8_t, 16> dxt5SolidBlock(uint8_t r, uint8_t g, uint8_t b, uint8_t a) {
  std::array<uint8_t, 16> blk{};
  blk[0] = a;
  blk[1] = a;
  const uint16_t c = uint16_t(((r >> 3) << 11) | ((g >> 2) << 5) | (b >> 3));
  blk[8]  = uint8_t(c & 0xFFu);
  blk[9]  = uint8_t(c >> 8u);
  blk[10] = blk[8];
  blk[11] = blk[9];
  return blk;
  }

template<class Fn>
void writeDxt5Dds(const std::filesystem::path& path, uint32_t width, uint32_t height, Fn&& blockFn) {
  const uint32_t bw = (width + 3u) / 4u;
  const uint32_t bh = (height + 3u) / 4u;
  std::vector<uint8_t> bytes(128 + size_t(bw) * bh * 16u, 0);
  auto putWord = [&](size_t at, uint32_t v) {
    for(size_t i = 0; i < 4; ++i)
      bytes[at * 4 + i] = uint8_t(v >> (i * 8));
    };
  putWord(0, 0x20534444u);
  putWord(1, 124u);
  putWord(2, 0x81007u);
  putWord(3, height);
  putWord(4, width);
  putWord(5, bw * bh * 16u);
  putWord(7, 1u);
  putWord(19, 32u);
  putWord(20, 4u);
  putWord(21, 0x35545844u);
  putWord(27, 0x1000u);
  size_t off = 128;
  for(uint32_t by = 0; by < bh; ++by)
    for(uint32_t bx = 0; bx < bw; ++bx) {
      const auto blk = blockFn(bx, by);
      std::memcpy(bytes.data() + off, blk.data(), 16);
      off += 16;
      }
  std::ofstream out(path, std::ios::binary);
  out.write(reinterpret_cast<const char*>(bytes.data()), std::streamsize(bytes.size()));
  require(bool(out), "unable to write DDS " + path.string());
  }

// Writes a small opaque cap quad GLB (0.32 m x 0.32 m in YZ plane facing -X) used as LOD3 Cap Mesh.
void writeCapGlb(const std::filesystem::path& path, std::string_view matName) {
  constexpr float H = 0.16f;
  std::vector<uint8_t> bin;
  const float pos[4][3] = {
    {0.f, -H, -H}, {0.f, -H,  H}, {0.f,  H,  H}, {0.f,  H, -H},
    };
  const float uv[4][2]  = {{0.f, 0.f}, {1.f, 0.f}, {1.f, 1.f}, {0.f, 1.f}};
  const uint16_t idx[6] = {0, 1, 2, 0, 2, 3};
  for(auto& p : pos) for(float v : p) real(bin, v);
  for(size_t i = 0; i < 4; ++i) { real(bin, 1.f); real(bin, 0.f); real(bin, 0.f); } // mirrored X -> -X in engine
  for(auto& t : uv)  for(float v : t) real(bin, v);
  for(uint16_t i : idx) { bin.push_back(uint8_t(i)); bin.push_back(uint8_t(i >> 8)); }

  std::string json =
    "{\"asset\":{\"version\":\"2.0\"},\"scene\":0,\"scenes\":[{\"nodes\":[0]}],\"nodes\":[{\"mesh\":0}],"
    "\"buffers\":[{\"byteLength\":" + std::to_string(bin.size()) + "}],"
    "\"bufferViews\":["
      "{\"buffer\":0,\"byteOffset\":0,\"byteLength\":48},"
      "{\"buffer\":0,\"byteOffset\":48,\"byteLength\":48},"
      "{\"buffer\":0,\"byteOffset\":96,\"byteLength\":32},"
      "{\"buffer\":0,\"byteOffset\":128,\"byteLength\":12}"
    "],"
    "\"accessors\":["
      "{\"bufferView\":0,\"componentType\":5126,\"count\":4,\"type\":\"VEC3\","
       "\"min\":[0,-0.16,-0.16],\"max\":[0,0.16,0.16]},"
      "{\"bufferView\":1,\"componentType\":5126,\"count\":4,\"type\":\"VEC3\"},"
      "{\"bufferView\":2,\"componentType\":5126,\"count\":4,\"type\":\"VEC2\"},"
      "{\"bufferView\":3,\"componentType\":5123,\"count\":6,\"type\":\"SCALAR\"}"
    "],"
    "\"materials\":[{\"name\":\"" + std::string(matName) + "\",\"alphaMode\":\"OPAQUE\"}],"
    "\"meshes\":[{\"primitives\":[{\"attributes\":{\"POSITION\":0,\"NORMAL\":1,\"TEXCOORD_0\":2},"
      "\"indices\":3,\"material\":0,\"mode\":4}]}]}";
  while(json.size() % 4 != 0) json += ' ';
  while(bin.size()  % 4 != 0) bin.push_back(0);

  std::vector<uint8_t> out;
  word(out, 0x46546c67u); word(out, 2u); word(out, uint32_t(12 + 8 + json.size() + 8 + bin.size()));
  word(out, uint32_t(json.size())); word(out, 0x4e4f534au);
  out.insert(out.end(), json.begin(), json.end());
  word(out, uint32_t(bin.size())); word(out, 0x004e4942u);
  out.insert(out.end(), bin.begin(), bin.end());
  std::ofstream file(path, std::ios::binary);
  file.write(reinterpret_cast<const char*>(out.data()), std::streamsize(out.size()));
  require(bool(file), "unable to write cap GLB " + path.string());
  }

// Builds a dense curtain of strands (HairCrown + Beard + Stubble) in a 30x30 cm YZ patch at x=0 facing -X.
HairAssetCpu buildTestGroom() {
  HairAssetCpu a;
  a.sourceVersion  = HairAssetCpu::Version2;
  a.materialName   = "HAIR_TEST_RAMP.TGA";
  a.capMeshRelPath = "hair_cap.glb";
  a.bboxMin        = {-4.f, -18.f, -18.f};
  a.bboxMax        = { 4.f,  18.f,  18.f};
  a.bboxCenter     = { 0.f,   0.f,   0.f};
  a.bboxRadius     = 26.f;

  auto addCurtain = [&](HairGroupKind kind, uint32_t k, uint32_t count, float halfWidthCm, float lenCm, float xOff) {
    HairGroupDesc g;
    g.kind            = kind;
    g.attach          = HairAttachMode::Rigid;
    g.firstStrand     = uint32_t(a.strands.size());
    g.strandCount     = count;
    g.firstPoint      = uint32_t(a.points.size());
    g.pointsPerStrand = k;
    g.meanWidthCm     = halfWidthCm * 2.f;
    g.meanLengthCm    = lenCm;
    HairAssetCpu::defaultFadeRange(kind, g.lodFadeStartM, g.lodFadeEndM);
    a.groups.push_back(g);

    for(uint32_t s = 0; s < count; ++s) {
      // Shuffled Halton-like z distribution so any prefix covers the full width evenly.
      const float u = std::fmod(float(s) * 0.61803399f, 1.0f);
      const float z = (u - 0.5f) * 28.f;
      HairStrandMetaGpu m;
      m.randId = uint8_t((s * 73u + uint32_t(kind) * 41u) & 0xFFu);
      a.strands.push_back(m);

      for(uint32_t j = 0; j < k; ++j) {
        const float t = float(j) / float(k - 1u);
        const float y = (0.5f - t) * lenCm;
        HairPointGpu pt;
        pt.posXY   = HairAssetCpu::packHalf2x16(xOff, y);
        pt.posZW   = HairAssetCpu::packHalf2x16(z, halfWidthCm);
        pt.tanVis  = uint32_t(HairAssetCpu::packOct16({0.f, -1.f, 0.f})) | (230u << 16u) | (uint32_t(t * 255.f) << 24u);
        pt.nrmTint = uint32_t(HairAssetCpu::packOct16({-0.85f, 0.526f, 0.f})) | (200u << 16u) | (uint32_t(kind) << 24u);
        a.points.push_back(pt);
        }
      }
    };

  addCurtain(HairGroupKind::HairCrown, 16, 1600, 0.045f, 24.f,  0.0f);
  addCurtain(HairGroupKind::Beard,      8,  400, 0.025f,  8.f, -0.2f);
  addCurtain(HairGroupKind::Stubble,    3,  200, 0.015f,  1.f, -0.3f);
  return a;
  }

struct Fixture {
  std::filesystem::path root;
  std::filesystem::path groomFile;

  Fixture() {
    std::string pat = (std::filesystem::temp_directory_path() / "gothic-hair-render-XXXXXX").string();
    if(mkdtemp(pat.data()) == nullptr)
      throw std::runtime_error("mkdtemp failed");
    root = pat;
    for(const auto* dir : {"game", "base", "base-cache", "base-store",
                           "content/materials/hair", "content/hair", "textures"})
      std::filesystem::create_directories(root / dir);

    unsetenv("GOTHIC_DIR");
    unsetenv("OPENGOTHIC_BASE_FINGERPRINT");
    unsetenv("OPENGOTHIC_VIDEOS_FINGERPRINT");
    unsetenv("OPENGOTHIC_CENSUS");
    unsetenv("OPENGOTHIC_HAIR_V2");
    setenv("OPENGOTHIC_GROOM_LOD",  "0.5",                     1);
    setenv("OPENGOTHIC_BASE",       (root / "base").c_str(),       1);
    setenv("OPENGOTHIC_BASE_CACHE", (root / "base-cache").c_str(), 1);
    setenv("OPENGOTHIC_BASE_STORE", (root / "base-store").c_str(), 1);
    setenv("OPENGOTHIC_CONTENT",           (root / "content").c_str(),    1);
    setenv("OPENGOTHIC_TEXTURES",          (root / "textures").c_str(),   1);
    setenv("OPENGOTHIC_VOLUMETRIC_CLOUDS", "0",                           1);

    // Warm golden-brown hair ramp (distinct against blue sky / dark backdrop).
    writeDxt5Dds(root / "content/materials/hair/ramp.dds", 256, 8, [](uint32_t bx, uint32_t) {
      const float t = float(bx) / 63.f;
      const uint8_t r = uint8_t(60.f  + t * 165.f);
      const uint8_t g = uint8_t(42.f  + t * 115.f);
      const uint8_t b = uint8_t(24.f  + t * 55.f);
      return dxt5SolidBlock(r, g, b, 255);
      });
    textFile(root / "content/materials/materials.json", R"({
      "HAIR_TEST_RAMP.TGA": {
        "albedo": "hair/ramp.dds",
        "hair": true,
        "strand": true
      },
      "HAIR_CAP_MAT.TGA": {
        "albedo": "hair/ramp.dds"
      }
    })");

    writeCapGlb(root / "content/hair/hair_cap.glb", "HAIR_CAP_MAT");
    groomFile = root / "content/hair/test.groom";
    HairAssetCpu::saveGrm2(groomFile, buildTestGroom());
    }

  ~Fixture() {
    std::error_code ec;
    std::filesystem::remove_all(root, ec);
    }
  };

constexpr uint32_t FrameW = 320, FrameH = 240;

Tempest::Pixmap renderShot(Tempest::Device& device, Renderer& renderer, WorldView& view, Camera& camera,
                           platform::Services& services, Tempest::Attachment& frame, uint32_t& step) {
  renderer.onWorldChanged();
  for(uint32_t i = 0; i < 6; ++i) {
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
  auto pixels = device.readPixels(frame);
  if(pixels.format() != Tempest::TextureFormat::RGBA8)
    pixels = Tempest::Pixmap(pixels, Tempest::TextureFormat::RGBA8);
  return pixels;
  }

float centerDiff(const Tempest::Pixmap& a, const Tempest::Pixmap& b) {
  const auto* pa = reinterpret_cast<const uint8_t*>(a.data());
  const auto* pb = reinterpret_cast<const uint8_t*>(b.data());
  double sum = 0.0;
  size_t cnt = 0;
  for(uint32_t y = FrameH / 4; y < (FrameH * 3) / 4; ++y)
    for(uint32_t x = FrameW / 4; x < (FrameW * 3) / 4; ++x) {
      const size_t off = (size_t(y) * a.w() + x) * 4u;
      sum += std::abs(double(pa[off + 0]) - double(pb[off + 0])) +
             std::abs(double(pa[off + 1]) - double(pb[off + 1])) +
             std::abs(double(pa[off + 2]) - double(pb[off + 2]));
      ++cnt;
      }
  return cnt > 0 ? float(sum / double(cnt * 3u)) : 0.f;
  }

// Mean RGB difference across the center region (insensitive to 6-frame TAA hashed-alpha phase jitter,
// while directly measuring real shading/darkening shifts).
float centerMeanDiff(const Tempest::Pixmap& a, const Tempest::Pixmap& b) {
  const auto* pa = reinterpret_cast<const uint8_t*>(a.data());
  const auto* pb = reinterpret_cast<const uint8_t*>(b.data());
  double dr = 0.0, dg = 0.0, db = 0.0;
  size_t cnt = 0;
  for(uint32_t y = FrameH / 4; y < (FrameH * 3) / 4; ++y)
    for(uint32_t x = FrameW / 4; x < (FrameW * 3) / 4; ++x) {
      const size_t off = (size_t(y) * a.w() + x) * 4u;
      dr += double(pa[off + 0]) - double(pb[off + 0]);
      dg += double(pa[off + 1]) - double(pb[off + 1]);
      db += double(pa[off + 2]) - double(pb[off + 2]);
      ++cnt;
      }
  if(cnt == 0)
    return 0.f;
  return float((std::abs(dr) + std::abs(dg) + std::abs(db)) / double(cnt * 3u));
  }

// Computes the average screen row (0 = top, FrameH-1 = bottom) of pixels differing significantly from background.
float foregroundRowCentroid(const Tempest::Pixmap& bg, const Tempest::Pixmap& shot, size_t& outPixelCount) {
  const auto* pb = reinterpret_cast<const uint8_t*>(bg.data());
  const auto* ps = reinterpret_cast<const uint8_t*>(shot.data());
  double rowSum = 0.0;
  size_t count  = 0;
  for(uint32_t y = 8; y < FrameH - 8; ++y) {
    for(uint32_t x = 16; x < FrameW - 16; ++x) {
      const size_t off = (size_t(y) * bg.w() + x) * 4u;
      const int    d   = std::abs(int(ps[off + 0]) - int(pb[off + 0])) +
                         std::abs(int(ps[off + 1]) - int(pb[off + 1])) +
                         std::abs(int(ps[off + 2]) - int(pb[off + 2]));
      if(d > 36) {
        rowSum += double(y);
        ++count;
        }
      }
    }
  outPixelCount = count;
  return count > 0 ? float(rowSum / double(count)) : -1.f;
  }

GltfHeadMesh buildChinHeadMesh() {
  GltfHeadMesh head;
  // Chin quad on x = 0, y in [-6, +6], z in [-8, +8] (cm).
  head.mesh.positions = {
    {0.f, -6.f, -8.f}, {0.f, 6.f, -8.f}, {0.f, 6.f, 8.f}, {0.f, -6.f, 8.f},
    };
  head.parts = {{"face", 0, 4}};
  asset::SubMesh sub;
  for(uint16_t i = 0; i < 4; ++i)
    sub.wedges.push_back({{-1.f, 0.f, 0.f}, {0.f, 0.f}, i});
  sub.triangles = {{{0, 1, 2}}, {{0, 2, 3}}};
  head.mesh.sub_meshes.push_back(std::move(sub));
  return head;
  }

HairAssetCpu buildSkinBeardGroom(const GltfHeadMesh& chinHead) {
  HairAssetCpu cpu;
  cpu.sourceVersion = HairAssetCpu::Version2;
  cpu.materialName  = "HAIR_TEST_RAMP.TGA";
  cpu.bboxMin       = Tempest::Vec3(-6.f, -14.f, -10.f);
  cpu.bboxMax       = Tempest::Vec3( 6.f,  10.f,  10.f);
  cpu.bboxCenter    = (cpu.bboxMin + cpu.bboxMax) * 0.5f;

  constexpr uint32_t Strands = 240;
  constexpr uint32_t K       = 6;
  HairGroupDesc g;
  g.kind            = HairGroupKind::Beard;
  g.attach          = HairAttachMode::Rigid; // auto-upgraded to SkinAttached by bindToHeadMesh
  g.firstStrand     = 0;
  g.strandCount     = Strands;
  g.firstPoint      = 0;
  g.pointsPerStrand = K;
  g.meanWidthCm     = 0.16f;
  g.meanLengthCm    = 6.f;
  HairAssetCpu::defaultFadeRange(g.kind, g.lodFadeStartM, g.lodFadeEndM);
  cpu.groups.push_back(g);

  const uint16_t tanOct = HairAssetCpu::packOct16(Tempest::Vec3(-0.25f, -0.968f, 0.f));
  const uint16_t nrmOct = HairAssetCpu::packOct16(Tempest::Vec3(-1.f, 0.f, 0.f));
  for(uint32_t s = 0; s < Strands; ++s) {
    const float u  = float(s % 24u) / 23.f;
    const float v  = float(s / 24u) / 9.f;
    const float ry = 0.5f + v * 5.0f;         // upper chin band y in [+0.5, +5.5]
    const float rz = -7.0f + u * 14.0f;       // z in [-7, +7]
    for(uint32_t j = 0; j < K; ++j) {
      const float         t  = float(j) / float(K - 1u);
      const Tempest::Vec3 wp(-0.05f - 1.0f * t, ry - 4.0f * t, rz);
      const Tempest::Vec3 lp = wp - cpu.bboxCenter;
      HairPointGpu        pt;
      pt.posXY   = HairAssetCpu::packHalf2x16(lp.x, lp.y);
      pt.posZW   = HairAssetCpu::packHalf2x16(lp.z, 0.08f);
      pt.tanVis  = uint32_t(tanOct) | (230u << 16u) | (uint32_t(t * 255.f) << 24u);
      pt.nrmTint = uint32_t(nrmOct) | (uint32_t(110u + (s % 100u)) << 16u) | ((uint32_t(g.kind) & 0x0Fu) << 24u);
      cpu.points.push_back(pt);
      }
    HairStrandMetaGpu m;
    m.randId = uint8_t((s * 53u) & 0xFFu);
    cpu.strands.push_back(m);
    }

  const uint32_t bound = HairSkin::bindToHeadMesh(cpu, chinHead, 1.5f);
  require(bound == Strands, "all synthetic beard strands must bind to chin mesh");
  return cpu;
  }

void saveStrip(const std::filesystem::path& file, const std::vector<Tempest::Pixmap>& shots) {
  Tempest::Pixmap strip(FrameW * uint32_t(shots.size()), FrameH, Tempest::TextureFormat::RGBA8);
  auto* dst = reinterpret_cast<uint8_t*>(strip.data());
  for(size_t s = 0; s < shots.size(); ++s) {
    const auto* src = reinterpret_cast<const uint8_t*>(shots[s].data());
    for(uint32_t y = 0; y < FrameH; ++y)
      std::memcpy(dst + (size_t(y) * strip.w() + s * FrameW) * 4u, src + size_t(y) * FrameW * 4u, FrameW * 4u);
    }
  strip.save(file.string().c_str());
  }

void runTest(Tempest::Device& device, const Fixture& fixture, const std::filesystem::path& outDir) {
  Resources resources(device, Resources::Audio::Off);
  platform::Services services(fixture.root / "game");
  require(Resources::selectedBaseFingerprint().empty(), "no Gothic base must be selected");

  const HairAsset* asset = Resources::loadHairAsset(fixture.groomFile);
  require(asset != nullptr, "GRM2 HairAsset must load");
  require(asset->sourceVersion() == 2, "asset version must be 2");
  require(asset->capMesh() != nullptr, "Cap Mesh GLB must load alongside GRM2");
  require(Resources::loadHairAsset(fixture.groomFile) == asset, "HairAsset must be cached/shared by path");

  {
    WorldView view(std::pair{Tempest::Vec3{-2000, -500, -2000}, Tempest::Vec3{2000, 500, 2000}}, "HAIR.ZEN");
    Camera camera;
    camera.setViewport(FrameW, FrameH);
    camera.setAngles({0.f, 0.f});
    services.game.view = &view;
    services.game.cam  = &camera;

    Renderer renderer;
    renderer.onWorldChanged();
    auto frame = device.attachment(Tempest::TextureFormat::RGBA8, FrameW, FrameH);
    uint32_t step = 0;

    // 1. Background baseline at 0.55 m along -X looking toward +X (Camera::mkRotation X-forward).
    camera.setPosition({-55.f, 0.f, 0.f});
    {
      Tempest::Vec3 originProj{0.f, 0.f, 0.f};
      camera.viewProj().project(originProj);
      require(std::abs(originProj.x) < 0.05f && std::abs(originProj.y) < 0.05f &&
              originProj.z > 0.f && originProj.z < 1.f,
              "camera must look directly at hair origin");
    }
    const auto bg = renderShot(device, renderer, view, camera, services, frame, step);

    // 2. Add GRM2 hair instance at origin.
    auto item = view.addHair(asset);
    require(!item.isEmpty(), "HairRenderer::Item must be valid");
    item.setObjMatrix(Tempest::Matrix4x4::mkIdentity());

    const auto shotClose = renderShot(device, renderer, view, camera, services, frame, step);
    const auto stClose   = view.hairRenderer()->stats();
    const float diffClose = centerDiff(bg, shotClose);
    std::cout << "close(0.55m): groups=" << stClose.drawnGroups
              << " strands=" << stClose.drawnStrands
              << " tris=" << stClose.drawnTriangles
              << " cap=" << stClose.capActiveCount
              << " diff=" << diffClose << '\n';
    require(stClose.drawnGroups == 3, "all 3 groups (hair+beard+stubble) must draw at 0.55 m");
    require(stClose.capActiveCount == 0, "cap must be hidden at 0.55 m");
    require(diffClose >= 10.f, "rendered GRM2 hair strands must be clearly visible against background");

    // 3. 2.0 m: Stubble culled early, triangle count drops via 2D-LOD.
    camera.setPosition({-200.f, 0.f, 0.f});
    const auto shotMid = renderShot(device, renderer, view, camera, services, frame, step);
    const auto stMid   = view.hairRenderer()->stats();
    std::cout << "mid(2.0m): groups=" << stMid.drawnGroups
              << " strands=" << stMid.drawnStrands
              << " tris=" << stMid.drawnTriangles
              << " cap=" << stMid.capActiveCount << '\n';
    require(stMid.drawnGroups == 2, "stubble must be culled at 2.0 m");
    require(stMid.drawnTriangles < stClose.drawnTriangles, "2D-LOD must reduce triangle count at 2.0 m");

    // 4. 5.0 m: Beard culled early, only HairCrown remains with coarse segment stride.
    camera.setPosition({-500.f, 0.f, 0.f});
    const auto shotFar = renderShot(device, renderer, view, camera, services, frame, step);
    const auto stFar   = view.hairRenderer()->stats();
    std::cout << "far(5.0m): groups=" << stFar.drawnGroups
              << " strands=" << stFar.drawnStrands
              << " tris=" << stFar.drawnTriangles
              << " cap=" << stFar.capActiveCount << '\n';
    require(stFar.drawnGroups == 1, "only HairCrown should remain at 5.0 m");
    require(stFar.drawnTriangles < stMid.drawnTriangles, "2D-LOD must further reduce triangles at 5.0 m");

    // 5. 12.0 m: 0 strand triangles, Cap Mesh active.
    camera.setPosition({-1200.f, 0.f, 0.f});
    const auto shotCap = renderShot(device, renderer, view, camera, services, frame, step);
    const auto stCap   = view.hairRenderer()->stats();
    std::cout << "cap(12.0m): groups=" << stCap.drawnGroups
              << " strands=" << stCap.drawnStrands
              << " tris=" << stCap.drawnTriangles
              << " cap=" << stCap.capActiveCount << '\n';
    require(stCap.drawnStrands == 0 && stCap.drawnTriangles == 0, "0 strand triangles past 11 m");
    require(stCap.capActiveCount == 1 && item.capVisible(), "Cap Mesh must activate at 12.0 m");

    // 6. Phase H3 Wetness + Roof Shelter + Water Immersion live GPU contract at 0.55 m.
    camera.setPosition({-55.f, 0.f, 0.f});
    // 6a. Dry weather: zero shelter queries, zero wetness.
    Renderer::benchRain    = -1.f;
    Renderer::benchWetness = -1.f;
    item.clearWetnessOverride();
    item.setWaterImmersion(0.f);
    const auto shotDryAuto = renderShot(device, renderer, view, camera, services, frame, step);
    const auto stDryAuto   = view.hairRenderer()->stats();
    require(stDryAuto.shelterQueries == 0 && stDryAuto.wetInstances == 0,
            "dry weather performs 0 shelter queries and 0 wet hair updates");
    require(item.effectiveWetness() == 0.f, "dry weather keeps hair wetness at 0");

    // 6b. Heavy downpour under open sky (exposure = 1.0): hair saturates & visibly darkens/glistens.
    float shelterExp = 1.f;
    view.hairRenderer()->setShelter([&](const Tempest::Vec3&) { return shelterExp; });
    Renderer::benchRain = 1.f;
    const auto  shotRainOpen = renderShot(device, renderer, view, camera, services, frame, step);
    const auto  stRainOpen   = view.hairRenderer()->stats();
    const float diffRainOpen = centerDiff(shotDryAuto, shotRainOpen);
    std::cout << "wet_rain_open(0.55m): w=" << item.effectiveWetness()
              << " shelterQ=" << stRainOpen.shelterQueries
              << " diff_vs_dry=" << diffRainOpen << '\n';
    require(stRainOpen.shelterQueries > 0 && stRainOpen.wetInstances == 1,
            "open-sky rain queries shelter and marks hair wet");
    require(item.effectiveWetness() > 0.95f, "open-sky rain saturates hair wetness");
    require(diffRainOpen >= 3.f, "open-sky rain visibly darkens and adds wet sheen");

    // 6c. Heavy downpour under roof (exposure = 0.0): hair stays completely dry and matches explicit dry hair
    // under the exact same storm sky (mean RGB shift isolates real shading from 6-frame TAA hashed-alpha phase).
    shelterExp = 0.f;
    const uint64_t roofTick       = services.game.ticks;
    const auto     shotRainRoof   = renderShot(device, renderer, view, camera, services, frame, step);
    const float    diffOpenVsRoof = centerMeanDiff(shotRainOpen, shotRainRoof);
    services.game.ticks = roofTick;
    item.setWetness(0.f);
    const auto     shotRainForcedDry = renderShot(device, renderer, view, camera, services, frame, step);
    const float    diffRoofVsDry     = centerMeanDiff(shotRainForcedDry, shotRainRoof);
    item.clearWetnessOverride();
    std::cout << "wet_rain_roof(0.55m): w=" << item.effectiveWetness()
              << " meanDiff_vs_open=" << diffOpenVsRoof
              << " meanDiff_vs_forced_dry=" << diffRoofVsDry << '\n';
    require(item.effectiveWetness() == 0.f, "roof shelter keeps hair dry during heavy rain");
    require(diffOpenVsRoof >= 3.f, "sheltered hair under roof visibly differs from rain-soaked hair");
    require(diffRoofVsDry < 2.0f, "sheltered hair under roof matches dry hair under the same storm sky");

    // 6d. Diving under dry roof: water immersion soaks hair to 1.0, then exiting water starts drying.
    Renderer::benchRain    = -1.f;
    Renderer::benchWetness = -1.f;
    item.setWaterImmersion(1.f);
    Tempest::Pixmap shotWater;
    for(int f = 0; f < 4; ++f) {
      services.game.ticks += 200;
      shotWater = renderShot(device, renderer, view, camera, services, frame, step);
      }
    const float wSubmerged = item.effectiveWetness();
    const float diffWater  = centerDiff(shotDryAuto, shotWater);
    item.setWaterImmersion(0.f);
    services.game.ticks += 4000;
    renderShot(device, renderer, view, camera, services, frame, step);
    const float wAfterExit = item.effectiveWetness();
    std::cout << "wet_water(0.55m): submerged=" << wSubmerged
              << " afterExit=" << wAfterExit << " diff_vs_dry=" << diffWater << '\n';
    require(wSubmerged >= 0.99f, "water immersion saturates hair even under roof in dry weather");
    require(diffWater >= 3.f, "water-soaked hair visibly alters render");
    require(wAfterExit < wSubmerged - 0.02f, "exiting water begins drying hair monotonically");

    // 6e. 3.0 m TAA anti-braid temporal stability check (consecutive frames without TAA reset).
    item.setWetness(0.f);
    camera.setPosition({-300.f, 0.f, 0.f});
    const auto shot3mA = renderShot(device, renderer, view, camera, services, frame, step);
    {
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
    auto shot3mB = device.readPixels(frame);
    if(shot3mB.format() != Tempest::TextureFormat::RGBA8)
      shot3mB = Tempest::Pixmap(shot3mB, Tempest::TextureFormat::RGBA8);
    const float jitter3m = centerDiff(shot3mA, shot3mB);
    std::cout << "aa_3m(3.0m): frameDiff=" << jitter3m << '\n';
    require(jitter3m < 3.5f, "3.0 m anti-braid hashed-alpha + roughness/strandId AA stays temporally stable");
    camera.setPosition({-55.f, 0.f, 0.f});

    // 6f. Helmet scalp hiding: hides HairCrown (and LOD3 capMesh) while keeping Beard & Stubble visible.
    item.setScalpHidden(true);
    const auto shotScalpHidden = renderShot(device, renderer, view, camera, services, frame, step);
    const auto stScalpHidden   = view.hairRenderer()->stats();
    const float diffHiddenVsFull = centerDiff(shotDryAuto, shotScalpHidden);
    const float diffHiddenVsBg   = centerDiff(bg, shotScalpHidden);
    std::cout << "helmet_hide(0.55m): groups=" << stScalpHidden.drawnGroups
              << " strands=" << stScalpHidden.drawnStrands
              << " diff_vs_full=" << diffHiddenVsFull
              << " diff_vs_bg=" << diffHiddenVsBg << '\n';
    require(stScalpHidden.drawnGroups == 2,
            "setScalpHidden(true) must hide HairCrown and keep Beard + Stubble active");
    require(stScalpHidden.drawnStrands == stClose.drawnStrands - 1600,
            "setScalpHidden(true) must remove all 1600 HairCrown strands while keeping facial hair");
    require(diffHiddenVsFull >= 3.f,
            "hiding scalp hair must visibly remove HairCrown curtain");
    require(diffHiddenVsBg >= 1.f,
            "hiding scalp hair must keep Beard and Stubble visible on face");

    camera.setPosition({-4000.f, 0.f, 0.f});
    renderShot(device, renderer, view, camera, services, frame, step);
    const auto stCapHidden = view.hairRenderer()->stats();
    require(stCapHidden.capActiveCount == 0 && stCapHidden.drawnStrands == 0,
            "setScalpHidden(true) must also hide LOD3 cap mesh under helmets");

    camera.setPosition({-55.f, 0.f, 0.f});
    item.setScalpHidden(false);
    renderShot(device, renderer, view, camera, services, frame, step);
    const auto stScalpRestored = view.hairRenderer()->stats();
    require(stScalpRestored.drawnGroups == 3 && stScalpRestored.drawnStrands == stClose.drawnStrands,
            "setScalpHidden(false) must restore HairCrown strands cleanly");

    // 7. Phase H1 live GPU Skin Attachment check: jaw drop moves SkinAttached beard downward and returns cleanly.
    item.reset();
    require(view.hairRenderer()->empty(), "HairRenderer must be empty after Item::reset()");

    const GltfHeadMesh chinHead  = buildChinHeadMesh();
    const HairAssetCpu skinCpu   = buildSkinBeardGroom(chinHead);
    const auto         skinAsset = HairAsset::fromCpu(skinCpu);
    require(skinAsset != nullptr && skinAsset->hasSkinAttach(), "SkinAttached HairAsset created");

    auto skinItem = view.addHair(skinAsset.get());
    skinItem.setObjMatrix(Tempest::Matrix4x4::mkIdentity());
    const auto shotSkinRest = renderShot(device, renderer, view, camera, services, frame, step);
    size_t     pxRest = 0, pxJaw = 0;
    const float rowRest = foregroundRowCentroid(bg, shotSkinRest, pxRest);

    std::vector<Tempest::Vec3> restPos, jawPos;
    for(const auto& p : chinHead.mesh.positions) {
      restPos.emplace_back(p.x, p.y, p.z);
      // Jaw drops -10 cm in Y and tilts slightly forward in -X (rigid head bone stays identity!).
      jawPos.emplace_back(p.x - (p.y < 0.f ? 2.5f : 0.5f), p.y - 10.f, p.z);
      }
    skinItem.setSkinDeformation(restPos, jawPos);
    const auto shotSkinJaw = renderShot(device, renderer, view, camera, services, frame, step);
    const auto stJaw       = view.hairRenderer()->stats();
    const float rowJaw     = foregroundRowCentroid(bg, shotSkinJaw, pxJaw);
    const float diffJaw    = centerDiff(shotSkinRest, shotSkinJaw);

    std::cout << "skin_jaw(0.55m): skinActive=" << stJaw.skinActiveCount
              << " skinTris=" << stJaw.skinTriangles
              << " rowRest=" << rowRest << " rowJaw=" << rowJaw
              << " pxRest=" << pxRest << " pxJaw=" << pxJaw
              << " diff=" << diffJaw << '\n';
    require(stJaw.skinActiveCount == 1 && stJaw.skinTriangles == 2,
            "SkinAttachment must upload active chin triangles");
    require(pxRest > 200 && pxJaw > 200, "beard visible both at rest and during jaw drop");
    require(diffJaw >= 2.f, "jaw drop must visibly move SkinAttached beard on GPU");
    require(rowJaw > rowRest + 15.f, "jaw drop (-10 cm Y) must shift rendered beard downward in image rows");

    skinItem.clearSkinDeformation();
    const auto  shotSkinClear = renderShot(device, renderer, view, camera, services, frame, step);
    const auto  stClear       = view.hairRenderer()->stats();
    size_t      pxClear       = 0;
    const float rowClear      = foregroundRowCentroid(bg, shotSkinClear, pxClear);
    const float diffClear     = centerDiff(shotSkinRest, shotSkinClear);
    std::cout << "skin_clear(0.55m): skinActive=" << stClear.skinActiveCount
              << " rowClear=" << rowClear << " diff_vs_rest=" << diffClear << '\n';
    require(stClear.skinActiveCount == 0, "clearSkinDeformation disables active skin upload");
    require(std::abs(rowClear - rowRest) < 2.0f, "clearing skin deformation returns beard centroid to rest row");
    require(diffClear < 3.5f, "clearing skin deformation returns beard to rest image within TAA jitter");

    if(!outDir.empty()) {
      std::filesystem::create_directories(outDir);
      saveStrip(outDir / "hair_render_strip.png",
                {bg, shotDryAuto, shotRainOpen, shotRainRoof, shotWater, shot3mA, shotCap, shotSkinRest, shotSkinJaw});
      }

    // 8. Clean release.
    skinItem.reset();
    require(view.hairRenderer()->empty(), "HairRenderer must be empty after skinItem::reset()");
    device.waitIdle();
  }
  }

} // namespace

int main(int argc, char** argv) {
  try {
    std::filesystem::path outDir;
    for(int i = 1; i < argc; ++i) {
      if(std::string_view(argv[i]) == "--out" && i + 1 < argc)
        outDir = std::filesystem::absolute(argv[++i]);
      else
        throw std::runtime_error("usage: gothic-hair-render-test [--out <dir>]");
      }
    Fixture fixture;
    platform::Arguments arguments(fixture.root / "game");
#if defined(__APPLE__)
    Tempest::MetalApi  api;
#else
    Tempest::VulkanApi api;
#endif
    Tempest::Device device(api);
    runTest(device, fixture, outDir);
    device.waitIdle();
    std::cout << "{\"test\":\"hair_render\",\"passed\":true,\"assertions\":" << assertions << "}\n";
    return 0;
    }
  catch(const std::exception& error) {
    std::cerr << "hair render test failed: " << error.what() << '\n';
    return 1;
    }
  }
