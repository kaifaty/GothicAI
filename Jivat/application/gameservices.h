#pragma once

#include "../common/gameservices.h"
#include "camerapresets.h"
#include "commandline.h"
#include "settings.h"

#include <array>
#include <filesystem>
#include <string>

class GameScene;

namespace application {

// Construct before Resources so it indexes only standalone content.
class Arguments final {
  public:
    explicit Arguments(const std::filesystem::path& gameDir);

  private:
    std::string               path;
    std::array<const char*,3> argv;
    CommandLine               cmd;
  };

// Settings need Resources and must outlive the scene and renderer.
class Options final {
  public:
    explicit Options(const std::filesystem::path& root);

  private:
    Settings settings;
  };

class Services final : public GameServices, private CameraPresets {
  public:
    Services();

    World*                  world()                   override { return nullptr; }
    WorldView*              worldView()         const override;
    const BloodDecalSource* bloodDecalSource()  const override { return nullptr; }
    Npc*                    player()                  override { return nullptr; }
    const CameraTarget*     cameraTarget()            override { return nullptr; }
    Camera*                 camera()                  override;
    void                    cameraProjection(Tempest::Matrix4x4&) override {}
    bool                    cameraShake(Tempest::Vec3&) override { return false; }
    bool                    isPause()           const override { return false; }

    int64_t                 worldTime()         const override;
    uint64_t                worldTickCount()    const override;
    DynamicWorld*           physicsWorld()      const override { return nullptr; }

    const VisualFx*         loadVisualFx(std::string_view) override { return nullptr; }
    const ParticleFx*       loadParticleFx(std::string_view, bool) override { return nullptr; }
    const ParticleFx*       loadParticleFx(const ParticleFx*, const VisualFx::Key*) override { return nullptr; }
    const Def::SoundEffect& soundEffect(std::string_view) const override { return sound; }
    const CameraPresets&    cameraDefinitions() const override { return *this; }

  private:
    friend class SceneBinding;
    GameScene*       game = nullptr;
    Def::SoundEffect sound{};
    Def::Camera      preset{};

    // The free camera has no mode-specific presets.
    const Def::Camera& dialogCam()    const override { return preset; }
    const Def::Camera& inventoryCam() const override { return preset; }
    const Def::Camera& stdCam()       const override { return preset; }
    const Def::Camera& fpCam()        const override { return preset; }
    const Def::Camera& backCam()      const override { return preset; }
    const Def::Camera& meleeCam()     const override { return preset; }
    const Def::Camera& rangeCam()     const override { return preset; }
    const Def::Camera& mageCam()      const override { return preset; }
    const Def::Camera& deathCam()     const override { return preset; }
    const Def::Camera& swimCam()      const override { return preset; }
    const Def::Camera& diveCam()      const override { return preset; }
    const Def::Camera& fallCam()      const override { return preset; }
    const Def::Camera& mobsiCam(std::string_view, std::string_view) const override { return preset; }
  };

// Bind after GameScene construction and before creating the window. A full
// reload can replace the FreeScene inside GameScene while the window stays open.
class SceneBinding final {
  public:
    SceneBinding(Services& services, GameScene& game);
    SceneBinding(const SceneBinding&) = delete;
    SceneBinding& operator=(const SceneBinding&) = delete;
    ~SceneBinding();

  private:
    Services& services;
  };

}
