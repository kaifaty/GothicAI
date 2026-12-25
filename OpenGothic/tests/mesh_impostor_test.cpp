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

#include "mesh_impostor_test_common.h"

#include "camera.h"
#include "gameservices.h"
#include "platform_services.h"
#include "resources.h"
#include "graphics/mesh/protomesh.h"
#include "graphics/renderer.h"
#include "graphics/visualobjects.h"
#include "graphics/worldview.h"

#include <Tempest/Attachment>
#include <Tempest/CommandBuffer>
#include <Tempest/Device>
#include <Tempest/Fence>
#include <Tempest/Matrix4x4>
#include <Tempest/Pixmap>
#include <Tempest/Vec>
#if defined(__APPLE__)
#include <Tempest/MetalApi>
#else
#include <Tempest/VulkanApi>
#endif

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <exception>
#include <filesystem>
#include <iostream>
#include <string>
#include <string_view>
#include <utility>

namespace {

using namespace mesh_impostor_test;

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
  GpuTestContext ctx{fx, device, services, view, camera, renderer, frame, step, 0};

  // Close camera: Off draws 3D .clod (wood brown); Force switches the .clod object to the green impostor atlas.
  const auto img3d    = drawFrames(ctx, VisualObjects::BenchImpostors::Off,   {0.f, 100.f, 400.f});
  const auto imgForce = drawFrames(ctx, VisualObjects::BenchImpostors::Force, {0.f, 100.f, 400.f});
  // Far camera (z=1600 -> ~34 px < 48 px): Auto transitions automatically to green impostor, then back to 3D close up.
  const auto imgFar   = drawFrames(ctx, VisualObjects::BenchImpostors::Auto, {0.f, 100.f, 1600.f});
  const auto imgBack  = drawFrames(ctx, VisualObjects::BenchImpostors::Auto, {0.f, 100.f, 400.f});

  // Check green dominance inside the central 96x96 window covering the prop (wood 180,120,70 vs atlas 40,210,80).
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

  ctx.savedTicks = services.game.ticks;
  runGpuVisBufferTests(ctx);
  runGpuAtestTests(ctx);
  runGpuGiAmbientTests(ctx);
  runGpuGiAllocTests(ctx);
  runGpuReflVsmTests(ctx);
  runGpuBatchTests(ctx);

  // Also verify standalone GLB (no .clod) switches cleanly between 3D and impostor on GPU.
  item = view.addStaticView("OWN_STANDALONE.3DS");
  item.setObjMatrix(Tempest::Matrix4x4::mkIdentity());
  const auto s3d    = drawFrames(ctx, VisualObjects::BenchImpostors::Off,   {0.f, 100.f, 400.f});
  const auto sForce = drawFrames(ctx, VisualObjects::BenchImpostors::Force, {0.f, 100.f, 400.f});
  const auto sFar   = drawFrames(ctx, VisualObjects::BenchImpostors::Auto,  {0.f, 100.f, 1600.f});
  const auto sBack  = drawFrames(ctx, VisualObjects::BenchImpostors::Auto,  {0.f, 100.f, 400.f});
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

  runGpuBvhAndDispMatTests(fx, device);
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
    mesh_impostor_test::Fixture fx;
    platform::Arguments arguments(fx.root / "game");
    if(!switchMode.empty()) {
      mesh_impostor_test::runSwitchCheck(fx, switchMode);
      std::cout << "gothic-mesh-impostor-test (" << switchMode << "): OK ("
                << mesh_impostor_test::assertions << " assertions)\n";
      return 0;
      }
    mesh_impostor_test::runCpuTests(fx);
    if(gpu)
      runGpuTest(fx);
    std::cout << "gothic-mesh-impostor-test: OK (" << mesh_impostor_test::assertions << " assertions"
              << (gpu ? ", +GPU" : "") << ")\n";
    return 0;
    }
  catch(const std::exception& error) {
    std::cerr << "gothic-mesh-impostor-test: FAILED: " << error.what() << "\n";
    return 1;
    }
  }
