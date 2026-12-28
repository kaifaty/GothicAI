#pragma once

#include "replication.h"
#include "islandservices.h"
#include "islandview.h"
#include "islandworld.h"
#include "camera.h"
#include "graphics/mesh/protomesh.h"
#include "graphics/renderer.h"
#include "resources.h"

#include <Tempest/Fence>
#include <Tempest/Pixmap>
#if defined(__APPLE__)
#include <Tempest/MetalApi>
#else
#include <Tempest/VulkanApi>
#endif

#include <chrono>
#include <cmath>
#include <cstdlib>
#include <thread>

// One device and one island scene per guest. Only accepted snapshots move the
// two meshes. Camera placement is fixed so their independent stops are visible.
class IslandNetworkView final {
  public:
    IslandNetworkView(int index,const char* shots)
      : folder(std::filesystem::path(shots)/std::to_string(index)) {
      std::filesystem::create_directories(folder);
      services.physics = &world.physics();
      services.view = &scene.view();
      services.cam = &camera;
      renderer.onWorldChanged();
      camera.setViewport(640,480);
      const auto& start = world.start();
      const float yaw = start.yaw*3.14159265f/180.f;
      const Tempest::Vec3 ahead(std::cos(yaw),0,std::sin(yaw));
      const Tempest::Vec3 side(-ahead.z,0,ahead.x);
      const auto center = start.feet+ahead*270.f+side*95.f;
      auto state = camera.saveState();
      state.origin = center+ahead*(index==0 ? -680.f : 680.f)+Tempest::Vec3(0,320,0);
      state.target = state.interTarget = center+Tempest::Vec3(0,100,0);
      state.angles = {std::atan2(220.f,680.f)*57.29578f,start.yaw+(index==0 ? 0.f : 180.f),0};
      camera.setSaveState(state);
      camera.markCut();
      if(const char* limit = std::getenv("GQ_OFFSCREEN_FPS"))
        interval = std::chrono::microseconds(1000000/std::max(1,std::atoi(limit)));
      }

    ~IslandNetworkView() {
      device.waitIdle();
      }

    void draw(std::span<const Jivat::Network::Pose> poses,int tick) {
      // Hold the last published transforms during baseline recovery.
      if(!poses.empty()) {
        if(poses.size()!=2 || poses[0].id.raw!=1 || poses[1].id.raw!=2)
          throw std::runtime_error("Expected both island players during capture");
        scene.setHero(body(poses[0]));
        other.setObjMatrix(body(poses[1]));
        }
      else if(frameNo==0)
        throw std::runtime_error("Missing initial view");
      if(frameNo==0)
        for(int i=0;i<16;++i)
          render(16);
      render(50);
      auto pixels = device.readPixels(frame);
      if(pixels.format()!=Tempest::TextureFormat::RGBA8)
        pixels = Tempest::Pixmap(pixels,Tempest::TextureFormat::RGBA8);
      const auto file = folder/(std::to_string(tick)+".png");
      pixels.save(file.string().c_str());
      if(!std::filesystem::is_regular_file(file))
        throw std::runtime_error("Could not save client view");
      }

  private:
    static island::DataDir folders() {
      island::DataDir data{ISLAND_DATA_DIR};
      island::useIslandFolders(data);
      return data;
      }

    static Tempest::Matrix4x4 body(const Jivat::Network::Pose& pose) {
      auto m = Tempest::Matrix4x4::mkIdentity();
      m.translate(float(pose.x),float(pose.y),float(pose.z));
      m.rotateOY(-float(pose.yaw));
      return m;
      }

    void render(uint64_t dt) {
      std::this_thread::sleep_until(nextFrame);
      nextFrame = std::chrono::steady_clock::now()+interval;
      const auto id = uint8_t(frameNo++%Resources::MaxFramesInFlight);
      services.tick(dt);
      scene.updateLandscape(camera,world.start().feet);
      Resources::resetRecycled(id);
      Tempest::CommandBuffer cmd;
      {
      auto enc = cmd.startEncoding(device);
      renderer.draw(frame,enc,id,scene.view(),camera);
      }
      device.submit(cmd).wait();
      }

    const std::filesystem::path folder;
    const island::DataDir data = folders();
    island::Arguments args{data.root};
#if defined(__APPLE__)
    Tempest::MetalApi api;
#else
    Tempest::VulkanApi api;
#endif
    Tempest::Device device{api};
    Resources resources{device,Resources::Audio::Off};
    island::Options options{data.root};
    island::Services services;
    Shaders shaders;
    island::World world{data};
    island::View scene{world};
    std::unique_ptr<ProtoMesh> second = island::capsuleMesh({30,132,232,255});
    MeshObjects::Mesh other = scene.view().addStaticView(second.get(),false);
    Camera camera;
    Renderer renderer;
    Tempest::Attachment frame = device.attachment(Tempest::TextureFormat::RGBA8,640,480);
    uint32_t frameNo = 0;
    std::chrono::microseconds interval{};
    std::chrono::steady_clock::time_point nextFrame{};
};
