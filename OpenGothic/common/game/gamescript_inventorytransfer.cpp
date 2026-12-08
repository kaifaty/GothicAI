#include "gamescript_inventorytransfer.h"

#include "daedalus/classes.h"
#include "modkit/rpg_rules.h"
#include "world/objects/npc.h"

namespace InventoryTransfer {

Result run(Npc* giver, Npc* taker, uint32_t item, int32_t amount,
           std::string_view previousItemName, const Text& text, const daedalus::IItem* prepared) {
  modkit::TransferNoticeConfig cfg;
  cfg.gold       = text.gold;
  cfg.goldGiven  = text.goldGiven;
  cfg.goldTaken  = text.goldTaken;
  cfg.itemGiven  = text.itemGiven;
  cfg.itemTaken  = text.itemTaken;
  cfg.itemsGiven = text.itemsGiven;
  cfg.itemsTaken = text.itemsTaken;
  cfg.goldGivenY = text.goldGivenY;
  cfg.goldTakenY = text.goldTakenY;
  cfg.itemGivenY = text.itemGivenY;
  cfg.itemTakenY = text.itemTakenY;

  const auto makePrepared = [prepared]() -> std::shared_ptr<ItemRecord> {
    return prepared != nullptr ? std::make_shared<daedalus::IItem>(*prepared) : nullptr;
    };

  auto core = modkit::RpgInventoryTransfer::run(
    giver,
    taker,
    item,
    amount,
    previousItemName,
    cfg,
    prepared,
    prepared != nullptr ? prepared->symbol_index() : 0u,
    nullptr,
    prepared != nullptr ? modkit::RpgInventoryTransfer::MakePreparedRecordFn(makePrepared)
                        : modkit::RpgInventoryTransfer::MakePreparedRecordFn{});

  Result result;
  result.value       = core.value;
  result.itemChanged = core.itemChanged;
  result.item        = core.item;
  result.itemName    = std::move(core.itemName);
  if(core.notice)
    result.notice = Notice{std::move(core.notice->text), core.notice->y};
  return result;
  }

}
