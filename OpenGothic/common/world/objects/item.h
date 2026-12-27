#pragma once

#include "world/records/itemrecord.h"

#include "graphics/objvisual.h"
#include "modkit/entityid.h"
#include "modkit/itemprops.h"
#include "physics/dynamicworldtypes.h"
#include "placedobject.h"

#include <memory>
#include <optional>

class World;
class Npc;
class Serialize;
class WorldObjects;
struct WorldItmIdContract;
class InventoryRenderer;

class Item : public PlacedObject {
  public:
    enum { MAX_UI_ROWS=6, NSLOT=255 };

    enum Type : uint8_t {
      T_World,
      T_WorldDyn,
      T_Inventory,
      };

    Item(World& owner, size_t     inst, Type type,
         const Tempest::Matrix4x4& initial = Tempest::Matrix4x4::mkIdentity());
    Item(World& owner, std::shared_ptr<ItemRecord> record, uint32_t instance);
    Item(World& owner, Serialize& fin,  Type type);
    Item(Item&&);
    ~Item();
    Item& operator=(Item&&)=delete;

    void        drawInventory(InventoryRenderer& renderer, int x, int y, int w, int h) const;
    static bool drawInventoryRecord(InventoryRenderer& renderer, const ItemRecord& itData,
                                    int x, int y, int w, int h, float spinDeg = 0.f);

    void    drawVobBox(DbgPainter& p) const;
    void    drawVobRay(DbgPainter& p, const Npc& npc) const;

    void    save(Serialize& fout) const override;

    virtual void clearView();
    virtual bool isTorchBurn() const;

    void    setPosition  (float x,float y,float z);
    void    setDirection (float x,float y,float z);
    void    setObjMatrix (const Tempest::Matrix4x4& m);
    virtual void setPhysicsMatrix(const Tempest::Matrix4x4& m);

    bool    isMission() const;
    bool    isEquipped() const { return equipped>0; }
    uint8_t equipCount() const { return equipped;   }
    void    setAsEquipped(bool e);

    virtual void setPhysicsEnable(World& w);
    // Mesh that setPhysicsEnable(World&) builds the body from; loads it once.
    const ProtoMesh* physicsProto();
    void    setPhysicsDisable();
    bool    wakePhysics();
    bool    activatePhysics();
    bool    isPlacedItem() const { return placedZenId!=uint32_t(-1); }
    uint32_t placedItemZenId() const { return placedZenId; }
    const ObjVisual* objVisual() const { return visual.get(); }
    bool    isDynamic() const override;
    float   physicsMass() const { return physic.mass(); }
    Tempest::Vec3 physicsVelocity() const { return physic.velocity(); } // cm/s
    bool    physicsSleeping() const { return physic.isSleeping(); }
    uint32_t physicsBodyId() const { return physic.nativeId(); }
    bool    physicsTouchedByNpc() const { return physic.touchedByNpc(); }
    bool    addSpellImpulse(const Tempest::Vec3& impulseNs, Npc* culprit = nullptr);

    uint8_t slot() const       { return itSlot;  }
    void    setSlot(uint8_t s) { itSlot = s;     }

    std::string_view    displayName() const;
    std::string_view    description() const;
    Tempest::Vec3       displayPosition() const;
    Tempest::Vec3       position() const;
    Tempest::Vec3       midPosition() const;
    const Tempest::Vec3*bBox() const;
    bool                isGold() const;
    ItmFlags            mainFlag() const;
    int32_t             itemFlag() const;

    bool                isMulti() const;
    bool                is2H() const;
    bool                isCrossbow() const;
    bool                isRing() const;
    bool                isArmor() const;
    bool                isSpellShoot() const;
    bool                isSpellOrRune() const;
    bool                isSpell() const;
    bool                isRune() const;
    int32_t             spellId() const;
    int32_t             swordLength() const;

    void                setCount(size_t cnt);
    size_t              count() const;

    std::string_view    uiText(size_t id) const;
    int32_t             uiValue(size_t id) const;
    int32_t             cost() const;
    int32_t             buyCost() const;
    int32_t             sellCost() const;

    bool                checkCond    (const Npc& other) const;
    bool                checkCondUse (const Npc& other,int32_t& atr,int32_t& nv) const;
    bool                checkCondRune(const Npc& other,int32_t& cPl,int32_t& cIt) const;

    const ItemRecord&                    handle() const { return *hitem; }
    ItemRecord&                          mutableHandle();
    const std::shared_ptr<ItemRecord>&   handlePtr();
    bool                                 isSharedRecord() const noexcept;
    size_t                              clsId() const;

    modkit::ItemUid                      uid() const { return itemUid; }
    void                                 setUid(modkit::ItemUid id) { itemUid = id; }
    modkit::EntityId                     entityId() const { return entId; }
    void                                 setEntityId(modkit::EntityId id) { entId = id; }

    const modkit::ItemInstanceProps*     props() const { return instanceProps.get(); }
    modkit::ItemInstanceProps&           mutableProps();
    void                                 setProps(std::optional<modkit::ItemInstanceProps> p);
    std::unique_ptr<modkit::ItemInstanceProps> cloneProps() const;
    bool                                 canStackWith(const Item& other) const;
    bool                                 hasVisualAllocated() const noexcept { return visual != nullptr; }

  protected:
    void                moveEvent() override;
    void                setPhysicsEnable(const ProtoMesh* mesh);

  private:
    friend class WorldObjects;
    friend struct NpcDefinitionContract;
    friend struct WorldItemRemovedContract;
    friend struct WorldPlacedItemsLoadContract;
    friend struct WorldTakeItemContract;
    friend struct WorldItmIdContract;
    void                bindPhysicsEntity();
    void                savePhysics(Serialize& fout) const;
    void                restorePhysics(const Tempest::Matrix4x4& matrix, const Tempest::Vec3& velocity,
                                       const Tempest::Vec3& angular, bool sleeping);
    void                updateMatrix();
    void                ensureUniqueRecord();
    ObjVisual&          ensureVisual();

    std::shared_ptr<ItemRecord>     hitem={};
    uint32_t                       itemInstanceSymbol=uint32_t(-1);
    Tempest::Vec3                   pos={};

    uint32_t                       amount   = 0;
    uint8_t                        equipped = 0;
    uint8_t                        itSlot   = NSLOT;
    bool                           placedAllowed : 1 = true;
    bool                           inPlacedDynamic : 1 = false;
    bool                           inWorldItems : 1 = false;
    uint32_t                       placedZenId = uint32_t(-1);
    uint32_t                       itemArrIdx  = uint32_t(-1);
    uint32_t                       placedItemIdx = uint32_t(-1); // slot in WorldObjects::placedItems
    uint32_t                       unenabledSlot = uint32_t(-1); // slot in WorldObjects::unenabledNonPlacedItems

    modkit::ItemUid                itemUid{};
    modkit::EntityId               entId{};
    std::unique_ptr<modkit::ItemInstanceProps> instanceProps;

    const ProtoMesh*               proto = nullptr;
    std::unique_ptr<ObjVisual>     visual;
    DynamicWorldTypes::Item             physic;
  };
