#pragma once

// Contract, parity, 0-alloc, and paired micro-benchmark checks for Inventory hot-path
// optimizations (#3368): sortItems(), hasRangedWeaponWithAmmo(), bestItem(), findStackable(),
// delItem(), transfer(), clear(), save()/implLoad().
// Included inside the anonymous namespace of inventory_lazy_contract.cpp.

inline int legacyInventoryOrderId(const Item& it) {
  const auto& invCatOrder = GameHost::inst().inventoryCategoryOrder();
  const auto  mflg        = ItmFlags(it.mainFlag());
  for(size_t i = 0; i < invCatOrder.size(); ++i)
    if(mflg != 0 && (mflg & invCatOrder[i]))
      return int(i);
  return int(invCatOrder.size());
  }

inline bool legacyInventoryLess(const Item& il, const Item& ir) {
  const int ordL = legacyInventoryOrderId(il);
  const int ordR = legacyInventoryOrderId(ir);
  if(ordL < ordR)
    return true;
  if(ordL > ordR)
    return false;

  int32_t lV = 0, rV = 0;
  if(il.mainFlag() & (ItmFlags::ITM_CAT_FOOD | ItmFlags::ITM_CAT_POTION | ItmFlags::ITM_CAT_DOCS)) {
    lV = 0;
    rV = 0;
    } else {
    lV = il.cost();
    rV = ir.cost();
    }

  const ItmFlags lFlag = il.mainFlag();
  const ItmFlags rFlag = ir.mainFlag();
  if(lFlag != rFlag)
    return lFlag < rFlag;
  const int32_t lDmg = il.handle().damage_total;
  const int32_t rDmg = ir.handle().damage_total;
  if(lDmg != rDmg)
    return lDmg > rDmg;
  if(lV != rV)
    return lV > rV;
  const size_t lNegCls = size_t(0) - il.clsId();
  const size_t rNegCls = size_t(0) - ir.clsId();
  if(lNegCls != rNegCls)
    return lNegCls < rNegCls;
  return il.uid().raw < ir.uid().raw;
  }

inline std::vector<uint64_t> collectIteratorUids(const Inventory& inv) {
  std::vector<uint64_t> out;
  for(auto it = inv.iterator(Inventory::T_Inventory); it.isValid(); ++it)
    out.push_back(it->uid().raw);
  return out;
  }

inline void testInventoryHotPathContract(World& world, const TestSymbols& syms) {
  Npc* npc = world.addNpc(syms.humanNpc, Tempest::Vec3{420.f, 0.f, 420.f});
  CHECK(npc != nullptr);
  if(npc == nullptr)
    return;

  // --------------------------------------------------------------------------
  // 1. sortItems(): N<=1 early exit, N<=64 stack 0-alloc path, N>64 heap path,
  //    and exact UID order parity against legacy comparator.
  // --------------------------------------------------------------------------
  {
    Inventory emptyInv;
    uint64_t  allocs = 0, bytes = 0;
    {
      ScopedAllocCounter c(allocs, bytes);
      auto it = emptyInv.iterator(Inventory::T_Inventory);
      CHECK(!it.isValid());
    }
    if constexpr(kCanCountAllocs)
      CHECK(allocs == 0 && bytes == 0);

    Inventory singleInv;
    singleInv.addItem(syms.swd, 1, world);
    {
      ScopedAllocCounter c(allocs, bytes);
      auto it = singleInv.iterator(Inventory::T_Inventory);
      CHECK(it.isValid() && it->clsId() == syms.swd);
    }
    if constexpr(kCanCountAllocs)
      CHECK(allocs == 0 && bytes == 0);

    auto runSortParity = [&](size_t count, bool checkZeroAlloc) {
      Inventory               inv;
      std::vector<const Item*> rawPtrs;
      rawPtrs.reserve(count);
      const std::array<size_t, 10> pool = {
        syms.swd, syms.blade, syms.bow, syms.arm, syms.herb,
        syms.pot, syms.gld, syms.arw, syms.runes[0], syms.runes[1],
        };
      for(size_t i = 0; i < count; ++i) {
        const size_t cls = pool[i % pool.size()];
        auto         it  = std::make_unique<Item>(world, cls, Item::T_Inventory);
        it->mutableProps().unique = true;
        auto& h = it->mutableHandle();
        h.damage_total = (i == 0) ? std::numeric_limits<int32_t>::min()
                                  : int32_t((i * 17u) % 70u) - 10;
        h.value        = (i == 1) ? std::numeric_limits<int32_t>::min()
                                  : int32_t((i * 31u) % 120u);
        if((i % 13u) == 0u)
          h.main_flag = int32_t(ItmFlags::ITM_CAT_DOCS);
        rawPtrs.push_back(it.get());
        inv.addItem(std::move(it));
        }

      std::sort(rawPtrs.begin(), rawPtrs.end(), [](const Item* l, const Item* r) {
        return legacyInventoryLess(*l, *r);
        });
      std::vector<uint64_t> expectedUids;
      expectedUids.reserve(count);
      for(const Item* p : rawPtrs)
        expectedUids.push_back(p->uid().raw);

      uint64_t sAllocs = 0, sBytes = 0;
      {
        ScopedAllocCounter c(sAllocs, sBytes);
        auto               it = inv.iterator(Inventory::T_Inventory);
        CHECK(it.isValid());
      }
      if constexpr(kCanCountAllocs) {
        if(checkZeroAlloc)
          CHECK(sAllocs == 0 && sBytes == 0);
        }

      const auto actualUids = collectIteratorUids(inv);
      CHECK(actualUids == expectedUids);
      };

    runSortParity(48, true);   // stack buffer (<= 64): 0 heap allocs
    runSortParity(192, false); // heap buffer (> 64): exact parity
  }

  // --------------------------------------------------------------------------
  // 2. hasRangedWeaponWithAmmo(): empty, <=8 alternating ammo classes (0 allocs),
  //    and >8 distinct ammo classes overflow fallback.
  // --------------------------------------------------------------------------
  {
    Inventory inv;
    uint64_t  allocs = 0, bytes = 0;
    {
      ScopedAllocCounter c(allocs, bytes);
      CHECK(!inv.hasRangedWeaponWithAmmo());
    }
    if constexpr(kCanCountAllocs)
      CHECK(allocs == 0 && bytes == 0);

    // 128 alternating bows with 2 distinct munition classes (arw and pot), no ammo present.
    for(size_t i = 0; i < 128; ++i) {
      auto bow = std::make_unique<Item>(world, syms.bow, Item::T_Inventory);
      bow->mutableProps().unique = true;
      bow->mutableHandle().munition = int32_t((i % 2u) == 0u ? syms.arw : syms.pot);
      inv.addItem(std::move(bow));
      }
    {
      ScopedAllocCounter c(allocs, bytes);
      CHECK(!inv.hasRangedWeaponWithAmmo());
    }
    if constexpr(kCanCountAllocs)
      CHECK(allocs == 0 && bytes == 0);

    // Add matching ammo for the second class -> true with 0 allocs.
    inv.addItem(syms.pot, 3, world);
    {
      ScopedAllocCounter c(allocs, bytes);
      CHECK(inv.hasRangedWeaponWithAmmo());
    }
    if constexpr(kCanCountAllocs)
      CHECK(allocs == 0 && bytes == 0);

    // >8 distinct munition classes overflow path (12 distinct classes).
    Inventory manyAmmoInv;
    const std::array<size_t, 12> ammoSyms = {
      syms.arw, syms.herb, syms.pot, syms.stp, syms.gld, syms.blt,
      syms.amu, syms.rng, syms.shd, syms.runes[0], syms.runes[1], syms.runes[2],
      };
    for(size_t i = 0; i < ammoSyms.size(); ++i) {
      auto bow = std::make_unique<Item>(world, syms.bow, Item::T_Inventory);
      bow->mutableProps().unique = true;
      bow->mutableHandle().munition = int32_t(ammoSyms[i]);
      manyAmmoInv.addItem(std::move(bow));
      }
    CHECK(!manyAmmoInv.hasRangedWeaponWithAmmo());
    manyAmmoInv.addItem(ammoSyms[11], 1, world);
    CHECK(manyAmmoInv.hasRangedWeaponWithAmmo());
  }

  // --------------------------------------------------------------------------
  // 3. bestItem() via equipBestMeleeWeapon / equipBestRangedWeapon:
  //    cond rejection, tie-breaking (first wins), <=8 & >8 distinct ammo classes.
  // --------------------------------------------------------------------------
  {
    Inventory inv;
    // Un-equippable heavy sword (STR 250 > NPC STR 30) must be rejected.
    inv.addItem(syms.hvy, 1, world);
    // Two identical melee weapons: first must win tie.
    auto swd1 = std::make_unique<Item>(world, syms.blade, Item::T_Inventory);
    swd1->mutableProps().unique = true;
    const uint64_t swd1Uid = swd1->uid().raw;
    inv.addItem(std::move(swd1));

    auto swd2 = std::make_unique<Item>(world, syms.blade, Item::T_Inventory);
    swd2->mutableProps().unique = true;
    inv.addItem(std::move(swd2));

    // Dominated sword with lower damage.
    inv.addItem(syms.swd, 1, world);

    inv.equipBestMeleeWeapon(*npc);
    CHECK(inv.currentMeleeWeapon() != nullptr);
    if(inv.currentMeleeWeapon() != nullptr)
      CHECK(inv.currentMeleeWeapon()->uid().raw == swd1Uid);
    inv.unequipWeapons(world.rules(), *npc);

    // Ranged weapons with 12 distinct munition classes; only ammo #10 is present.
    Inventory rInv;
    const std::array<size_t, 12> ammoSyms = {
      syms.arw, syms.herb, syms.pot, syms.stp, syms.gld, syms.blt,
      syms.amu, syms.rng, syms.shd, syms.runes[0], syms.runes[1], syms.runes[2],
      };
    uint64_t expectedBowUid = 0;
    for(size_t i = 0; i < ammoSyms.size(); ++i) {
      auto bow = std::make_unique<Item>(world, syms.bow, Item::T_Inventory);
      bow->mutableProps().unique     = true;
      bow->mutableHandle().munition  = int32_t(ammoSyms[i]);
      bow->mutableHandle().damage_total = int32_t(100 + i * 10);
      if(i == 10)
        expectedBowUid = bow->uid().raw;
      rInv.addItem(std::move(bow));
      }
    // Highest-damage bow (i==11) lacks ammo; i==10 has ammo and must be chosen.
    rInv.addItem(ammoSyms[10], 5, world);
    rInv.equipBestRangedWeapon(*npc);
    CHECK(rInv.currentRangedWeapon() != nullptr);
    if(rInv.currentRangedWeapon() != nullptr)
      CHECK(rInv.currentRangedWeapon()->uid().raw == expectedBowUid);
    rInv.unequipWeapons(world.rules(), *npc);
  }

  // --------------------------------------------------------------------------
  // 4. findStackable() unique short-circuit, delItem() batch compaction (0 alloc),
  //    and transfer() batch compaction + equipped + self-transfer parity.
  // --------------------------------------------------------------------------
  {
    Inventory src;
    src.addItem(syms.herb, 10, world); // stackable item before unique items
    std::vector<uint64_t> swordUids;
    for(size_t i = 0; i < 200; ++i) {
      auto it = std::make_unique<Item>(world, syms.swd, Item::T_Inventory);
      it->mutableProps().unique = true;
      swordUids.push_back(it->uid().raw);
      src.addItem(std::move(it));
      }
    src.addItem(syms.pot, 5, world); // trailing stackable item
    CHECK(src.itemCount(syms.swd) == 200u);

    // Delete 150 unequipped unique swords in O(N) with 0 heap allocations.
    const uint32_t verBefore = src.version();
    uint64_t       allocs = 0, bytes = 0;
    {
      ScopedAllocCounter c(allocs, bytes);
      src.delItem(syms.swd, 150, *npc);
    }
    if constexpr(kCanCountAllocs)
      CHECK(allocs == 0 && bytes == 0);
    CHECK(src.itemCount(syms.swd) == 50u);
    CHECK(src.itemCount(syms.herb) == 10u);
    CHECK(src.itemCount(syms.pot) == 5u);
    CHECK(src.version() == verBefore + 150u);
    // Remaining 50 swords must preserve original relative order [150..199].
    size_t seenIdx = 150;
    for(uint32_t idx = 0; ; ++idx) {
      auto* it = src.itemByIndex(idx);
      if(it == nullptr)
        break;
      if(it->clsId() == syms.swd) {
        CHECK(seenIdx < swordUids.size() && it->uid().raw == swordUids[seenIdx]);
        ++seenIdx;
        }
      }
    CHECK(seenIdx == 200u);

    // Equip the 2nd remaining sword + put 1st in mdlSlot, then delete 3 swords.
    Item* secondSword = src.findByUid(modkit::ItemUid{swordUids[151]});
    CHECK(secondSword != nullptr);
    if(secondSword != nullptr)
      CHECK(src.useByUid(secondSword->uid(), *npc, Item::NSLOT, true));
    src.putToSlot(*npc, syms.swd, "ZS_RIGHTHAND");
    CHECK(src.currentMeleeWeapon() == secondSword);
    src.delItem(syms.swd, 3, *npc);
    CHECK(src.currentMeleeWeapon() == nullptr);
    CHECK(src.itemCount(syms.swd) == 47u);

    // Transfer 40 swords from src -> dst, verifying order, counts & exact changeVersion deltas.
    Inventory dst;
    const uint32_t srcVerBefore = src.version();
    const uint32_t dstVerBefore = dst.version();
    const size_t   moved        = Inventory::transfer(dst, src, npc, syms.swd, 40, world);
    CHECK(moved == 40u);
    CHECK(src.itemCount(syms.swd) == 7u);
    CHECK(dst.itemCount(syms.swd) == 40u);
    CHECK(src.version() == srcVerBefore + 40u);
    CHECK(dst.version() == dstVerBefore + 80u); // +1 in transfer +1 in to.addItem per stack
    for(uint32_t idx = 0; idx < 40u; ++idx) {
      auto* it = dst.itemByIndex(idx);
      CHECK(it != nullptr && it->uid().raw == swordUids[153u + idx]);
      }

    // Repeated small-batch non-stackable addItem(cls, 2, world) must preserve geometric vector growth
    // (same O(log N) allocation profile as 1-by-1 emplace_back, not O(N^2) exact-size reallocations).
    {
      constexpr size_t Batches = 128;
      Inventory        singleInv;
      uint64_t         singleAllocs = 0, singleBytes = 0;
      {
        ScopedAllocCounter c(singleAllocs, singleBytes);
        for(size_t k = 0; k < Batches * 2u; ++k)
          singleInv.addItem(syms.swd, 1, world);
      }
      Inventory batchInv;
      uint64_t  batchAllocs = 0, batchBytes = 0;
      {
        ScopedAllocCounter c(batchAllocs, batchBytes);
        for(size_t b = 0; b < Batches; ++b)
          batchInv.addItem(syms.swd, 2, world);
      }
      CHECK(singleInv.itemCount(syms.swd) == Batches * 2u);
      CHECK(batchInv.itemCount(syms.swd) == Batches * 2u);
      if constexpr(kCanCountAllocs) {
        CHECK(batchAllocs <= singleAllocs + 2u);
        CHECK(batchBytes <= singleBytes + 4096u);
        }
    }

    // Cross-inventory full-stack transfer of stackable items into a non-empty destination stack
    // must consume the source stack cleanly (never duplicate when addItem stacks in place).
    Inventory stackSrc, stackDst;
    stackSrc.addItem(syms.herb, 7, world);
    stackDst.addItem(syms.herb, 5, world);
    const uint32_t sSrcVer = stackSrc.version();
    const uint32_t sDstVer = stackDst.version();
    CHECK(Inventory::transfer(stackDst, stackSrc, npc, syms.herb, 7, world) == 7u);
    CHECK(stackSrc.itemCount(syms.herb) == 0u);
    CHECK(stackSrc.itemByIndex(0) == nullptr);
    CHECK(stackDst.itemCount(syms.herb) == 12u);
    CHECK(stackSrc.version() == sSrcVer + 1u);
    CHECK(stackDst.version() == sDstVer + 2u);

    // Mixed full-stack + trailing partial split transfer (exercises compaction before split Item ctor).
    Inventory splitSrc, splitDst;
    auto      st1 = std::make_unique<Item>(world, syms.herb, Item::T_Inventory);
    st1->setCount(3);
    st1->mutableProps().quality = 1.0f;
    auto      st2 = std::make_unique<Item>(world, syms.herb, Item::T_Inventory);
    st2->setCount(5);
    st2->mutableProps().quality = 2.0f;
    splitSrc.addItem(std::move(st1));
    splitSrc.addItem(std::move(st2));
    const size_t splitMoved = Inventory::transfer(splitDst, splitSrc, npc, syms.herb, 6, world);
    CHECK(splitMoved == 6u);
    CHECK(splitDst.itemCount(syms.herb) == 6u);
    CHECK(splitSrc.itemCount(syms.herb) == 2u);
    CHECK(splitSrc.itemByIndex(0) != nullptr && splitSrc.itemByIndex(1) == nullptr);

    // Transfer with an equipped item and fromNpc == nullptr must stop safely without leaving nulls.
    Item* equippedDst = dst.findByUid(modkit::ItemUid{swordUids[154]});
    CHECK(equippedDst != nullptr);
    if(equippedDst != nullptr)
      CHECK(dst.useByUid(equippedDst->uid(), *npc, Item::NSLOT, true));
    Inventory errTo;
    const size_t movedBeforeErr = Inventory::transfer(errTo, dst, nullptr, syms.swd, 10, world);
    CHECK(movedBeforeErr == 1u); // item 153 moved before hitting equipped 154
    CHECK(errTo.itemCount(syms.swd) == 1u);
    CHECK(dst.itemCount(syms.swd) == 39u);
    // Verify dst has no null slots (itemByIndex up to size is valid).
    for(uint32_t idx = 0; idx < 39u; ++idx)
      CHECK(dst.itemByIndex(idx) != nullptr);

    // Transfer with fromNpc != nullptr must unequip and move equipped item cleanly.
    const size_t movedWithNpc = Inventory::transfer(errTo, dst, npc, syms.swd, 5, world);
    CHECK(movedWithNpc == 5u);
    CHECK(dst.currentMeleeWeapon() == nullptr);
    CHECK(errTo.itemCount(syms.swd) == 6u);

    // Self-transfer (&to == &from): stackable (partial & full) and unique (order & changeVersion).
    Inventory selfStack;
    selfStack.addItem(syms.herb, 10, world);
    const uint32_t ssVer0 = selfStack.version();
    CHECK(Inventory::transfer(selfStack, selfStack, npc, syms.herb, 4, world) == 4u);
    CHECK(selfStack.itemCount(syms.herb) == 10u);
    CHECK(selfStack.version() == ssVer0 + 3u);
    const uint32_t ssVer1 = selfStack.version();
    CHECK(Inventory::transfer(selfStack, selfStack, npc, syms.herb, 10, world) == 10u);
    CHECK(selfStack.itemCount(syms.herb) == 10u);
    CHECK(selfStack.version() == ssVer1 + 3u);

    Inventory selfUnique;
    std::array<uint64_t, 3> suUids{};
    for(size_t k = 0; k < 3; ++k) {
      auto u = std::make_unique<Item>(world, syms.swd, Item::T_Inventory);
      u->mutableProps().unique = true;
      suUids[k] = u->uid().raw;
      selfUnique.addItem(std::move(u));
      }
    const uint32_t suVer0 = selfUnique.version();
    CHECK(Inventory::transfer(selfUnique, selfUnique, npc, syms.swd, 2, world) == 2u);
    CHECK(selfUnique.itemCount(syms.swd) == 3u);
    CHECK(selfUnique.version() == suVer0 + 6u);
    CHECK(selfUnique.itemByIndex(0) != nullptr && selfUnique.itemByIndex(0)->uid().raw == suUids[2]);
    CHECK(selfUnique.itemByIndex(1) != nullptr && selfUnique.itemByIndex(1)->uid().raw == suUids[0]);
    CHECK(selfUnique.itemByIndex(2) != nullptr && selfUnique.itemByIndex(2)->uid().raw == suUids[1]);
  }

  // --------------------------------------------------------------------------
  // 5. clear() (Npc and Interactive overloads): 0-alloc in-place compaction &
  //    exact equipped / mission item retention order.
  // --------------------------------------------------------------------------
  {
    Inventory npcInv;
    auto      normal1 = std::make_unique<Item>(world, syms.swd, Item::T_Inventory);
    auto      mission = std::make_unique<Item>(world, syms.amu, Item::T_Inventory);
    auto      eqSword = std::make_unique<Item>(world, syms.blade, Item::T_Inventory);
    auto      normal2 = std::make_unique<Item>(world, syms.herb, Item::T_Inventory);
    normal1->mutableProps().unique = true;
    mission->mutableProps().unique = true;
    mission->mutableHandle().flags = mission->mutableHandle().flags | ItemFlag::MISSION;
    eqSword->mutableProps().unique = true;
    const uint64_t missionUid = mission->uid().raw;
    const uint64_t eqUid      = eqSword->uid().raw;

    npcInv.addItem(std::move(normal1));
    npcInv.addItem(std::move(mission));
    npcInv.addItem(std::move(eqSword));
    npcInv.addItem(std::move(normal2));
    CHECK(npcInv.useByUid(modkit::ItemUid{eqUid}, *npc, Item::NSLOT, true));

    uint64_t allocs = 0, bytes = 0;
    {
      ScopedAllocCounter c(allocs, bytes);
      npcInv.clear(world.rules(), *npc, false);
    }
    if constexpr(kCanCountAllocs)
      CHECK(allocs == 0 && bytes == 0);
    CHECK(npcInv.itemByIndex(0) != nullptr && npcInv.itemByIndex(0)->uid().raw == missionUid);
    CHECK(npcInv.itemByIndex(1) != nullptr && npcInv.itemByIndex(1)->uid().raw == eqUid);
    CHECK(npcInv.itemByIndex(2) == nullptr);

    {
      ScopedAllocCounter c(allocs, bytes);
      npcInv.clear(world.rules(), *npc, true);
    }
    if constexpr(kCanCountAllocs)
      CHECK(allocs == 0 && bytes == 0);
    CHECK(npcInv.itemByIndex(0) != nullptr && npcInv.itemByIndex(0)->uid().raw == eqUid);
    CHECK(npcInv.itemByIndex(1) == nullptr);
    npcInv.unequipWeapons(world.rules(), *npc);

    // Interactive overload (keeps mission items only when includeMissionItm == false).
    Interactive* chest = world.mobsiById(0);
    CHECK(chest != nullptr);
    if(chest != nullptr) {
      Inventory chestInv;
      auto      cNorm = std::make_unique<Item>(world, syms.herb, Item::T_Inventory);
      auto      cMiss = std::make_unique<Item>(world, syms.rng, Item::T_Inventory);
      cMiss->mutableHandle().flags = cMiss->mutableHandle().flags | ItemFlag::MISSION;
      const uint64_t cMissUid = cMiss->uid().raw;
      chestInv.addItem(std::move(cNorm));
      chestInv.addItem(std::move(cMiss));
      {
        ScopedAllocCounter c(allocs, bytes);
        chestInv.clear(world.rules(), *chest, false);
      }
      if constexpr(kCanCountAllocs)
        CHECK(allocs == 0 && bytes == 0);
      CHECK(chestInv.itemByIndex(0) != nullptr && chestInv.itemByIndex(0)->uid().raw == cMissUid);
      CHECK(chestInv.itemByIndex(1) == nullptr);
      }
  }

  // --------------------------------------------------------------------------
  // 6. save() / implLoad(): single-pass slot index resolution for both <=32
  //    stack path and >32 heap overflow path (with duplicate slot pointers).
  // --------------------------------------------------------------------------
  {
    Inventory fullInv;
    for(size_t i = 0; i < 80; ++i) {
      auto filler = std::make_unique<Item>(world, syms.swd, Item::T_Inventory);
      filler->mutableProps().unique = true;
      fullInv.addItem(std::move(filler));
      }
    fullInv.addItem(syms.arm, 1, world);
    fullInv.addItem(syms.blt, 1, world);
    fullInv.addItem(syms.amu, 1, world);
    Item* ring1 = fullInv.addItem(syms.rng, 1, world);
    Item* ring2 = fullInv.addItem(syms.rng, 1, world);
    fullInv.addItem(syms.blade, 1, world);
    fullInv.addItem(syms.bow, 1, world);
    fullInv.addItem(syms.shd, 1, world);
    fullInv.addItem(syms.arw, 10, world);
    fullInv.addItem(syms.pot, 2, world);
    for(size_t i = 0; i < 8; ++i)
      fullInv.addItem(syms.runes[i], 1, world);

    CHECK(fullInv.use(syms.arm, *npc, Item::NSLOT, true));
    CHECK(fullInv.use(syms.blt, *npc, Item::NSLOT, true));
    CHECK(fullInv.use(syms.amu, *npc, Item::NSLOT, true));
    CHECK(ring1 != nullptr && fullInv.useByUid(ring1->uid(), *npc, Item::NSLOT, true));
    CHECK(ring2 != nullptr && fullInv.useByUid(ring2->uid(), *npc, Item::NSLOT, true));
    CHECK(fullInv.use(syms.blade, *npc, Item::NSLOT, true));
    CHECK(fullInv.use(syms.bow, *npc, Item::NSLOT, true));
    CHECK(fullInv.use(syms.shd, *npc, Item::NSLOT, true));
    for(uint8_t i = 0; i < 8; ++i)
      CHECK(fullInv.use(syms.runes[i], *npc, uint8_t(3u + i), true));
    fullInv.switchActiveWeapon(*npc, 5);
    fullInv.putAmmunition(*npc, syms.arw, "ZS_RIGHTHAND");
    CHECK(fullInv.putState(*npc, syms.pot, 0));
    fullInv.putCurrentToSlot(*npc, "ZS_LEFTHAND");
    // Add 18 distinct mdlSlots (totalSlots = 18 + 18 = 36 > 32) including duplicate pointer to blade.
    for(size_t s = 0; s < 18; ++s) {
      const std::string slotName = "ZS_SLOT_" + std::to_string(s);
      fullInv.putToSlot(*npc, (s % 2u == 0u) ? syms.blade : syms.pot, slotName);
      }

    std::vector<uint8_t> savedBytes;
    {
      Tempest::MemWriter w(savedBytes);
      Serialize          fout(w);
      fout.setContext(&world);
      fout.setEntry("inventory");
      fullInv.save(fout);
    }
    Inventory reloaded;
    {
      Tempest::MemReader r(savedBytes);
      Serialize          fin(r);
      fin.setContext(&world);
      CHECK(fin.setEntry("inventory"));
      reloaded.load(fin, *npc);
    }
    CHECK(reloaded.currentArmor() != nullptr && reloaded.currentArmor()->clsId() == syms.arm);
    CHECK(InventoryLazyContract::belt(reloaded) != nullptr && InventoryLazyContract::belt(reloaded)->clsId() == syms.blt);
    CHECK(InventoryLazyContract::amulet(reloaded) != nullptr && InventoryLazyContract::amulet(reloaded)->clsId() == syms.amu);
    CHECK(InventoryLazyContract::ringL(reloaded) != nullptr && InventoryLazyContract::ringL(reloaded)->clsId() == syms.rng);
    CHECK(InventoryLazyContract::ringR(reloaded) != nullptr && InventoryLazyContract::ringR(reloaded)->clsId() == syms.rng);
    CHECK(InventoryLazyContract::ringL(reloaded) != InventoryLazyContract::ringR(reloaded));
    CHECK(reloaded.currentMeleeWeapon() != nullptr && reloaded.currentMeleeWeapon()->clsId() == syms.blade);
    CHECK(reloaded.currentRangedWeapon() != nullptr && reloaded.currentRangedWeapon()->clsId() == syms.bow);
    CHECK(reloaded.currentShield() != nullptr && reloaded.currentShield()->clsId() == syms.shd);
    CHECK(reloaded.currentSpellSlot() == 5u);
    CHECK(InventoryLazyContract::ammotSlotItem(reloaded) != nullptr &&
          InventoryLazyContract::ammotSlotItem(reloaded)->clsId() == syms.arw);
    CHECK(reloaded.stateSlotItem() != nullptr && reloaded.stateSlotItem()->clsId() == syms.pot);
    for(uint8_t i = 0; i < 8; ++i)
      CHECK(reloaded.currentSpell(i) != nullptr && reloaded.currentSpell(i)->clsId() == syms.runes[i]);
    CHECK(InventoryLazyContract::mdlSlotsCount(reloaded) == 18u);
    for(size_t s = 0; s < 18; ++s) {
      const std::string slotName = "ZS_SLOT_" + std::to_string(s);
      const Item*       sl       = reloaded.slotItem(slotName);
      CHECK(sl != nullptr && sl->clsId() == ((s % 2u == 0u) ? syms.blade : syms.pot));
      }
    fullInv.unequipWeapons(world.rules(), *npc);
    fullInv.unequipArmor(world.rules(), *npc);
  }

  // --------------------------------------------------------------------------
  // 7. Paired micro-benchmark (hasRangedWeaponWithAmmo O(N^2) vs O(N), sortItems).
  // --------------------------------------------------------------------------
  {
    using Clock = std::chrono::steady_clock;
    constexpr size_t N = 256;
    Inventory        benchInv;
    std::vector<const Item*> legacyItems;
    legacyItems.reserve(N);
    for(size_t i = 0; i < N; ++i) {
      auto bow = std::make_unique<Item>(world, syms.bow, Item::T_Inventory);
      bow->mutableProps().unique    = true;
      bow->mutableHandle().munition = int32_t((i % 2u) == 0u ? syms.arw : syms.pot);
      legacyItems.push_back(bow.get());
      benchInv.addItem(std::move(bow));
      }

    auto legacyHasAmmo = [&]() -> bool {
      uint32_t munition = 0;
      for(const Item* i : legacyItems) {
        const uint32_t cls = uint32_t(i->handle().munition);
        if(cls > 0 && cls != munition) {
          for(const Item* it : legacyItems)
            if(it->clsId() == cls)
              return true;
          munition = cls;
          }
        }
      return false;
      };

    constexpr int Iters = 200;
    const auto    t0    = Clock::now();
    int           bAcc  = 0;
    for(int r = 0; r < Iters; ++r)
      bAcc += int(legacyHasAmmo());
    const double baseUs = std::chrono::duration<double, std::micro>(Clock::now() - t0).count();

    const auto t1   = Clock::now();
    int        oAcc = 0;
    for(int r = 0; r < Iters; ++r)
      oAcc += int(benchInv.hasRangedWeaponWithAmmo());
    const double optUs = std::chrono::duration<double, std::micro>(Clock::now() - t1).count();
    CHECK(bAcc == oAcc && oAcc == 0);
    std::printf(
        "[bench Inventory hotpath N=%zu x%d] hasRangedWeaponWithAmmo: baseline=%.1f us, opt=%.1f us (%.1fx)\n",
        N, Iters, baseUs, optUs, optUs > 0.0 ? (baseUs / optUs) : 0.0);
  }

  world.removeNpc(*npc);
  }
