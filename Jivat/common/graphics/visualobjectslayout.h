#pragma once

#include <Tempest/Matrix4x4>
#include <Tempest/Vec>

#include <cassert>
#include <cstdint>
#include <type_traits>
#include <utility>
#include <vector>

#include "asset/worldtypes.h"
#include "engineconstants.h"
#include "graphics/drawbuckets.h"
#include "graphics/drawcommands.h"
#include "graphics/instancestorage.h"
#include "graphics/material.h"
#include "graphics/mesh/texeldensity.h"
#include "graphics/meshlevels.h"
#include "graphics/rtscene.h"
#include "resourcetypes.h"

namespace VisualObjectsLayout {

inline constexpr uint32_t kInvalidSideSlot = UINT32_MAX;
inline constexpr uint8_t  kNoLevels        = 0xFF;

// A morph anim fades in from timeStart and out until timeUntil, at the speeds of its mesh (the original
// engine's blend in/out: a face comes and goes in about a second); one face replacing another on the
// same layer fades in while the other fades out
struct MorphAnim {
  size_t   id        = 0;
  uint64_t timeStart = 0;
  uint64_t timeUntil = 0;
  uint32_t frame0    = 0;
  uint32_t frame1    = 0;
  float    intensity = 0;
  float    alpha     = 0;
  bool     manual    = false;  // frames set by the owner (setMMShape) instead of played in time
  };

struct MorphState {
  MorphAnim           morphAnim[MaxMorphLayers];
  InstanceStorage::Id objMorphAnim;
  };

struct DeformState {
  InstanceStorage::Id objDeform;
  uint32_t            deformCount = 0;
  uint32_t            deformFirst = 0;  // the packed vertex objDeform starts at
  };

// A tree with a bough hierarchy (treelevelband.h): the second cluster, its instance and command for the coarser
// side of a level band, the meshlets reserved for it, and the band word of the object's own instance
struct LevelBandState {
  InstanceStorage::Id bandInstance;
  uint32_t            bandCluster = uint32_t(-1);
  uint32_t            bandReserve = 0;
  uint32_t            bandWord    = 0;
  uint16_t            bandCmd     = uint16_t(-1);
  };

// Cold texture-streaming state attached only to Static, spatial Dynamic, or chunked Landscape owners.
struct TextureOwnerState {
  uint64_t                   textureStamp = 0;     // of its entry in textureScreen
  TexelDensity               textureLocal;
  TexelDensity               textureTexel;
  float                      textureAxes[3][3] = {};  // the axes of pos it was placed with
  Tempest::Vec3              textureAnchor;
  Tempest::Vec3              texturePosition;
  ResourceTypes::TextureNeed     textureNeed;
  std::pair<int32_t,int32_t> textureChunk{};
  uint32_t                   textureSlot   = 0;  // position in the registered chunk's dense id list
  float                      textureRadius = -1; // sphere radius around texturePosition, cm; -1 for bounds from textureTexel
  float                      textureScale  = 1;  // the scale of pos it was placed with
  float                      textureReach  = 0;  // reach from texturePosition without calling back, cm
  bool                       texturePlaced           = false;
  bool                       textureScheduled        = false;
  bool                       textureChunkRegistered  = false;
  bool                       textureLocalInitialized = false;
  };

struct Object {
  bool isEmpty() const { return cmdId==uint16_t(-1); }

  // 8-byte aligned
  InstanceStorage::Id    objInstance;
  DrawBuckets::Id        bucketId;
  uint64_t               lodKey = 0;

  // 4-byte aligned
  Tempest::Matrix4x4     pos;
  uint32_t               wrinkleBits         = 0;  // packed 4x7-bit wrinkle weights (SkinWrinkle::packWeights)
  uint32_t               iboOff              = 0;
  uint32_t               iboLen              = 0;
  uint32_t               animPtr             = 0;
  uint32_t               rootSlope           = 0;
  uint32_t               pagedInstanceId     = uint32_t(-1);
  uint32_t               pagedPayloadReserve = 0;
  uint32_t               clusterId           = 0;
  uint32_t               clusterCount        = 1;
  float                  windIntensity       = 0;
  float                  fatness             = 0;
  uint32_t               strandMeshlets      = 0;    // strands: the first meshlets drawn now; 0: not strands
  float                  strandWider         = 1;    // ...and how much wider each strand is for the ones left out
  // the fade's interval cache (foliagefadeinterval.h)
  float                  fadePx              = -1;
  float                  fadeLo              = 0;
  float                  fadeHi              = 0;
  uint32_t               treeEntry           = 0;
  // the level selection cache (preFrameUpdateLevels)
  uint32_t               posStamp            = 0;
  uint32_t               levelEntry          = 0;
  uint32_t               lodDeform           = 0;
  float                  lodHeight           = 0;
  float                  lodShadowHeight     = 0;
  float                  lodLoSq             = 1.f;
  float                  lodHiSq             = 0.f;
  uint32_t               rtSlot              = RtScene::NoSlot;  // its slot of the ray scene
  uint32_t               morphSlot           = kInvalidSideSlot;
  uint32_t               deformSlot          = kInvalidSideSlot;
  uint32_t               bandSlot            = kInvalidSideSlot;
  uint32_t               textureStateSlot    = kInvalidSideSlot;

  // 2-byte aligned
  uint16_t               cmdId               = uint16_t(-1);
  uint16_t               impostorShadowCmd   = uint16_t(-1);
  uint16_t               pagedMainCmdId      = uint16_t(-1);
  uint16_t               bodyWet             = 0;     // BodyWetness::pack
  uint16_t               treeFade            = 0;     // ...the fade its sphere is grown by now (preFrameUpdateTrees)

  // 1-byte aligned
  DrawCommands::Type     type                = DrawCommands::Type::Landscape;
  Material::AlphaFunc    alpha               = Material::Solid;
  asset::AnimationType   wind                = asset::AnimationType::NONE;
  uint8_t                strandLevel         = 0;    // ...the level: 2^(-level/8) of the list
  uint8_t                levelSub            = kNoLevels; // its submesh of a mesh with levels of detail (meshlevels.h)
  MeshLevels::Selection  level;                      // ...the stage selected for this instance, 0 the mesh itself
  uint8_t                shadowLevel         = 0;
  uint8_t                shadowProbeLevel    = 0;
  ResourceTypes::TextureCategory textureCategory = ResourceTypes::TextureCategory::Dynamic;
  bool                   tree                    = false; // a tree in the wind: its sphere follows the wind's fade
  bool                   clusterLod              = false;
  bool                   isGhost                 = false;
  bool                   visible                 = true;
  bool                   retained                = false;
  bool                   vsmDynamic              = false;
  bool                   sectorCrown             = false;
  bool                   rtDirty                 = false; // in rtDirty: distinct byte (mutated under rtSync)
  bool                   textureDemand           = false;
  bool                   textureMeasured         = false;
  bool                   textureChunkedLandscape = false;
  bool                   textureWorldOwner       = false;
  };

template<class T>
struct SidePool final {
  std::vector<T>        entries;
  std::vector<uint32_t> freeList;

  uint32_t activeCount() const { return uint32_t(entries.size() - freeList.size()); }
  bool     empty() const       { return activeCount() == 0; }

  uint32_t alloc(uint32_t& slot) {
    assert(slot == kInvalidSideSlot);
    if(!freeList.empty()) {
      slot = freeList.back();
      freeList.pop_back();
      entries[slot] = T{};
      return slot;
      }
    slot = uint32_t(entries.size());
    entries.emplace_back();
    return slot;
    }

  void free(uint32_t& slot) {
    if(slot == kInvalidSideSlot)
      return;
    assert(slot < entries.size());
    entries[slot] = T{};
    freeList.push_back(slot);
    slot = kInvalidSideSlot;
    }

  T* tryGet(uint32_t slot) {
    return (slot != kInvalidSideSlot && slot < entries.size()) ? &entries[slot] : nullptr;
    }

  const T* tryGet(uint32_t slot) const {
    return (slot != kInvalidSideSlot && slot < entries.size()) ? &entries[slot] : nullptr;
    }

  T& getOrAlloc(uint32_t& slot) {
    if(slot == kInvalidSideSlot)
      alloc(slot);
    return entries[slot];
    }

  void clear() {
    entries.clear();
    freeList.clear();
    }
  };

struct ColdPools final {
  SidePool<MorphState>        morph;
  SidePool<DeformState>       deform;
  SidePool<LevelBandState>    levelBand;
  SidePool<TextureOwnerState> texture;

  uint32_t deformCount(const Object& obj) const {
    const auto* ds = deform.tryGet(obj.deformSlot);
    return ds != nullptr ? ds->deformCount : 0u;
    }

  uint32_t deformFirst(const Object& obj) const {
    const auto* ds = deform.tryGet(obj.deformSlot);
    return ds != nullptr ? ds->deformFirst : 0u;
    }

  uint32_t bandCluster(const Object& obj) const {
    const auto* bs = levelBand.tryGet(obj.bandSlot);
    return bs != nullptr ? bs->bandCluster : uint32_t(-1);
    }

  uint32_t bandWord(const Object& obj) const {
    const auto* bs = levelBand.tryGet(obj.bandSlot);
    return bs != nullptr ? bs->bandWord : 0u;
    }

  ResourceTypes::TextureNeed textureNeed(const Object& obj) const {
    const auto* ts = texture.tryGet(obj.textureStateSlot);
    return ts != nullptr ? ts->textureNeed : ResourceTypes::TextureNeed{};
    }

  bool textureChunkRegistered(const Object& obj) const {
    const auto* ts = texture.tryGet(obj.textureStateSlot);
    return ts != nullptr && ts->textureChunkRegistered;
    }

  bool texturePlaced(const Object& obj) const {
    const auto* ts = texture.tryGet(obj.textureStateSlot);
    return ts != nullptr && ts->texturePlaced;
    }

  bool textureScheduled(const Object& obj) const {
    const auto* ts = texture.tryGet(obj.textureStateSlot);
    return ts != nullptr && ts->textureScheduled;
    }

  void detachAll(Object& obj) {
    morph.free(obj.morphSlot);
    deform.free(obj.deformSlot);
    levelBand.free(obj.bandSlot);
    texture.free(obj.textureStateSlot);
    }

  void clear() {
    morph.clear();
    deform.clear();
    levelBand.clear();
    texture.clear();
    }

  bool empty() const {
    return morph.empty() && deform.empty() && levelBand.empty() && texture.empty();
    }
  };

static_assert(sizeof(Object) <= 320, "VisualObjectsLayout::Object must stay compact <= 320 bytes");
static_assert(std::is_nothrow_move_constructible_v<MorphState> && std::is_nothrow_move_assignable_v<MorphState>);
static_assert(std::is_nothrow_move_constructible_v<DeformState> && std::is_nothrow_move_assignable_v<DeformState>);
static_assert(std::is_nothrow_move_constructible_v<LevelBandState> && std::is_nothrow_move_assignable_v<LevelBandState>);
static_assert(std::is_nothrow_move_constructible_v<TextureOwnerState> && std::is_nothrow_move_assignable_v<TextureOwnerState>);
static_assert(std::is_nothrow_move_constructible_v<Object> && std::is_nothrow_move_assignable_v<Object>);

} // namespace VisualObjectsLayout
