// Live GPU contract for Phase H2 Guide Strand Physics (shader/hair/hair_sim.comp) on real WorldView + Renderer
// (Metal on macOS, Vulkan on Linux, zero Gothic base files required).
// Verifies on a reference 128-guide x 16-point (30 cm) long loose hairstyle + 6 humanoid BoneRole capsules:
//   - Frame 0 RESET places all 2,048 guide points exactly at rest (< 1e-3 cm);
//   - Free-hanging + 8 m/s crosswind preserves segment lengths (< 0.1%), deflects tips in +Z, and visibly moves
//     rendered hair strands sideways on screen;
//   - Wind pushing long locks into the 6 humanoid capsules (Head, Neck, Chest, L/R Shoulder, Collar) has
//     zero penetration across all 2,048 guide points;
//   - 10 m instant teleport triggers RESET (no explosion), dt=0.2 s spike stays stable and finite;
//   - Tier 0 (< 6 m) -> Tier 1 (10 m) -> Tier 2 (20 m: 0 dispatches / 0 ms GPU) -> clean wake.
//
//   gothic-hair-physics-test [--out <dir>]   # optional: saves calm / wind / torso-wind strip PNG

#include "platform_services.h"

#include "camera.h"
#include "graphics/hair/hairasset.h"
#include "graphics/hair/hairformat.h"
#include "graphics/hair/hairphysics.h"
#include "graphics/hair/hairrenderer.h"
#include "graphics/mesh/skeletonprofile.h"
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

void require(bool cond, std::string_view msg) {
  ++assertions;
  if(!cond)
    throw std::runtime_error(std::string(msg));
  }

void writeText(const std::filesystem::path& p, std::string_view text) {
  std::filesystem::create_directories(p.parent_path());
  std::ofstream out(p, std::ios::binary);
  if(!out)
    throw std::runtime_error("cannot write " + p.string());
  out.write(text.data(), std::streamsize(text.size()));
  }

uint16_t packRgb565(uint8_t r, uint8_t g, uint8_t b) {
  return uint16_t(((uint32_t(r) >> 3u) << 11u) | ((uint32_t(g) >> 2u) << 5u) | (uint32_t(b) >> 3u));
  }

void writeRampDds(const std::filesystem::path& p) {
  std::filesystem::create_directories(p.parent_path());
  constexpr uint32_t W = 256, H = 8;
  const uint32_t     bx = W / 4, by = H / 4;
  std::vector<uint8_t> buf(128u + size_t(bx) * by * 16u, 0u);
  auto put32 = [&](size_t off, uint32_t v) { std::memcpy(buf.data() + off, &v, 4); };
  std::memcpy(buf.data(), "DDS ", 4);
  put32(4, 124);
  put32(8, 0x00081007u);
  put32(12, H);
  put32(16, W);
  put32(20, bx * by * 16u);
  put32(28, 1);
  put32(76, 32);
  put32(80, 0x4u);
  std::memcpy(buf.data() + 84, "DXT5", 4);
  put32(108, 0x1000u);
  for(uint32_t y = 0; y < by; ++y) {
    for(uint32_t x = 0; x < bx; ++x) {
      const float   t  = float(x) / float(bx - 1u);
      const uint8_t r  = uint8_t(60.f + t * 165.f);
      const uint8_t g  = uint8_t(42.f + t * 115.f);
      const uint8_t b  = uint8_t(24.f + t * 55.f);
      const uint16_t c = packRgb565(r, g, b);
      uint8_t* dst = buf.data() + 128u + (size_t(y) * bx + x) * 16u;
      dst[0] = 255u; dst[1] = 255u;
      dst[8] = uint8_t(c & 0xFFu); dst[9]  = uint8_t(c >> 8u);
      dst[10] = uint8_t(c & 0xFFu); dst[11] = uint8_t(c >> 8u);
      }
    }
  std::ofstream out(p, std::ios::binary);
  if(!out)
    throw std::runtime_error("cannot write " + p.string());
  out.write(reinterpret_cast<const char*>(buf.data()), std::streamsize(buf.size()));
  }

// Reference long loose hairstyle: 640 render strands (128 guides x 16 points, 30 cm long locks)
// rooted in a clean curtain outside the skull sphere so both free swing and capsule collisions are tested.
HairAssetCpu buildLongLooseHair(float tipStiffness) {
  HairAssetCpu cpu;
  cpu.sourceVersion = HairAssetCpu::Version2;
  cpu.materialName  = "HAIR_PHYS_RAMP.TGA";
  cpu.bboxMin       = Tempest::Vec3(-20.f, -35.f, -20.f);
  cpu.bboxMax       = Tempest::Vec3( 20.f,  15.f,  20.f);
  cpu.bboxCenter    = (cpu.bboxMin + cpu.bboxMax) * 0.5f;

  constexpr uint32_t Strands = 640;
  constexpr uint32_t K       = 16;
  HairGroupDesc g;
  g.kind            = HairGroupKind::HairDynamic;
  g.attach          = HairAttachMode::Rigid; // upgraded to GuideSimulated by generateGuides
  g.firstStrand     = 0;
  g.strandCount     = Strands;
  g.firstPoint      = 0;
  g.pointsPerStrand = K;
  g.meanWidthCm     = 0.14f;
  g.meanLengthCm    = 30.f;
  HairAssetCpu::defaultFadeRange(g.kind, g.lodFadeStartM, g.lodFadeEndM);
  cpu.groups.push_back(g);

  const uint16_t tanOct = HairAssetCpu::packOct16(Tempest::Vec3(0.f, -1.f, 0.f));
  const uint16_t nrmOct = HairAssetCpu::packOct16(Tempest::Vec3(-1.f, 0.f, 0.f));
  for(uint32_t s = 0; s < Strands; ++s) {
    // Curtain along Z in [-11..+11] cm at x = -11 cm (just outside the 9.5 cm head sphere), hanging y = +8..-22 cm.
    const float u  = float(s % 64u) / 63.f;
    const float v  = float(s / 64u) / 9.f;
    const float rx = -11.5f - v * 1.8f;
    const float rz = -11.f + u * 22.f;
    for(uint32_t j = 0; j < K; ++j) {
      const float         t  = float(j) / float(K - 1u);
      const Tempest::Vec3 wp(rx, 8.f - 30.f * t, rz);
      const Tempest::Vec3 lp = wp - cpu.bboxCenter;
      HairPointGpu        pt;
      pt.posXY   = HairAssetCpu::packHalf2x16(lp.x, lp.y);
      pt.posZW   = HairAssetCpu::packHalf2x16(lp.z, 0.07f);
      pt.tanVis  = uint32_t(tanOct) | (230u << 16u) | (uint32_t(t * 255.f) << 24u);
      pt.nrmTint = uint32_t(nrmOct) | (uint32_t(90u + (s % 140u)) << 16u) | ((uint32_t(g.kind) & 0x0Fu) << 24u);
      cpu.points.push_back(pt);
      }
    HairStrandMetaGpu m;
    m.randId = uint8_t((s * 73u) & 0xFFu);
    cpu.strands.push_back(m);
    }

  const uint32_t nGuides = HairPhysics::generateGuides(cpu, 128u, tipStiffness);
  require(nGuides == 128u, "reference long loose hair must generate 128 guides");
  return cpu;
  }

struct Fixture {
  std::filesystem::path root;

  Fixture() {
    std::string pat = (std::filesystem::temp_directory_path() / "gothic-hair-phys-XXXXXX").string();
    char*       dir = mkdtemp(pat.data());
    if(dir == nullptr)
      throw std::runtime_error("mkdtemp failed");
    root = dir;
    for(const char* sub : {"game/Data", "game/System", "base", "base-cache", "base-store",
                           "content/materials/hair", "textures"})
      std::filesystem::create_directories(root / sub);

    unsetenv("GOTHIC_DIR");
    unsetenv("OPENGOTHIC_BASE_FINGERPRINT");
    unsetenv("OPENGOTHIC_VIDEOS_FINGERPRINT");
    unsetenv("OPENGOTHIC_CENSUS");
    unsetenv("OPENGOTHIC_HAIR_V2");
    unsetenv("OPENGOTHIC_HAIR_PHYSICS");
    setenv("OPENGOTHIC_GROOM_LOD",  "0.5",                     1);
    setenv("OPENGOTHIC_BASE",       (root / "base").c_str(),       1);
    setenv("OPENGOTHIC_BASE_CACHE", (root / "base-cache").c_str(), 1);
    setenv("OPENGOTHIC_BASE_STORE", (root / "base-store").c_str(), 1);
    setenv("OPENGOTHIC_CONTENT",    (root / "content").c_str(),    1);
    setenv("OPENGOTHIC_TEXTURES",   (root / "textures").c_str(),   1);

    writeRampDds(root / "content/materials/hair/ramp.dds");
    writeText(root / "content/materials/materials.json", R"({
      "HAIR_PHYS_RAMP.TGA": {
        "albedo": "hair/ramp.dds",
        "hair": true,
        "strand": true
      }
    })");
    }

  ~Fixture() {
    std::error_code ec;
    std::filesystem::remove_all(root, ec);
    }
  };

constexpr uint32_t FrameW = 320, FrameH = 240;

void stepFrames(Tempest::Device& device, Renderer& renderer, WorldView& view, Camera& camera,
                platform::Services& services, Tempest::Attachment& frame, uint32_t& step,
                uint32_t count, uint64_t dtMs = 16) {
  for(uint32_t i = 0; i < count; ++i) {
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
    }
  }

Tempest::Pixmap readShot(Tempest::Device& device, Tempest::Attachment& frame) {
  auto pixels = device.readPixels(frame);
  if(pixels.format() != Tempest::TextureFormat::RGBA8)
    pixels = Tempest::Pixmap(pixels, Tempest::TextureFormat::RGBA8);
  return pixels;
  }

float capsuleDist(const Tempest::Vec3& p, const HairCapsuleGpu& cap) {
  const Tempest::Vec3 a(cap.aRadius.x, cap.aRadius.y, cap.aRadius.z);
  const Tempest::Vec3 b(cap.bPad.x, cap.bPad.y, cap.bPad.z);
  const Tempest::Vec3 ab  = b - a;
  const float         ab2 = ab.quadLength();
  const float         t   = (ab2 > 1e-6f) ? std::clamp(Tempest::Vec3::dotProduct(p - a, ab) / ab2, 0.f, 1.f) : 0.f;
  return (p - (a + ab * t)).length() - cap.aRadius.w;
  }

float foregroundColCentroid(const Tempest::Pixmap& bg, const Tempest::Pixmap& shot, size_t& outPixels) {
  const auto* pb = reinterpret_cast<const uint8_t*>(bg.data());
  const auto* ps = reinterpret_cast<const uint8_t*>(shot.data());
  double colSum = 0.0;
  size_t count  = 0;
  for(uint32_t y = 8; y < FrameH - 8; ++y) {
    for(uint32_t x = 8; x < FrameW - 8; ++x) {
      const size_t off = (size_t(y) * bg.w() + x) * 4u;
      const int    d   = std::abs(int(ps[off + 0]) - int(pb[off + 0])) +
                         std::abs(int(ps[off + 1]) - int(pb[off + 1])) +
                         std::abs(int(ps[off + 2]) - int(pb[off + 2]));
      if(d > 36) {
        colSum += double(x);
        ++count;
        }
      }
    }
  outPixels = count;
  return count > 0 ? float(colSum / double(count)) : -1.f;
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
  Resources          resources(device, Resources::Audio::Off);
  platform::Services services(fixture.root / "game");
  require(Resources::selectedBaseFingerprint().empty(), "no Gothic base must be selected");

  const HairAssetCpu cpu = buildLongLooseHair(0.04f);

  // Build 6 humanoid capsules from a standard BIP01 SkeletonProfile.
  const std::vector<std::string> boneNames = {
    "BIP01", "BIP01 PELVIS", "BIP01 SPINE1", "BIP01 SPINE2", "BIP01 NECK", "BIP01 HEAD",
    "BIP01 L CLAVICLE", "BIP01 L UPPERARM", "BIP01 R CLAVICLE", "BIP01 R UPPERARM"
    };
  const SkeletonProfile prof = SkeletonProfile::detect(boneNames);
  const std::vector<Tempest::Vec3> bonePos = {
    {0, 0, 0}, {0, 95, 0}, {0, 118, 0}, {0, 138, 0}, {0, 152, 0}, {0, 165, 0},
    {0, 146, -8}, {0, 142, -20}, {0, 146, 8}, {0, 142, 20}
    };
  auto boneMat = [&](size_t id) {
    auto m = Tempest::Matrix4x4::mkIdentity();
    if(id < bonePos.size())
      m.translate(bonePos[id]);
    return m;
    };
  HairCapsuleGpu caps[HairSimParamsGpu::MaxCapsules];
  const uint32_t nCaps = HairPhysics::buildCapsules(prof, boneMat, boneMat(5), Tempest::Vec3(0.f, 2.f, 0.f), 0.f, 0.f, caps);
  require(nCaps == 6u, "6 humanoid capsules built from BIP01 SkeletonProfile");

  {
    WorldView view(std::pair{Tempest::Vec3{-4000.f, -2000.f, -4000.f}, Tempest::Vec3{4000.f, 2000.f, 4000.f}}, "HAIR.ZEN");
    Camera camera;
    camera.setViewport(FrameW, FrameH);
    camera.setAngles({0.f, 0.f});
    camera.setPosition({-95.f, -8.f, 0.f});
    services.game.view = &view;
    services.game.cam  = &camera;

    Renderer renderer;
    renderer.onWorldChanged();
    auto frame = device.attachment(Tempest::TextureFormat::RGBA8, FrameW, FrameH);
    uint32_t step = 0;

    // Background reference frame.
    stepFrames(device, renderer, view, camera, services, frame, step, 4);
    const auto bg = readShot(device, frame);

    const auto asset = HairAsset::fromCpu(cpu);
    require(asset != nullptr && asset->hasGuides() && asset->guideCount() == 128u, "HairAsset with 128 guides created");

    auto item = view.addHair(asset.get());
    require(!item.isEmpty() && item.hasGuides() && item.guideStateBuffer() != nullptr,
            "HairRenderer::Item owns persistent GPU guideState buffer");
    item.setObjMatrix(Tempest::Matrix4x4::mkIdentity());
    item.setPhysicsCapsules(caps, nCaps);

    const size_t totalPts = asset->guidePointCount();
    std::vector<Tempest::Vec4> state(totalPts * 3u);
    auto readGuideState = [&]() {
      device.waitIdle();
      device.readBytes(*item.guideStateBuffer(), state.data(), state.size() * sizeof(Tempest::Vec4));
      };

    // 1. Frame 0 RESET: all 2,048 guide points initialized exactly to rest pose.
    view.hairRenderer()->setWindOverride(Tempest::Vec3(0.f));
    stepFrames(device, renderer, view, camera, services, frame, step, 1);
    readGuideState();
    float maxResetErr = 0.f;
    for(size_t i = 0; i < totalPts; ++i) {
      const Tempest::Vec3 cur(state[i].x, state[i].y, state[i].z);
      const Tempest::Vec3 rst(cpu.guidePoints[i].x, cpu.guidePoints[i].y, cpu.guidePoints[i].z);
      maxResetErr = std::max(maxResetErr, (cur - rst).length());
      }
    std::cout << "reset: maxErrCm=" << maxResetErr << '\n';
    require(maxResetErr < 1e-3f, "frame 0 RESET must place all 2,048 guide points exactly at rest");

    // 2. Calm settle (16 frames) + capture calm visual.
    stepFrames(device, renderer, view, camera, services, frame, step, 16);
    const auto shotCalm = readShot(device, frame);
    size_t     pxCalm   = 0;
    const float colCalm = foregroundColCentroid(bg, shotCalm, pxCalm);
    readGuideState();
    double calmTipZ = 0.0;
    for(const auto& gd : cpu.guides)
      calmTipZ += double(state[gd.firstPoint + gd.pointCount - 1u].z);
    calmTipZ /= double(cpu.guides.size());

    // 3. Strong crosswind (8 m/s along +Z, 60 frames = ~1 s): verify segment length preservation (< 0.1%),
    //    tip deflection in +Z, and rendered horizontal centroid shift.
    view.hairRenderer()->setWindOverride(Tempest::Vec3(0.f, 0.f, 8.f));
    stepFrames(device, renderer, view, camera, services, frame, step, 60);
    const auto shotWind = readShot(device, frame);
    size_t     pxWind   = 0;
    const float colWind = foregroundColCentroid(bg, shotWind, pxWind);
    readGuideState();

    double windTipZ     = 0.0;
    float  maxLenErrPct = 0.f;
    float  minCapClear  = 1e9f;
    bool   allFinite    = true;
    for(const auto& gd : cpu.guides) {
      for(uint32_t j = 0; j < gd.pointCount; ++j) {
        const size_t        idx = gd.firstPoint + j;
        const Tempest::Vec3 p(state[idx].x, state[idx].y, state[idx].z);
        if(!std::isfinite(p.x) || !std::isfinite(p.y) || !std::isfinite(p.z))
          allFinite = false;
        if(j > 0) {
          const Tempest::Vec3 prev(state[idx - 1u].x, state[idx - 1u].y, state[idx - 1u].z);
          const Tempest::Vec3 rCur(cpu.guidePoints[idx].x, cpu.guidePoints[idx].y, cpu.guidePoints[idx].z);
          const Tempest::Vec3 rPrv(cpu.guidePoints[idx - 1u].x, cpu.guidePoints[idx - 1u].y, cpu.guidePoints[idx - 1u].z);
          const float         restL = (rCur - rPrv).length();
          const float         simL  = (p - prev).length();
          if(restL > 1e-4f)
            maxLenErrPct = std::max(maxLenErrPct, std::abs(simL - restL) / restL * 100.f);
          for(uint32_t c = 0; c < nCaps; ++c)
            minCapClear = std::min(minCapClear, capsuleDist(p, caps[c]));
          }
        }
      windTipZ += double(state[gd.firstPoint + gd.pointCount - 1u].z);
      }
    windTipZ /= double(cpu.guides.size());
    const double tipShiftZ = windTipZ - calmTipZ;
    std::cout << "crosswind(8m/s +Z): tipShiftZ=" << tipShiftZ
              << "cm maxLenErrPct=" << maxLenErrPct
              << "% minCapClearCm=" << minCapClear
              << " colCalm=" << colCalm << " colWind=" << colWind
              << " pxCalm=" << pxCalm << " pxWind=" << pxWind << '\n';
    require(allFinite, "all simulated guide positions must remain finite");
    require(maxLenErrPct < 0.1f, "FTL must preserve segment lengths within < 0.1% under 8 m/s wind");
    require(minCapClear >= -0.02f, "no guide point may penetrate any of the 6 capsules");
    require(tipShiftZ > 3.0, "8 m/s +Z crosswind must deflect 30 cm hair tips > 3 cm in +Z");
    require(pxCalm > 300 && pxWind > 300, "long loose hair clearly visible in both calm and wind shots");
    require(std::abs(colWind - colCalm) > 5.f, "crosswind must visibly shift rendered hair horizontally on screen");

    // 4. Wind pushing long locks directly into the torso/chest/neck/shoulders (+8 m/s along +X):
    //    verify zero capsule penetration across all 2,048 points x 6 capsules!
    view.hairRenderer()->setWindOverride(Tempest::Vec3(8.f, 0.f, 0.f));
    stepFrames(device, renderer, view, camera, services, frame, step, 24);
    const auto shotTorso = readShot(device, frame);
    readGuideState();
    float minTorsoClear = 1e9f;
    bool  torsoFinite   = true;
    for(const auto& gd : cpu.guides) {
      for(uint32_t j = 1; j < gd.pointCount; ++j) {
        const size_t        idx = gd.firstPoint + j;
        const Tempest::Vec3 p(state[idx].x, state[idx].y, state[idx].z);
        if(!std::isfinite(p.x) || !std::isfinite(p.y) || !std::isfinite(p.z))
          torsoFinite = false;
        for(uint32_t c = 0; c < nCaps; ++c)
          minTorsoClear = std::min(minTorsoClear, capsuleDist(p, caps[c]));
        }
      }
    std::cout << "torso_wind(8m/s +X): minCapClearCm=" << minTorsoClear << '\n';
    require(torsoFinite, "torso collision simulation must stay finite");
    require(minTorsoClear >= -0.05f, "no visible penetration (<0.5 mm) into 6 humanoid capsules when wind blows hair into chest/shoulders");

    // 5. dt = 0.2 s spike stability check (must clamp to 1/30 s, remain finite & bounded).
    stepFrames(device, renderer, view, camera, services, frame, step, 3, 200);
    readGuideState();
    bool spikeOk = true;
    for(size_t i = 0; i < totalPts; ++i) {
      const Tempest::Vec3 p(state[i].x, state[i].y, state[i].z);
      if(!std::isfinite(p.x) || !std::isfinite(p.y) || !std::isfinite(p.z) || p.length() > 80.f)
        spikeOk = false;
      }
    require(spikeOk, "dt=0.2s spike must remain finite and bounded");

    // 6. 10 m instant teleport (+1000 cm X) -> automatic RESET to exact rest pose, zero explosion!
    auto jumped = Tempest::Matrix4x4::mkIdentity();
    jumped.translate(Tempest::Vec3(1000.f, 0.f, 0.f));
    item.setObjMatrix(jumped);
    camera.setPosition({905.f, -8.f, 0.f});
    stepFrames(device, renderer, view, camera, services, frame, step, 1);
    readGuideState();
    float maxTpErr = 0.f;
    for(size_t i = 0; i < totalPts; ++i) {
      const Tempest::Vec3 cur(state[i].x, state[i].y, state[i].z);
      const Tempest::Vec3 rst(cpu.guidePoints[i].x, cpu.guidePoints[i].y, cpu.guidePoints[i].z);
      maxTpErr = std::max(maxTpErr, (cur - rst).length());
      }
    std::cout << "teleport(10m): maxErrCm=" << maxTpErr << '\n';
    require(maxTpErr < 1e-3f, "10 m teleport must trigger RESET back to exact rest pose");

    // 7. Tier 0 (< 6 m) -> Tier 1 (10 m) -> Tier 2 (20 m: 0 dispatches / 0 ms GPU) -> clean wake.
    const auto stT0 = view.hairRenderer()->stats();
    require(stT0.simTier0 == 1 && stT0.simInstances == 1 && stT0.simGuides == 128, "0.95 m runs Tier 0 (128 guides)");

    camera.setPosition({0.f, -8.f, 0.f}); // 10 m away from x=1000
    stepFrames(device, renderer, view, camera, services, frame, step, 1);
    const auto stT1 = view.hairRenderer()->stats();
    require(stT1.simTier1 == 1 && stT1.simInstances == 1 && stT1.simGuides == 128, "10 m runs Tier 1 (2 substeps)");

    camera.setPosition({-1000.f, -8.f, 0.f}); // 20 m away from x=1000
    stepFrames(device, renderer, view, camera, services, frame, step, 1);
    const auto stT2 = view.hairRenderer()->stats();
    std::cout << "tiers: T0_inst=" << stT0.simInstances << " T1_inst=" << stT1.simInstances
              << " T2_inst=" << stT2.simInstances << " T2_guides=" << stT2.simGuides << '\n';
    require(stT2.simTier2 == 1 && stT2.simInstances == 0 && stT2.simGuides == 0,
            "Tier 2 (>15 m) must issue 0 compute dispatches (0 ms GPU)");

    if(!outDir.empty()) {
      std::filesystem::create_directories(outDir);
      saveStrip(outDir / "hair_physics_strip.png", {bg, shotCalm, shotWind, shotTorso});
      }

    item.reset();
    require(view.hairRenderer()->empty(), "HairRenderer empty after Item::reset()");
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
        throw std::runtime_error("usage: gothic-hair-physics-test [--out <dir>]");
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
    std::cout << "{\"test\":\"hair_physics\",\"passed\":true,\"assertions\":" << assertions << "}\n";
    return 0;
    }
  catch(const std::exception& error) {
    std::cerr << "hair physics test failed: " << error.what() << '\n';
    return 1;
    }
  }
