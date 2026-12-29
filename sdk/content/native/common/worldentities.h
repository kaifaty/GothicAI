#pragma once

#include "worldchunkmanifest.h"

#include <atomic>
#include <compare>
#include <map>
#include <memory>
#include <span>
#include <string_view>
#include <variant>

// Immutable authored identity. Simulation IDs belong to the session, never to the cook.
namespace WorldEntities {

struct Key {
  std::string path;
  static Key placed(std::string_view world, std::string_view provider, std::string_view object);
  Key child(std::string_view socket, std::string_view object) const;
  auto operator<=>(const Key&) const = default;
  };

struct Pose {
  asset::Vec3 position;
  asset::Mat3 rotation = asset::Mat3::identity();
  bool operator==(const Pose&) const = default;
  };

struct Start {
  std::string name;
  bool freePoint=false;
  bool operator==(const Start&) const = default;
  };

struct Light {
  std::string name, preset, flare, cookie;
  asset::Color color {255,196,128,255};
  float range=800, cone=0;
  uint8_t type=0, quality=0;
  bool stationary=false, enabled=true, movable=true;
  std::vector<float> rangeScale;
  std::vector<asset::Color> colors;
  float rangeFps=0, colorFps=0;
  bool smoothRange=true, smoothColor=true;
  bool operator==(const Light&) const = default;
  };

struct Sound {
  std::string name, clip, alternate;
  float radius=0, volume=100, delay=0, variation=0, cone=0;
  float startHour=0, endHour=24;
  uint8_t mode=1, volumeType=0;
  bool enabled=false, ambient=false, obstruction=true;
  bool operator==(const Sound&) const = default;
  };

struct Model {
  std::string asset;
  uint8_t wind=0;
  float strength=0;
  bool decal=false;
  float width=0, height=0, offsetX=0, offsetY=0, fps=0;
  uint8_t alpha=0, weight=0;
  bool twoSided=false, ignoreDaylight=false;
  bool operator==(const Model&) const = default;
  };
// Static triangle shape. Friction and surface group come from the colliding
// materials in this asset, independently of the appearance or its LOD.
struct Collision { std::string asset; float massKg=0; bool operator==(const Collision&) const = default; };
struct Animation { std::string asset; bool operator==(const Animation&) const = default; };

struct Interaction {
  enum Type : uint8_t { Generic, Door, Switch, Container, Bed, Ladder };
  std::string name, target, key, combination;
  int32_t states=0;
  uint8_t type=Generic;
  bool locked=false, rewind=false;
  bool operator==(const Interaction&) const = default;
  };

struct Signal {
  enum Type : uint8_t { Relay, Mover, Controller, Level, Adapter };
  std::string name, target, destination, entrance;
  uint32_t order=0, limit=UINT32_MAX;
  float delay=0, cooldown=0;
  int32_t key=0;
  uint8_t type=Relay, message=0;
  bool enabled=true, untrigger=true, activate=true, touch=true, npc=true, player=true, object=true;
  bool operator==(const Signal&) const = default;
  };

struct Motion {
  struct Frame {
    asset::Vec3 position;
    asset::Quat rotation;
    bool operator==(const Frame&) const = default;
    };
  std::vector<Frame> frames;
  float speed=0, hold=0;
  uint8_t behavior=0, easing=0, curve=0;
  bool orient=false;
  bool operator==(const Motion&) const = default;
  };

// A prototype reference is independent of session entity and inventory IDs.
struct Pickup {
  std::string instance;
  bool operator==(const Pickup&) const = default;
  };

struct Music {
  std::string name;
  bool fallback=false;
  bool operator==(const Music&) const = default;
  };

struct Particle {
  std::string name, visual, effect;
  bool controlled=false, running=true, killWhenDone=false;
  uint8_t facing=0;
  int32_t bias=0;
  Model sprite;
  bool operator==(const Particle&) const = default;
  };

struct SceneCamera {
  struct Frame {
    asset::Vec3 position;
    float time=0;
    uint8_t motion=0;
    bool operator==(const Frame&) const = default;
    };
  std::string name;
  std::vector<Frame> positions, targets;
  float duration=0, delay=0;
  bool movable=false, untrigger=false;
  bool operator==(const SceneCamera&) const = default;
  };

struct Damage {
  std::string name;
  float amount=0, repeat=0;
  bool barrier=false, blunt=false, edge=false, fire=false, fly=false, magic=false, point=false, fall=false;
  bool operator==(const Damage&) const = default;
  };

// On-disk tags. Changing the order requires a format version change.
enum class Kind : uint8_t { Start, Light, Sound, Model, Collision, Animation, Interaction, Signal, Motion, Pickup, Music, Particle, SceneCamera, Damage };
using Component = std::variant<Start,Light,Sound,Model,Collision,Animation,Interaction,Signal,Motion,Pickup,Music,Particle,SceneCamera,Damage>;

struct Placement {
  Key key, parent;
  std::string socket;
  Pose world;
  asset::Aabb bounds;
  std::vector<Component> components;
  uint32_t soundOrder=0;
  };

constexpr uint32_t NoParent = UINT32_MAX;
struct PlacementDetail {
  uint32_t owner=NoParent;
  std::string socket;
  Pose local;
  asset::Aabb bounds;
  };

struct SoundDefaults {
  std::string name;
  float radius=0;
  uint32_t order=0;
  bool enabled=false;
  };

// Identity and routing live as long as the catalogue. Poses and bounds do not.
struct Entity {
  Key key;
  uint32_t parent = NoParent; // local index, never persisted in a game slot
  ChunkId cell;
  uint32_t mask = 0;
  bool lightEnabled=false;
  std::shared_ptr<const SoundDefaults> sound;
  bool has(Kind kind) const { return size_t(kind)<std::variant_size_v<Component> && (mask & (1u<<unsigned(kind)))!=0; }
  };

struct Block {
  Kind kind;
  ChunkId cell;
  uint64_t offset;
  uint32_t size, checksum;
  std::vector<uint32_t> owners;
  };

struct Entry {
  uint32_t entity;
  Component value;
  };

// Conversion inputs only. The previous directory is never a publication target.
struct BuildInput {
  std::filesystem::path previous;
  std::string revision;
  std::filesystem::path newDestination(std::filesystem::path path,bool allowEmpty=false) const;
  };

struct BuildStats {
  size_t reused=0, rebuilt=0, corrupt=0, removed=0;
  size_t pagesReused=0, pagesRebuilt=0;
  size_t added=0, changed=0, damagedPages=0;
  std::string reason;
  std::string summary() const;
  };

class Catalogue final {
  public:
    struct Page {
      ChunkId cell;
      uint64_t offset=0;
      uint32_t size=0, checksum=0, first=0, count=0;
      };
    // The destination is a new directory. No existing catalogue is replaced.
    static BuildStats write(const std::filesystem::path& destination, const WorldChunkManifest& world,
                            std::vector<Placement> placements, const BuildInput& input={});
    static Catalogue open(const std::filesystem::path& directory, const WorldChunkManifest& world);
    // Derived archives retain the open generation while reads are in flight.
    void pack(const std::filesystem::path& file,const WorldChunkManifest& world,std::string_view fingerprint) const;
    static Catalogue openArchive(const std::filesystem::path& file,const WorldChunkManifest& world,std::string_view fingerprint);
    void verify() const;
    void writeLayer(const std::filesystem::path& file,const Catalogue& replacement) const;
    void applyLayer(const std::filesystem::path& file);
    bool overridden(Kind kind,uint32_t owner) const;
    void applyTo(std::span<Placement> placements) const;
    std::span<const Entity> identities() const { return rows; }
    std::span<const Page> pages() const { return locations; }
    // The returned vector owns a snapshot. No pointers into a replaceable cache.
    std::vector<PlacementDetail> details(ChunkId cell) const;
    std::span<const Block> blocks() const { return directory; }
    const Entity* find(const Key& key) const;
    const Block* block(Kind kind, ChunkId cell) const;
    // A cancelled read returns no entries, never a partial block.
    std::vector<Entry> read(Kind kind, ChunkId cell, const std::atomic_bool* cancelled=nullptr) const;
    struct ReadPart {
      const Block* block;
      const std::atomic_bool* cancelled;
      std::vector<Entry>* entries;
      std::string* error;
      uint64_t transferred=0;
      };
    // Blocks belong to this catalogue, in ascending file order. Outputs own
    // their decoded data and never borrow the worker's scratch space.
    bool adjacent(const Block& left,const Block& right) const;
    void readBatch(std::span<ReadPart> parts,std::span<uint8_t> buffer,uint64_t& reads,uint64_t& bytes) const;
    static uint64_t openHandles();

  private:
    struct Archive;
    const Archive* ownerOf(const Block& part) const;
    std::vector<Entry> decodeBlock(const Block& part,std::span<const uint8_t> bytes,const std::atomic_bool* cancelled) const;
    static Catalogue decode(const std::filesystem::path& directory,const WorldChunkManifest& world,
                            std::span<const uint8_t> bytes,bool archived);
    std::vector<uint8_t> indexBytes() const;
    static const char* blockFile(Kind kind);
    std::vector<uint8_t> pageBytes(const Page& page) const;
    std::vector<uint8_t> blockBytes(const Block& block,const std::atomic_bool* cancelled) const;
    std::shared_ptr<Archive> archive;
    struct Layer {
      std::shared_ptr<Archive> file;
      Block original;
      std::vector<uint32_t> changed;
      };
    std::map<size_t,Layer> layers;
    std::string layerBase;
    WorldChunkSource source;
    std::filesystem::path root;
    std::vector<Entity> rows;
    std::vector<Page> locations;
    std::vector<uint32_t> pageOwners;
    std::vector<uint8_t> inlinePages; // only for pre-paging v2 bases
    std::vector<Block> directory;
  };

// Compile a standalone world.json directly, without a Gothic object tree.
std::vector<Placement> readStandalone(const std::filesystem::path& worldDir, std::string_view provider);
BuildStats writeStandalone(const std::filesystem::path& worldDir, std::string_view provider,
                           const std::filesystem::path& destination, const BuildInput& input={});

}
