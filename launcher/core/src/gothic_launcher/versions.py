"""Version requirements of `dependencies` in mod.json.

The same rules as OpenGothic/common/modkit/modversion.cpp.
"""

from __future__ import annotations

import re

_VERSION = re.compile(r"[0-9]+(?:\.[0-9]+){0,2}")
_MAX_PART = 2**32 - 1


def _parse(text: str) -> tuple[tuple[int, int, int], int] | None:
    if not _VERSION.fullmatch(text):
        return None
    given = [int(part) for part in text.split(".")]
    if max(given) > _MAX_PART:
        return None
    major, minor, patch = (*given, 0, 0)[:3]
    return (major, minor, patch), len(given)


def _parse_range(text: str) -> tuple[str, tuple[int, int, int], int] | None:
    kind = next((prefix for prefix in ("^", ">=") if text.startswith(prefix)), "")
    parsed = _parse(text[len(kind) :])
    return None if parsed is None else (kind, *parsed)


def is_version_range(text: object) -> bool:
    return isinstance(text, str) and (text == "*" or _parse_range(text) is not None)


def version_satisfies(version: str, requirement: str) -> bool:
    if requirement == "*":
        return True
    wanted = _parse_range(requirement)
    installed = _parse(re.split(r"[-+]", version, maxsplit=1)[0])
    if wanted is None or installed is None:
        return False
    kind, start, given = wanted
    have = installed[0]
    if not kind:
        return have == start
    if have < start:
        return False
    if kind == ">=":
        return True
    # The leftmost part that is not zero must stay the same.
    fixed = next((i for i in range(given) if start[i]), given - 1)
    return have[: fixed + 1] == start[: fixed + 1]
