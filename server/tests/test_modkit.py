"""Tests for Modkit Phase 3 server projection (protocol v66, ModDesk TurnExtension)."""

from __future__ import annotations

from types import SimpleNamespace

import pytest

from gothic_ai import cli
from gothic_ai.modkit import ModDesk
from gothic_ai.protocol import (
    MODKIT_PROTOCOL,
    PROTOCOL_VERSION,
    InventoryItem,
    ItemPropsSnap,
    ModCatalog,
    ModFact,
    ModFactEntry,
    ModFactionSnap,
    ModInfoSnap,
    ModItemDefSnap,
    ModQuestSnap,
    ModRecipeDefSnap,
    NpcState,
    PlayerState,
    Saved,
    Session,
    Snapshot,
    WorldInfo,
    parse_game_message,
)


def _fake_link() -> SimpleNamespace:
    return SimpleNamespace(listeners=[], snapshots={})


def _sample_catalog() -> ModCatalog:
    return ModCatalog(
        type="mod_catalog",
        mods=[
            ModInfoSnap(id="ember_smithing", version="1.0.0"),
            ModInfoSnap(id="forge_trial", version="1.0.0"),
        ],
        items=[
            ModItemDefSnap(
                id="ember_smithing:ember_blade",
                name="Ember Blade",
                description="A red-hot forged blade imbued with lingering forge embers.",
                value=500,
                damage_total=60,
                ai_tags=["weapon", "ember", "crafted"],
            )
        ],
        recipes=[
            ModRecipeDefSnap(
                id="ember_smithing:forge_ember_blade",
                title="Forge Ember Blade",
                station_scheme="BSANVIL",
                outputs=["ember_smithing:ember_blade"],
            )
        ],
        quests=[
            ModQuestSnap(
                id="forge_trial:trial_of_embers",
                title="Trial of Embers",
                status="running",
                summary="Harad challenged the hero to forge an Ember Blade.",
                entries=["I forged the Ember Blade. I should show it to Harad."],
            )
        ],
        factions=[
            ModFactionSnap(id="gothic:blacksmiths", name="Smiths Guild", reputation=25),
            ModFactionSnap(id="gothic:citizens", name="Citizens of Khorinis", reputation=0),
        ],
        facts=[
            ModFactEntry(
                fact_id="forge_trial:blade_ready",
                mod="forge_trial",
                scope="npc",
                subject="VLK_412_HARAD",
                text="The hero forged a glowing Ember Blade at Harad's anvil.",
                tags=["ember_blade", "smithing"],
                t=12000,
            ),
            ModFactEntry(
                fact_id="other:bosper_secret",
                mod="forge_trial",
                scope="npc",
                subject="VLK_413_BOSPER",
                text="Bosper lost his bow in the woods.",
                tags=["secret"],
                t=12100,
            ),
        ],
    )


def _sample_snapshot(npc_id: str = "VLK_412_HARAD") -> Snapshot:
    return Snapshot(
        type="snapshot",
        t=15000,
        world=WorldInfo(name="NEWWORLD.ZEN", day=1, hour=11, minute=0),
        npc=NpcState(
            id=npc_id,
            name="Гарад",
            pos=(5800.0, 270.0, -1420.0),
            rot=90.0,
            hp=100,
            hp_max=100,
            busy=False,
        ),
        player=PlayerState(
            name="Безымянный",
            pos=(5820.0, 270.0, -1420.0),
            distance=20.0,
            melee="Ember Blade",
            mod_items=[
                InventoryItem(
                    item="ember_smithing:ember_blade",
                    canonical_id="ember_smithing:ember_blade",
                    name="Ember Blade",
                    count=1,
                    equipped=True,
                    uid=42,
                    props=ItemPropsSnap(
                        quality=0.75,
                        durability=100.0,
                        max_durability=100.0,
                        temperature=720.0,
                        unique=True,
                    ),
                    ai_tags=["weapon", "ember", "crafted"],
                )
            ],
        ),
    )


def test_protocol_v66_parses_mod_messages() -> None:
    assert PROTOCOL_VERSION == 66
    assert MODKIT_PROTOCOL == 66

    cat = parse_game_message(
        '{"type":"mod_catalog","mods":[{"id":"ember_smithing","version":"1.0.0"}],'
        '"items":[{"id":"ember_smithing:ember_blade","name":"Ember Blade",'
        '"value":500,"damage_total":60,"ai_tags":["ember"]}],'
        '"recipes":[{"id":"ember_smithing:forge_ember_blade","title":"Forge Ember Blade",'
        '"station_scheme":"BSANVIL","outputs":["ember_smithing:ember_blade"]}],'
        '"quests":[{"id":"forge_trial:trial_of_embers","title":"Trial of Embers",'
        '"status":"running","summary":"Forge blade","entries":["Step 1"]}],'
        '"factions":[{"id":"gothic:blacksmiths","name":"Smiths Guild","reputation":25}],'
        '"facts":[{"fact_id":"f1","mod":"forge_trial","scope":"global","subject":"",'
        '"text":"Hero forged Ember Blade.","tags":["smithing"],"t":100}]}'
    )
    assert isinstance(cat, ModCatalog)
    assert cat.items[0].value == 500
    assert cat.quests[0].status == "running"

    fact = parse_game_message(
        '{"type":"mod_fact","fact_id":"f2","mod":"forge_trial","scope":"npc","subject":"VLK_412_HARAD","text":"Done.","tags":["quest"],"t":200}'
    )
    assert isinstance(fact, ModFact)
    assert fact.subject == "VLK_412_HARAD"


def test_mod_desk_situation_and_scope_filtering() -> None:
    link = _fake_link()
    desk = ModDesk(link)  # type: ignore[arg-type]
    desk.on_message(_sample_catalog())
    link.snapshots["VLK_412_HARAD"] = _sample_snapshot("VLK_412_HARAD")

    harad_ctx = desk.situation("VLK_412_HARAD")
    assert harad_ctx is not None
    assert "Ember Blade" in harad_ctx
    assert "качество 75%" in harad_ctx
    assert "температура 720°" in harad_ctx
    assert "Trial of Embers" in harad_ctx
    assert "Smiths Guild: +25" in harad_ctx
    assert "Citizens of Khorinis" not in harad_ctx  # zero reputation omitted
    assert "forged a glowing Ember Blade" in harad_ctx
    assert "Bosper lost his bow" not in harad_ctx  # npc-scoped to Bosper, not Harad

    # Recall hits catalog item, quest and fact
    recalled = desk.recall("VLK_412_HARAD", "ember")
    assert recalled is not None
    assert "Ember Blade" in recalled
    assert "Trial of Embers" in recalled


def test_mod_desk_incremental_fact_and_save_branch_rewind() -> None:
    link = _fake_link()
    desk = ModDesk(link)  # type: ignore[arg-type]
    desk.on_message(Session(type="session", branch="b1", reason="new_game"))
    desk.on_message(_sample_catalog())
    desk.on_message(Saved(type="saved", branch="b1", seq=10))

    # Fact recorded after saving
    desk.on_message(
        ModFact(
            type="mod_fact",
            fact_id="forge_trial:completed",
            mod="forge_trial",
            scope="global",
            subject="VLK_412_HARAD",
            text="The hero passed Harad's Trial of Embers.",
            tags=["quest"],
            t=20000,
        )
    )
    assert any(f.fact_id == "forge_trial:completed" for f in desk.facts)

    # Load save at b1@10 -> branches to b2, rewinding post-save facts
    desk.on_message(Session(type="session", branch="b2", parent="b1", parent_seq=10, reason="load"))
    assert not any(f.fact_id == "forge_trial:completed" for f in desk.facts)
    assert any(f.fact_id == "forge_trial:blade_ready" for f in desk.facts)


@pytest.mark.parametrize("flags", [[], ["--no-mods"]])
def test_cli_no_mods_flag(monkeypatch: pytest.MonkeyPatch, flags: list[str]) -> None:
    async def serve(args: SimpleNamespace) -> int:
        assert args.no_mods == ("--no-mods" in flags)
        return 0

    monkeypatch.setattr(cli, "serve", serve)
    monkeypatch.setattr("sys.argv", ["gothic-ai", "serve", *flags])
    with pytest.raises(SystemExit) as exit_info:
        cli.main()
    assert exit_info.value.code == 0
