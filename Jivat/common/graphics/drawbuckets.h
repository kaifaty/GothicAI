#pragma once

#include <Tempest/DescriptorArray>
#include <Tempest/StorageBuffer>
#include <array>
#include <memory>
#include <unordered_map>
#include <vector>

#include "material.h"
#include "graphics/buckettextures.h"
#include "graphics/gputable.h"
#include "graphics/meshletspheres.h"
#include "graphics/rangeallocator.h"
#include "graphics/watermaterial.h"
#include "graphics/mesh/submesh/staticmesh.h"

class StaticMesh;
class AnimMesh;
namespace TreeBough { struct Page; }
namespace FrameProfile { class Scope; }

class DrawBuckets {
  public:
    DrawBuckets();

    struct Bucket {
      const StaticMesh* staticMesh = nullptr;
      const AnimMesh*   animMesh   = nullptr;
      const TreeBough::Page* boughPage = nullptr;
      Material          mat;
      // Static draws share the same pipelines for the lifetime of this bucket.
      uint16_t          staticCommand = uint16_t(-1);

      const Tempest::StorageBuffer& iboBuffer() const;
      const Tempest::StorageBuffer& vboBuffer() const;
      };

    // Published bucket of the frame being recorded: mesh buffer and texture handles copied by value (ref-counted),
    // so a streaming publish that move-assigns the holder, or destroys the chunk mesh / AnimMesh, cannot change
    // what recording binds nor free the allocation before the recording joins. No live mesh pointer is dereferenced.
    struct BucketPub {
      Tempest::StorageBuffer ibo, vbo;
      Tempest::StorageBuffer morphId, morph;
      Tempest::Texture2d tex, normal, orm, waterVat;
      Tempest::Texture2d frAlbedo, frNormal, frOrm;
      std::vector<Tempest::Texture2d> frames;
      uint64_t texAniFPSInv = 0;
      bool     frameAni     = false;
      bool     fringeOn     = false;

      const Tempest::StorageBuffer& iboBuffer() const { return ibo; }
      const Tempest::StorageBuffer& vboBuffer() const { return vbo; }
      };
    const std::vector<BucketPub>& published() const { return *curBuckets; }

    class Id {
      public:
        Id() = default;
        Id(DrawBuckets& owner):owner(&owner){}
        Id(Id&& other) noexcept;
        Id& operator = (Id&& other) noexcept;
        ~Id();

        uint32_t toInt() const { return id; }
        Id share() const { return Id(owner,id); }

        Bucket& operator *  () { return  owner->bucketsCpu[id]; }
        Bucket* operator -> () { return &owner->bucketsCpu[id]; }
        const Bucket* operator -> () const { return &owner->bucketsCpu[id]; }

      private:
        Id(DrawBuckets* owner, size_t id);

        DrawBuckets* owner = nullptr;
        uint32_t     id    = 0;
      friend class DrawBuckets;
      };

    Id   alloc(const Material& mat, const StaticMesh& mesh, const TreeBough::Page* page = nullptr);
    Id   alloc(const Material& mat, const AnimMesh&   mesh);
    void invalidate(const StaticMesh& mesh);

    const Bucket& operator[](size_t i) { return bucketsCpu[i]; }

    auto ssbo() const -> const Tempest::StorageBuffer& { return bucketsGpu.ssbo(); }
    auto buckets() const -> const std::vector<Bucket>&;
    // the spheres of the meshlets of the buckets' static meshes (Bucket::meshletSpheres of scene.glsl)
    auto meshletSpheres() const -> const Tempest::StorageBuffer& { return spheres.ssbo(); }
    auto treeHiZBounds() const -> const Tempest::StorageBuffer& { return treeHiZBoundsGpu.ssbo(); }
    auto waterParams() const -> const Tempest::StorageBuffer& { return waterParamsGpu.ssbo(); }
    const Tempest::StorageBuffer& primitiveOffsetTable() const { return primitiveOffsets; }
    const Tempest::StorageBuffer& primitiveCountTable() const { return primitiveCounts; }

    const Tempest::DescriptorArray& textures()  const;
    const Tempest::DescriptorArray& normals()   const;
    const Tempest::DescriptorArray& orm()       const;
    const Tempest::DescriptorArray& waterVats() const;
    const Tempest::DescriptorArray& vbo()      const;
    const Tempest::DescriptorArray& ibo()      const;
    const Tempest::DescriptorArray& morphId()  const;
    const Tempest::DescriptorArray& morph()    const;

    bool commit(Tempest::Encoder<Tempest::CommandBuffer>& cmd, uint8_t fId);
    bool textureBankRebuilt() const { return rebuiltTextureBank; }

  private:
    bool updateBindlessArrays(uint8_t fId);
    void updateTextureArrays(uint8_t fId, FrameProfile::Scope& timing);
    void updateBufferArrays(uint8_t fId, FrameProfile::Scope& timing);
    void updatePrimitiveCounts(Tempest::Encoder<Tempest::CommandBuffer>& cmd);

    enum BucketFlg : uint32_t {
      BK_SOLID = 0x1,
      BK_SKIN  = 0x2,
      BK_MORPH = 0x4,
      BK_WATER = 0x8,
      BK_NORMAL = 0x10,
      BK_ORM    = 0x20,
      BK_MATERIAL_MAPS = 0x40,
      BK_ANTITILE = 0x80,
      BK_ANTITILE_ROTATE = 0x100,
      BK_HASHED_ALPHA = 0x200,
      BK_HAIR = 0x400,
      BK_STRAND = 0x800,
      BK_EYE = 0x1000,
      BK_PROJECTION = 0x2000,
      BK_FRINGE = 0x4000,
      BK_FOLIAGE = 0x8000,
      BK_GRASS = 0x10000,
      BK_WINDOW = 0x20000,
      BK_GROUND = 0x40000,
      BK_VERGE = 0x80000,
      BK_TRACK = 0x100000,
      BK_TWO_SIDED = 0x200000,
      BK_TWO_SIDED_FLIP = 0x400000,
      BK_CROWN = 0x800000,
      BK_CANOPY = 0x1000000,
      BK_OWN_MESH = 0x2000000,
      BK_SSS = 0x4000000,
      BK_PARALLAX = 0x8000000,
      BK_PARALLAX_AO = 0x10000000,
      BK_WRINKLE = 0x20000000,
      BK_WATERFALL = 0x40000000,
      BK_WATERFALL_FOAM = 0x80000000,
      };

    enum BucketExtraFlg : uint32_t {
      // bits 1..3 (0xE) belong to AquaticFlora::Class
      BK2_DETAIL_NORMAL = 0x10,  // tiled micro-detail normal map (reuses fringeTex, fringeBottom0=scale, fringeBottom1=strength)
      BK2_SHEEN         = 0x20,  // Charlie fabric sheen (sheen strength in BucketGpu::sheen; encoded in gbufOrm.a + GBufClothBits)
      BK2_DISPLACEMENT     = 0x40,  // Nanite geometric displacement active (dispScaleCm/dispMaxCm/dispParams/dispFadePacked)
      BK2_DISPLACEMENT_AO  = 0x80,  // displacement height sampled from ORM.r (AO) instead of ORM.a
      BK2_DISPLACEMENT_TEX = 0x100, // displacement height sampled from dedicated textureOrm[fringeTex].r
      BK2_ALPHA_TEST       = 0x200, // masked Material::AlphaTest (VisBuffer ATEST HW queue + GBuf hint bit 2)
      BK2_CARPET           = 0x400, // near volumetric carpet slices under grass (grass_layers.glsl; packed in dispParams)
      BK2_NO_SHADOW        = 0x800, // undergrowth material casts no shadow map geometry (graphics/foliagebush.h)
      BK2_BUSH_OPT         = 0x1000,// undergrowth opts packed in BucketGpu::dispFadePacked (graphics/foliagebush.h)
      BK2_CROWN_RAYS       = 0x2000,// rays meet this crown at the density of its needles (StaticMesh::crownRays)
      BK2_PROJECTED_RELIEF = 0x4000, // keep three-plane shading when geometry is disabled
      };

    struct BucketGpu final {
      Tempest::Vec4  bbox[2];
      Tempest::Point texAniMapDirPeriod;
      float          bboxRadius       = 0;
      float          waveMaxAmplitude = 0;
      float          alphaWeight      = 1;
      float          envMapping       = 0;
      uint32_t       flags            = 0;
      float          uvScale          = 1.f;
      float          antitileCell     = 1.f;
      uint32_t       diffuseFrames   = 0;
      uint32_t       frameCount      = 0;
      uint32_t       frameDuration   = 0;
      float          turbidity        = 0.f;
      float          turbidityDepth   = 0.f;
      float          emissive         = 0.f;
      float          reactive         = 0.f; // Material::taaReactive (graphics plan 1v); scalars: an array member here
                                             // faulted the GPU on Metal
      // the layer over a projection (BK_FRINGE, material_projection.glsl): where its three maps sit in the bindless
      // arrays, its repeats per repeat of the projection, its bands as shares of v (Material::Fringe)
      uint32_t       fringeTex        = 0;
      float          fringeScale      = 0.f;
      float          fringeTop0       = 0.f;
      float          fringeTop1       = 0.f;
      float          fringeBottom0    = 0.f;
      float          fringeBottom1    = 0.f;
      uint32_t       foliage          = 0;   // BK_FOLIAGE: FoliageWind::pack of Material::foliage;
                                             // BK_GRASS: Grass::pack of Material::grass;
                                             // BK_WINDOW: WindowGlow::pack of Material::window
      float          foliageReach     = 0.f; // its mesh at rest: the largest arm, or a tree's height (FoliageTree::reach)
      uint32_t       meshletSpheres   = MeshletSpheres::None; // its mesh's first sphere in meshletSpheres()
      uint32_t       treeHiZFirst     = 0;   // range of rest boxes in treeHiZBounds()
      uint32_t       treeHiZCount     = 0;
      float          parallaxScale    = 0.f; // BK_PARALLAX: UV height scale
      uint32_t       landscapeMeta    = 0;   // LandscapeBlend::packMeta (natural landscape surfaces only)
      uint32_t       emberAuto        = 0;   // GBUFFER: HearthFire::EmberStyle; WATER/WATERFALL: WaterParams[] index (waterId)
      uint32_t       extraFlags       = 0;   // BucketExtraFlg (BK2_*); occupies former landscapePad1 slot
      float          sheen            = 0.f; // BK2_SHEEN: Charlie fabric sheen strength [0..1]
      float          dispScaleCm      = 0.f; // BK2_DISPLACEMENT: world displacement range in cm (0 = off)
      float          dispMaxCm        = 0.f; // BK2_DISPLACEMENT: max |displacement| in cm for frustum/Hi-Z/VSM bounds inflation
      uint32_t       dispParams       = 0;   // BK2_DISPLACEMENT: center16 | (maxSubdiv << 16); BK2_CARPET: Grass::packCarpet
      uint32_t       dispFadePacked   = 0;   // BK2_DISPLACEMENT: fadeStartCm16 | (fadeEndCm16 << 16); BK2_BUSH_OPT: FoliageBush::packOpt
      };
    static_assert(sizeof(BucketGpu)==176); // GPU array stride of Bucket in scene.glsl

    struct BufferArrays {
      Tempest::DescriptorArray vbo;
      Tempest::DescriptorArray ibo;
      Tempest::DescriptorArray morphId;
      Tempest::DescriptorArray morph;
      };
    BufferArrays desc;

    struct TextureArrays {
      std::array<Tempest::DescriptorArray,BucketTextures::Count> arrays;
      // What this bank has yet to follow: slots of each array, and the buckets whose mesh buffers may have changed
      std::array<std::vector<uint32_t>,BucketTextures::Count> pending;
      std::vector<uint32_t> pendingBuckets;
      bool rebuild = true;
      // A mutable buffer array and all its cached descriptor sets belong to this slot.
      bool updateBuffers = false;
      BufferArrays buffers;
      };
    std::vector<TextureArrays> textureDesc;
    BucketTextures textureSlots;
    size_t  bufferCapacity = 0;
    static std::array<const Tempest::StorageBuffer*,4> bufferSlots(const Bucket& bucket); // vbo, ibo, morphId, morph
    void    patchArrays(TextureArrays& bank, FrameProfile::Scope& timing);
    uint8_t currentFrame = 0;
    bool rebuiltTextureBank = false;

    // What the GPU's tables hold. A publication rewrites the entries of its own buckets only (dirtyRecords); the
    // rest stay in place until the texture arrays grow or a switch the records are packed with changes.
    struct Owned {
      std::vector<BucketTextures::RunRef> runs;         // frames, fringe or layers (BucketGpu::diffuseFrames, fringeTex)
      uint32_t                            waterRow = 0; // of waterParamsList; 0: none
      };
    struct RecordSwitches {
      uint8_t foliage      = 0;
      uint8_t grass        = 0;
      bool    displacement = false;
      bool    wrinkle      = false;
      bool operator==(const RecordSwitches&) const = default;
      };
    void                     resetRecords();
    void                     updateRecords();
    std::vector<uint32_t>    dirtyRecords;
    std::vector<BucketGpu>   records;
    std::vector<Owned>       owned;
    RangeAllocator           treeRows, waterRows;
    std::vector<StaticMesh::TreeHiZBounds> treeBounds;
    std::vector<WaterMaterial::GpuParams>  waterParamsList;
    RecordSwitches           switches;

    struct StaticBucketKey {
      const StaticMesh*         mesh          = nullptr;
      const TreeBough::Page*    page          = nullptr;
      const Tempest::Texture2d* tex           = nullptr;
      const Tempest::Texture2d* normal        = nullptr;
      const Tempest::Texture2d* orm           = nullptr;
      uint32_t                  uvScaleBits   = 0;
      uint32_t                  landscapeMeta = 0;
      Material::AlphaFunc       alpha         = Material::AlphaTest;
      bool operator==(const StaticBucketKey&) const = default;
      };
    struct StaticBucketKeyHash {
      size_t operator()(const StaticBucketKey& k) const noexcept;
      };
    struct AnimBucketKey {
      const AnimMesh*           mesh        = nullptr;
      const Tempest::Texture2d* tex         = nullptr;
      const Tempest::Texture2d* normal      = nullptr;
      const Tempest::Texture2d* orm         = nullptr;
      uint32_t                  uvScaleBits = 0;
      Material::AlphaFunc       alpha       = Material::AlphaTest;
      bool operator==(const AnimBucketKey&) const = default;
      };
    struct AnimBucketKeyHash {
      size_t operator()(const AnimBucketKey& k) const noexcept;
      };

    static void              fillBucketPub(const Bucket& b, BucketPub& pb);

    std::vector<Bucket>      bucketsCpu;
    std::unordered_map<StaticBucketKey, std::vector<uint32_t>, StaticBucketKeyHash> staticIndex;
    std::unordered_map<AnimBucketKey,   std::vector<uint32_t>, AnimBucketKeyHash>   animIndex;
    std::unordered_map<const StaticMesh*, std::vector<uint32_t>>                    meshBuckets;
    std::vector<uint32_t>    freeBuckets;
    std::vector<uint32_t>    dirtyPubBuckets;
    std::shared_ptr<std::vector<BucketPub>> pubBuckets;
    const std::vector<BucketPub>* curBuckets = nullptr;
    uint64_t                 pubGeneration = 0;
    bool                     cpuDirty = true;
    void                     publishBuckets();
    GpuTable                 bucketsGpu;
    GpuTable                 treeHiZBoundsGpu;
    GpuTable                 waterParamsGpu;
    Tempest::StorageBuffer   primitiveOffsets, primitiveCounts;
    MeshletSpheres           spheres;
    bool                     bucketsDurtyBit = false;
    uint64_t                 textureGeneration = 0;
  };
