#pragma once

#include "hairformat.h"

#include <Tempest/StorageBuffer>
#include <Tempest/Texture2d>

#include <filesystem>
#include <memory>
#include <string>
#include <vector>

struct GltfHeadMesh;
class ProtoMesh;

// Shared read-only GPU hair asset (Phase H0: one VRAM copy per hairstyle, shared across any number of NPCs).
// Holds compact 16 B/point and 8 B/strand SSBOs, color ramp texture, optional LOD3 Cap Mesh, and Phase H1 skin triangles.
class HairAsset final {
  public:
    HairAsset() = default;
    ~HairAsset();
    HairAsset(HairAsset&&) noexcept = default;
    HairAsset& operator=(HairAsset&&) noexcept = default;
    HairAsset(const HairAsset&) = delete;
    HairAsset& operator=(const HairAsset&) = delete;

    static std::unique_ptr<HairAsset> load(const std::filesystem::path& path,
                                           float share = 1.f,
                                           const Tempest::Texture2d* rampOverride = nullptr,
                                           std::unique_ptr<ProtoMesh> capOverride = nullptr,
                                           const GltfHeadMesh* headForAutoBind = nullptr);
    static std::unique_ptr<HairAsset> fromCpu(const HairAssetCpu& cpu,
                                              const Tempest::Texture2d* ramp = nullptr,
                                              std::unique_ptr<ProtoMesh> cap = nullptr);

    const Tempest::StorageBuffer&     pointsBuffer()     const { return pointsSsbo; }
    const Tempest::StorageBuffer&     strandsBuffer()    const { return strandsSsbo; }
    const Tempest::StorageBuffer&     guideDescsBuffer() const { return guideDescsSsbo; }
    const Tempest::StorageBuffer&     guideRestBuffer()  const { return guideRestSsbo; }
    const Tempest::Texture2d&         rampTexture()      const;
    const ProtoMesh*                  capMesh()          const { return cap.get(); }

    const std::vector<HairGroupDesc>& groups()           const { return groupList; }
    const std::vector<HairSkinTri>&   skinTris()         const { return skinTriList; }
    bool                              hasSkinAttach()    const { return !skinTriList.empty(); }
    bool                              hasGuides()        const { return guideCountVal > 0 && guidePointCountVal > 0; }
    uint32_t                          guideCount()       const { return guideCountVal; }
    uint32_t                          guidePointCount()  const { return guidePointCountVal; }
    const Tempest::Vec3&              bboxMin()       const { return boundsMin; }
    const Tempest::Vec3&              bboxMax()       const { return boundsMax; }
    const Tempest::Vec3&              bboxCenter()    const { return boundsCenter; }
    float                             bboxRadius()    const { return boundsRadius; }
    uint32_t                          sourceVersion() const { return version; }
    size_t                            gpuByteSize()   const { return gpuBytes; }
    size_t                            totalStrands()  const { return strandTotal; }
    size_t                            totalPoints()   const { return pointTotal; }
    const std::string&                materialName()  const { return matName; }

  private:
    Tempest::StorageBuffer     pointsSsbo;
    Tempest::StorageBuffer     strandsSsbo;
    Tempest::StorageBuffer     guideDescsSsbo;
    Tempest::StorageBuffer     guideRestSsbo;
    const Tempest::Texture2d*  rampTex            = nullptr;
    std::unique_ptr<ProtoMesh> cap;
    std::vector<HairGroupDesc> groupList;
    std::vector<HairSkinTri>   skinTriList;
    std::string                matName;
    Tempest::Vec3              boundsMin          = Tempest::Vec3(0);
    Tempest::Vec3              boundsMax          = Tempest::Vec3(0);
    Tempest::Vec3              boundsCenter       = Tempest::Vec3(0);
    float                      boundsRadius       = 0.f;
    uint32_t                   version            = 0;
    uint32_t                   guideCountVal      = 0;
    uint32_t                   guidePointCountVal = 0;
    size_t                     gpuBytes           = 0;
    size_t                     strandTotal        = 0;
    size_t                     pointTotal         = 0;
  };
