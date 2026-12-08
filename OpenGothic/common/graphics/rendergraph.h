#pragma once

#include <Tempest/Attachment>
#include <Tempest/Size>
#include <cstdint>
#include <deque>
#include <vector>

namespace RenderGraph {

// Estimated bytes per pixel for attachment formats used by Renderer transient passes.
inline uint32_t bytesPerPixel(Tempest::TextureFormat fmt) {
  switch(fmt) {
    case Tempest::TextureFormat::R8:
      return 1u;
    case Tempest::TextureFormat::RG8:
    case Tempest::TextureFormat::R16:
      return 2u;
    case Tempest::TextureFormat::RGBA8:
    case Tempest::TextureFormat::R32F:
    case Tempest::TextureFormat::R32U:
    case Tempest::TextureFormat::RG16:
    case Tempest::TextureFormat::RG16F:
    case Tempest::TextureFormat::R11G11B10UF:
      return 4u;
    case Tempest::TextureFormat::RGBA16:
    case Tempest::TextureFormat::RGBA16F:
    case Tempest::TextureFormat::RG32F:
      return 8u;
    case Tempest::TextureFormat::RGBA32F:
      return 16u;
    default:
      return 4u;
    }
  }

struct AttachmentDesc final {
  Tempest::TextureFormat format = Tempest::TextureFormat::Undefined;
  uint32_t               w      = 0;
  uint32_t               h      = 0;

  bool operator==(const AttachmentDesc& o) const {
    return format==o.format && w==o.w && h==o.h;
    }

  uint64_t estimatedBytes() const {
    return uint64_t(w) * uint64_t(h) * uint64_t(bytesPerPixel(format));
    }
  };

struct PoolStats final {
  uint32_t slotCount      = 0; // currently GPU-allocated slots in pool
  uint32_t activeCount    = 0; // currently checked-out slots
  uint32_t acquireCount   = 0; // total acquire() calls this frame
  uint32_t reuseCount     = 0; // acquire() calls satisfied by an already-allocated slot this frame
  uint32_t sameFrameReuse = 0; // acquire() calls reusing a slot already used earlier in the SAME frame
  uint32_t evictedCount   = 0; // cumulative idle slots evicted
  uint64_t poolBytes      = 0; // estimated VRAM currently held by allocated pool slots
  uint64_t requestedBytes = 0; // total transient bytes requested this frame without aliasing
  uint64_t savedBytes     = 0; // bytes saved this frame via same-frame aliasing
  };

// Pure CPU lifetime-aliasing & idle-eviction model shared by TransientPool and unit tests.
class PoolModel final {
  public:
    static constexpr uint32_t IdleEvictFrames = 120u;
    static constexpr uint32_t InvalidSlot     = ~0u;

    struct SlotMeta final {
      AttachmentDesc desc;
      bool           allocated     = false;
      bool           inUse         = false;
      uint64_t       lastUsedFrame = 0;
      const char*    lastTag       = "";
      };

    void     beginFrame();
    uint32_t acquire(AttachmentDesc desc, const char* tag, bool& needsAlloc);
    void     release(uint32_t idx);
    void     collectEvictions(uint32_t idleFrames, std::vector<uint32_t>& outIndices);
    void     reset();

    PoolStats stats() const;
    uint64_t  frameIndex() const { return frameNo; }
    uint32_t  activeCount() const { return active; }
    const std::vector<SlotMeta>& slots() const { return metas; }

  private:
    std::vector<SlotMeta> metas;
    uint64_t              frameNo         = 0;
    uint32_t              active          = 0;
    uint32_t              frameAcquires   = 0;
    uint32_t              frameReuses     = 0;
    uint32_t              frameAliasReuse = 0;
    uint32_t              totalEvicted    = 0;
    uint64_t              frameReqBytes   = 0;
    uint64_t              frameSavedBytes = 0;
  };

// Pooled transient Tempest::Attachment allocator for single-frame non-overlapping render passes.
// Uses std::deque so Tempest::Attachment references remain stable even as new slots are created.
class TransientPool final {
  public:
    class ScopedAttachment final {
      public:
        ScopedAttachment() = default;
        ScopedAttachment(TransientPool* pool, uint32_t slot) : pool(pool), slot(slot) {}
        ScopedAttachment(const ScopedAttachment&) = delete;
        ScopedAttachment& operator=(const ScopedAttachment&) = delete;
        ScopedAttachment(ScopedAttachment&& o) noexcept : pool(o.pool), slot(o.slot) {
          o.pool = nullptr;
          o.slot = PoolModel::InvalidSlot;
          }
        ScopedAttachment& operator=(ScopedAttachment&& o) noexcept {
          if(this!=&o) {
            release();
            pool   = o.pool;
            slot   = o.slot;
            o.pool = nullptr;
            o.slot = PoolModel::InvalidSlot;
            }
          return *this;
          }
        ~ScopedAttachment() { release(); }

        bool valid() const { return pool!=nullptr && slot!=PoolModel::InvalidSlot; }
        Tempest::Attachment& attachment() const { return pool->attachmentAt(slot); }
        operator Tempest::Attachment&() const { return attachment(); }
        operator const Tempest::Attachment&() const { return attachment(); }

        void release() {
          if(pool!=nullptr && slot!=PoolModel::InvalidSlot) {
            pool->releaseSlot(slot);
            pool = nullptr;
            slot = PoolModel::InvalidSlot;
            }
          }

      private:
        TransientPool* pool = nullptr;
        uint32_t       slot = PoolModel::InvalidSlot;
      };

    void beginFrame();
    void endFrame();
    void reset();

    ScopedAttachment acquire(Tempest::TextureFormat fmt, uint32_t w, uint32_t h, const char* tag);
    ScopedAttachment acquire(Tempest::TextureFormat fmt, Tempest::Size sz, const char* tag) {
      return acquire(fmt, uint32_t(sz.w), uint32_t(sz.h), tag);
      }

    PoolStats stats() const { return model.stats(); }

  private:
    Tempest::Attachment& attachmentAt(uint32_t idx) { return storage[idx]; }
    void                 releaseSlot(uint32_t idx);

    PoolModel                       model;
    std::deque<Tempest::Attachment> storage;
    std::vector<uint32_t>           evictScratch;
  };

// Symbolic frame resources tracked by the lightweight FrameGraph pass ledger.
enum Resource : uint32_t {
  ResNone        = 0u,
  ResHiZ         = 1u << 0,
  ResGBuffer     = 1u << 1,
  ResDepth       = 1u << 2,
  ResSSAO        = 1u << 3,
  ResShadows     = 1u << 4,
  ResSky         = 1u << 5,
  ResClouds      = 1u << 6,
  ResGI          = 1u << 7,
  ResSceneLinear = 1u << 8,
  ResSceneOpaque = 1u << 9,
  ResSurfaceRefl = 1u << 10,
  ResWater       = 1u << 11,
  ResWaterRefl   = 1u << 12,
  ResFog         = 1u << 13,
  ResHairOit     = 1u << 14,
  ResLightFog    = 1u << 15,
  ResTranslucent = 1u << 16,
  ResTaa         = 1u << 17,
  ResDof         = 1u << 18,
  ResMotionBlur  = 1u << 19,
  ResBloom       = 1u << 20,
  ResFinal       = 1u << 21,
  };

// Lightweight per-frame pass graph tracker, dependency verifier, and optional diagnostics dumper
// (OPENGOTHIC_RG_DUMP=1 logs pass execution order + transient VRAM aliasing statistics once).
class FrameGraph final {
  public:
    struct PassEntry final {
      const char* name  = "";
      uint32_t    reads = 0;
      uint32_t    writes = 0;
      };

    void beginFrame(uint32_t externalMask = ResNone);
    void recordPass(const char* name, uint32_t readMask, uint32_t writeMask);
    void endFrame(const PoolStats& poolStats);

    uint32_t passCount() const { return uint32_t(passes.size()); }
    uint32_t missingDependencyCount() const { return missingDeps; }
    uint32_t writtenMask() const { return produced; }
    const std::vector<PassEntry>& entries() const { return passes; }

  private:
    std::vector<PassEntry> passes;
    uint32_t               produced    = 0;
    uint32_t               missingDeps = 0;
    uint32_t               dumpFrames        = 0;
    uint32_t               dumpedMaxAcquires = 0;
    uint64_t               dumpedMaxSaved    = 0;
    bool                   dumpChecked       = false;
    bool                   dumpEnabled       = false;
    bool                   dumped            = false;
  };

} // namespace RenderGraph
