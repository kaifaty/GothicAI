"""One person behind several script names (`people.json`, docs/npc-identity.md).

The game often has a script name of its own for the same character in every world. What he lived through (his
talks with the hero, what he saw, what he was told) belongs to the person, so it is read under all his names
and written under the one he has now. Nobody is ever joined by a display name or a persona: two guards
called the same stay two people, and a name listed for two people belongs to neither of them."""

from __future__ import annotations

import logging
from collections.abc import Iterable, Mapping

log = logging.getLogger(__name__)


class Identities:
    def __init__(self, people: Mapping[str, Iterable[str]] | None = None) -> None:
        self._names: dict[str, tuple[str, ...]] = {}
        disputed: set[str] = set()
        groups = {
            person: tuple(dict.fromkeys(str(n).strip().upper() for n in names if str(n).strip()))
            for person, names in (people or {}).items()
        }
        owner: dict[str, str] = {}
        for person, names in groups.items():
            for name in names:
                if owner.setdefault(name, person) != person:
                    log.warning("people: %s is listed for both %s and %s: skipped", name, owner[name], person)
                    disputed.add(name)
        for names in groups.values():
            own = tuple(n for n in names if n not in disputed)
            if len(own) > 1:
                self._names.update(dict.fromkeys(own, own))

    def names(self, npc: str) -> tuple[str, ...]:
        """All script names of the person behind `npc`, always in the same order; `npc` alone if it has no
        other."""
        npc = npc.upper()
        return self._names.get(npc, (npc,))
