from types import SimpleNamespace

from gothic_ai.lore import Lore
from gothic_ai.places import PlaceBook
from gothic_ai.protocol import Look, NpcView, PlayerState
from gothic_ai.sightings import HERO, Mind, Sighting
from gothic_ai.whereabouts import Whereabouts

CAVALORN = "BAU_4300_ADDON_CAVALORN"
BOOK = {
    "version": 2,
    "world": "NEWWORLD.ZEN",
    "places": [
        {"id": "XARDAS_STAIRS", "ru": "ступени на дороге от башни Ксардаса",
         "where_ru": "на ступенях на дороге от башни Ксардаса", "en": "steps", "where_en": "on the steps",
         "center": [0, 0, 0], "kind": "road", "neighbours": ["XARDAS_BANDITS"]},
        {"id": "XARDAS_BANDITS", "ru": "пещера бандитов под лестницей к башне Ксардаса",
         "where_ru": "в пещере бандитов под лестницей к башне Ксардаса", "en": "the bandits' cave",
         "where_en": "in the bandits' cave", "center": [0, 0, 3000], "kind": "cave", "inside": True,
         "entrances": [{"in": "NW_XARDAS_BANDITS_01", "out": "NW_XARDAS_STAIRS_04", "pos": [0, 0, 1500],
                        "side": "XARDAS_STAIRS"}],
         "neighbours": ["XARDAS_STAIRS"]},
        {"id": "XARDAS_TOWER_WATERFALL", "ru": "пещера у водопада возле башни Ксардаса",
         "where_ru": "в пещере у водопада", "en": "a cave", "where_en": "in a cave",
         "center": [9000, 0, 0], "kind": "cave", "inside": True},
        {"id": "TAVERNE_IN", "ru": "таверна «Мёртвая гарпия»", "where_ru": "в таверне", "en": "tavern",
         "where_en": "in the tavern", "center": [15000, 0, 0], "kind": "house", "inside": True},
    ],
    "points": {"NW_XARDAS_STAIRS_04": 0, "NW_XARDAS_BANDITS_01": 1, "NW_XARDAS_TOWER_WATERFALL_01": 2,
               "NW_TAVERNE_IN_01": 3},
}  # fmt: skip


class _Desk:
    def __init__(self, view: NpcView | None) -> None:
        self._view = view

    def view(self, npc: str) -> NpcView | None:
        return self._view


def _where(*, sightings: list[Sighting] = (), sees: list[Look] = (), now: int = 600) -> Whereabouts:
    hero = PlayerState(name="Я", pos=(0, 0, 0), ahead=(1, 0), right=(0, -1), distance=200)
    link = SimpleNamespace(snapshots={}, player=hero)
    view = NpcView(npc=CAVALORN, name="Кавалорн", waypoint="NW_XARDAS_STAIRS_04", sees=list(sees))
    seen = SimpleNamespace(mind=lambda npc: Mind(list(sightings)), now=now)
    return Whereabouts(link, PlaceBook(BOOK), sightings=seen, desk=_Desk(view))  # type: ignore[arg-type]


def test_a_cave_by_its_kind_the_nearest_with_its_way_in_and_who_was_seen_there():
    brago = Sighting("BDT_1014_BANDIT_L", "Браго", 580, 590, place_ids=["XARDAS_BANDITS"])
    answer = _where(sightings=[brago]).where(CAVALORN, "пещеру")
    first, near, seen = answer.split("\n")
    assert first.startswith(
        "XARDAS_BANDITS — the bandits' cave: cave, 15 m from you"
    )
    assert "left relative to the hero" in first and "entrance: on the steps" in first
    assert first.endswith("; indoors.")
    assert near == "Nearby: steps (XARDAS_STAIRS)."
    assert seen == "You saw: Браго — 10 minutes ago."


def test_a_place_by_its_id_or_name():
    where = _where()
    assert where.where(CAVALORN, "XARDAS_TOWER_WATERFALL").startswith(
        "XARDAS_TOWER_WATERFALL — a cave"
    )
    assert where.where(CAVALORN, "пещера у водопада").startswith(
        "XARDAS_TOWER_WATERFALL"
    )  # not the nearest cave
    assert where.where(CAVALORN, "таверна").startswith("TAVERNE_IN — tavern: house, 150 m")
    assert where.where(CAVALORN, "замок").startswith("You know no nearby place")


def test_someone_in_sight_or_last_seen():
    bandit = Look(id="BDT_1013_BANDIT_L", name="Бандит", distance=800, waypoint="NW_XARDAS_STAIRS_04")
    assert (
        _where(sees=[bandit])
        .where(CAVALORN, "бандит")
        .startswith("Бандит is in sight, 8 m away — on the steps (XARDAS_STAIRS).")
    )
    brago = Sighting("BDT_1014_BANDIT_L", "Браго", 480, 540, place_ids=["XARDAS_BANDITS"])
    hero = Sighting(HERO, "Я", 590, 600, places=["у костра"])
    where = _where(sightings=[brago, hero])
    where.lore = Lore.load(where.book, None)
    answer = where.where(CAVALORN, "Браго")
    assert where.where(CAVALORN, "Where is Brago?") == answer
    assert where.where(CAVALORN, brago.who) == answer
    visible = _where(sees=[Look(id=brago.who, name=brago.name, distance=800)])
    visible.lore = where.lore
    assert "is in sight" in visible.where(CAVALORN, "Brago")
    assert answer.startswith(
        "You last saw Браго about an hour ago — in the bandits' cave"
    )
    assert "\nXARDAS_BANDITS — the bandits' cave" in answer  # and the place itself
    assert where.where(CAVALORN, "где герой?") == "You last saw the hero just now — у костра."
