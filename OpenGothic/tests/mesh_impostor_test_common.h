#pragma once

#include "graphics/visualobjects.h"

#include <Tempest/Vec>

#include <array>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

class Camera;
class Renderer;
class WorldView;

namespace platform {
struct Services;
}

namespace Tempest {
class Attachment;
class Device;
class Pixmap;
}

namespace mesh_impostor_test {

extern size_t assertions;

void require(bool condition, const std::string& message);
void textFile(const std::filesystem::path& path, std::string_view text);
void word(std::vector<uint8_t>& out, uint32_t value);
void real(std::vector<uint8_t>& out, float value);

void writeDxt5Dds(const std::filesystem::path& path, uint32_t width, uint32_t height, uint32_t mipCount,
                  uint8_t r, uint8_t g, uint8_t b, uint8_t a);
void writeDxt1Dds(const std::filesystem::path& path, uint32_t width, uint32_t height,
                  uint8_t r, uint8_t g, uint8_t b);
void writePatternedHeightOrmDds(const std::filesystem::path& path, uint32_t size);
void writePatternedAlphaDds(const std::filesystem::path& path, uint32_t size);
void writeMultiMipAlphaDds(const std::filesystem::path& path, uint32_t size);
void writeHardCubeGlb(const std::filesystem::path& path, std::string_view matName, uint16_t gridN);
void writeGridGlb(const std::filesystem::path& path, std::string_view matName, uint16_t side,
                  std::string_view alphaMode = "OPAQUE");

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

  Fixture();
  ~Fixture();

  void setMeshes(std::string_view json) const;
  void mount() const;
  };

struct GpuTestContext {
  const Fixture&       fx;
  Tempest::Device&     device;
  platform::Services&  services;
  WorldView&           view;
  Camera&              camera;
  Renderer&            renderer;
  Tempest::Attachment& frame;
  uint32_t&            step;
  uint64_t             savedTicks;
  };

Tempest::Pixmap drawFrames(GpuTestContext& ctx, VisualObjects::BenchImpostors mode, Tempest::Vec3 camPos);
int greenExcess(const Tempest::Pixmap& p, uint32_t lo, uint32_t hi);
int woodPixCount(const Tempest::Pixmap& p, uint32_t lo, uint32_t hi);
std::array<int, 3> centerRgb(const Tempest::Pixmap& p);
double imageMae(const Tempest::Pixmap& a, const Tempest::Pixmap& b,
                uint32_t x0, uint32_t y0, uint32_t x1, uint32_t y1, int& maxDiffOut);
uint16_t fp16FromFloat(float v);
float fp16ToFloat(uint16_t h);
bool fp16IsFinite(uint16_t h);
uint32_t encodeOctaNormal(Tempest::Vec3 n);

void runCpuTests(const Fixture& fx);
void runSwitchCheck(const Fixture& fx, std::string_view mode);
void runGpuVisBufferTests(GpuTestContext& ctx);
void runGpuAtestTests(GpuTestContext& ctx);
void runGpuGiAmbientTests(GpuTestContext& ctx);
void runGpuGiAllocTests(GpuTestContext& ctx);
void runGpuReflVsmTests(GpuTestContext& ctx);
void runGpuBatchTests(GpuTestContext& ctx);
void runGpuBvhAndDispMatTests(const Fixture& fx, Tempest::Device& device);

}
