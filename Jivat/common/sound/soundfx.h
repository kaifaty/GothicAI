#pragma once

#include <Tempest/SoundEffect>
#include <Tempest/Sound>
#include <cstdint>
#include <functional>
#include <future>
#include <memory>
#include <mutex>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

#include "records/definitions.h"

class SoundFx {
  public:
    using Buffer = std::shared_ptr<const Tempest::Sound>;

    // Effects have stable addresses in the game. Only their decoded samples
    // participate in eviction. A selected sample owns its buffer until use.
    class Cache {
      public:
        explicit Cache(size_t budget = 16*1024*1024);
        ~Cache();
        Cache(const Cache&) = delete;
        Cache& operator=(const Cache&) = delete;
        Buffer load(std::string_view file);
        // Only the simulation thread submits predictions, before the NPC pass.
        void prefetch(std::string_view name, bool wav);

      private:
        static constexpr uint32_t kInvalidSlot = uint32_t(-1);
        static constexpr size_t   kMaxEntries  = 256;

        struct TransparentStringHash final {
          using is_transparent = void;
          size_t operator()(std::string_view sv) const noexcept { return std::hash<std::string_view>{}(sv); }
          size_t operator()(const std::string& s) const noexcept { return std::hash<std::string_view>{}(s); }
          size_t operator()(const char* s) const noexcept { return std::hash<std::string_view>{}(s); }
          };

        struct Slot {
          const std::string* key  = nullptr;
          Buffer             sound;
          size_t             size = 0;
          bool               prefetched = false;
          uint32_t           prev = kInvalidSlot;
          uint32_t           next = kInvalidSlot;
          };

        Buffer store(std::string_view file, Tempest::Sound decoded, bool predicted);
        std::future<void> warming;
        uint32_t allocateSlot();
        void     pushFront(uint32_t idx) noexcept;
        void     moveToFront(uint32_t idx) noexcept;
        uint32_t popBack() noexcept;

        const size_t budget;
        size_t warmed=0, used=0;
        size_t bytes=0, peak=0, hits=0, evictions=0, bypasses=0;
        std::mutex sync;
        std::vector<Slot> slots;
        uint32_t head=kInvalidSlot, tail=kInvalidSlot, freeHead=kInvalidSlot;
        std::unordered_map<std::string,uint32_t,TransparentStringHash,std::equal_to<>> files;
      };

    static bool soundLogEnabled();
    static bool prepare(std::string_view name);
    enum class Source { Effect, File };
    SoundFx(Cache& cache, std::string_view name, Source source=Source::Effect);
    SoundFx(SoundFx&&)=default;
    SoundFx& operator=(SoundFx&&)=default;

    struct Sample {
      Buffer                sound;
      float                 volume = 0.f;
      bool                  loop = false;
      };

    // A silent simulation still selects the native variant (including its RNG draw).
    Sample selectSample() const;
    Tempest::SoundEffect load(Tempest::SoundDevice& dev, bool& loop) const;

    // Each group is tried in order. A successful group contains the native
    // base selection followed by its contiguous _A variants.
    struct SoundVar {
      std::string file;
      float       vol  = 1.f;
      bool        loop = false;
      };
    using Candidates = std::vector<std::vector<SoundVar>>;
    static Candidates candidates(std::string_view name);
    std::string_view  name() const { return debugName; }

  private:
    Cache*                cache;
    std::vector<SoundVar> inst;
    std::string           debugName;
    void implLoad    (std::string_view name);
    bool addVariant  (const Def::SoundEffect& sfx);
  };

