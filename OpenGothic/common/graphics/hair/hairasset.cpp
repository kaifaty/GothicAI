#include "hairasset.h"
#include "hairskin.h"

#include "gltfmesh.h"
#include "graphics/mesh/protomesh.h"
#include "graphics/mesh/submesh/packedmesh.h"
#include "resources.h"

#include <Tempest/Device>
#include <Tempest/Log>

#include <stdexcept>

HairAsset::~HairAsset() = default;

const Tempest::Texture2d& HairAsset::rampTexture() const {
  return rampTex != nullptr ? *rampTex : Resources::fallbackTexture();
  }

std::unique_ptr<HairAsset> HairAsset::fromCpu(const HairAssetCpu& cpu,
                                              const Tempest::Texture2d* ramp,
                                              std::unique_ptr<ProtoMesh> cap) {
  if(cpu.points.empty() || cpu.strands.empty() || cpu.groups.empty())
    throw std::runtime_error("HairAsset::fromCpu received empty groom");

  auto asset = std::make_unique<HairAsset>();
  auto& device = Resources::device();

  asset->pointsSsbo  = device.ssbo(cpu.points.data(),  cpu.points.size()  * sizeof(HairPointGpu));
  asset->strandsSsbo = device.ssbo(cpu.strands.data(), cpu.strands.size() * sizeof(HairStrandMetaGpu));
  if(cpu.hasGuides()) {
    asset->guideDescsSsbo     = device.ssbo(cpu.guides.data(),      cpu.guides.size()      * sizeof(HairGuideDesc));
    asset->guideRestSsbo      = device.ssbo(cpu.guidePoints.data(), cpu.guidePoints.size() * sizeof(HairGuideRestPoint));
    asset->guideCountVal      = uint32_t(cpu.guides.size());
    asset->guidePointCountVal = uint32_t(cpu.guidePoints.size());
    } else {
    const HairGuideDesc      dummyDesc{};
    const HairGuideRestPoint dummyPt{};
    asset->guideDescsSsbo     = device.ssbo(&dummyDesc, sizeof(dummyDesc));
    asset->guideRestSsbo      = device.ssbo(&dummyPt,   sizeof(dummyPt));
    asset->guideCountVal      = 0;
    asset->guidePointCountVal = 0;
    }
  asset->rampTex     = ramp;
  if(asset->rampTex == nullptr && !cpu.materialName.empty()) {
    const auto maps = Resources::loadMaterialMaps(cpu.materialName);
    asset->rampTex  = maps.albedo != nullptr ? maps.albedo : Resources::loadTexture(cpu.materialName);
    }
  asset->cap          = std::move(cap);
  asset->groupList    = cpu.groups;
  asset->skinTriList  = cpu.skinTris;
  asset->matName      = cpu.materialName;
  asset->boundsMin    = cpu.bboxMin;
  asset->boundsMax    = cpu.bboxMax;
  asset->boundsCenter = cpu.bboxCenter;
  asset->boundsRadius = cpu.bboxRadius;
  asset->version      = cpu.sourceVersion;
  asset->gpuBytes     = cpu.gpuByteSize();
  asset->strandTotal  = cpu.strands.size();
  asset->pointTotal   = cpu.points.size();
  return asset;
  }

std::unique_ptr<HairAsset> HairAsset::load(const std::filesystem::path& path,
                                           float share,
                                           const Tempest::Texture2d* rampOverride,
                                           std::unique_ptr<ProtoMesh> capOverride,
                                           const GltfHeadMesh* headForAutoBind) {
  HairAssetCpu cpu = HairAssetCpu::load(path, share);
  if(!cpu.hasSkinAttach() && headForAutoBind != nullptr) {
    const uint32_t bound = HairSkin::bindToHeadMesh(cpu, *headForAutoBind);
    if(bound > 0)
      Tempest::Log::i("hair: auto-bound ", bound, " facial strands to ", cpu.skinTris.size(), " face triangles");
    }

  std::unique_ptr<ProtoMesh> cap = std::move(capOverride);
  if(cap == nullptr && !cpu.capMeshRelPath.empty()) {
    const auto capPath = path.parent_path() / cpu.capMeshRelPath;
    if(std::filesystem::exists(capPath)) {
      try {
        asset::StaticMesh sm = loadGltfMesh(capPath);
        PackedMesh        packed(sm, PackedMesh::PK_Visual, true);
        cap = std::make_unique<ProtoMesh>(std::move(packed), capPath.generic_string(), false);
        }
      catch(const std::exception& err) {
        Tempest::Log::e("hair: unable to load cap mesh \"", capPath.string(), "\": ", err.what());
        }
      }
    }

  return fromCpu(cpu, rampOverride, std::move(cap));
  }
