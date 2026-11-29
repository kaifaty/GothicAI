#pragma once

#include "contentregistry.h"
#include "entityid.h"
#include "modtransaction.h"

#include <map>
#include <memory>
#include <string>
#include <vector>

class World;

namespace modkit {

// Real engine adapter bridging IWorldAdapter to OpenGothic's World/Npc/Inventory/Item (RPG layer).
class RealWorldAdapter final : public IWorldAdapter {
  public:
    explicit RealWorldAdapter(World& world) : wrld(world) {}

    EntityId heroId() const override;
    bool     entityExists(EntityId id) const override;

    size_t   itemCount(EntityId entity, std::string_view canonicalItemId,
                       std::optional<float> minQuality = std::nullopt,
                       std::optional<float> minTemperature = std::nullopt) const override;
    int64_t  goldCount(EntityId entity) const override;
    int32_t  attribute(EntityId entity, std::string_view attrName) const override;
    std::optional<ItemInstanceProps> itemProps(EntityId entity, ItemUid uid) const override;
    std::string canonicalItemIdOf(EntityId entity, ItemUid uid) const override;

    bool     consumeItem(EntityId entity, std::string_view canonicalItemId, uint32_t count,
                         std::optional<float> minQuality, std::optional<float> minTemperature) override;
    ItemUid  giveItem(EntityId entity, std::string_view canonicalItemId, uint32_t count,
                      const std::optional<ItemInstanceProps>& props) override;
    bool     setItemProps(EntityId entity, ItemUid uid, const ItemInstanceProps& props) override;
    bool     modifyGold(EntityId entity, int64_t delta) override;
    bool     addXp(EntityId entity, int32_t amount) override;
    bool     modifyAttr(EntityId entity, std::string_view attrName, int32_t delta) override;
    void     showToast(std::string_view message) override;

  private:
    World& wrld;
  };

// Lightweight headless in-memory world adapter for `gothic-mod-runner` and fast C++ contract tests.
class HeadlessWorldAdapter final : public IWorldAdapter {
  public:
    struct Stack final {
      ItemUid                          uid{};
      std::string                      canonicalId;
      uint32_t                         count = 1;
      std::optional<ItemInstanceProps> props;
      };

    struct Actor final {
      EntityId                    id{};
      std::string                 name;
      int64_t                     gold = 0;
      int32_t                     xp   = 0;
      std::map<std::string, int32_t> attrs{
        {"hp", 100}, {"hp_max", 100}, {"mana", 50}, {"mana_max", 50}, {"str", 30}, {"dex", 20}
        };
      std::vector<Stack>          inventory;
      };

    explicit HeadlessWorldAdapter(const ContentRegistry& reg);

    EntityId addActor(std::string name, bool isHero = false);
    EntityId addStation(std::string scheme);

    const Actor* findActor(EntityId id) const;
    Actor*       findActor(EntityId id);
    const std::vector<std::string>& toasts() const noexcept { return toastLog; }

    EntityId heroId() const override { return heroEnt; }
    bool     entityExists(EntityId id) const override;

    size_t   itemCount(EntityId entity, std::string_view canonicalItemId,
                       std::optional<float> minQuality = std::nullopt,
                       std::optional<float> minTemperature = std::nullopt) const override;
    int64_t  goldCount(EntityId entity) const override;
    int32_t  attribute(EntityId entity, std::string_view attrName) const override;
    std::optional<ItemInstanceProps> itemProps(EntityId entity, ItemUid uid) const override;
    std::string canonicalItemIdOf(EntityId entity, ItemUid uid) const override;

    bool     consumeItem(EntityId entity, std::string_view canonicalItemId, uint32_t count,
                         std::optional<float> minQuality, std::optional<float> minTemperature) override;
    ItemUid  giveItem(EntityId entity, std::string_view canonicalItemId, uint32_t count,
                      const std::optional<ItemInstanceProps>& props) override;
    bool     setItemProps(EntityId entity, ItemUid uid, const ItemInstanceProps& props) override;
    bool     modifyGold(EntityId entity, int64_t delta) override;
    bool     addXp(EntityId entity, int32_t amount) override;
    bool     modifyAttr(EntityId entity, std::string_view attrName, int32_t delta) override;
    void     showToast(std::string_view message) override;

  private:
    const ContentRegistry&               registry;
    IdGenerator                          ids;
    EntityId                             heroEnt{};
    std::map<uint64_t, Actor>            actors;
    std::map<uint64_t, std::string>      stations;
    std::vector<std::string>             toastLog;
  };

} // namespace modkit
