"""Exact Gothic texture keys from the three #2940 world and object inventories.

A key selects one material across regions, room prefixes and static visuals.
Only SETS can be replaced automatically. Unlisted textures stay untouched.
"""
from pathlib import Path


SETS = {
    # Khorinis beds, including the static STALAG_V02/V03 outcrops on 03.
    "NW_NATURE_STEIN_01.TGA": "warm",
    "NW_NATURE_STEIN_02.TGA": "warm",
    "NW_NATURE_STEIN_03.TGA": "warm",
    "NW_NATURE_STEIN_04.TGA": "warm",
    "NW_NATURE_STEIN_07.TGA": "warm",
    "NW_NATURE_STEIN_08.TGA": "warm",
    "NW_NATURE_STONE_01.TGA": "warm",
    "NW_NATURE_DARKWOOD_FELS_01.TGA": "dark",
    "NW_NATURE_DARKWOOD_FELS_VAR_01.TGA": "dark",
    "NW_NATURE_DARKWOOD_STEIN_04.TGA": "dark",
    "NW_MISC_CAVEWALL_02.TGA": "cave",
    "NW_MISC_CAVEWALL_03.TGA": "cave",
    # Valley outcrops and loose stones. GREEN03 and GREEN04 occur only on VOBs.
    "OMWABROWN03.TGA": "brown",
    "OMWABROWN10.TGA": "brown",
    "OMWABROWNGREEN01.TGA": "green",
    "OMWAGREEN03.TGA": "green",
    "OMWAGREEN04.TGA": "green",
    "OMWAGREEN05.TGA": "green",
    "OMWAGREY01.TGA": "grey",
    "OWODWADARKSTONE.TGA": "dark",
    "OWODWAMOUNTAINCLOSE.TGA": "grey",
    "OWODWAMOUNTAINFAR.TGA": "grey",
    "OWODWAMOUNTAINFARCLOSE.TGA": "grey",
    "OW_SURFACE_MOUNTAIN_01.TGA": "grey",
    "OW_SURFACE_MOUNTAIN_03.TGA": "grey",
    "OW_SURFACE_MOUNTAINDARK_02.TGA": "dark",
    "OW_SURFACE_ROCK_02.TGA": "grey",
    "OW_FOREST_ROCK_02.TGA": "green",
    "OW_SWAMPDRAGON_MOUNTAIN_03.TGA": "green",
    "OW_STONEDRAGON_CAVEWALL_10.TGA": "cave",
    "OW_FIREDRAGON_VOLCANO_01.TGA": "volcanic",
    "OW_FIREDRAGON_VOLCANO_02.TGA": "volcanic",
    "OW_FIREDRAGON_ VOLCANO_03.TGA": "volcanic",  # Space in the source key.
    "OW_FIREDRAGON_VOLCANO_04.TGA": "volcanic",
    "OW_ICEDRAGON_MOUNTAIN_02.TGA": "ice",
    "OW_ICEDRAGON_MOUNTAIN_03.TGA": "ice",
    "OW_ICEDRAGON_MOUNTAIN_04.TGA": "ice",
    "OW_ICEDRAGON_MOUNTAIN_05.TGA": "ice",
    "OW_ICEDRAGON_MOUNTAIN_06.TGA": "ice",
    # Jharkendar. Keep the canyon beds separate from slopes and temple rock.
    "NW_SEQ_CANYONWALL_01.TGA": "ochre",
    "NW_SEQ_CANYONWALL_02.TGA": "ochre",
    "NW_SEQ_CANYONWALL_03.TGA": "ochre",
    "NW_SEQ_CANYONWALL_04.TGA": "ochre",
    "NW_SEQ_CANYONWALL_05.TGA": "ochre",
    "NW_SEQ_CANYONWALL_06.TGA": "ochre",
    "NW_SEQ_CANYONWALL_07.TGA": "ochre",
    "NW_SEQ_CANYONWALL_08.TGA": "ochre",
    "NW_SEQ_CANYONWALL_09.TGA": "ochre",
    "NW_SEQ_CANYONWALL_10.TGA": "canyon",
    "NW_SEQ_CANYONWALL_11.TGA": "ochre",
    "NW_SEQ_CANYONWALL_12.TGA": "ochre",
    "NW_SEQ_MOUNTAIN_02_XL.TGA": "moss",
    "NW_SEQ_MOUNTAIN_03_XL.TGA": "mountain",
    "NW_SEQ_MAYA_NATURESTONE_02_XL.TGA": "red",
    "NW_SEQ_MAYA_NATURESTONE_03_XL.TGA": "red",
    "NW_SEQ_MAYA_NATURESTONE_04_XL.TGA": "maya",
    "NW_SEQ_MAYA_NATURESTONE_05_L.TGA": "maya",
}

HOLD = {
    "OW_ICEDRAGON_ICECAVE_01.TGA": "Glacial ice needs translucent veins, not a snow-capped cliff",
    "OW_ICEDRAGON_ICECAVEWALL_01.TGA": "Vertical ice formations in the cavern",
    "NW_NATURE_STEIN_06.TGA": "Warm rock shared with fireplaces",
    "NW_MISC_CAVEWALL_01.TGA": "Cave stone shared with carved altars and graves",
    "OMWABROWN05.TGA": "Brown rock shared with attached mushroom meshes",
    "OW_SURFACE_WASTELAND_04.TGA": "Cave record also used as ground",
    "OW_STONEDRAGON_RELIEF_02.TGA": "Preserve the authored relief pattern",
    "NW_SEQ_MAYA_NATURESTONE_06_L.TGA": "Temple stone shared with dungeon debris",
    "OBJ_CITY_BOULDERBIG_01.TGA": "Large fireplace",
    "OBJ_CITY_BOULDERBIG_02.TGA": "Large fireplace",
    "OBJ_CITY_BOULDERBIG_03.TGA": "Stone window surround",
    "OBJ_CITY_BOULDERPOOR_01.TGA": "Fireplace",
}


def map_paths(value):
    """Include nested records and arrays such as ground.carpet.slices."""
    if isinstance(value, dict):
        value = value.values()
    elif not isinstance(value, list):
        if isinstance(value, str) and value.lower().endswith(".dds"):
            if Path(value).is_absolute() or ".." in Path(value).parts:
                raise ValueError(f"Invalid material path: {value}")
            yield value
        return
    for item in value:
        yield from map_paths(item)
