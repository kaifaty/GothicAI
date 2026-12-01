// Projected PBR World Decals GPU & CPU contract (reports/render-features/2026-12-01-pbr-decals/README.md).
// Verifies WorldDecalData JSON parsing/validation AND renders through the real WorldView + Renderer
// (Apple Metal on macOS, Vulkan on Linux) with zero Gothic base files:
//   1. OPENGOTHIC_WORLD_DECALS=0 / WorldDecals::setEnabled(false) matches baseline (0 decals);
//   2. Stain decal darkens stone inside projection box and leaves outside pixels untouched;
//   3. Custom PBR blend decal shifts albedo AND perturbs integer R32U G-buffer normal (normalStrength > 0 vs 0);
//   4. G-buffer hint exclusion: decal projected onto skin (GBufSkinBits) does not modify skin pixels;
//   5. Normal-angle fade: decal projected perpendicular to surface normal is completely culled.
//
//   gothic-world-decals-test [--out <dir>]   # optional: saves comparison strip PNG
//
// Every include here is the platform's (scripts/engine_layers.py layer_of) or a third-party library's.

#include "platform_services.h"

#include "camera.h"
#include "resources.h"
#include "graphics/renderer.h"
#include "graphics/worlddecaldata.h"
#include "graphics/worlddecals.h"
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
#include <stdexcept>
#include <string>
#include <string_view>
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

std::array<uint8_t,16> dxt5SolidBlock(uint8_t r, uint8_t g, uint8_t b, uint8_t a) {
  std::array<uint8_t,16> blk{};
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
  std::filesystem::create_directories(path.parent_path());
  const uint32_t bw = (width + 3u) / 4u;
  const uint32_t bh = (height + 3u) / 4u;
  std::vector<uint8_t> bytes(128 + size_t(bw) * bh * 16u, 0);
  auto putWord = [&](size_t at, uint32_t v) {
    for(size_t i=0; i<4; ++i)
      bytes[at*4 + i] = uint8_t(v >> (i*8));
    };
  putWord(0,  0x20534444u); // "DDS "
  putWord(1,  124u);
  putWord(2,  0x81007u);    // CAPS | HEIGHT | WIDTH | PIXELFORMAT | LINEARSIZE
  putWord(3,  height);
  putWord(4,  width);
  putWord(5,  bw * bh * 16u);
  putWord(7,  1u);
  putWord(19, 32u);
  putWord(20, 4u);          // DDPF_FOURCC
  putWord(21, 0x35545844u); // "DXT5"
  putWord(27, 0x1000u);     // DDSCAPS_TEXTURE
  size_t off = 128;
  for(uint32_t by=0; by<bh; ++by)
    for(uint32_t bx=0; bx<bw; ++bx) {
      const auto blk = blockFn(bx, by);
      std::memcpy(bytes.data() + off, blk.data(), 16);
      off += 16;
      }
  std::ofstream out(path, std::ios::binary);
  out.write(reinterpret_cast<const char*>(bytes.data()), std::streamsize(bytes.size()));
  require(bool(out), "unable to write DDS " + path.string());
  }

void writeQuadGlb(const std::filesystem::path& path, std::string_view matName,
                  float x0, float x1, float z0, float z1) {
  std::filesystem::create_directories(path.parent_path());
  std::vector<uint8_t> bin;
  const float pos[4][3] = {
    {x0, 0.f, z0},
    {x0, 0.f, z1},
    {x1, 0.f, z1},
    {x1, 0.f, z0},
    };
  const float uv[4][2] = {{0.f, 0.f}, {0.f, 1.f}, {1.f, 1.f}, {1.f, 0.f}};
  const uint16_t idx[6] = {0, 1, 2, 0, 2, 3};
  for(auto& p:pos) for(float v:p) real(bin, v);
  for(size_t i=0; i<4; ++i) { real(bin, 0.f); real(bin, 1.f); real(bin, 0.f); }
  for(auto& t:uv)  for(float v:t) real(bin, v);
  for(uint16_t i:idx) { bin.push_back(uint8_t(i)); bin.push_back(uint8_t(i >> 8)); }

  char minMax[160];
  std::snprintf(minMax, sizeof(minMax), "\"min\":[%.3f,0,%.3f],\"max\":[%.3f,0,%.3f]", x0, z0, x1, z1);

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
      "{\"bufferView\":0,\"componentType\":5126,\"count\":4,\"type\":\"VEC3\"," + std::string(minMax) + "},"
      "{\"bufferView\":1,\"componentType\":5126,\"count\":4,\"type\":\"VEC3\"},"
      "{\"bufferView\":2,\"componentType\":5126,\"count\":4,\"type\":\"VEC2\"},"
      "{\"bufferView\":3,\"componentType\":5123,\"count\":6,\"type\":\"SCALAR\"}"
    "],"
    "\"materials\":[{\"name\":\"" + std::string(matName) + "\",\"alphaMode\":\"OPAQUE\"}],"
    "\"meshes\":[{\"primitives\":[{\"attributes\":{\"POSITION\":0,\"NORMAL\":1,\"TEXCOORD_0\":2},"
      "\"indices\":3,\"material\":0,\"mode\":4}]}]}";
  while(json.size()%4!=0) json += ' ';
  while(bin.size()%4!=0)  bin.push_back(0);

  std::vector<uint8_t> out;
  word(out, 0x46546c67u); word(out, 2u); word(out, uint32_t(12 + 8 + json.size() + 8 + bin.size()));
  word(out, uint32_t(json.size())); word(out, 0x4e4f534au);
  out.insert(out.end(), json.begin(), json.end());
  word(out, uint32_t(bin.size())); word(out, 0x004e4942u);
  out.insert(out.end(), bin.begin(), bin.end());
  std::ofstream file(path, std::ios::binary);
  file.write(reinterpret_cast<const char*>(out.data()), std::streamsize(out.size()));
  require(bool(file), "unable to write GLB " + path.string());
  }

struct Fixture {
  std::filesystem::path root;

  Fixture() {
    std::string pattern = (std::filesystem::temp_directory_path() / "gothic-world-decals-XXXXXX").string();
    if(mkdtemp(pattern.data())==nullptr)
      throw std::runtime_error("unable to create temporary folder");
    root = pattern;
    for(const auto* dir : {"game", "base", "base-cache", "base-store",
                           "content/meshes/decals", "content/materials/decals",
                           "content/decals/custom", "content/worlds/DECALS/decals.d",
                           "textures"})
      std::filesystem::create_directories(root / dir);

    unsetenv("GOTHIC_DIR");
    unsetenv("OPENGOTHIC_BASE_FINGERPRINT");
    unsetenv("OPENGOTHIC_VIDEOS_FINGERPRINT");
    unsetenv("OPENGOTHIC_CENSUS");
    unsetenv("OPENGOTHIC_WORLD_DECALS");
    setenv("OPENGOTHIC_BASE",       (root / "base").c_str(),       1);
    setenv("OPENGOTHIC_BASE_CACHE", (root / "base-cache").c_str(), 1);
    setenv("OPENGOTHIC_BASE_STORE", (root / "base-store").c_str(), 1);
    setenv("OPENGOTHIC_CONTENT",    (root / "content").c_str(),    1);
    setenv("OPENGOTHIC_TEXTURES",   (root / "textures").c_str(),   1);

    // Note: glTF X is mirrored to engine -X (metres -> cm).
    // Stone quad spans engine X in [-160, +160], Z in [-160, +80] (covers left/center/outer).
    // Skin quad spans engine X in [-160, +160], Z in [+95, +215] (separate strip for exclusion test).
    writeQuadGlb(root / "content/meshes/decals/stone_quad.glb", "DECAL_TEST_STONE", -1.6f, 1.6f, -1.6f, 0.8f);
    writeQuadGlb(root / "content/meshes/decals/skin_quad.glb",  "DECAL_TEST_SKIN",  -1.6f, 1.6f,  0.95f, 2.15f);
    textFile(root / "content/meshes/meshes.json", R"({
      "DECAL_STONE_QUAD": {"glb": "decals/stone_quad.glb"},
      "DECAL_SKIN_QUAD":  {"glb": "decals/skin_quad.glb"}
    })");

    // Light grey matte stone + warm skin material maps.
    writeDxt5Dds(root / "content/materials/decals/stone_alb.dds", 32, 32,
                 [](uint32_t, uint32_t) { return dxt5SolidBlock(196, 192, 186, 255); });
    writeDxt5Dds(root / "content/materials/decals/flat_nrm.dds", 32, 32,
                 [](uint32_t, uint32_t) { return dxt5SolidBlock(0, 128, 0, 128); });
    writeDxt5Dds(root / "content/materials/decals/stone_orm.dds", 32, 32,
                 [](uint32_t, uint32_t) { return dxt5SolidBlock(255, 217, 0, 255); });
    writeDxt5Dds(root / "content/materials/decals/skin_alb.dds", 32, 32,
                 [](uint32_t, uint32_t) { return dxt5SolidBlock(214, 168, 136, 255); });
    writeDxt5Dds(root / "content/materials/decals/skin_orm.dds", 32, 32,
                 [](uint32_t, uint32_t) { return dxt5SolidBlock(255, 118, 0, 255); });

    // Custom PBR decal textures: green moss cover + steep tilted DXT5nm normal + glossy-rough ORM.
    writeDxt5Dds(root / "content/decals/custom/moss_alb.dds", 32, 32,
                 [](uint32_t, uint32_t) { return dxt5SolidBlock(68, 172, 58, 255); });
    // Steeply tilted normal (DXT5nm: X in A=20, Y in G=20 -> strong lighting shift vs flat +Y).
    writeDxt5Dds(root / "content/decals/custom/moss_nrm.dds", 32, 32,
                 [](uint32_t, uint32_t) { return dxt5SolidBlock(0, 20, 0, 20); });
    writeDxt5Dds(root / "content/decals/custom/moss_orm.dds", 32, 32,
                 [](uint32_t, uint32_t) { return dxt5SolidBlock(210, 195, 0, 255); });

    textFile(root / "content/materials/materials.json", R"({
      "DECAL_TEST_STONE.TGA": {
        "albedo": "decals/stone_alb.dds",
        "normal": "decals/flat_nrm.dds",
        "orm":    "decals/stone_orm.dds"
      },
      "DECAL_TEST_SKIN.TGA": {
        "albedo": "decals/skin_alb.dds",
        "normal": "decals/flat_nrm.dds",
        "orm":    "decals/skin_orm.dds",
        "skin":   true
      }
    })");
    }

  ~Fixture() {
    std::error_code ec;
    std::filesystem::remove_all(root, ec);
    }
  };

void runParserTests(const Fixture& fx) {
  const auto dir = fx.root / "parser_check";
  const auto decalsD = dir / "decals.d";

  textFile(decalsD / "01_valid.json", R"({
    "version": 1,
    "decals": [
      {
        "id": "late_moss",
        "preset": "moss",
        "pos": [10, 0, 20],
        "size": [70, 70],
        "sort_order": 20
      },
      {
        "id": "early_damp",
        "preset": "damp",
        "pos": [0, 0, 0],
        "normal": [0, 2, 0],
        "dir": [0, 1, 0],
        "size": [80, 35, 90],
        "opacity": 0.9,
        "sort_order": 5
      }
    ]
  })");

  textFile(decalsD / "02_custom.json", R"({
    "version": 1,
    "decals": [
      {
        "id": "custom_pbr",
        "albedo": "custom/moss_alb.dds",
        "normal_map": "custom/moss_nrm.dds",
        "orm": "custom/moss_orm.dds",
        "mode": "blend",
        "pos": [0, 0, 0],
        "size": [60, 40, 60],
        "normal_strength": 1.2,
        "sort_order": 10
      }
    ]
  })");

  // Invalid files: each must be rejected atomically without disturbing 01 & 02.
  textFile(decalsD / "03_bad_json.json", "{ broken json");
  textFile(decalsD / "04_bad_preset.json", R"({"version":1,"decals":[{"preset":"lava","pos":[0,0,0]}]})");
  textFile(decalsD / "05_bad_path.json", R"({"version":1,"decals":[{"albedo":"../secret.dds","pos":[0,0,0]}]})");
  textFile(decalsD / "06_bad_size.json", R"({"version":1,"decals":[{"preset":"soot","pos":[0,0,0],"size":[0,50]}]})");
  textFile(decalsD / "07_bad_key.json", R"({"version":1,"decals":[{"preset":"soot","pos":[0,0,0],"bogus":1}]})");
  textFile(decalsD / "08_bad_range.json", R"({"version":1,"decals":[{"preset":"soot","pos":[0,0,0],"opacity":1.5}]})");

  const auto loaded = WorldDecalData::loadWorldDecals({dir});
  require(loaded.size()==3, "expected 3 valid decals after atomic rejection of 6 bad files");
  require(loaded[0].id=="early_damp" && loaded[0].sortOrder==5, "sort_order 5 must come first");
  require(loaded[1].id=="custom_pbr" && loaded[1].sortOrder==10 && loaded[1].hasCustomTextures(),
          "sort_order 10 custom PBR decal must come second");
  require(loaded[2].id=="late_moss" && loaded[2].sortOrder==20, "sort_order 20 must come third");

  // Orthonormal basis check even when dir is collinear with normal.
  Tempest::Vec3 u, v, w;
  WorldDecalData::buildBasis(loaded[0], u, v, w);
  require(std::abs(u.length() - 80.f) < 1e-2f, "axisU length must match halfSize.x");
  require(std::abs(v.length() - 35.f) < 1e-2f, "axisV length must match halfSize.y");
  require(std::abs(w.length() - 90.f) < 1e-2f, "axisW length must match halfSize.z");
  require(std::abs(Tempest::Vec3::dotProduct(u, v)) < 1e-2f &&
          std::abs(Tempest::Vec3::dotProduct(v, w)) < 1e-2f &&
          std::abs(Tempest::Vec3::dotProduct(u, w)) < 1e-2f,
          "projection basis axes must be mutually orthogonal");

  std::string err;
  require(!WorldDecalData::validateRelativeTexturePath("/abs/a.dds", err), "absolute path must be rejected");
  require(!WorldDecalData::validateRelativeTexturePath("a/../b.dds", err), "parent traversal must be rejected");
  require(!WorldDecalData::validateRelativeTexturePath("a/b.exe", err), "unsupported extension must be rejected");
  require(WorldDecalData::validateRelativeTexturePath("custom/ok.png", err), "valid .png must be accepted");
  }

constexpr uint32_t FrameW = 320, FrameH = 240;

struct Rect { int x0 = 0, y0 = 0, x1 = 0, y1 = 0; };

Rect worldRect(const Camera& camera, float x0, float z0, float x1, float z1) {
  float xmin = 1e9f, xmax = -1e9f, ymin = 1e9f, ymax = -1e9f;
  const auto vp = camera.viewProj();
  for(float x : {x0, x1})
    for(float z : {z0, z1}) {
      Tempest::Vec3 p = {x, 0.f, z};
      vp.project(p);
      require(std::abs(p.x)<1.f && std::abs(p.y)<1.f && p.z>0.f && p.z<1.f,
              "world test region must lie inside camera viewport");
      const float px = (p.x * 0.5f + 0.5f) * float(FrameW);
      const float py = (p.y * 0.5f + 0.5f) * float(FrameH);
      xmin = std::min(xmin, px); xmax = std::max(xmax, px);
      ymin = std::min(ymin, py); ymax = std::max(ymax, py);
      }
  Rect r{int(std::ceil(xmin)), int(std::ceil(ymin)), int(std::floor(xmax)), int(std::floor(ymax))};
  require(r.x1 - r.x0 >= 10 && r.y1 - r.y0 >= 10, "projected region must cover at least 10x10 pixels");
  return r;
  }

struct MeanRgb {
  float r = 0.f, g = 0.f, b = 0.f, luma = 0.f;
  };

MeanRgb measureRgb(const Tempest::Pixmap& frame, const Rect& rc) {
  const auto* p = reinterpret_cast<const uint8_t*>(frame.data());
  double sr = 0.0, sg = 0.0, sb = 0.0;
  size_t cnt = 0;
  for(int y=rc.y0; y<rc.y1; ++y)
    for(int x=rc.x0; x<rc.x1; ++x) {
      const auto* px = p + (size_t(y) * frame.w() + size_t(x)) * 4u;
      sr += double(px[0]);
      sg += double(px[1]);
      sb += double(px[2]);
      ++cnt;
      }
  if(cnt==0)
    return {};
  MeanRgb m;
  m.r = float(sr / double(cnt));
  m.g = float(sg / double(cnt));
  m.b = float(sb / double(cnt));
  m.luma = 0.2126f * m.r + 0.7152f * m.g + 0.0722f * m.b;
  return m;
  }

float meanAbsDiff(const Tempest::Pixmap& a, const Tempest::Pixmap& b, const Rect& rc) {
  const auto* pa = reinterpret_cast<const uint8_t*>(a.data());
  const auto* pb = reinterpret_cast<const uint8_t*>(b.data());
  double sum = 0.0;
  size_t cnt = 0;
  for(int y=rc.y0; y<rc.y1; ++y)
    for(int x=rc.x0; x<rc.x1; ++x) {
      const size_t off = (size_t(y) * a.w() + size_t(x)) * 4u;
      const double la = 0.2126 * double(pa[off+0]) + 0.7152 * double(pa[off+1]) + 0.0722 * double(pa[off+2]);
      const double lb = 0.2126 * double(pb[off+0]) + 0.7152 * double(pb[off+1]) + 0.0722 * double(pb[off+2]);
      sum += std::abs(la - lb);
      ++cnt;
      }
  return cnt>0 ? float(sum / double(cnt)) : 0.f;
  }

Tempest::Pixmap renderState(Tempest::Device& device, Renderer& renderer, WorldView& view, Camera& camera,
                            platform::Services& services, Tempest::Attachment& frame, uint32_t& stepCounter) {
  renderer.onWorldChanged();
  for(uint32_t i=0; i<8; ++i) {
    const auto fId = uint8_t((stepCounter++) % Resources::MaxFramesInFlight);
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
  if(pixels.format()!=Tempest::TextureFormat::RGBA8)
    pixels = Tempest::Pixmap(pixels, Tempest::TextureFormat::RGBA8);
  return pixels;
  }

void saveStrip(const std::filesystem::path& file, const std::vector<Tempest::Pixmap>& shots) {
  Tempest::Pixmap strip(FrameW * uint32_t(shots.size()), FrameH, Tempest::TextureFormat::RGBA8);
  auto* dst = reinterpret_cast<uint8_t*>(strip.data());
  for(size_t s=0; s<shots.size(); ++s) {
    const auto* src = reinterpret_cast<const uint8_t*>(shots[s].data());
    for(uint32_t y=0; y<FrameH; ++y)
      std::memcpy(dst + (size_t(y) * strip.w() + s * FrameW) * 4u, src + size_t(y) * FrameW * 4u, FrameW * 4u);
    }
  strip.save(file.string().c_str());
  }

void runGpuTests(Tempest::Device& device, const Fixture& fx, const std::filesystem::path& outDir) {
  WorldDecals::setEnabled(true);
  Resources resources(device, Resources::Audio::Off);
  platform::Services services(fx.root / "game");
  require(Resources::selectedBaseFingerprint().empty(), "no Gothic base must be selected");

  {
  WorldView view(std::pair{Tempest::Vec3{-1000, -100, -1000}, Tempest::Vec3{1000, 100, 1000}}, "DECALS.ZEN");
  auto stone = view.addStaticView("DECAL_STONE_QUAD.3DS");
  stone.setObjMatrix(Tempest::Matrix4x4::mkIdentity());
  auto skin = view.addStaticView("DECAL_SKIN_QUAD.3DS");
  skin.setObjMatrix(Tempest::Matrix4x4::mkIdentity());

  Camera camera;
  camera.setViewport(FrameW, FrameH);
  camera.setPosition({0.f, 430.f, 30.f});
  camera.setAngles({90.f, 90.f});

  services.game.view = &view;
  services.game.cam  = &camera;

  Renderer renderer;
  renderer.onWorldChanged();
  auto frame = device.attachment(Tempest::TextureFormat::RGBA8, FrameW, FrameH);
  uint32_t step = 0;

  // Screen test regions:
  // stoneCenter: inside decal center (X in [-35, +35], Z in [-95, -25])
  // stoneOuter:  outside decal box   (X in [-135, -85], Z in [-135, -85])
  // skinCenter:  on skin quad        (X in [-45, +45], Z in [+125, +185])
  const Rect stoneCenter = worldRect(camera, -35.f, -95.f,   35.f, -25.f);
  const Rect stoneOuter  = worldRect(camera, -135.f, -135.f, -85.f, -85.f);
  const Rect skinCenter  = worldRect(camera, -45.f,  125.f,   45.f, 185.f);

  // 0. Baseline (no decals).
  view.setWorldDecals({});
  const auto baseline = renderState(device, renderer, view, camera, services, frame, step);
  const auto baseStone = measureRgb(baseline, stoneCenter);
  std::cout << "baseline stoneCenter luma=" << baseStone.luma << " rgb=("
            << baseStone.r << "," << baseStone.g << "," << baseStone.b << ")\n";
  require(baseStone.luma > 40.f, "baseline stone quad must be visibly lit");

  // 1. Stain decal (soot) centered at (0, 0, -60) covering stoneCenter but NOT stoneOuter.
  WorldDecalData::Decal soot;
  WorldDecalData::applyPresetDefaults(WorldDecalData::Preset::Soot, soot);
  soot.id       = "test_soot";
  soot.pos      = {0.f, 0.f, -60.f};
  soot.halfSize = {55.f, 40.f, 55.f};
  soot.opacity  = 0.95f;
  soot.tint     = {0.12f, 0.12f, 0.12f};

  view.setWorldDecals({soot});
  const auto stainShot = renderState(device, renderer, view, camera, services, frame, step);
  const auto stainStone = measureRgb(stainShot, stoneCenter);
  const float stainOuterDiff = meanAbsDiff(baseline, stainShot, stoneOuter);
  std::cout << "stain stoneCenter luma=" << stainStone.luma
            << " delta=" << (baseStone.luma - stainStone.luma)
            << " outerDiff=" << stainOuterDiff << '\n';
  require(baseStone.luma - stainStone.luma >= 18.f,
          "stain decal must markedly darken stone inside projection box");
  require(stainOuterDiff <= 1.5f,
          "pixels outside decal projection box must stay untouched");

  // 2. Disabled switch (OPENGOTHIC_WORLD_DECALS=0 / WorldDecals::setEnabled(false)) -> exact passthrough.
  WorldDecals::setEnabled(false);
  const auto disabledShot = renderState(device, renderer, view, camera, services, frame, step);
  WorldDecals::setEnabled(true);
  const float disabledDiff = meanAbsDiff(baseline, disabledShot, stoneCenter);
  std::cout << "disabled stoneCenter diff=" << disabledDiff << '\n';
  require(disabledDiff <= 1.5f, "WorldDecals::setEnabled(false) must match baseline");

  // 3. Custom PBR blend decal: albedo shift + integer R32U G-buffer normal perturbation.
  WorldDecalData::Decal customFlat;
  WorldDecalData::applyPresetDefaults(WorldDecalData::Preset::Custom, customFlat);
  customFlat.id             = "test_custom_moss";
  customFlat.mode           = WorldDecalData::BlendMode::Blend;
  customFlat.albedoPath     = "custom/moss_alb.dds";
  customFlat.normalPath     = "custom/moss_nrm.dds";
  customFlat.ormPath        = "custom/moss_orm.dds";
  customFlat.pos            = {0.f, 0.f, -60.f};
  customFlat.halfSize       = {55.f, 40.f, 55.f};
  customFlat.opacity        = 0.95f;
  customFlat.normalStrength = 0.f;

  view.setWorldDecals({customFlat});
  const auto customFlatShot = renderState(device, renderer, view, camera, services, frame, step);
  const auto flatRgb = measureRgb(customFlatShot, stoneCenter);
  std::cout << "customFlat rgb=(" << flatRgb.r << "," << flatRgb.g << "," << flatRgb.b << ")\n";
  require(flatRgb.g - flatRgb.r >= 25.f,
          "custom green blend decal must shift stoneCenter albedo toward green");

  auto customBump = customFlat;
  customBump.normalStrength = 1.25f;
  view.setWorldDecals({customBump});
  const auto customBumpShot = renderState(device, renderer, view, camera, services, frame, step);
  const float normDiff = meanAbsDiff(customFlatShot, customBumpShot, stoneCenter);
  std::cout << "customBump vs customFlat diff=" << normDiff << '\n';
  require(normDiff >= 6.f,
          "custom PBR decal normal map must perturb integer R32U G-buffer normal and change lit shading");

  // 4. G-buffer exclusion: decal projected directly over human skin quad must NOT modify skin pixels.
  WorldDecalData::Decal skinSoot = soot;
  skinSoot.id       = "skin_exclusion_probe";
  skinSoot.pos      = {0.f, 0.f, 155.f};
  skinSoot.halfSize = {110.f, 60.f, 80.f};
  view.setWorldDecals({skinSoot});
  const auto skinExcludedShot = renderState(device, renderer, view, camera, services, frame, step);
  const float skinDiff = meanAbsDiff(baseline, skinExcludedShot, skinCenter);
  std::cout << "skinExclusion skinCenter diff=" << skinDiff << '\n';
  require(skinDiff <= 1.5f, "world decals must NOT modify human skin pixels (GBufSkinBits)");

  // 5. Steep normal-angle fade: decal projecting along +X onto horizontal +Y stone must be culled.
  WorldDecalData::Decal steepDecal = soot;
  steepDecal.id     = "angle_fade_probe";
  steepDecal.normal = {1.f, 0.f, 0.f};
  steepDecal.dir    = {0.f, 0.f, 1.f};
  view.setWorldDecals({steepDecal});
  const auto angleShot = renderState(device, renderer, view, camera, services, frame, step);
  const float angleDiff = meanAbsDiff(baseline, angleShot, stoneCenter);
  std::cout << "steepAngle stoneCenter diff=" << angleDiff << '\n';
  require(angleDiff <= 1.5f, "decal projecting perpendicular to surface normal must be culled by angle fade");

  if(!outDir.empty()) {
    std::filesystem::create_directories(outDir);
    saveStrip(outDir / "world_decals_strip.png",
              {baseline, stainShot, customFlatShot, customBumpShot, skinExcludedShot, angleShot});
    }

  WorldDecals::clearEnabledOverride();
  device.waitIdle();
  }
  }

} // namespace

int main(int argc, char** argv) {
  try {
    std::filesystem::path outDir;
    for(int i=1; i<argc; ++i) {
      if(std::string_view(argv[i])=="--out" && i+1<argc)
        outDir = std::filesystem::absolute(argv[++i]);
      else
        throw std::runtime_error("usage: gothic-world-decals-test [--out <dir>]");
      }

    Fixture fx;
    runParserTests(fx);

    platform::Arguments arguments(fx.root / "game");
#if defined(__APPLE__)
    Tempest::MetalApi  api;
#else
    Tempest::VulkanApi api;
#endif
    Tempest::Device device(api);
    runGpuTests(device, fx, outDir);
    device.waitIdle();

    std::cout << "{\"test\":\"world_decals\",\"passed\":true,\"assertions\":" << assertions << "}\n";
    return 0;
    }
  catch(const std::exception& error) {
    std::cerr << "world decals test failed: " << error.what() << '\n';
    return 1;
    }
  }
