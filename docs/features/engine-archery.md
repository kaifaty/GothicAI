## Engine archery

Part of the [feature registry](../features.md). See the [column guide](../features.md#reading-the-columns).

| Feature | How to disable | Module | Verification | Document |
|---|---|---|---|---|
| Hero's hand-sight | Cannot be turned off: the only mode with 2026-11-08 | `common/game/archery.cpp`, `aimcamera.h` | benches `manual-aim`, `aim-cant`, `aim-corner`, `aim-over-edge`, `aim-stance`, `aim-steep-wall`, `crossbow`, `edge-shot`, `bow-pole`, `hero-balance`, `archery-smoke` | [manual-aim.md](../manual-aim.md) |
| Tension of the bow from the force: speed, level limit and jerk | `JIVAT_BOWSTRENGTH=0` or `[GAME] bowDrawByStrength=0` (default 1); Marvin `toggle bowstrength`, test bench `bowstrength on\|off` | `common/game/archery.*`, `common/world/objects/archer.*`, `common/game/archerai.cpp` | contract `gothic-archery-contract` | [manual-aim.md](../manual-aim.md) |
| Archer's hand-sight NPC | `JIVAT_NPCAIM=0` or `[GAME] npcManualAim=0` | `common/game/archerai.*` | benches `npc-mech`, `npc-fight`, `npc-lead`; `npc-today` — bones, by comparison | [manual-aim.md](../manual-aim.md) |
