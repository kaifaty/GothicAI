# Feature registry

Features are enabled by default unless listed otherwise. Use their switches for before-and-after comparisons and debugging. Each row describes one feature, how to disable it, where it lives, how to test it and where to read more. See the [project map](README.md) for component relationships.

A PR adding a feature or switch must add a row in the appropriate `docs/features/<area>.md` file.

The video tool lives in the private `kaifaty/gothic-shorts` repository.

<a id="reading-the-columns"></a>

**Reading the columns**

- **How to disable.** Pass `--no-X` to `gothic-ai serve` (`server/src/gothic_ai/cli.py`). The game reads environment variables such as `GOTHIC_AI_*=0` and `JIVAT_*=0`. Set `[GAME] x=0` in `Gothic.ini`. Physics settings also support the Marvin command `toggle x`. “None” means the feature is always active.
- **Module.** Server modules live under `server/src/gothic_ai/`. Engine paths are relative to `Jivat/`.
- **Check.** For e2e tests, select `SCENARIO=<name>` from the header of `scripts/e2e.sh`. Run benchmarks defined in `scripts/bench/<name>.bench` with `scripts/bench.sh <name>`. A “live” scenario needs a real model (`LLM=chatgpt`) and consumes quota.

## Areas

| Area | File | Rows | Coverage |
|---|---|---:|---|
| Server dialogue and voice | [server-talk.md](features/server-talk.md) | 39 | Conversations, voices and NPC reactions. |
| Server fast loop and body | [server-body.md](features/server-body.md) | 18 | Fast decisions, planning and body control. |
| Server perception and knowledge | [server-knowledge.md](features/server-knowledge.md) | 7 | Perception, knowledge and rumors. |
| Server facts, crimes and lies | [server-truth.md](features/server-truth.md) | 23 | Facts, crimes, evidence and deception. |
| Server trades and tasks | [server-deals.md](features/server-deals.md) | 7 | Trades, assignments and rewards. |
| Server story | [server-story.md](features/server-story.md) | 19 | Story, director, WorldPack policy, ModDesk v2 and event progression. |
| Engine bridge | [engine-bridge.md](features/engine-bridge.md) | 3 | Communication between the engine and AI server. |
| Engine memory | [engine-memory.md](features/engine-memory.md) | 12 | World memory, perception and navigation. |
| Engine physics | [engine-physics.md](features/engine-physics.md) | 66 | Jolt physics, bodies, objects and melee combat. |
| Engine animation | [engine-animation.md](features/engine-animation.md) | 15 | Character animation and movement. |
| Engine rendering, lighting and anti-aliasing | [engine-render.md](features/engine-render.md) | 34 | Lighting, VSM shadows, ray tracing, GI probes, HZB-SSR, MegaLights stochastic lamp shadows, TAA/TAAU, upscaling, tone mapping, RDG heap aliasing, Vulkan Async Compute, 5-bin & Movable VisBuffer, TreePose reuse, RGBA16F HDR and post-processing. |
| Engine environment | [engine-environment.md](features/engine-environment.md) | 12 | Materials, decals, clouds, water, windows, fire and vegetation. |
| Engine fire, particles and water | [engine-effects.md](features/engine-effects.md) | 23 | Fire, custom particles, glow, evening windows, water, reflections and wet surfaces. |
| Engine materials, trees and grass | [engine-foliage.md](features/engine-foliage.md) | 42 | Custom PBR materials, hex tiling, animated foliage, wind, canopy LOD (`JIVAT_TREE_COVERAGE_LOD=0`) and grass. |
| Engine characters, heads and hair | [engine-characters.md](features/engine-characters.md) | 20 | Rendering skeleton, custom glTF head, expressions, eyes, skin and hair. |
| Engine asset base and streaming | [engine-streaming.md](features/engine-streaming.md) | 85 | Animation poses, streaming music, required base (P6–P19), entity catalogue, state, component, audio and static object streaming, logical mechanisms, world chunks, physics demand, seams, collision blocks, terrain queries, moving physics windows, buildings, movers, water, items, debris, NPC simulation, teleportation, cluster LOD, textures, caches and custom GLB files. |
| Engine native Night of the Raven rules | [engine-rules.md](features/engine-rules.md) | 62 | Native definitions, placement, activities, combat, perceptions, magic, routines and M8 modkit decoupling. |
| Engine archery | [engine-archery.md](features/engine-archery.md) | 3 | Shooting, aiming and projectiles. |
| Engine input | [engine-input.md](features/engine-input.md) | 8 | Text input, player controls, hand movement and the Joy-Con bridge. |
| Disabled by default | [off-by-default.md](features/off-by-default.md) | 28 | Experimental and opt-in features. |
| Coverage gaps | [coverage-gaps.md](features/coverage-gaps.md) | 0 | Features without e2e tests or benchmarks and features with special test requirements. |
| Development tools | [dev-tools.md](features/dev-tools.md) | 108 | Builds, test environments, worktree freshness, project site, checks and developer tools. |
