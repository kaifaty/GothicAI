#pragma once

#include <Tempest/Vec>

#include <cstdint>
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

// Pure platform data model & strict JSON loader for Projected PBR World Decals (Step D5).
// Reads content/worlds/<WORLD>/decals.d/*.json atomically per file.
class WorldDecalData final {
  public:
    enum class Preset : uint8_t {
      Custom = 0,
      Damp   = 1,
      Grime  = 2,
      Soot   = 3,
      Moss   = 4,
      Mud    = 5,
      Wear   = 6,
      Puddle = 7,
      };

    enum class BlendMode : uint8_t {
      Blend = 0, // alpha-covered PBR layer (albedo + ORM + normal)
      Stain = 1, // multiplicative albedo tint/darkening + ORM + normal
      };

    struct Decal {
      std::string   id;
      Preset        preset         = Preset::Damp;
      BlendMode     mode           = BlendMode::Stain;
      Tempest::Vec3 pos            = {};
      Tempest::Vec3 normal         = {0.f, 1.f, 0.f};
      Tempest::Vec3 dir            = {1.f, 0.f, 0.f};
      Tempest::Vec3 halfSize       = {80.f, 40.f, 80.f}; // (halfU, halfDepthV, halfW) in world cm
      Tempest::Vec3 tint           = {1.f, 1.f, 1.f};
      float         opacity        = 0.85f;
      float         roughness      = 0.50f;
      float         ao             = 0.85f;
      float         metallic       = 0.f;
      float         ormWeight      = 1.f;
      float         normalStrength = 0.5f;
      float         flattenNormal  = 0.f;  // blends surface normal toward projection axis (e.g. puddle)
      float         angleFade      = 0.35f; // dot(N_surf, N_proj) fade midpoint (0..0.95)
      float         fadeDistCm     = 6000.f;
      int32_t       sortOrder      = 0;
      uint32_t      seed           = 0;
      // Optional custom PBR textures (validated relative paths under content/materials/ or content/decals/).
      std::string   albedoPath;
      std::string   normalPath;
      std::string   ormPath;

      bool hasCustomTextures() const {
        return !albedoPath.empty() || !normalPath.empty() || !ormPath.empty();
        }
      };

    static constexpr uint32_t CurrentVersion = 1;
    static constexpr size_t   MaxDecalsPerWorld = 8192;

    static bool parsePreset(std::string_view name, Preset& out);
    static const char* presetName(Preset preset);
    static void applyPresetDefaults(Preset preset, Decal& out);

    // Builds an orthonormal projection frame (axisU, axisV=normal, axisW) scaled by halfSize.
    static void buildBasis(const Decal& d,
                           Tempest::Vec3& axisU,
                           Tempest::Vec3& axisV,
                           Tempest::Vec3& axisW);

    static bool validateRelativeTexturePath(std::string_view rel, std::string& error);
    static bool parseJson(std::string_view text,
                          std::vector<Decal>& out,
                          std::string& error);
    static bool parseFile(const std::filesystem::path& file,
                          std::vector<Decal>& out,
                          std::string& error);
    static void sortDecals(std::vector<Decal>& list);

    // Loads all *.json files from each <worldDir>/decals.d in sorted order (atomic per file).
    static std::vector<Decal> loadWorldDecals(const std::vector<std::filesystem::path>& worldDirs);
  };
