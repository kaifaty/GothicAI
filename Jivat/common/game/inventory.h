#pragma once

#include <vector>
#include <memory>
#include <string_view>
#include <string>

#include "game/rpgvocabulary.h"
#include "modkit/entityid.h"

namespace modkit {
struct ItemInstanceProps;
}

class Item;
class World;
class GameRules;
class Npc;
class Interactive;
class Serialize;

class Inventory final {
  public:
    Inventory();
    Inventory(Inventory&&) noexcept = default;
    Inventory& operator = (Inventory&&) noexcept;
    ~Inventory();

    bool         isEmpty() const;
    uint32_t     version() const { return changeVersion; }

    void         load(Serialize& s, Npc& owner);
    void         load(Serialize& s, Interactive& owner, World &w);
    void         save(Serialize& s) const;

    enum IteratorType : uint8_t {
      T_Inventory,
      T_Trade,
      T_Ransack,
      };

    class Iterator {
      public:
        const Item& operator*   () const;
        const Item* operator -> () const;

        size_t      count() const;
        bool        isEquipped() const;
        uint8_t     slot() const;

        Iterator&   operator++();

        bool        isValid() const;

      private:
        Iterator(IteratorType t, const Inventory* owner);
        void skipHidden();

        IteratorType     type  = T_Inventory;
        const Inventory* owner = nullptr;
        size_t           at    = 0;
        size_t           subId = 0;
      friend class Inventory;
      };

    Iterator     iterator(IteratorType t) const;

    int32_t      priceOf(size_t item) const;
    int32_t      buyPriceOf(size_t item) const;
    int32_t      sellPriceOf(size_t item) const;
    int32_t      priceOfUid(modkit::ItemUid uid) const;
    int32_t      buyPriceOfUid(modkit::ItemUid uid) const;
    int32_t      sellPriceOfUid(modkit::ItemUid uid) const;
    size_t       goldCount() const;
    size_t       itemCount(const size_t id) const;
    size_t       countByUid(modkit::ItemUid uid) const;

    static size_t transfer(Inventory& to, Inventory& from, Npc *fromNpc, size_t cls, size_t count, World &wrld);
    static size_t transferByUid(Inventory& to, Inventory& from, Npc* fromNpc,
                                modkit::ItemUid uid, size_t count, World& wrld);

    Item*        getItem(size_t instance);
    Item*        findByUid(modkit::ItemUid uid);
    const Item*  findByUid(modkit::ItemUid uid) const;
    Item*        itemByIndex(uint32_t index) const;
    uint32_t     indexOf(const Item* item) const;
    Item*        addItem(std::unique_ptr<Item>&& p);
    Item*        addItem(std::string_view name, size_t count, World &owner);
    Item*        addItem(size_t cls, size_t count, World &owner);
    void         delItem(size_t cls, size_t count, Npc &owner);
    void         delItemByUid(modkit::ItemUid uid, size_t count, Npc& owner);
    bool         use    (size_t cls, Npc &owner, uint8_t slotHint, bool force);
    bool         useByUid(modkit::ItemUid uid, Npc& owner, uint8_t slotHint, bool force);
    bool         equip  (size_t cls, Npc &owner, bool force);
    bool         unequip(size_t cls, Npc &owner);
    bool         unequipByUid(modkit::ItemUid uid, Npc& owner);
    void         unequip(Item*  cls, Npc &owner);
    void   invalidateCond(Npc &owner);
    void   autoEquipWeapons(Npc &owner);
    void   equipArmor           (int32_t cls, Npc &owner);
    void   equipBestArmor       (Npc &owner);
    void   equipBestMeleeWeapon (Npc &owner);
    void   equipBestRangedWeapon(Npc &owner);
    void   unequipWeapons(GameRules &vm, Npc &owner);
    void   unequipArmor(GameRules &vm, Npc &owner);
    void   clear(GameRules &vm, Npc &owner, bool includeMissionItm = false);
    void   clear(GameRules &vm, Interactive &owner, bool includeMissionItm = false);
    bool   hasSpell(int32_t spl) const;
    bool   hasMissionItems() const;
    bool   hasRangedWeaponWithAmmo() const;

    void   updateArmorView (Npc& owner);
    void   updateSwordView (Npc& owner);
    void   updateBowView   (Npc& owner);
    void   updateShieldView(Npc& owner);
    void   updateRuneView  (Npc& owner);
    void   updateView      (Npc& owner);

    const Item*  activeWeapon() const;
    Item*  activeWeapon();
    void   switchActiveWeaponFist();
    void   switchActiveWeapon(Npc &owner, uint8_t slot);
    void   switchActiveSpell (int32_t spell, Npc &owner);

    Item*  currentArmor()          { return equipState ? equipState->armor  : nullptr; }
    Item*  currentMeleeWeapon()    { return equipState ? equipState->melee  : nullptr; }
    Item*  currentRangedWeapon()   { return equipState ? equipState->range  : nullptr; }
    Item*  currentShield()         { return equipState ? equipState->shield : nullptr; }
    Item*  currentSpell(uint8_t s) { return (equipState && equipState->extra) ? equipState->extra->numslot[s] : nullptr; }
    const Item*  currentSpell(uint8_t s) const { return (equipState && equipState->extra) ? equipState->extra->numslot[s] : nullptr; }
    Item*  findByFlags(ItmFlags f, uint32_t num) const;
    // the carried item of that class (the arrows of a bow: the quiver shows their mesh); nullptr if none
    Item*  itemOfClass(size_t cls) { return findByClass(cls); }

    uint8_t currentSpellSlot() const;
    bool    hasStateItem() const;
    const Item* slotItem(std::string_view slot) const {
      if(equipState==nullptr || equipState->extra==nullptr)
        return nullptr;
      for(const auto& i:equipState->extra->mdlSlots)
        if(i.slot==slot)return i.item;
      return nullptr;
      }
    // the item the npc holds for its state (a beer, a torch, a broom); nullptr if none
    const Item* stateSlotItem() const { return (equipState && equipState->extra) ? equipState->extra->stateSlot.item : nullptr; }

    void   putCurrentToSlot(Npc& owner, std::string_view slot);
    void   putToSlot       (Npc& owner, size_t cls, std::string_view slot);
    bool   clearSlot       (Npc& owner, std::string_view slot, bool remove);
    void   putAmmunition   (Npc& owner, size_t cls, std::string_view slot);
    bool   putState        (Npc& owner, size_t cls, int state);

    static void moveItem(Npc& owner, Inventory& invNpc, Interactive& mobsi);

    void   setCurrentItem(size_t cls);
    void   setStateItem  (size_t cls);

  private:
    friend struct InventoryLazyContract;

    struct MdlSlot final {
      std::string slot;
      Item*       item = nullptr;
      };

    struct ExtraSlots final {
      Item*                numslot[8] = {};
      std::vector<MdlSlot> mdlSlots;
      MdlSlot              ammotSlot;
      MdlSlot              stateSlot;
      };

    struct EquipState final {
      Item*                       armor     = nullptr;
      Item*                       belt      = nullptr;
      Item*                       amulet    = nullptr;
      Item*                       ringL     = nullptr;
      Item*                       ringR     = nullptr;
      Item**                      active    = nullptr;
      Item*                       melee     = nullptr;
      Item*                       range     = nullptr;
      Item*                       shield    = nullptr;
      std::unique_ptr<ExtraSlots> extra;
      int32_t                     curItem   = 0;
      int32_t                     stateItem = 0;
      };

    EquipState& ensureEquip();
    ExtraSlots& ensureExtra();
    static bool checkSlotConditions(Item* next, Npc& owner, bool force);
    bool        setEquipSlot(Item* EquipState::* member, Item* next, Npc& owner, bool force);

    void   implLoad(Npc *owner, World &world, Serialize& s);
    void   implPutState(Npc& owner, size_t cls, std::string_view slot);

    bool   setSlot     (Item*& slot, Item *next, Npc &owner, bool force);
    bool   equipNumSlot(Item *next, uint8_t slotHint, Npc &owner, bool force);
    void   applyArmor  (Item& it, Npc &owner, int32_t sgn);

    Item*  findByClass(size_t cls);
    Item*  findStackable(size_t cls, const modkit::ItemInstanceProps* props);
    bool   useItem    (Item* it, Npc& owner, uint8_t slotHint, bool force);
    void   delItem    (Item* it, size_t count, Npc& owner);
    void   invalidateCond(Item*& slot,  Npc &owner);

    Item*  bestItem       (Npc &owner, ItmFlags f);
    Item*  bestArmor      (Npc &owner);
    Item*  bestMeleeWeapon(Npc &owner);
    Item*  bestRangedWeapon(Npc &owner);

    void   applyWeaponStats(Npc &owner, const Item& weap, int sgn);

    bool        isInEquipSlot(const Item* it) const noexcept;
    void        compactNullItems() noexcept;
    void        sortItems() const;
    static bool less   (const Item &il, const Item &ir);
    static int  orderId(const Item& l);
    static int  orderId(ItmFlags mflg, const std::vector<ItmFlags>& invCatOrder);
    uint8_t     slotId (Item*& slt) const;

    Item*                              readPtr(Serialize& fin);

    mutable std::vector<std::unique_ptr<Item>> items;
    std::unique_ptr<EquipState>                equipState;
    uint32_t                                   changeVersion = 1;
    mutable bool                               sorted        = false;
  };
