from __future__ import annotations

import copy
import json
import sys
from collections.abc import Callable
from pathlib import Path
from typing import Any

import pytest

SCRIPTS_DIR = Path(__file__).resolve().parent.parent
if str(SCRIPTS_DIR) not in sys.path:
    sys.path.insert(0, str(SCRIPTS_DIR))

import gothic_mod  # noqa: E402
import gothic_mod_schemas  # noqa: E402

REPO_ROOT = SCRIPTS_DIR.parent
SCHEMAS_DIR = REPO_ROOT / "sdk" / "v4" / "schemas"


def test_schema_index_and_files_are_complete_draft_2020_12() -> None:
    index = gothic_mod_schemas.load_schema_index(SCHEMAS_DIR)
    assert index["sdk_api"] == "4.0.0"
    assert index["draft"] == "https://json-schema.org/draft/2020-12/schema"

    referenced: set[str] = {
        str(index["manifest"]),
        str(index["patches"]),
        str(index["ui"]),
        str(index["catalog"]),
    }
    referenced.update(str(v) for v in index["data_files"].values())
    referenced.update(str(v) for v in index["data_sections"].values())
    referenced.update(str(v) for v in index["media_globs"].values())
    referenced.update(str(v) for v in index["ai_files"].values())

    assert len(index["data_files"]) == 22
    assert len(index["ai_files"]) == 17
    assert len(set(index["media_globs"].values())) == 9

    for rel in sorted(referenced):
        schema = gothic_mod_schemas.load_schema(rel, SCHEMAS_DIR)
        assert schema["$schema"] == "https://json-schema.org/draft/2020-12/schema", rel
        assert schema["$id"].endswith(f"/{rel}"), rel
        assert isinstance(schema.get("title"), str) and schema["title"], rel


def test_manifest_schema_positive_and_negative() -> None:
    ok_mod = {
        "id": "ember_forge",
        "version": "1.0.0",
        "sdk_api": "^4.0",
        "state_schema": 1,
        "data": ["data/items.json"],
        "ui": ["ui/hud.json"],
        "patches": ["patches/balance.json"],
        "scripts": ["scripts/main.luau"],
    }
    assert gothic_mod_schemas.validate_with_schema_file(ok_mod, "mod.manifest.schema.json", label="mod.json") == []

    ok_game = {
        "id": "ashvale_demo",
        "version": "1.0.0",
        "kind": "game",
        "sdk_api": "^4.0",
        "game": {"entry_world": "ASHVALE.ZEN", "start_waypoint": "WP_START"},
    }
    assert gothic_mod_schemas.validate_with_schema_file(ok_game, "mod.manifest.schema.json", label="mod.json") == []

    bad_game_no_world = {"id": "broken_game", "version": "1.0.0", "kind": "game", "sdk_api": "^4.0"}
    errs = gothic_mod_schemas.validate_with_schema_file(bad_game_no_world, "mod.manifest.schema.json", label="mod.json")
    assert any("game" in e for e in errs)

    bad_sdk = {"id": "future_mod", "version": "1.0.0", "sdk_api": "^5.0"}
    errs = gothic_mod_schemas.validate_with_schema_file(bad_sdk, "mod.manifest.schema.json", label="mod.json")
    assert any("$.sdk_api" in e for e in errs)


VALID_DATA_SAMPLES: list[tuple[str, dict[str, Any], dict[str, Any]]] = [
    (
        "data/items.schema.json",
        {"items": [{"id": "m:sword", "name": "Sword", "category": "weapon_1h", "base_value": 50, "on_state": ["USE_SWORD", None]}]},
        {"items": [{"id": "m:sword", "category": "spaceship", "base_value": "fifty"}]},
    ),
    (
        "data/recipes.schema.json",
        {"recipes": [{"id": "m:forge", "ingredients": [{"item": "m:ore", "count": 2}], "outputs": [{"item": "m:sword", "count": 1}]}]},
        {"recipes": [{"id": "m:forge", "ingredients": [{"item": "m:ore", "count": 0}]}]},
    ),
    (
        "data/quests.schema.json",
        {"quests": [{"id": "m:q1", "title": "Quest", "section": "mission", "close_status": "obsolete"}]},
        {"quests": [{"id": "m:q1", "section": "invalid_section"}]},
    ),
    (
        "data/dialogs.schema.json",
        {"dialogs": [{"id": "m:d1", "npc": "NPC_A", "title": "Hi", "lines": [{"speaker": "hero", "text": "Hello"}]}]},
        {"dialogs": [{"id": "m:d1", "lines": [{"speaker": "dragon", "text": "Roar"}]}]},
    ),
    (
        "data/chapters.schema.json",
        {"chapters": [{"id": "m:ch1", "chapter": 1, "title": "Chapter I", "duration_ms": 4000}]},
        {"chapters": [{"id": "m:ch1", "title": "Missing chapter int"}]},
    ),
    (
        "data/triggers.schema.json",
        {"triggers": [{"id": "m:t1", "handler": "ON_ENTER", "once": True}]},
        {"triggers": [{"id": "m:t1", "once": "yes"}]},
    ),
    (
        "data/factions.schema.json",
        {
            "factions": [{"id": "m:smiths", "name": "Smiths"}],
            "guild_config": {"guild_count": 66, "default_attitude": "neutral"},
            "guilds": [{"id": 1, "symbol": "GIL_PAL", "values": {"blood_emitter": "PFX_BLOOD", "step_height": 50}}],
            "attitudes": [{"from": 1, "to": 2, "attitude": "friendly"}],
            "monster_attitudes": [{"from": 20, "to": 1, "attitude": "hostile"}],
        },
        {"attitudes": [{"from": 1, "to": 2, "attitude": "chaotic"}]},
    ),
    (
        "data/rules.schema.json",
        {"rules": {"id": "m:rules", "lp_per_level": 10, "hp_per_level": 12, "trade_multiplier": 0.25}},
        {"rules": {"lp_per_level": -5}},
    ),
    (
        "data/worlds.schema.json",
        {"worlds": [{"id": "m:valley", "world_file": "VALLEY.ZEN", "start_point": [0, 50, 0]}]},
        {"worlds": [{"id": "m:valley", "start_point": [0, 50]}]},
    ),
    (
        "data/npcs.schema.json",
        {"npcs": [{"id": "m:smith", "name": "Bran", "level": 5, "routine": [{"hour": 6, "waypoint": "WP_FORGE"}]}]},
        {"npcs": [{"id": "m:smith", "level": "five"}]},
    ),
    (
        "data/mobs.schema.json",
        {"mobs": [{"id": "m:anvil", "name": "Anvil", "scheme": "BSANVIL"}]},
        {"mobs": [{"id": "not_canonical"}]},
    ),
    (
        "data/spells.schema.json",
        {"spells": [{"id": "m:bolt", "runtime_id": -1, "cost_mana": 10, "effect_kind": "damage", "spell_type": "bad"}]},
        {"spells": [{"id": "m:bolt", "effect_kind": "laser_beam"}]},
    ),
    (
        "data/statuses.schema.json",
        {"statuses": [{"id": "m:burn", "tags": ["debuff", "fire"], "stack_policy": "refresh", "control_flag": "none"}]},
        {"statuses": [{"id": "m:burn", "control_flag": "levitate"}]},
    ),
    (
        "data/trades.schema.json",
        {"trades": [{"id": "m:t_smith", "batches": [{"grants": [{"item_id": "m:sword", "amount": 1}, {"item_symbol": "ITMI_GOLD", "amount": 10}]}]}]},
        {"trades": [{"id": "m:t_smith", "batches": [{"grants": [{"amount": 1}]}]}]},
    ),
    (
        "data/trophies.schema.json",
        {"trophies": [{"id": "m:wolf_teeth", "target": "species:wolf", "grants": [{"item_id": "m:teeth", "amount": 2, "chance": 1.0}]}]},
        {"trophies": [{"id": "m:wolf_teeth", "grants": [{"item_id": "m:teeth", "chance": 2.5}]}]},
    ),
    (
        "data/placements.schema.json",
        {"placements": [{"id": "m:p1", "world_id": "m:valley", "kind": "npc", "archetype_id": "m:smith", "waypoint": "WP_FORGE"}]},
        {"placements": [{"id": "m:p1", "kind": "spaceship"}]},
    ),
    (
        "data/routines.schema.json",
        {"routines": [{"id": "m:rtn_1", "rows": [{"start_hour": 6, "end_hour": 20, "state_id": "ZS_SMITH", "waypoint": "WP_FORGE"}]}]},
        {"routines": [{"id": "m:rtn_1", "rows": [{"start_hour": 99, "end_hour": 20, "state_id": "ZS_SMITH"}]}]},
    ),
    (
        "data/activities.schema.json",
        {"activities": [{"id": "m:act_smith", "gesture_reset_timers": [True, False]}], "scheme_bodystates": {"BSANVIL": 1}},
        {"activities": [{"id": "m:act_smith", "approach_distance": "far"}]},
    ),
    (
        "data/strings.schema.json",
        {"strings": [{"id": "m:hello", "text": {"default": "Hello", "ru": "Привет"}}]},
        {"strings": [{"id": "m:hello"}]},
    ),
    (
        "data/ou.schema.json",
        {"ou": [{"id": "m:ou_1", "audio": "DIA_1.WAV", "text": {"default": "Line"}}]},
        {"ou": [{"id": "m:ou_1", "text": 42}]},
    ),
    (
        "data/svm.schema.json",
        {"svm": [{"id": "m:svm_1", "voice": 1, "text": {"default": "Watch it!"}}]},
        {"svm": [{"id": "m:svm_1", "voice": -1, "text": "Bad voice"}]},
    ),
]


@pytest.mark.parametrize(("schema_rel", "valid_doc", "invalid_doc"), VALID_DATA_SAMPLES)
def test_all_21_data_domain_schemas(schema_rel: str, valid_doc: dict[str, Any], invalid_doc: dict[str, Any]) -> None:
    assert gothic_mod_schemas.validate_with_schema_file(valid_doc, schema_rel, label=schema_rel) == []
    errs = gothic_mod_schemas.validate_with_schema_file(invalid_doc, schema_rel, label=schema_rel)
    assert errs, f"expected {schema_rel} to reject invalid payload"


def test_patches_schema_positive_and_negative() -> None:
    valid = {
        "patches": [
            {"target": "gothic:itmw_1h_sword", "op": "merge", "set": {"damage_total": 45}},
            {"domain": "rules", "target": "base_gothic:rules", "op": "set", "field": "trade_multiplier", "value": 0.5},
            {"target": "m:rec", "op": "add_ingredient", "item": "gothic:itmi_gold", "count": 5},
            {"target": "m:old", "op": "remove"},
            {"target": "m:off", "op": "disable"},
        ]
    }
    assert gothic_mod_schemas.validate_with_schema_file(valid, "patches.schema.json", label="patches.json") == []

    for bad_patch in (
        {"patches": [{"target": "m:x", "op": "explode"}]},
        {"patches": [{"target": "m:x", "op": "merge"}]},
        {"patches": [{"target": "m:x", "op": "set", "value": 1}]},
        {"patches": [{"target": "m:x", "op": "add_ingredient", "count": 2}]},
    ):
        errs = gothic_mod_schemas.validate_with_schema_file(bad_patch, "patches.schema.json", label="patches.json")
        assert errs


def test_ui_schema_engine_core_and_negative() -> None:
    ui_dir = REPO_ROOT / "assets" / "engine-core" / "ui"
    ui_files = sorted(ui_dir.glob("*.json"))
    assert ui_files
    for path in ui_files:
        doc = json.loads(path.read_text(encoding="utf-8"))
        assert gothic_mod_schemas.validate_with_schema_file(doc, "ui.schema.json", label=str(path)) == []

    # Aliases screens / themes are also supported.
    alias_doc = {
        "screens": [{"id": "m:menu", "root": [{"kind": "vstack", "children": [{"type": "button", "id": "ok", "label": "OK"}]}]}],
        "themes": [{"id": "m:dark", "opacity": 0.9}],
    }
    assert gothic_mod_schemas.validate_with_schema_file(alias_doc, "ui.schema.json", label="alias.json") == []

    bad_kind = {"ui_screens": [{"id": "m:bad", "root": [{"kind": "hologram_widget"}]}]}
    assert gothic_mod_schemas.validate_with_schema_file(bad_kind, "ui.schema.json", label="bad.json")

    bad_opacity = {"ui_themes": [{"id": "m:bad_theme", "opacity": 1.5}]}
    assert gothic_mod_schemas.validate_with_schema_file(bad_opacity, "ui.schema.json", label="bad.json")


MEDIA_SAMPLES: list[tuple[str, dict[str, Any], dict[str, Any]]] = [
    ("media/sfx.schema.json", {"SFX_HIT": {"file": "hit.wav", "vol": 100}}, {"SFX_HIT": {"vol": "loud"}}),
    ("media/music.schema.json", {"MUS_TOWN": {"file": "town.ogg", "vol": 0.8, "loop": True}}, {"MUS_TOWN": {"loopStartMs": -1}}),
    ("media/vfx.schema.json", {"format": 1, "effects": {"VFX_A": {"visName_S": "PFX_A", "visAlpha": 0.8}}}, {"effects": {"VFX_A": {"visAlpha": "half"}}}),
    ("media/particles.schema.json", {"format": 1, "effects": [{"name": "PFX_SPARK", "set": {"ppsValue": 10.0}}]}, {"format": 1}),
    ("media/cameras.schema.json", {"CAMMODDIALOG": {"bestRange": 3.0}}, {"CAMMODDIALOG": {"bestRange": "close"}}),
    ("media/fight_ai.schema.json", {"tactics": {"42": {"my_w_focus": ["ATTACK"]}}}, {"tactics": {"42": {"my_w_focus": [True]}}}),
    ("media/meshes.schema.json", {"OWN_SWORD": {"glb": "sword.glb", "scale": 1.0}}, {"format": 1}),
    ("media/materials.schema.json", {"format": 1, "materials": {"MAT_A": {"roughness": 0.5}}}, {"version": "one"}),
    ("media/fonts.schema.json", {"image": "font.png", "height": 16, "glyphs": {}}, {"height": 0}),
]


@pytest.mark.parametrize(("schema_rel", "valid_doc", "invalid_doc"), MEDIA_SAMPLES)
def test_all_9_media_schemas(schema_rel: str, valid_doc: dict[str, Any], invalid_doc: dict[str, Any]) -> None:
    assert gothic_mod_schemas.validate_with_schema_file(valid_doc, schema_rel, label=schema_rel) == []
    assert gothic_mod_schemas.validate_with_schema_file(invalid_doc, schema_rel, label=schema_rel)


AI_SAMPLES: list[tuple[str, dict[str, Any], dict[str, Any]]] = [
    ("ai/world.schema.json", {"id": "m", "title": "World", "is_gothic_default": False}, {"id": "", "is_gothic_default": "no"}),
    ("ai/places.schema.json", {"version": 2, "world": "W.ZEN", "places": [{"id": "square", "name": "Square"}]}, {"places": "bad"}),
    ("ai/characters.schema.json", {"version": 1, "cards": {"NPC_1": {"name": "Bran"}}}, {"version": 1}),
    ("ai/lore.schema.json", {"version": 1, "names": {"NPC_1": "Bran"}, "world_facts": [{"text": "Fact"}]}, {"names": {"NPC_1": 123}, "world_facts": ["Fact"]}),
    ("ai/communities.schema.json", {"version": 1, "communities": {"town": {}}}, {"version": 0}),
    ("ai/gates.schema.json", {"community": "city", "city_gate_npcs": ["GUARD_1"]}, {"city_gate_npcs": [123]}),
    ("ai/bandit_bounty.schema.json", {"lure_npc": "BDT_1", "witness_radius_cm": 1500}, {"witness_radius_cm": -10}),
    ("ai/stash.schema.json", {"purse": {}, "stash": {}}, {"purse": []}),
    ("ai/quest_rewards.schema.json", {"Q1": {"gold": 50}}, {"Q1": "bad"}),
    ("ai/far_fight.schema.json", {"version": 3, "response_delay": [0.1, 0.2]}, {"response_delay": {}}),
    ("ai/svm_events.schema.json", {"$AARGH_1": {"tag": "pain"}}, {"$AARGH_1": 123}),
    ("ai/voices.schema.json", {"hero_voice": "15", "female_indexes": [16]}, {"female_indexes": "bad"}),
    ("ai/prompts.schema.json", {"persona_rules": "Stay in character."}, {"persona_rules": 123}),
    ("ai/people.schema.json", {"people": {"RANGER": ["m:a", "m:b"], "OLD": None}}, {"people": {"RANGER": "m:a"}}),
]


@pytest.mark.parametrize(("schema_rel", "valid_doc", "invalid_doc"), AI_SAMPLES)
def test_ai_schemas(schema_rel: str, valid_doc: dict[str, Any], invalid_doc: dict[str, Any]) -> None:
    assert gothic_mod_schemas.validate_with_schema_file(valid_doc, schema_rel, label=schema_rel) == []
    assert gothic_mod_schemas.validate_with_schema_file(invalid_doc, schema_rel, label=schema_rel)


def test_base_cache_service_artifacts_are_skipped_cleanly(tmp_path: Path) -> None:
    base_dir = tmp_path / "base_gothic"
    for rel in (
        "data", "ui", "ai", "definitions", "sources", "storygraph", "outputunits",
        "content/models", "content/audio", "content/textures", "content/zen",
    ):
        (base_dir / rel).mkdir(parents=True, exist_ok=True)

    (base_dir / "base.json").write_text('{"fingerprint": "demo"}\n', encoding="utf-8")
    (base_dir / "base-files.json").write_text('{"files": []}\n', encoding="utf-8")
    # Deliberately non-mod JSON inside ignored cache dirs must not break validation.
    (base_dir / "definitions" / "raw.json").write_text('{"internal": true}\n', encoding="utf-8")
    (base_dir / "sources" / "raw.json").write_text('{"internal": true}\n', encoding="utf-8")
    (base_dir / "storygraph" / "graph.json").write_text('{"nodes": []}\n', encoding="utf-8")
    (base_dir / "outputunits" / "ou.json").write_text('{"entries": []}\n', encoding="utf-8")
    (base_dir / "content" / "models" / "HERO.MAN.json").write_text('{"internal_anim": 1}\n', encoding="utf-8")

    (base_dir / "mod.json").write_text(
        json.dumps({
            "id": "base_gothic",
            "version": "1.0.0",
            "kind": "game",
            "sdk_api": "^4.0",
            "game": {"entry_world": "NEWWORLD.ZEN", "ai_pack": "ai"},
            "data": ["data/items.json"],
            "ui": ["ui/hud.json"],
        }),
        encoding="utf-8",
    )
    (base_dir / "data" / "items.json").write_text(
        json.dumps({"items": [{"id": "base_gothic:itmi_gold", "name": "Gold", "category": "misc", "base_value": 1}]}),
        encoding="utf-8",
    )
    (base_dir / "ui" / "hud.json").write_text(
        json.dumps({"ui_screens": [{"id": "gothic:hud", "root": [{"kind": "bar", "id": "hp"}]}]}),
        encoding="utf-8",
    )
    (base_dir / "ai" / "world.json").write_text(
        json.dumps({"id": "base_gothic", "title": "Gothic II", "is_gothic_default": True}),
        encoding="utf-8",
    )

    assert gothic_mod.validate_mod_dir_python(base_dir) == []


def test_repo_examples_and_community_catalog_validate_against_schemas() -> None:
    examples_dir = REPO_ROOT / "mods" / "examples"
    for mod_dir in sorted(p for p in examples_dir.iterdir() if p.is_dir() and (p / "mod.json").is_file()):
        assert gothic_mod.validate_mod_dir_python(mod_dir) == [], f"failed on {mod_dir.name}"

    cat = json.loads((REPO_ROOT / "mods" / "community-catalog.json").read_text(encoding="utf-8"))
    assert gothic_mod.validate_catalog_data(cat, label="community-catalog.json") == []


def test_engine_supported_variant_representations() -> None:
    # Spells: array-valued damage_type
    assert gothic_mod_schemas.validate_with_schema_file(
        {"spells": [{"id": "rpg_game:charge_blast", "damage_type": ["fire", "magic"]}]},
        "data/spells.schema.json",
        label="spells.json",
    ) == []
    assert gothic_mod_schemas.validate_with_schema_file(
        {"spells": [{"id": "rpg_game:bad_blast", "damage_type": [True]}]},
        "data/spells.schema.json",
        label="spells.json",
    )

    # Factions: integer bitmask guild_config.beyond_flags
    assert gothic_mod_schemas.validate_with_schema_file(
        {"guild_config": {"guild_count": 16, "beyond_flags": 2}},
        "data/factions.schema.json",
        label="factions.json",
    ) == []

    # Items: melee / ranged aliases and string/array flags
    assert gothic_mod_schemas.validate_with_schema_file(
        {
            "items": [
                {"id": "m:axe", "category": "melee", "flags": ["SWORD"]},
                {"id": "m:sling", "category": "ranged", "flags": "BOW"},
            ]
        },
        "data/items.schema.json",
        label="items.json",
    ) == []

    # Patches: merge with field + value
    assert gothic_mod_schemas.validate_with_schema_file(
        {
            "patches": [
                {
                    "domain": "trades",
                    "target": "base_gothic:trader_x",
                    "op": "merge",
                    "field": "batches[0]",
                    "value": {"minimum_chapter": 5},
                }
            ]
        },
        "patches.schema.json",
        label="patches.json",
    ) == []
    assert gothic_mod_schemas.validate_with_schema_file(
        {"patches": [{"target": "m:x", "op": "merge", "field": "batches[0]"}]},
        "patches.schema.json",
        label="patches.json",
    )

    # Media SFX: top-level array and wrapped collections (presets/sounds/effects/sfx)
    assert gothic_mod_schemas.validate_with_schema_file(
        [{"name": "SFX_TEST", "file": "test.wav", "vol": 100}],
        "media/sfx.schema.json",
        label="sfx_arr.json",
    ) == []
    for wrapper in ("presets", "sounds", "effects", "sfx"):
        assert gothic_mod_schemas.validate_with_schema_file(
            {wrapper: [{"name": "SFX_TEST", "file": "test.wav", "vol": 100}]},
            "media/sfx.schema.json",
            label=f"sfx_{wrapper}.json",
        ) == []
    assert gothic_mod_schemas.validate_with_schema_file(
        {"sounds": [{"file": "missing_name.wav"}]},
        "media/sfx.schema.json",
        label="sfx_bad.json",
    )

    # Media music: top-level array and wrapped themes / music collections
    assert gothic_mod_schemas.validate_with_schema_file(
        [{"name": "MUS_TEST", "file": "test.ogg"}],
        "media/music.schema.json",
        label="music_arr.json",
    ) == []
    for wrapper in ("themes", "music"):
        assert gothic_mod_schemas.validate_with_schema_file(
            {wrapper: [{"name": "MUS_TEST", "file": "test.ogg"}]},
            "media/music.schema.json",
            label=f"music_{wrapper}.json",
        ) == []

    # Media VisualFX: array-valued effects and top-level array
    assert gothic_mod_schemas.validate_with_schema_file(
        {"effects": [{"name": "OWN_TEST", "set": {"visName_S": "PFX_TEST"}}]},
        "media/vfx.schema.json",
        label="vfx_list.json",
    ) == []
    assert gothic_mod_schemas.validate_with_schema_file(
        [{"name": "OWN_TEST", "visName_S": "PFX_TEST"}],
        "media/vfx.schema.json",
        label="vfx_arr.json",
    ) == []

    # Media particles: top-level array allowed for data/particles.json
    assert gothic_mod_schemas.validate_with_schema_file(
        [{"name": "OWN_TEST", "set": {"ppsValue": 10}}],
        "media/particles.schema.json",
        label="particles_arr.json",
    ) == []

    # Dialog speaker alias 'player'
    assert gothic_mod_schemas.validate_with_schema_file(
        {"dialogs": [{"id": "m:d2", "lines": [{"speaker": "player", "text": "Hello"}]}]},
        "data/dialogs.schema.json",
        label="dialogs.json",
    ) == []

    # Item integer callback IDs
    assert gothic_mod_schemas.validate_with_schema_file(
        {"items": [{"id": "m:cb_item", "on_equip": 123, "on_unequip": 124, "on_state": [125, None]}]},
        "data/items.schema.json",
        label="items.json",
    ) == []

    # Media cameras: top-level array and wrapped cameras / presets collections
    assert gothic_mod_schemas.validate_with_schema_file(
        {"cameras": [{"name": "CAMMODDIALOG", "bestRange": 2.5}]},
        "media/cameras.schema.json",
        label="cameras_list.json",
    ) == []
    assert gothic_mod_schemas.validate_with_schema_file(
        [{"name": "CAMMODDIALOG", "bestRange": 2.5}],
        "media/cameras.schema.json",
        label="cameras_arr.json",
    ) == []

    # Media fight_ai: nested slots / moves maps
    assert gothic_mod_schemas.validate_with_schema_file(
        {"tactics": {"42": {"slots": {"my_w_focus": ["ATTACK"]}, "moves": {"enemy_prehit": ["PARRY"]}}}},
        "media/fight_ai.schema.json",
        label="fight_ai_nested.json",
    ) == []

    # UI flags pipe-delimited string + non-string theme colors
    assert gothic_mod_schemas.validate_with_schema_file(
        {
            "ui_screens": [{"id": "m:s", "flags": "overtop|modal", "root": [{"kind": "button", "flags": "selectable|disabled"}]}],
            "ui_themes": [{"id": "m:t", "accent_color": [255, 128, 0, 255], "text_color": 16777215, "danger_color": {"r": 200, "g": 40, "b": 40}}],
        },
        "ui.schema.json",
        label="ui_variants.json",
    ) == []

    # Trophy grants using 'item' alias + 'count'
    assert gothic_mod_schemas.validate_with_schema_file(
        {"trophies": [{"id": "m:tr", "grants": [{"item": "m:fur", "count": 1}]}]},
        "data/trophies.schema.json",
        label="trophies_alias.json",
    ) == []

    # Music numeric transType / transSubType
    assert gothic_mod_schemas.validate_with_schema_file(
        {"MUS_TEST": {"file": "test.ogg", "transType": 1, "transSubType": 2}},
        "media/music.schema.json",
        label="music_num.json",
    ) == []

    # Issue #2189 legacy aliases: trade grant item/count, routine row state, scalar fight_ai move
    assert gothic_mod_schemas.validate_with_schema_file(
        {"trades": [{"id": "m:tr", "batches": [{"grants": [{"item": "m:sword", "count": 2}]}]}]},
        "data/trades.schema.json",
        label="trades_alias.json",
    ) == []
    assert gothic_mod_schemas.validate_with_schema_file(
        {"routines": [{"id": "m:rt", "rows": [{"start_hour": 6, "end_hour": 18, "state": "ZS_STAND_AROUND"}]}]},
        "data/routines.schema.json",
        label="routines_alias.json",
    ) == []
    assert gothic_mod_schemas.validate_with_schema_file(
        {"tactics": {"42": {"slots": {"my_w_focus": "ATTACK"}, "moves": {"enemy_prehit": 3}}}},
        "media/fight_ai.schema.json",
        label="fight_ai_scalar.json",
    ) == []

    # Phase M7b extended fields: NpcArchetypeDef visual/hitchance/talents/aivar, worlds startup, rules focus/perceptions, guild display_name
    assert gothic_mod_schemas.validate_with_schema_file(
        {
            "npcs": [{
                "id": "m:guard",
                "name": "Guard",
                "skeleton": "HUMANS.MDS",
                "visual": {"body_mesh": "HUM_BODY_NAKED0", "body_tex": 1, "head_mesh": "HUM_HEAD_PONY", "overlays": ["HUMANS_MILITIA.MDS"], "scale": [1.0, 1.0, 1.0], "fatness": 0.5},
                "npc_id": 42,
                "npc_type": 0,
                "flags": 0,
                "voice": 7,
                "senses": 7,
                "senses_range": 2000,
                "hitchance": {"1h": 60, "2h": 30, "bow": 10, "cbow": 10},
                "talents": {"1": 1},
                "aivar": {"10": 1},
                "protections": {"edge": 20, "fly": 10, "barrier": 5},
                "daily_routine": "RTN_START_42",
                "start_aistate": "ZS_STAND_AROUND",
            }]
        },
        "data/npcs.schema.json",
        label="npcs_m7b.json",
    ) == []
    assert gothic_mod_schemas.validate_with_schema_file(
        {
            "worlds": [{
                "id": "m:valley",
                "world_file": "VALLEY.ZEN",
                "initial_time": {"day": 0, "hour": 8, "minute": 0},
                "initial_dead_npcs": ["m:bandit_dead"],
                "mob_routines": [{"hour": 20, "minute": 0, "name": "FIREPLACE", "state": 1}],
                "room_guilds": [{"label": "CITY", "guild": 2, "condition_flag": "CITY_OPEN", "expected_value": 1, "otherwise_label": "CITY", "otherwise_guild": 0}],
            }]
        },
        "data/worlds.schema.json",
        label="worlds_m7b.json",
    ) == []
    assert gothic_mod_schemas.validate_with_schema_file(
        {
            "rules": {
                "perception_ranges": {"assessdamage": 9999, "drawweapon": 500},
                "focus_normal": {"npc_longrange": 1000.0, "npc_range2": 600.0},
                "npc_dam_dive_time": 100,
                "view_time_per_char": 550,
                "whirlwind_duration": 10000,
                "story_npc_types": [0, 2, 3],
                "picklock_sounds": {"move": "PICKLOCK_MOV", "unlock": "PICKLOCK_UNLOCK"},
            }
        },
        "data/rules.schema.json",
        label="rules_m7b.json",
    ) == []
    assert gothic_mod_schemas.validate_with_schema_file(
        {"guilds": [{"id": 1, "symbol": "GIL_PAL", "display_name": "Paladin"}]},
        "data/factions.schema.json",
        label="factions_m7b.json",
    ) == []


def _make_base_water_world() -> dict[str, Any]:
    return {
        "worlds": [
            {
                "id": "water_test:valley",
                "world_file": "VALLEY.ZEN",
                "water": {
                    "bodies": [
                        {
                            "id": "water_test:basin",
                            "shape": "box",
                            "center": [0, 100, 0],
                            "half_extents": [200, 100, 300],
                            "default_level": 50.0,
                            "level": 50.0,
                            "min_level": 0.0,
                            "max_level": 200.0,
                            "viscosity": 1.0,
                            "recovery_rate": 25.0,
                            "flow": [0, 0, 0],
                            "persistent": False,
                        }
                    ],
                    "sources": [
                        {
                            "id": "water_test:inflow",
                            "body_id": "water_test:basin",
                            "pos": [0, 100, -150],
                            "radius": 120.0,
                            "rate": 40.0,
                            "flow": [0, 0, 200],
                            "enabled": False,
                        }
                    ],
                    "sinks": [
                        {
                            "id": "water_test:drain",
                            "body_id": "water_test:basin",
                            "pos": [0, 60, 200],
                            "radius": 100.0,
                            "rate": 20.0,
                            "flow": [0, 0, 150],
                            "enabled": True,
                        }
                    ],
                },
            }
        ]
    }


def _validate_water_mod(tmp_path: Path, worlds_doc: dict[str, Any]) -> list[str]:
    mod_dir = tmp_path / "water_mod"
    (mod_dir / "data").mkdir(parents=True, exist_ok=True)
    manifest = {
        "id": "water_test",
        "version": "1.0.0",
        "sdk_api": "^4.0",
        "data": ["data/worlds.json"],
    }
    (mod_dir / "mod.json").write_text(json.dumps(manifest), encoding="utf-8")
    (mod_dir / "data" / "worlds.json").write_text(json.dumps(worlds_doc), encoding="utf-8")
    return gothic_mod_schemas.validate_mod_schemas(mod_dir, manifest)


def test_world_water_valid_shapes_and_vec3_forms(tmp_path: Path) -> None:
    doc = {
        "worlds": [
            {
                "id": "water_test:all_shapes",
                "world_file": "ALL_SHAPES.ZEN",
                "water": {
                    "bodies": [
                        {
                            "id": "water_test:box_arr",
                            "shape": "box",
                            "center": [0, 100, 0],
                            "half_extents": [250, 100, 400],
                            "default_level": 40.0,
                            "level": 60.0,
                            "min_level": 0.0,
                            "max_level": 200.0,
                            "viscosity": 1.0,
                            "recovery_rate": 20.0,
                            "flow": [10, 0, 30],
                            "persistent": False,
                        },
                        {
                            "id": "water_test:box_obj",
                            "shape": "box",
                            "center": {"x": 500, "y": 100, "z": 0},
                            "half_extents": {"x": 150, "y": 80, "z": 250},
                            "default_level": 80.0,
                            "flow": {"x": 0, "y": 0, "z": 0},
                            "persistent": True,
                        },
                        {
                            "id": "water_test:cyl_obj",
                            "shape": "cylinder",
                            "center": {"x": -400, "y": 50, "z": 100},
                            "radius": 180.0,
                            "half_height": 75.0,
                            "default_level": 50.0,
                            "viscosity": 0.0,
                            "recovery_rate": 0.0,
                            "flow": {"x": -15, "y": 0, "z": 25},
                        },
                        {
                            "id": "water_test:sphere_arr",
                            "shape": "sphere",
                            "center": [0, 200, -500],
                            "radius": 120.0,
                            "level": 220.0,
                        },
                    ],
                    "sources": [
                        {
                            "id": "water_test:src_arr",
                            "body_id": "water_test:box_arr",
                            "pos": [0, 80, -200],
                            "radius": 150.0,
                            "rate": 50.0,
                            "flow": [0, 0, 300],
                            "enabled": True,
                            "persistent": True,
                        },
                        {
                            "id": "water_test:src_obj",
                            "body_id": "water_test:cyl_obj",
                            "pos": {"x": -400, "y": 40, "z": 100},
                            "radius": 90.0,
                            "rate": 0.0,
                            "flow": {"x": 10, "y": 0, "z": 0},
                            "enabled": False,
                            "persistent": False,
                        },
                    ],
                    "sinks": [
                        {
                            "id": "water_test:sink_arr",
                            "body_id": "water_test:box_arr",
                            "pos": [0, 40, 300],
                            "radius": 120.0,
                            "rate": 25.0,
                            "persistent": False,
                        },
                        {
                            "id": "water_test:sink_obj",
                            "body_id": "water_test:sphere_arr",
                            "pos": {"x": 0, "y": 190, "z": -500},
                            "radius": 60.0,
                            "rate": 15.0,
                            "flow": {"x": 0, "y": -10, "z": 0},
                            "enabled": True,
                            "persistent": True,
                        },
                    ],
                },
            }
        ]
    }
    assert gothic_mod_schemas.validate_with_schema_file(doc, "data/worlds.schema.json", label="data/worlds.json") == []
    assert _validate_water_mod(tmp_path, doc) == []


def _mutate_body(field: str, value: Any) -> Callable[[dict[str, Any]], None]:
    def _apply(doc: dict[str, Any]) -> None:
        doc["worlds"][0]["water"]["bodies"][0][field] = value

    return _apply


def _delete_body_field(field: str) -> Callable[[dict[str, Any]], None]:
    def _apply(doc: dict[str, Any]) -> None:
        doc["worlds"][0]["water"]["bodies"][0].pop(field, None)

    return _apply


def _make_cylinder_missing(missing_field: str) -> Callable[[dict[str, Any]], None]:
    def _apply(doc: dict[str, Any]) -> None:
        body = {
            "id": "water_test:cyl",
            "shape": "cylinder",
            "center": [0, 50, 0],
            "radius": 100.0,
            "half_height": 50.0,
            "default_level": 50.0,
        }
        body.pop(missing_field)
        doc["worlds"][0]["water"]["bodies"] = [body]
        doc["worlds"][0]["water"]["sources"] = []
        doc["worlds"][0]["water"]["sinks"] = []

    return _apply


def _make_sphere_missing_radius(doc: dict[str, Any]) -> None:
    doc["worlds"][0]["water"]["bodies"] = [
        {
            "id": "water_test:sph",
            "shape": "sphere",
            "center": [0, 50, 0],
            "default_level": 50.0,
        }
    ]
    doc["worlds"][0]["water"]["sources"] = []
    doc["worlds"][0]["water"]["sinks"] = []


def _mutate_port(section: str, field: str, value: Any) -> Callable[[dict[str, Any]], None]:
    def _apply(doc: dict[str, Any]) -> None:
        doc["worlds"][0]["water"][section][0][field] = value

    return _apply


def _duplicate_entry(section: str) -> Callable[[dict[str, Any]], None]:
    def _apply(doc: dict[str, Any]) -> None:
        entries = doc["worlds"][0]["water"][section]
        entries.append(copy.deepcopy(entries[0]))

    return _apply


def _exceed_bodies(doc: dict[str, Any]) -> None:
    base = doc["worlds"][0]["water"]["bodies"][0]
    doc["worlds"][0]["water"]["bodies"] = [{**base, "id": f"water_test:b{i}"} for i in range(257)]


def _exceed_ports(section: str) -> Callable[[dict[str, Any]], None]:
    def _apply(doc: dict[str, Any]) -> None:
        base = doc["worlds"][0]["water"][section][0]
        doc["worlds"][0]["water"][section] = [{**base, "id": f"water_test:p{i}"} for i in range(513)]

    return _apply


def _exceed_ports_per_body(doc: dict[str, Any]) -> None:
    base = doc["worlds"][0]["water"]["sources"][0]
    doc["worlds"][0]["water"]["sources"] = [{**base, "id": f"water_test:pb{i}"} for i in range(33)]
    doc["worlds"][0]["water"]["sinks"] = []


def _exceed_overlapping_bodies(doc: dict[str, Any]) -> None:
    base = doc["worlds"][0]["water"]["bodies"][0]
    doc["worlds"][0]["water"]["bodies"] = [{**base, "id": f"water_test:ov{i}"} for i in range(17)]
    doc["worlds"][0]["water"]["sources"] = []
    doc["worlds"][0]["water"]["sinks"] = []


WATER_ERROR_CASES: list[tuple[str, Callable[[dict[str, Any]], None], str]] = [
    ("negative_viscosity", _mutate_body("viscosity", -0.5), "$.worlds[0].water.bodies[0].viscosity"),
    ("negative_recovery_rate", _mutate_body("recovery_rate", -1.0), "$.worlds[0].water.bodies[0].recovery_rate"),
    ("negative_source_rate", _mutate_port("sources", "rate", -5.0), "$.worlds[0].water.sources[0].rate"),
    ("negative_sink_rate", _mutate_port("sinks", "rate", -2.0), "$.worlds[0].water.sinks[0].rate"),
    (
        "zero_sphere_radius",
        lambda d: d["worlds"][0]["water"]["bodies"].__setitem__(
            0, {"id": "water_test:basin", "shape": "sphere", "center": [0, 50, 0], "radius": 0.0, "level": 50.0}
        ),
        "$.worlds[0].water.bodies[0].radius",
    ),
    (
        "negative_cylinder_radius",
        lambda d: d["worlds"][0]["water"]["bodies"].__setitem__(
            0,
            {
                "id": "water_test:basin",
                "shape": "cylinder",
                "center": [0, 50, 0],
                "radius": -10.0,
                "half_height": 50.0,
                "level": 50.0,
            },
        ),
        "$.worlds[0].water.bodies[0].radius",
    ),
    (
        "non_positive_half_height",
        lambda d: d["worlds"][0]["water"]["bodies"].__setitem__(
            0,
            {
                "id": "water_test:basin",
                "shape": "cylinder",
                "center": [0, 50, 0],
                "radius": 50.0,
                "half_height": 0.0,
                "level": 50.0,
            },
        ),
        "$.worlds[0].water.bodies[0].half_height",
    ),
    ("zero_source_radius", _mutate_port("sources", "radius", 0.0), "$.worlds[0].water.sources[0].radius"),
    ("negative_sink_radius", _mutate_port("sinks", "radius", -1.0), "$.worlds[0].water.sinks[0].radius"),
    ("zero_half_extents_arr", _mutate_body("half_extents", [100, 0, 100]), "$.worlds[0].water.bodies[0].half_extents[1]"),
    (
        "negative_half_extents_obj",
        _mutate_body("half_extents", {"x": 100, "y": -5, "z": 100}),
        "$.worlds[0].water.bodies[0].half_extents.y",
    ),
    (
        "max_level_below_min_level",
        lambda d: d["worlds"][0]["water"]["bodies"][0].update({"min_level": 120.0, "max_level": 80.0}),
        "$.worlds[0].water.bodies[0].max_level",
    ),
    ("level_above_max_level", _mutate_body("level", 250.0), "$.worlds[0].water.bodies[0].level"),
    ("level_below_min_level", _mutate_body("level", -10.0), "$.worlds[0].water.bodies[0].level"),
    (
        "level_outside_implicit_bounds",
        lambda d: (
            d["worlds"][0]["water"]["bodies"][0].pop("min_level", None),
            d["worlds"][0]["water"]["bodies"][0].pop("max_level", None),
            d["worlds"][0]["water"]["bodies"][0].__setitem__("level", 250.0),
        ),
        "$.worlds[0].water.bodies[0].level",
    ),
    ("default_level_outside_bounds", _mutate_body("default_level", -5.0), "$.worlds[0].water.bodies[0].default_level"),
    ("box_missing_half_extents", _delete_body_field("half_extents"), "$.worlds[0].water.bodies[0].half_extents"),
    ("cylinder_missing_radius", _make_cylinder_missing("radius"), "$.worlds[0].water.bodies[0].radius"),
    ("cylinder_missing_half_height", _make_cylinder_missing("half_height"), "$.worlds[0].water.bodies[0].half_height"),
    ("sphere_missing_radius", _make_sphere_missing_radius, "$.worlds[0].water.bodies[0].radius"),
    (
        "missing_both_levels",
        lambda d: (
            d["worlds"][0]["water"]["bodies"][0].pop("level", None),
            d["worlds"][0]["water"]["bodies"][0].pop("default_level", None),
        ),
        "$.worlds[0].water.bodies[0].default_level",
    ),
    ("dangling_source_body_id", _mutate_port("sources", "body_id", "water_test:missing"), "$.worlds[0].water.sources[0].body_id"),
    ("dangling_sink_body_id", _mutate_port("sinks", "body_id", "water_test:missing"), "$.worlds[0].water.sinks[0].body_id"),
    ("duplicate_body_id", _duplicate_entry("bodies"), "$.worlds[0].water.bodies[1].id"),
    ("duplicate_source_id", _duplicate_entry("sources"), "$.worlds[0].water.sources[1].id"),
    ("duplicate_sink_id", _duplicate_entry("sinks"), "$.worlds[0].water.sinks[1].id"),
    ("nan_body_level", _mutate_body("level", float("nan")), "$.worlds[0].water.bodies[0].level"),
    ("inf_body_viscosity", _mutate_body("viscosity", float("inf")), "$.worlds[0].water.bodies[0].viscosity"),
    ("neginf_body_center", _mutate_body("center", [0.0, float("-inf"), 0.0]), "$.worlds[0].water.bodies[0].center[1]"),
    (
        "nan_body_flow_obj",
        _mutate_body("flow", {"x": float("nan"), "y": 0.0, "z": 0.0}),
        "$.worlds[0].water.bodies[0].flow.x",
    ),
    ("inf_source_rate", _mutate_port("sources", "rate", float("inf")), "$.worlds[0].water.sources[0].rate"),
    ("nan_sink_pos", _mutate_port("sinks", "pos", [0.0, 0.0, float("nan")]), "$.worlds[0].water.sinks[0].pos[2]"),
    ("non_bool_source_persistent", _mutate_port("sources", "persistent", "yes"), "$.worlds[0].water.sources[0].persistent"),
    ("non_bool_sink_persistent", _mutate_port("sinks", "persistent", "yes"), "$.worlds[0].water.sinks[0].persistent"),
    ("excessive_body_flow_arr", _mutate_body("flow", [3e38, 0, 0]), "$.worlds[0].water.bodies[0].flow[0]"),
    ("excessive_body_flow_obj", _mutate_body("flow", {"x": -3e38, "y": 0, "z": 0}), "$.worlds[0].water.bodies[0].flow.x"),
    ("excessive_source_flow", _mutate_port("sources", "flow", [3e38, 0, 0]), "$.worlds[0].water.sources[0].flow[0]"),
    ("excessive_source_rate", _mutate_port("sources", "rate", 100001.0), "$.worlds[0].water.sources[0].rate"),
    ("excessive_sink_rate", _mutate_port("sinks", "rate", 3e38), "$.worlds[0].water.sinks[0].rate"),
    ("excessive_recovery_rate", _mutate_body("recovery_rate", 100001.0), "$.worlds[0].water.bodies[0].recovery_rate"),
    ("excessive_viscosity", _mutate_body("viscosity", 10001.0), "$.worlds[0].water.bodies[0].viscosity"),
    ("excessive_body_level", _mutate_body("level", 1e9), "$.worlds[0].water.bodies[0].level"),
    ("excessive_body_max_level", _mutate_body("max_level", 1e9), "$.worlds[0].water.bodies[0].max_level"),
    ("excessive_body_center_arr", _mutate_body("center", [1e9, 0, 0]), "$.worlds[0].water.bodies[0].center[0]"),
    (
        "excessive_body_radius",
        lambda d: d["worlds"][0]["water"]["bodies"].__setitem__(
            0,
            {
                "id": "water_test:basin",
                "shape": "sphere",
                "center": [0, 50, 0],
                "radius": 1e9,
                "level": 50.0,
            },
        ),
        "$.worlds[0].water.bodies[0].radius",
    ),
    ("excessive_source_radius", _mutate_port("sources", "radius", 1e9), "$.worlds[0].water.sources[0].radius"),
    ("too_many_bodies", _exceed_bodies, "$.worlds[0].water.bodies"),
    ("too_many_sources", _exceed_ports("sources"), "$.worlds[0].water.sources"),
    ("too_many_sinks", _exceed_ports("sinks"), "$.worlds[0].water.sinks"),
    ("too_many_ports_per_body", _exceed_ports_per_body, "$.worlds[0].water.sources[32].body_id"),
    ("too_many_overlapping_bodies", _exceed_overlapping_bodies, "$.worlds[0].water.bodies[16]"),
    ("overlong_body_id", _mutate_body("id", "water_test:" + "a" * 260), "$.worlds[0].water.bodies[0].id"),
    ("overlong_port_id", _mutate_port("sources", "id", "water_test:" + "p" * 260), "$.worlds[0].water.sources[0].id"),
]


@pytest.mark.parametrize(("case_id", "mutator", "expected_field_path"), WATER_ERROR_CASES)
def test_world_water_validation_errors_report_file_and_field_path(
    tmp_path: Path,
    case_id: str,
    mutator: Callable[[dict[str, Any]], None],
    expected_field_path: str,
) -> None:
    doc = _make_base_water_world()
    mutator(doc)
    errs = _validate_water_mod(tmp_path, doc)
    assert errs, f"{case_id}: expected validation error"
    assert any("data/worlds.json" in err and expected_field_path in err for err in errs), (
        f"{case_id}: expected error with file 'data/worlds.json' and field {expected_field_path!r}, got {errs!r}"
    )


def test_world_water_overlap_depth_boundaries(tmp_path: Path) -> None:
    # 16 overlapping bodies pass, and 256 vertically separated bodies (shared & staggered X/Z) pass quickly
    doc_16 = _make_base_water_world()
    base = doc_16["worlds"][0]["water"]["bodies"][0]
    doc_16["worlds"][0]["water"]["bodies"] = [{**base, "id": f"water_test:ov{i}"} for i in range(16)]
    doc_16["worlds"][0]["water"]["sources"] = []
    doc_16["worlds"][0]["water"]["sinks"] = []
    assert _validate_water_mod(tmp_path / "ov16", doc_16) == []

    doc_256_y = _make_base_water_world()
    doc_256_y["worlds"][0]["water"]["bodies"] = [
        {
            "id": f"water_test:y{i}",
            "shape": "box",
            "center": [float(i), 50 + i * 300, float(i)],
            "half_extents": [500, 50, 500],
            "min_level": 0 + i * 300,
            "max_level": 100 + i * 300,
            "level": 50 + i * 300,
        }
        for i in range(256)
    ]
    doc_256_y["worlds"][0]["water"]["sources"] = []
    doc_256_y["worlds"][0]["water"]["sinks"] = []
    assert _validate_water_mod(tmp_path / "y256", doc_256_y) == []

    # 16 nested + 1 partial offset at one shared region (17 total) must fail
    doc_staggered = _make_base_water_world()
    doc_staggered["worlds"][0]["water"]["bodies"] = [
        {
            "id": f"water_test:s{i}",
            "shape": "box",
            "center": [float(i * 5), 50.0, float(i * 5)],
            "half_extents": [500, 50, 500],
            "min_level": 0.0,
            "max_level": 100.0,
            "level": 50.0,
        }
        for i in range(17)
    ]
    doc_staggered["worlds"][0]["water"]["sources"] = []
    doc_staggered["worlds"][0]["water"]["sinks"] = []
    errs = _validate_water_mod(tmp_path / "staggered", doc_staggered)
    assert errs and any("$.worlds[0].water.bodies[16]" in err for err in errs), errs


def test_sluice_gate_demo_validates_with_validate_mod_schemas() -> None:
    mod_dir = REPO_ROOT / "mods" / "examples" / "sluice_gate_demo"
    manifest = json.loads((mod_dir / "mod.json").read_text(encoding="utf-8"))
    assert gothic_mod_schemas.validate_mod_schemas(mod_dir, manifest) == []
    assert gothic_mod.validate_mod_dir_python(mod_dir) == []
