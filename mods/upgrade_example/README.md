# Update of two dependent mods

`upgrade_addon` needs `upgrade_core`. The example shows how to check, before publishing, that players can go on with their saves.

| Directory | `upgrade_core` | `upgrade_addon` | Requirement of the addon |
|---|---|---|---|
| `old` | 1.0.0, schema 1 | 1.0.0, schema 1 | `"upgrade_core": "^1.0"` |
| `new` | 1.1.0, schema 2 | 1.1.0, schema 2 | `"upgrade_core": "^1.1"` |
| `mismatch` | 1.0.0, schema 1 | 1.1.0, schema 2 | `"upgrade_core": "^1.1"` |

Both new versions keep their state under other keys and convert it in `scripts/migrations.luau`.

Build `gothic-mod-runner`, then run from the root of the repository. The first command starts the old pair in an empty world and saves `rep = 30`, `orders_small = 5` and `orders_large = 2`. A save made in the game with the old pair works too.

```bash
python3 scripts/gothic_mod.py make-save mods/upgrade_example/old .bench-out/upgrade-old.sav
```

```bash
python3 scripts/gothic_mod.py check-upgrade .bench-out/upgrade-old.sav mods/upgrade_example/new
```

```text
Mods of the save:
  upgrade_core 1.0.0, state schema 1
  upgrade_addon 1.0.0, state schema 1
After the update:
  upgrade_core 1.0.0 -> 1.1.0, state schema 1 -> 2, migrated
    rep: 30 -> none
    standing: none -> 30
  upgrade_addon 1.0.0 -> 1.1.0, state schema 1 -> 2, migrated
    migrations: none -> 1
    orders: none -> 7
    orders_large: 2 -> none
    orders_small: 5 -> none
Second load of the converted copy: state is the same, no migration ran again.
The save was not changed, sha256 ...
Upgrade check PASSED
```

The incompatible pair keeps the old core. The check, the game and the launcher refuse it:

```bash
python3 scripts/gothic_mod.py check-upgrade .bench-out/upgrade-old.sav mods/upgrade_example/mismatch
```

```text
[problem] Mod 'upgrade_addon' 1.1.0 requires 'upgrade_core' version ^1.1, installed version is 1.0.0
Upgrade check FAILED
```

The check only reads the save and prints its SHA-256 at the end. Keep saves out of Git.
