#include "landscape.h"
#include "resources.h"

#include <Tempest/Log>
#include <cassert>
#include <cstddef>

#include "graphics/aquaticflora.h"
#include "graphics/mesh/submesh/packedmesh.h"
#include "graphics/grass/grassauto.h"
#include "graphics/landscapeseamfield.h"
#include "graphics/rtproxyblas.h"
#include "graphics/shaders.h"

using namespace Tempest;

Landscape::Landscape(VisualObjects& visual, const PackedMesh &packed, LandscapeSeamField* seams)
  :visual(visual),mesh(packed) {
  init(packed,true,nullptr,seams,nullptr);
  }

Landscape::Landscape(VisualObjects& visual, const PackedMesh& packed, LandscapePages& pages, const Vec3& texturePosition,
                     LandscapeSeamField* seams, const ChunkId* chunkId,
                     const LandscapeSeamField::RawChunk* rawSeams, bool immediateSeamCommit,
                     std::span<const Material> materials)
  :visual(visual),mesh(packed,pages) {
  init(packed,false,&texturePosition,seams,chunkId,rawSeams,immediateSeamCommit,materials);
  }

void Landscape::init(const PackedMesh& packed, bool wholeWorld, const Vec3* texturePosition,
                     LandscapeSeamField* seams, const ChunkId* chunkId,
                     const LandscapeSeamField::RawChunk* rawSeams, bool immediateSeamCommit,
                     std::span<const Material> materials) {
  assert(materials.empty() || materials.size()==packed.subMeshes.size());
  if(packed.indices.empty())
    return;
  auto&      device = Resources::device();
  const bool inRays = Shaders::options().doRtScene;

  if(wholeWorld) {
    meshletDesc = Resources::ssbo(packed.meshletBounds.data(), packed.meshletBounds.size()*sizeof(packed.meshletBounds[0]));
    }

  std::vector<RtGeometry>        rtBuild[2];
  std::vector<RtScene::Geometry> rtGeom[2];
  std::vector<LandscapeSeamField::SubInfo> seamSubs;
  if(seams!=nullptr)
    seamSubs.resize(packed.subMeshes.size());
  const bool withRelief = seams!=nullptr && Resources::projectedReliefPresent();
  const bool hierarchy = !packed.clusterLevels.empty();
  blocks.reserve(packed.subMeshes.size());
  for(size_t i=0; i<packed.subMeshes.size(); ++i) {
    auto& sub      = packed.subMeshes[i];
    auto  id       = uint32_t(sub.iboOffset/PackedMesh::MaxInd);
    auto  material = materials.empty() ? Resources::loadMaterial(sub.material,true) : materials[i];
    if(material.alpha==Material::AdditiveLight || sub.iboLength==0) {
      continue;
      }
    if(material.alpha==Material::AlphaTest && material.aquaticFlora==0)
      material.aquaticFlora = uint8_t(AquaticFlora::classifyWorldMesh(sub.material.name, sub.material.texture));

    LandscapeBlend::Class lsCls    = LandscapeBlend::Class::None;
    uint16_t              lsMatKey = 0u;
    if(seams!=nullptr && material.isSolid() && !material.isAlphaTestRequired() &&
       !material.hasFrameAnimation() && !material.hasUvAnimation() && material.waveMaxAmplitude==0.f &&
       material.emissive<=0.f && !material.hasProjection() &&
       material.antitile==Material::Antitile::Off && !material.parallax.enabled() && !material.displacement.enabled() &&
       !material.hair && !material.eye && !material.skin && !material.foliage.on && !material.window.on) {
      lsCls = sub.material.landscapeClass;
      if(lsCls!=LandscapeBlend::Class::None) {
        lsMatKey = seams->internMaterial(material.tex);
        const uint16_t tileCm = sub.material.landscapeTileCm;
        material.landscapeMeta = LandscapeBlend::packMeta(lsCls, lsMatKey, tileCm);
        }
      }

    // Register geometry contacts without opting projected surfaces into landscape color blending.
    if(withRelief && material.hasProjection() && material.displacement.enabled() && material.alpha==Material::Solid) {
      lsCls = sub.material.landscapeClass;
      lsMatKey = material.reliefKey = seams->internRelief(material);
      }

    if(!material.grass.on && Grass::autoEnabled() && material.isSolid() && !material.isAlphaTestRequired() &&
       !material.hasFrameAnimation() && !material.hasUvAnimation() && material.waveMaxAmplitude==0.f &&
       material.emissive<=0.f && !material.hasProjection() && !material.foliage.on && !material.window.on) {
      material.grass = Grass::autoParams(sub.material);
      }

    const auto levels = hierarchy ? std::span(packed.clusterLevels).subspan(id,sub.iboLength/PackedMesh::MaxInd) :
                                    std::span<const PackedMesh::ClusterLevel>();
    auto block = visual.get(mesh,material,sub.iboOffset,sub.iboLength,&packed.meshletBounds[id],DrawCommands::Landscape,texturePosition,
                            &sub.texel,levels,sub.pagedMaterial,!wholeWorld);
    block.setObjMatrix(Matrix4x4::mkIdentity());
    if(!block.isEmpty())
      levelRecords += levels.size();
    // A flat neighbor can constrain geometry without donating its color (POM, projection, unclassified).
    const bool flat = withRelief && material.alpha==Material::Solid &&
                      !material.displacement.enabled() && material.waveMaxAmplitude==0.f && !material.foliage.on;
    if(seams!=nullptr && (lsMatKey!=0u || flat) && !block.isEmpty())
      seamSubs[i] = {block.bucketId(), lsMatKey, lsCls};

    const bool useProxy = hierarchy && RtProxyBlas::enabled() && sub.rtProxyLength>0;
    const auto rtOffset = useProxy ? sub.rtProxyOffset : sub.iboOffset;
    const auto rtLength = useProxy ? sub.rtProxyLength : (hierarchy ? sub.clusterL0Length : sub.iboLength);
    if(inRays && !block.isEmpty() && rtLength>0) {
      if(RtScene::isMergedLandscape(material,RtScene::Landscape)) {
        const size_t k = material.alpha==Material::Solid ? 0 : 1;
        rtBuild[k].push_back(mesh.rtGeometry(rtOffset,rtLength));
        rtGeom [k].push_back({material.tex,&mesh.vboBuffer(),&mesh.rtIbo(),mesh.rtFirstIndex(rtOffset),rtLength});
        }
      else if(RtScene::isSupported(material,RtScene::Landscape)) {
        // water: a slot of its own, its object finds the BLAS by the submesh's slice
        mesh.sub[i].rtOffset = rtOffset;
        mesh.sub[i].rtLength = rtLength;
        mesh.sub[i].blas = device.blas({mesh.rtGeometry(rtOffset,rtLength)});
        }
      }
    blocks.emplace_back(std::move(block));
    }
  if(!wholeWorld)
    visual.landscapeDemand(blocks,true);

  if(seams!=nullptr) {
    if(chunkId!=nullptr) {
      if(rawSeams!=nullptr)
        seams->addPrecomputedChunk(*chunkId, *rawSeams, seamSubs, immediateSeamCommit);
      else
        seams->addChunk(*chunkId, packed, seamSubs, immediateSeamCommit);
      } else {
      seams->addWholeWorld(packed, seamSubs);
      }
    }

  for(size_t k=0; k<2; ++k) {
    if(rtBuild[k].empty())
      continue;
    rt[k].blas = device.blas(rtBuild[k]);
    rt[k].id   = visual.addRtLandscape(rt[k].blas, k==0 ? Material::Solid : Material::AlphaTest, std::move(rtGeom[k]));
    }
  }

Landscape::~Landscape() {
  visual.landscapeDemand(blocks,false);
  blocks.clear();
  for(auto& part:rt) {
    if(part.id!=size_t(-1))
      visual.freeRtLandscape(part.id);
    // the frames in flight keep it; the next one takes its slot out of the scene
    Resources::recycle(std::move(part.blas));
    }
  visual.invalidate(mesh);
  // The recycle slot is released only after the corresponding frame fence.
  Resources::recycle(std::move(mesh.vbo));
  Resources::recycle(std::move(mesh.ibo));
  Resources::recycle(std::move(mesh.ibo8));
  Resources::recycle(std::move(meshletDesc));
  for(auto& sub:mesh.sub)
    Resources::recycle(std::move(sub.blas));
  }

void Landscape::setVisible(bool visible) {
  for(auto& block:blocks)
    block.setVisible(visible);
  for(auto& part:rt)
    if(part.id!=size_t(-1))
      visual.setRtLandscapeVisible(part.id, visible);
  }
