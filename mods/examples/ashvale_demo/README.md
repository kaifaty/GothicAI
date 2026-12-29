# Ashvale Valley (`ashvale_demo`)

Full-fledged autonomous vertical slice 3D Action-RPG, built on the basis of `engine-platform` + `engine-rpg` + `assets/engine-core` + **Modkit SDK v4.0** + **WorldPack** — **fileless Gothic II**.

## What's inside

- The [forge crate](data/placements.json) has a durable key, an independent model and collision, and a mass of 18 kg. The world builder generates its GLB. The standalone contract checks mass before saving and after loading.

- **Valley 100×100 m** (`ASHVALE.ZEN`, assembled procedurally in `content/worlds/ASHVALE/` script `scripts/build_ashvale_world.py` + `gothic-mod build-world`): southern tract, square, Branagh forge, "inn Ash hearth,"watchtower, northern edge and parking of scouts + `navmesh.bin`.
- **4 AI-inhabitant** (Bran, Mira, Ward, Cale) with `WorldPack` (`ai/world.json`, `places.json`, `characters.json`, `lore.json`, `communities.json`) and **2 counter-fighter** (Ash wolf, Scout from the Pass).
- **Action-RPG battle-sign**: `combat.formula` (`<= 0.25 мс`), `level.up`, sign "Spark of Coals" (`ashvale_demo:igni_spark`, `spell.cast`), crafting the Blade of Coal on the Anvil (`BSANVIL`), consumable elixir of cheerfulness (`item.use`).
- **Quest "Ash Track" with two outcomes**: power (`combat_victory` via Varda) or Peace Truce (`peaceful_accord` via Kayle), both post `mod_fact` in memory of AI-NPC.
- **UI**: minimalist HUD (`ashvale_demo:hud`) and Valley Codex (`F7` / Mod Hub `F11`).

## Valley assembly and launch

```bash
# 1. To collect a full working copy of the game with 3D-valley 100x100 m (outside git):
python3 scripts/build_ashvale_world.py --stage-game .bench-out/ashvale_demo

# 2. Run the engine directly without Gothic II:
JIVAT_ENGINE_CORE=assets/engine-core \
  ./Jivat/build/jivat/Gothic2Notr -window --game .bench-out/ashvale_demo

# 3. Run an AI server with Ashvale's WorldPack :
uv run --project server gothic-ai --world-pack .bench-out/ashvale_demo/ai --llm off

# 4. Or assemble a .gmod packet and install through the launcher or (from the directory GitHub):
python3 scripts/gothic_mod.py pack .bench-out/ashvale_demo .bench-out/ashvale_demo-1.0.0.gmod
```
