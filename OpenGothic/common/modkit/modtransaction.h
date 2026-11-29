#pragma once

#include "entityid.h"
#include "itemprops.h"
#include "modstate.h"

#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace modkit {

class ContentRegistry;

struct ModEvent final {
  std::string                          name;
  std::map<std::string, ItemPropValue> payload;
  };

// Abstract world interface implemented by both RealWorldAdapter (Gothic2Notr)
// and HeadlessWorldAdapter (gothic-mod-runner / unit tests).
class IWorldAdapter {
  public:
    virtual ~IWorldAdapter() = default;

    virtual EntityId heroId() const = 0;
    virtual bool     entityExists(EntityId id) const = 0;

    virtual size_t   itemCount(EntityId entity, std::string_view canonicalItemId,
                               std::optional<float> minQuality = std::nullopt,
                               std::optional<float> minTemperature = std::nullopt) const = 0;
    virtual int64_t  goldCount(EntityId entity) const = 0;
    virtual int32_t  attribute(EntityId entity, std::string_view attrName) const = 0;
    virtual std::optional<ItemInstanceProps> itemProps(EntityId entity, ItemUid uid) const = 0;
    virtual std::string canonicalItemIdOf(EntityId entity, ItemUid uid) const = 0;

    // Mutations invoked exclusively during TxPlan::commit after full validation.
    virtual bool     consumeItem(EntityId entity, std::string_view canonicalItemId, uint32_t count,
                                 std::optional<float> minQuality, std::optional<float> minTemperature) = 0;
    virtual ItemUid  giveItem(EntityId entity, std::string_view canonicalItemId, uint32_t count,
                              const std::optional<ItemInstanceProps>& props) = 0;
    virtual bool     setItemProps(EntityId entity, ItemUid uid, const ItemInstanceProps& props) = 0;
    virtual bool     modifyGold(EntityId entity, int64_t delta) = 0;
    virtual bool     addXp(EntityId entity, int32_t amount) = 0;
    virtual bool     modifyAttr(EntityId entity, std::string_view attrName, int32_t delta) = 0;
    virtual void     showToast(std::string_view message) = 0;
  };

// Atomic transaction plan collected during `world.transaction(function(tx) ... end)`.
// Validates all preconditions before mutating the world or ModState.
class TxPlan final {
  public:
    explicit TxPlan(std::string modId) : ownerMod(std::move(modId)) {}

    void addConsumeItem(EntityId entity, std::string itemId, uint32_t count,
                        std::optional<float> minQuality = std::nullopt,
                        std::optional<float> minTemperature = std::nullopt);
    void addGiveItem(EntityId entity, std::string itemId, uint32_t count,
                     std::optional<ItemInstanceProps> props = std::nullopt);
    void addSetItemProps(EntityId entity, ItemUid uid, ItemInstanceProps props);
    void addModifyGold(EntityId entity, int64_t delta);
    void addXp(EntityId entity, int32_t amount);
    void addModifyAttr(EntityId entity, std::string attrName, int32_t delta);
    void addSetState(std::string key, ItemPropValue value);
    void addOnceKey(std::string key);
    void addEmitEvent(std::string eventName, std::map<std::string, ItemPropValue> payload);
    void addToast(std::string message);

    bool hasPendingOnceKey(std::string_view key) const;
    const std::string& modId() const noexcept { return ownerMod; }

    bool validate(const IWorldAdapter& world, const ContentRegistry& registry,
                  const ModStateStore& state, std::string& error) const;

    bool commit(IWorldAdapter& world, const ContentRegistry& registry, ModStateStore& state,
                std::vector<ModEvent>& outEvents, std::vector<ItemUid>& outGivenUids,
                std::string& error) const;

  private:
    enum class OpKind : uint8_t {
      ConsumeItem,
      GiveItem,
      SetItemProps,
      ModifyGold,
      AddXp,
      ModifyAttr,
      SetState,
      MarkOnce,
      EmitEvent,
      Toast,
      };

    struct Op final {
      OpKind                           kind = OpKind::Toast;
      EntityId                         entity{};
      ItemUid                          itemUid{};
      std::string                      strA;
      uint32_t                         count = 0;
      int64_t                          delta = 0;
      std::optional<float>             minQuality;
      std::optional<float>             minTemperature;
      std::optional<ItemInstanceProps> props;
      ItemPropValue                    stateVal;
      std::map<std::string, ItemPropValue> payload;
      };

    std::string     ownerMod;
    std::vector<Op> ops;
  };

} // namespace modkit
