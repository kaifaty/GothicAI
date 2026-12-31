# Mod versions and load order: one library or shared cases (#2896)

[Issue #2896](https://github.com/kaifaty/GothicAI/issues/2896), part of #2875. **Decision:** the engine keeps its C++ and the launcher its Python. Both now check themselves against one file, [`mod_rules.json`](../../../Jivat/tests/mod_rules.json): 28 versions against ranges, 15 invalid ranges and 23 sets of mods with the expected order, the first error of the engine and the full list of the launcher. No Rust was written.

## What the shared cases found

The old launcher failed three cases and one test of the active game. The engine decides what loads, so the launcher was changed in all four.

| Case | Engine | Launcher before |
|---|---|---|
| Mod depends on the active game (`base_gothic` or a standalone one) | loads | "requires a missing mod", unless both were prepared packages |
| Mod conflicts with itself | refuses | no error |
| Version written with a space, `" 1.2.0"` | does not match a range | trimmed and accepted |
| `base_gothic` as a mod beside another game | cycle | no error |

Only the first is likely in practice: the SDK guide tells authors to name the patched mod or the base game in `dependencies` or `load_after`. The launcher only displayed the error, it did not stop the game.

One difference stays. The launcher reports a `dependencies`, `load_after` or `conflicts` field of a wrong type, the engine skips it. The engine was left as it is, because refusing would stop mods that load today.

## Why not one library

- **Delivery.** The launcher core cannot get a compiled module today: see [the launcher's Windows jobs](../2026-12-31-windows-jobs/README.md). The same obstacle stops a C++ extension.
- **Engine side.** Rust is not part of the engine build. #2876, which would measure that cost, is open.
- **Size.** The version rules take 94 lines in C++ and 51 in Python, the ordering about as much again. The clients differ in what surrounds the rules: the engine stops at the first problem, the launcher lists all of them in Russian and tells a missing mod from a disabled one. Two bindings would replace little and leave that part in place.

Come back if #2876 brings Rust into the engine build and the launcher gets a published compiled package for another reason.

## Checks

On dev-ubuntu the engine side passed all cases, built with `-Wall -Wconversion -Werror`, and reported both of two cases broken on purpose. `test_mods.py`, `test_catalog.py` and `test_control.py` of the launcher passed, 101 of 101. The game was not started.

Repeat with `cmake --build <build> --target check-manifest` and, from `launcher/core`, `uv run --locked pytest -q tests/test_mods.py`. A new rule starts with a case in `mod_rules.json`.
