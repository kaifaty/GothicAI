// Dynamic facial wrinkle maps GPU contract (reports/render-features/2026-12-01-skin-wrinkles/README.md).
// Renders a lit skin quad with a 4-quadrant RGBA wrinkle mask + DXT5nm wrinkle normal map + optional ORM
// through the real WorldView + Renderer (Metal on macOS, Vulkan on Linux) with zero Gothic base files:
//   - Neutral (wrinkles = 0) matches OPENGOTHIC_WRINKLE_MAPS=0;
//   - Zone 0 (R), Zone 1 (G), Zone 3 (A) perturb ONLY their own quadrant while leaving other zones unchanged;
//   - Invalid materials.json "wrinkle" entries are rejected cleanly.
//
//   gothic-skin-wrinkle-test [--out <dir>]   # optional: saves neutral/zone0/zone1/zone3 comparison PNG
//
// Every include here is the platform's (scripts/engine_layers.py layer_of) or a third-party library's.

#include "platform_services.h"

#include "camera.h"
#include "resources.h"
#include "graphics/renderer.h"
#include "graphics/skinwrinkle.h"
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
  std::ofstream out(path, std::ios::binary);
  out.write(text.data(), std::streamsize(text.size()));
  require(bool(out), "unable to write "+path.string());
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

// Packs a constant-colour 4x4 DXT5 block (alpha0=alpha1=a, rgb0=rgb1=rgb565(r,g,b), zero indices).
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

// Writes an uncompressed-mip DXT5 DDS (width x height, multiples of 4) by evaluating blockFn(bx, by).
template<class Fn>
void writeDxt5Dds(const std::filesystem::path& path, uint32_t width, uint32_t height, Fn&& blockFn) {
  const uint32_t bw = (width + 3u) / 4u;
  const uint32_t bh = (height + 3u) / 4u;
  std::vector<uint8_t> bytes(128 + size_t(bw)*bh*16u, 0);
  auto putWord = [&](size_t at, uint32_t v) {
    for(size_t i=0; i<4; ++i)
      bytes[at*4 + i] = uint8_t(v >> (i*8));
    };
  putWord(0, 0x20534444u); // "DDS "
  putWord(1, 124u);
  putWord(2, 0x81007u);    // CAPS | HEIGHT | WIDTH | PIXELFORMAT | LINEARSIZE
  putWord(3, height);
  putWord(4, width);
  putWord(5, bw * bh * 16u);
  putWord(7, 1u);
  putWord(19, 32u);
  putWord(20, 4u);         // DDPF_FOURCC
  putWord(21, 0x35545844u);// "DXT5"
  putWord(27, 0x1000u);    // DDSCAPS_TEXTURE
  size_t off = 128;
  for(uint32_t by=0; by<bh; ++by)
    for(uint32_t bx=0; bx<bw; ++bx) {
      const auto blk = blockFn(bx, by);
      std::memcpy(bytes.data() + off, blk.data(), 16);
      off += 16;
      }
  std::ofstream out(path, std::ios::binary);
  out.write(reinterpret_cast<const char*>(bytes.data()), std::streamsize(bytes.size()));
  require(bool(out), "unable to write DDS "+path.string());
  }

constexpr float QuadHalf = 1.2f; // 2.4 m square at y = 0

void writeSkinQuadGlb(const std::filesystem::path& path, std::string_view matName) {
  std::vector<uint8_t> bin;
  const float pos[4][3] = {
    {-QuadHalf, 0.f, -QuadHalf},
    {-QuadHalf, 0.f,  QuadHalf},
    { QuadHalf, 0.f,  QuadHalf},
    { QuadHalf, 0.f, -QuadHalf},
    };
  const float uv[4][2] = {{0.f, 0.f}, {0.f, 1.f}, {1.f, 1.f}, {1.f, 0.f}};
  const uint16_t idx[6] = {0, 1, 2, 0, 2, 3};
  for(auto& p:pos) for(float v:p) real(bin, v);
  for(size_t i=0; i<4; ++i) { real(bin, 0.f); real(bin, 1.f); real(bin, 0.f); }
  for(auto& t:uv)  for(float v:t) real(bin, v);
  for(uint16_t i:idx) { bin.push_back(uint8_t(i)); bin.push_back(uint8_t(i >> 8)); }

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
       "\"min\":[-1.2,0,-1.2],\"max\":[1.2,0,1.2]},"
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
  require(bool(file), "unable to write GLB "+path.string());
  }

struct Fixture {
  std::filesystem::path root;

  Fixture() {
    std::string pattern = (std::filesystem::temp_directory_path()/"gothic-skin-wrinkle-XXXXXX").string();
    if(mkdtemp(pattern.data())==nullptr)
      throw std::runtime_error("unable to create temporary folder");
    root = pattern;
    for(const auto* dir:{"game", "base", "base-cache", "base-store",
                         "content/meshes/wrinkle", "content/materials/wrinkle", "textures"})
      std::filesystem::create_directories(root/dir);
    unsetenv("GOTHIC_DIR");
    unsetenv("OPENGOTHIC_BASE_FINGERPRINT");
    unsetenv("OPENGOTHIC_VIDEOS_FINGERPRINT");
    unsetenv("OPENGOTHIC_CENSUS");
    unsetenv("OPENGOTHIC_WRINKLE_MAPS");
    setenv("OPENGOTHIC_BASE",       (root/"base").c_str(),       1);
    setenv("OPENGOTHIC_BASE_CACHE", (root/"base-cache").c_str(), 1);
    setenv("OPENGOTHIC_BASE_STORE", (root/"base-store").c_str(), 1);
    setenv("OPENGOTHIC_CONTENT",    (root/"content").c_str(),    1);
    setenv("OPENGOTHIC_TEXTURES",   (root/"textures").c_str(),   1);

    writeSkinQuadGlb(root/"content/meshes/wrinkle/skin_quad.glb", "WRINKLE_TEST_SKIN");
    textFile(root/"content/meshes/meshes.json", R"({"WRINKLE_QUAD":{"glb":"wrinkle/skin_quad.glb"}})");

    // Warm skin albedo, neutral base normal, skin ORM (AO=1, roughness=0.45, metal=0).
    writeDxt5Dds(root/"content/materials/wrinkle/albedo.dds", 64, 64,
                 [](uint32_t, uint32_t) { return dxt5SolidBlock(212, 166, 134, 255); });
    writeDxt5Dds(root/"content/materials/wrinkle/normal.dds", 64, 64,
                 [](uint32_t, uint32_t) { return dxt5SolidBlock(0, 128, 0, 128); });
    writeDxt5Dds(root/"content/materials/wrinkle/orm.dds", 64, 64,
                 [](uint32_t, uint32_t) { return dxt5SolidBlock(255, 115, 0, 255); });

    // 4 disjoint UV quadrants for the 4 wrinkle zones (R=zone0, G=zone1, B=zone2, A=zone3).
    // 64x64 = 16x16 blocks; each quadrant is 8x8 blocks with clean margin from borders.
    writeDxt5Dds(root/"content/materials/wrinkle/mask.dds", 64, 64, [](uint32_t bx, uint32_t by) {
      if(bx<8 && by<8)  return dxt5SolidBlock(255, 0,   0,   0);   // Zone 0 (R)
      if(bx>=8 && by<8) return dxt5SolidBlock(0,   255, 0,   0);   // Zone 1 (G)
      if(bx<8 && by>=8) return dxt5SolidBlock(0,   0,   255, 0);   // Zone 2 (B)
      return dxt5SolidBlock(0, 0, 0, 255);                         // Zone 3 (A)
      });

    // Strong crease normal (DXT5nm: X in A, Y in G) + crease cavity ORM (AO=0.45, roughness=0.70).
    // Alternating crease stripes tilt sharply to create clear normal + cavity contrast under sun lighting.
    writeDxt5Dds(root/"content/materials/wrinkle/wr_normal.dds", 64, 64, [](uint32_t, uint32_t by) {
      // Steep crease tilt in both X and Y so shading changes regardless of sun azimuth.
      return (by % 2u)==0u ? dxt5SolidBlock(0, 24, 0, 24) : dxt5SolidBlock(0, 232, 0, 24);
      });
    writeDxt5Dds(root/"content/materials/wrinkle/wr_orm.dds", 64, 64,
                 [](uint32_t, uint32_t) { return dxt5SolidBlock(115, 180, 0, 255); });

    textFile(root/"content/materials/materials.json", R"({
      "WRINKLE_TEST_SKIN.TGA": {
        "albedo": "wrinkle/albedo.dds",
        "normal": "wrinkle/normal.dds",
        "orm": "wrinkle/orm.dds",
        "skin": true,
        "wrinkle": {
          "mask": "wrinkle/mask.dds",
          "normal": "wrinkle/wr_normal.dds",
          "orm": "wrinkle/wr_orm.dds",
          "strength": 1.0,
          "cavity": 0.30
        }
      },
      "WRINKLE_BAD_CONFLICT.TGA": {
        "albedo": "wrinkle/albedo.dds",
        "skin": false,
        "wrinkle": {
          "mask": "wrinkle/mask.dds",
          "normal": "wrinkle/wr_normal.dds"
        }
      },
      "WRINKLE_BAD_STRENGTH.TGA": {
        "albedo": "wrinkle/albedo.dds",
        "wrinkle": {
          "mask": "wrinkle/mask.dds",
          "normal": "wrinkle/wr_normal.dds",
          "strength": 3.0
        }
      }
    })");
    }

  ~Fixture() {
    std::error_code ec;
    std::filesystem::remove_all(root, ec);
    }
  };

constexpr uint32_t FrameW = 320, FrameH = 240;

struct Rect { int x0 = 0, y0 = 0, x1 = 0, y1 = 0; };

// Projects a UV sub-rectangle [u0..u1] x [v0..v1] of the quad onto screen coordinates.
Rect uvRect(const Camera& camera, float u0, float v0, float u1, float v1) {
  float xmin = 1e9f, xmax = -1e9f, ymin = 1e9f, ymax = -1e9f;
  const auto vp = camera.viewProj();
  for(float u : {u0, u1})
    for(float v : {v0, v1}) {
      const float gx = -QuadHalf + u * (2.f * QuadHalf);
      const float gz = -QuadHalf + v * (2.f * QuadHalf);
      Tempest::Vec3 p = {-gx * 100.f, 0.f, gz * 100.f}; // glTF metres -> engine cm, x mirrored
      vp.project(p);
      require(std::abs(p.x)<1.f && std::abs(p.y)<1.f && p.z>0.f && p.z<1.f, "quadrant must be inside camera view");
      const float px = (p.x*0.5f + 0.5f) * float(FrameW);
      const float py = (p.y*0.5f + 0.5f) * float(FrameH);
      xmin = std::min(xmin, px); xmax = std::max(xmax, px);
      ymin = std::min(ymin, py); ymax = std::max(ymax, py);
      }
  Rect r{int(std::ceil(xmin)), int(std::ceil(ymin)), int(std::floor(xmax)), int(std::floor(ymax))};
  require(r.x1 - r.x0 >= 12 && r.y1 - r.y0 >= 12, "quadrant must cover at least 12x12 pixels");
  return r;
  }

float meanLuma(const Tempest::Pixmap& frame, const Rect& r) {
  const auto* p = reinterpret_cast<const uint8_t*>(frame.data());
  double sum = 0.0;
  size_t cnt = 0;
  for(int y=r.y0; y<r.y1; ++y)
    for(int x=r.x0; x<r.x1; ++x) {
      const auto* px = p + (size_t(y)*frame.w() + size_t(x))*4u;
      sum += 0.2126*double(px[0]) + 0.7152*double(px[1]) + 0.0722*double(px[2]);
      ++cnt;
      }
  return cnt>0 ? float(sum/double(cnt)) : 0.f;
  }

float meanAbsDiff(const Tempest::Pixmap& a, const Tempest::Pixmap& b, const Rect& r) {
  const auto* pa = reinterpret_cast<const uint8_t*>(a.data());
  const auto* pb = reinterpret_cast<const uint8_t*>(b.data());
  double sum = 0.0;
  size_t cnt = 0;
  for(int y=r.y0; y<r.y1; ++y)
    for(int x=r.x0; x<r.x1; ++x) {
      const size_t off = (size_t(y)*a.w() + size_t(x))*4u;
      const double la = 0.2126*double(pa[off+0]) + 0.7152*double(pa[off+1]) + 0.0722*double(pa[off+2]);
      const double lb = 0.2126*double(pb[off+0]) + 0.7152*double(pb[off+1]) + 0.0722*double(pb[off+2]);
      sum += std::abs(la - lb);
      ++cnt;
      }
  return cnt>0 ? float(sum/double(cnt)) : 0.f;
  }

Tempest::Pixmap renderState(Tempest::Device& device, Renderer& renderer, WorldView& view, Camera& camera,
                            platform::Services& services, Tempest::Attachment& frame, uint32_t& stepCounter) {
  // Drop previous state's TAAU history before settling the new wrinkle state.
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
      std::memcpy(dst + (size_t(y)*strip.w() + s*FrameW)*4u, src + size_t(y)*FrameW*4u, FrameW*4u);
    }
  strip.save(file.string().c_str());
  }

void runTest(Tempest::Device& device, const Fixture& fixture, const std::filesystem::path& outDir) {
  SkinWrinkle::setEnabled(true);
  Resources resources(device, Resources::Audio::Off);
  platform::Services services(fixture.root/"game");
  require(Resources::selectedBaseFingerprint().empty(), "no Gothic base must be selected");

  // Verify materials.json parsing & rejections directly via Resources::loadMaterialMaps.
  const auto goodMaps = Resources::loadMaterialMaps("WRINKLE_TEST_SKIN.TGA");
  require(goodMaps.present && goodMaps.skin && goodMaps.wrinkle.present() && goodMaps.wrinkle.orm!=nullptr,
          "valid wrinkle material entry must load mask, normal, orm, and skin=true");
  require(!Resources::loadMaterialMaps("WRINKLE_BAD_CONFLICT.TGA").present,
          "wrinkle record with skin:false must be rejected");
  require(!Resources::loadMaterialMaps("WRINKLE_BAD_STRENGTH.TGA").present,
          "wrinkle record with strength > 2 must be rejected");

  {
  WorldView view(std::pair{Tempest::Vec3{-1000, -100, -1000}, Tempest::Vec3{1000, 100, 1000}}, "WRINKLE.ZEN");
  auto mesh = view.addStaticView("WRINKLE_QUAD.3DS");
  mesh.setObjMatrix(Tempest::Matrix4x4::mkIdentity());
  require(mesh.nodesCount()==1 && mesh.node(0).material().hasWrinkle(),
          "rendered quad material must have hasWrinkle()==true");

  Camera camera;
  camera.setViewport(FrameW, FrameH);
  camera.setPosition({0.f, 280.f, 0.f});
  camera.setAngles({90.f, 90.f});

  services.game.view = &view;
  services.game.cam  = &camera;

  Renderer renderer;
  renderer.onWorldChanged();
  auto frame = device.attachment(Tempest::TextureFormat::RGBA8, FrameW, FrameH);
  uint32_t step = 0;

  // Inner regions of each quadrant (inset away from quadrant borders and quad edges).
  const std::array<Rect,4> quads = {{
    uvRect(camera, 0.12f, 0.12f, 0.38f, 0.38f), // Zone 0 (R)
    uvRect(camera, 0.62f, 0.12f, 0.88f, 0.38f), // Zone 1 (G)
    uvRect(camera, 0.12f, 0.62f, 0.38f, 0.88f), // Zone 2 (B)
    uvRect(camera, 0.62f, 0.62f, 0.88f, 0.88f), // Zone 3 (A)
    }};

  mesh.setWrinkles({0.f, 0.f, 0.f, 0.f});
  const auto neutral = renderState(device, renderer, view, camera, services, frame, step);

  mesh.setWrinkles({1.f, 0.f, 0.f, 0.f});
  const auto z0 = renderState(device, renderer, view, camera, services, frame, step);

  mesh.setWrinkles({0.f, 1.f, 0.f, 0.f});
  const auto z1 = renderState(device, renderer, view, camera, services, frame, step);

  mesh.setWrinkles({0.f, 0.f, 0.f, 1.f});
  const auto z3 = renderState(device, renderer, view, camera, services, frame, step);

  // Disabling via SkinWrinkle::setEnabled(false) clears active wrinkles back to neutral.
  SkinWrinkle::setEnabled(false);
  mesh.setWrinkles({1.f, 1.f, 1.f, 1.f});
  const auto disabled = renderState(device, renderer, view, camera, services, frame, step);
  SkinWrinkle::setEnabled(true);

  if(!outDir.empty()) {
    std::filesystem::create_directories(outDir);
    saveStrip(outDir/"skin_wrinkle_strip.png", {neutral, z0, z1, z3, disabled});
    }

  auto checkZone = [&](const char* label, const Tempest::Pixmap& shot, size_t activeIdx) {
    for(size_t q=0; q<4; ++q) {
      const float diff = meanAbsDiff(neutral, shot, quads[q]);
      const float l0   = meanLuma(neutral, quads[q]);
      const float l1   = meanLuma(shot,    quads[q]);
      std::cout << label << " Q" << q << ": neutral=" << l0 << " shot=" << l1 << " diff=" << diff << '\n';
      if(q==activeIdx)
        require(diff>=8.0f, std::string(label) + ": active quadrant must show clear wrinkle shading change");
      else
        require(diff<=2.0f, std::string(label) + ": inactive quadrant must stay unchanged from neutral");
      }
    };

  checkZone("zone0(R)", z0, 0);
  checkZone("zone1(G)", z1, 1);
  checkZone("zone3(A)", z3, 3);

  for(size_t q=0; q<4; ++q) {
    const float diff = meanAbsDiff(neutral, disabled, quads[q]);
    std::cout << "disabled Q" << q << ": diff=" << diff << '\n';
    require(diff<=2.0f, "OPENGOTHIC_WRINKLE_MAPS=0 must match neutral on all quadrants");
    }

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
        throw std::runtime_error("usage: gothic-skin-wrinkle-test [--out <dir>]");
      }
    Fixture fixture;
    platform::Arguments arguments(fixture.root/"game");
#if defined(__APPLE__)
    Tempest::MetalApi  api;
#else
    Tempest::VulkanApi api;
#endif
    Tempest::Device device(api);
    runTest(device, fixture, outDir);
    device.waitIdle();
    std::cout << "{\"test\":\"skin_wrinkle\",\"passed\":true,\"assertions\":" << assertions << "}\n";
    return 0;
    }
  catch(const std::exception& error) {
    std::cerr << "skin wrinkle test failed: " << error.what() << '\n';
    return 1;
    }
  }
