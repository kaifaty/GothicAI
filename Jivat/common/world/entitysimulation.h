#pragma once

#include "modkit/component.h"
#include "mechanism.h"

#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <set>

class SaveArchive;
namespace modkit { class ContentRegistry; class ModHost; struct PlacementDef; struct WorldMobPlacementDef; }

namespace WorldEntities {

using modkit::EntityId;

// Build before Luau initialization. Slots record the set used to create the
// session, including contributions to worlds which are no longer resident.
using Requirements=std::map<std::string,std::string>;
// `migrations` receives the packages that ship scripts/migrations.luau.
Requirements packageRequirements(const std::filesystem::path& packages,const std::filesystem::path& root={},
                                 std::set<std::string>* migrations=nullptr);
// Data and scripts must be the ones the slot was written with. A package named in `migrations` may change them
// within one major version if it raises its state schema: it converts its own state then.
void requireCompatible(const Requirements& saved,const Requirements& active,const std::set<std::string>& migrations={});
void saveRequirements(SaveArchive& archive,const Requirements& required);
Requirements loadRequirements(SaveArchive& archive);

// A name selects an ordered group. The action belongs to a receiver, never to the name.
enum class Handler : uint8_t { Forward, ToggleLight, ActivateSound, Signal, Interact, Component };
struct TriggerBinding {
  Key owner;
  std::string address;
  Handler handler;
  std::string target; // Forward address or component type
  std::string event{}; // Named event on the receiving component
  };

struct Scene;
Requirements sceneRequirements(std::span<const Scene> scenes,const std::filesystem::path& packages);

struct Scene {
  std::filesystem::path directory;
  std::string onStart;
  std::vector<TriggerBinding> triggers; // registration order, independent of sorted catalogue keys
  };

struct Attachment {
  EntityId parent;
  std::string socket;
  Pose local;
  bool operator==(const Attachment&) const = default;
  };

struct Instance {
  Key prototype;
  Attachment transform;
  std::optional<bool> light, sound;
  bool created=false;
  bool removed=false;
  uint64_t soundReadyAt=0;
  modkit::ItemUid item;
  };

struct Event {
  std::string address, emitter;
  uint64_t due=0, sequence=0;
  bool reverse=false;
  EntityId recipient{};
  std::string component{}, value{};
  TriggerEvent::Type type=TriggerEvent::T_Trigger;
  asset::MoverMessageType message=asset::MoverMessageType::FIXED_DIRECT;
  int32_t key=0;
  bool operator==(const Event&) const = default;
  };

struct Delivery {
  Event event;
  EntityId recipient;
  Handler handler;
  std::string error{};
  bool operator==(const Delivery&) const = default;
  };

// What a session's `worlds/<world>/components` entry was written with and what the scripts declare now: "<component>
// on <placement key>" to its version and defaults. A session loads only when they match for that world.
Requirements savedComponents(SaveArchive& archive,const std::string& entry);
Requirements declaredComponents(const modkit::ModHost& scripts);

// What package data adds to a world by itself, under the keys components are bound to: placements of kind "entity" and
// the mobs of the world's record. What the world's own files place is not here.
std::vector<std::pair<Key,const modkit::PlacementDef*>> packagePlacements(const modkit::ContentRegistry& data,const std::string& world);
std::vector<std::pair<Key,const modkit::WorldMobPlacementDef*>> worldMobs(const modkit::ContentRegistry& data,const std::string& world);

// One logical session across worlds. Only the active world ticks. No view,
// physics body or audio device is needed to edit, dispatch or save state.
class Simulation final {
  public:
    // A live RPG world borrows the session clock and script host. Native
    // adapters advance the same mechanism records as the save codec.
    explicit Simulation(std::string world);
    const Catalogue* catalogueFor(const Key& key) const { return worlds.at(active).catalogueFor(key).get(); }
    void attachNeighbour(std::string_view world,std::shared_ptr<const Catalogue> catalogue);
    static std::shared_ptr<const Catalogue> loadCatalogue(const std::filesystem::path& directory,
                                                          const WorldChunkManifest& manifest);
    const Catalogue& openCatalogue(const std::filesystem::path& directory);
    Mechanisms& mechanisms() { return current().definitions; }
    void bindReceiver(std::string_view name,uint32_t handle);
    void bindInteraction(std::string_view name,EntityId id);
    void resetInteractions();
    const std::vector<uint32_t>& receivers(std::string_view name) const;
    std::span<const EntityId> interactions(std::string_view name) const;
    void postTrigger(const TriggerEvent& event);
    std::vector<TriggerEvent> pendingTriggers() const;
    void saveSession(Serialize& out) const;
    void bindSession(modkit::ModHost* host,Serialize* saved,
                     const std::function<EntityId(const Key&,EntityId)>& resolve,
                     std::function<bool(EntityId)> openDoor);
    void registerSound(const Key& key,const Pose& pose);
    bool activateSound(std::string_view name);
    bool triggerComponent(const TriggerEvent& event,EntityId id);
    void tickSession(uint64_t time,const std::function<void(const TriggerEvent&)>& deliver);

    Simulation(Simulation&&)=default;
    Simulation& operator=(Simulation&&)=default;
    static Simulation newGame(std::string edition, std::span<const Scene> scenes, std::string first,
                              const std::filesystem::path& packages={});
    static Simulation load(const std::filesystem::path& profile, uint32_t slot,
                           std::string edition, std::span<const Scene> scenes,
                           const std::filesystem::path& packages={});
    void save(const std::filesystem::path& profile, uint32_t slot) const;

    const std::string& activeWorld() const { return active; }
    uint64_t time() const { return now; }
    void enter(std::string name);
    EntityId placed(const Key& key) const;
    const Instance* find(EntityId id) const;
    EntityId create(const Key& prototype, Attachment transform);
    modkit::ItemUid takeItem(EntityId id);
    EntityId dropItem(modkit::ItemUid item, Attachment transform);
    void remove(EntityId id);
    void move(EntityId id, Attachment transform);
    void setLight(EntityId id, bool enabled);
    void setSound(EntityId id, bool enabled);
    void soundStarted(EntityId id, bool repeat, uint64_t delay);

    const Mechanism& mechanism(EntityId id) const;
    void unlock(EntityId id);
    bool interact(EntityId id,bool reverse,uint64_t duration);
    void occupy(EntityId id,bool occupied);
    Pose worldPose(EntityId id) const;
    void postComponent(EntityId id, std::string type, std::string event, uint64_t due, std::string value={});
    modkit::ComponentFields componentState(EntityId id,std::string_view type) const;
    size_t componentScriptBytes() const;
    uint64_t componentCalls() const { return calls; }
    void post(std::string address, std::string emitter, uint64_t due,bool reverse=false);
    std::vector<Delivery> tick(uint64_t gameTime);

  private:
    friend class ComponentStream;
    // Only the active stream subscribes. A world switch detaches it, including
    // a round trip to the same catalogue between two publication points.
    struct Changes {
      using Target=std::pair<EntityId,Kind>;
      std::set<Target> dirty;
      std::map<EntityId,std::set<Target>> watched;
      std::map<EntityId,std::set<EntityId>> soundParents;
      std::set<EntityId> movedSounds;
      bool listening=false;
      std::function<void()> leave;
      };
    std::weak_ptr<Changes> changes;
    void changed(EntityId id);
    struct BehaviorRuntime;
    std::shared_ptr<BehaviorRuntime> runtime;
    modkit::ModHost* host=nullptr;
    std::function<bool(EntityId)> openDoor;
    uint64_t calls=0;
    void bindTypes(modkit::ModHost& host,const std::function<EntityId(const Key&)>& resolve);
    std::vector<Event> takeDue(uint64_t time);
    void bindComponents(const std::filesystem::path& packages);
    void dispatchComponent(const Event& event,std::string& error);
    void dispatchSession(const Event& event);
    void advanceMechanisms(uint64_t dt);
    void fire(EntityId id,const TriggerEvent& event);
    void deliver(EntityId id,const TriggerEvent& event);
    struct Source {
      EntityId id;
      Key parent;
      Attachment transform;
      std::optional<bool> light, sound;
      std::string soundName;
      bool pickup=false;
      };
    struct Receiver {
      EntityId id;
      Handler handler;
      std::string target;
      std::string event{};
      };
    struct Group {
      std::vector<uint32_t> receivers;
      std::vector<EntityId> interactions;
      std::vector<Receiver> triggers;
      std::vector<EntityId> sounds;
      };
    struct State {
      std::string indexHash, onStart;
      std::shared_ptr<const Catalogue> catalogue;
      std::map<std::string,std::shared_ptr<const Catalogue>,std::less<>> neighbours;
      std::map<Key,std::shared_ptr<const Catalogue>> importedPickups;
      bool isNeighbour(const Key& key) const {
        const auto slash=key.path.find('/');
        return slash!=std::string::npos && neighbours.contains(std::string_view(key.path).substr(0,slash));
        }
      const std::shared_ptr<const Catalogue>& catalogueFor(const Key& key) const {
        if(!importedPickups.empty())
          if(auto i=importedPickups.find(key);i!=importedPickups.end()) return i->second;
        if(!neighbours.empty()) {
          const auto slash=key.path.find('/');
          if(slash!=std::string::npos) {
            const auto world=std::string_view(key.path).substr(0,slash);
            if(auto it=neighbours.find(world);it!=neighbours.end()) return it->second;
            }
          }
        return catalogue;
        }
      std::vector<TriggerBinding> triggers;
      Mechanisms definitions;
      std::map<Key,std::map<std::string,std::shared_ptr<const modkit::ComponentType>,std::less<>>> bindings;
      std::map<std::pair<EntityId,std::string>,modkit::ComponentFields> fields;
      const modkit::ComponentType& component(EntityId id,std::string_view type) const;
      std::map<EntityId,Mechanism> mechanisms;
      std::set<EntityId> busy, occupied;
      std::map<Key,Source> sources;
      std::map<EntityId,Instance> objects;
      std::map<std::string,Group,std::less<>> routes;
      std::map<std::pair<uint64_t,uint64_t>,Event> pending;
      bool entered=false;
      // Only inactive standalone worlds can reuse a previously written block.
      mutable std::string savedBlock;

      Instance initial(const Key& key) const;
      static void placeMover(Mechanism& m, const Instance& obj);
      void bind();
      void bindInstance(EntityId id, const Instance& obj);
      void unbind(EntityId id, const Instance& obj);
      void checkTransform(EntityId id, const Attachment& transform) const;
      Instance& live(EntityId id);
      };

    Simulation(std::string edition, std::span<const Scene> scenes, const std::filesystem::path& packages);
    void seedPlacements();
    void importPickup(State& into,const Key& prototype);
    State& current() { return worlds.at(active); }
    Requirements required;
    std::string edition, active, destination;
    std::map<std::string,State> worlds;
    EntityId instantiate(const Key& prototype, Attachment transform, modkit::ItemUid item);
    std::map<modkit::ItemUid,Key> inventory;
    modkit::IdGenerator ids;
    uint64_t now=0, nextEvent=1;
    bool ticking=false;
  };

}
