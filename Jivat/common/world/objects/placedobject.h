#pragma once

#include <Tempest/Matrix4x4>
#include <Tempest/Vec>
#include <memory>
#include <string>
#include <vector>

#include "sceneinstance.h"

class World;
class Serialize;
class Interactive;
class StaticObj;

class PlacedObject {
  public:
    size_t probeBaseBytes() const;

    struct AttachmentSnapshot {
      uint32_t zenId = uint32_t(-1), parentZenId = uint32_t(-1);
      std::string visual;
      bool isLight = false, hasRenderedPosition = false;
      Tempest::Matrix4x4 transform;
      Tempest::Vec3 renderedPosition;
      };

    enum Flags:uint8_t {
      None      = 0,
      Startup   = 0x1 << 0,
      Static    = 0x1 << 1,
      Neighbour = 0x1 << 2,
      Addon     = 0x1 << 3,
      };
    friend Flags operator | (Flags a, Flags b) { return Flags(uint8_t(a) | uint8_t(b)); }
    friend Flags operator & (Flags a, Flags b) { return Flags(uint8_t(a) & uint8_t(b)); }
    friend Flags operator ~ (Flags a)          { return Flags(~uint8_t(a));             }

    PlacedObject(World& owner);
    PlacedObject(const WorldEntities::SceneEntry* parent, World& owner, const WorldEntities::SceneEntry& vob, Flags flags);
    virtual ~PlacedObject();
    const WorldEntities::Key& placementKey() const { return placement; }
    uint32_t handle() const { return runtimeHandle; }
    bool persistent() const { return !placement.path.empty() && !layerObject && role!=WorldEntities::Role::Model; }

    virtual void  save(Serialize& fout) const;

    virtual void  load(Serialize& fin);

    Tempest::Vec3 position() const;
    auto          transform() const -> const Tempest::Matrix4x4& { return physicsPos ? *physicsPos : pos; }
    bool          hasPhysicsTransform() const noexcept { return physicsPos != nullptr; }
    void          setGlobalTransform(const Tempest::Matrix4x4& p);

    auto          localTransform() const -> const Tempest::Matrix4x4& { return local; }
    void          setLocalTransform(const Tempest::Matrix4x4& p);
    virtual bool  setMobState(std::string_view scheme, int32_t st);
    virtual void  collectMobStateReceivers(std::vector<Interactive*>&,
                                           std::vector<StaticObj*>&) {}

    virtual bool  isDynamic() const;
    bool          fromAddon() const { return addonObject; }
    bool          fromNeighbour() const { return neighbourObject; }
    virtual float extendedSearchRadius() const;

  protected:
    World&                            world;
    WorldEntities::Role               role=WorldEntities::Role::Anchor;
  private:
    bool                              layerObject = false;
    bool                              neighbourObject = false, addonObject = false;
  protected:
    uint32_t                          runtimeHandle = uint32_t(-1);
    WorldEntities::Key                placement;

    virtual void  moveEvent();
    virtual void  physicsMoveEvent();
    virtual bool  hasDynamicBody() const;
    virtual void  fillAttachmentSnapshot(AttachmentSnapshot& out) const;
    void          setPhysicsTransform(const Tempest::Matrix4x4& p);

  private:
    friend struct WorldDataContract;
    friend struct WorldMobStateContract;
    friend class SceneComponents;
    friend class WorldObjects;

    // Physics poses are transient: pos/local retain the authored save identity.
    Tempest::Matrix4x4                  pos, local;
    std::unique_ptr<Tempest::Matrix4x4> physicsPos;
    PlacedObject*                       parent = nullptr;

    void          setPhysicsTransformValue(const Tempest::Matrix4x4& p);
    void          clearPhysicsTransform() noexcept { physicsPos.reset(); }
    void          recalculateTransform();
  };

