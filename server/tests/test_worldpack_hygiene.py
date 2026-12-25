"""M8e hygiene guard: core AI server Python modules must stay free of hardcoded Gothic II symbols.

World-specific data (NPC IDs, dialogs, items, guilds, worlds, patron wraths) belongs in
`gamedata/*.json` (for the built-in Gothic II default pack) or `<game|mod>/ai/*.json` (for
standalone games and mods), never hardcoded in core `server/src/gothic_ai/*.py` modules.
"""

from __future__ import annotations

import pathlib
import re

SERVER_SRC = pathlib.Path(__file__).resolve().parent.parent / "src" / "gothic_ai"

# Gothic II specific identifiers that must live in gamedata/ or scenarios/, not core server Python.
G2_LITERAL_RE = re.compile(
    r"\b("
    r"NONE_100_XARDAS"
    r"|VLK_\d+_[A-Z0-9_]+"
    r"|MIL_\d+_[A-Z0-9_]+"
    r"|PAL_\d+_[A-Z0-9_]+"
    r"|SLD_\d+_[A-Z0-9_]+"
    r"|KDF_\d+_[A-Z0-9_]+"
    r"|BDT_\d+_[A-Z0-9_]+"
    r"|BAU_\d+_[A-Z0-9_]+"
    r"|DJG_\d+_[A-Z0-9_]+"
    r"|NOV_\d+_[A-Z0-9_]+"
    r"|DIA_[A-Z0-9_]+"
    r"|MIS_[A-Z0-9_]+"
    r"|ITMI_[A-Z0-9_]+"
    r"|ITWR_[A-Z0-9_]+"
    r"|ITFO_[A-Z0-9_]+"
    r"|ITMW_[A-Z0-9_]+"
    r"|ITAR_[A-Z0-9_]+"
    r"|GIL_[A-Z0-9_]+"
    r"|NEWWORLD\.ZEN"
    r"|OLDWORLD\.ZEN"
    r"|ADDONWORLD\.ZEN"
    r"|DRAGONISLAND\.ZEN"
    r"|SPL_SKULL"
    r")\b"
)

# Directories/files that legitimately hold G2 scenario scripts or G2 gamedata loaders.
EXEMPT_DIRS = frozenset({"gamedata", "scenarios"})
EXEMPT_FILES = frozenset()


def test_core_server_has_no_hardcoded_gothic2_literals() -> None:
    violations: list[str] = []
    for py_file in sorted(SERVER_SRC.rglob("*.py")):
        rel = py_file.relative_to(SERVER_SRC)
        if rel.parts[0] in EXEMPT_DIRS or rel.name in EXEMPT_FILES:
            continue
        for lineno, line in enumerate(py_file.read_text(encoding="utf-8").splitlines(), 1):
            hits = G2_LITERAL_RE.findall(line)
            if hits:
                violations.append(f"{rel}:{lineno}: {', '.join(hits)} | {line.strip()[:100]}")
    assert not violations, (
        "Hardcoded Gothic II literals found in core server modules (move to gamedata/*.json):\n"
        + "\n".join(violations)
    )
