# Engine, Mod Kit and games

The engine must stay independent of any game project. Our goal is to support any genre and let authors combine engine capabilities into new mechanics. Gothic II follows the same public SDK contract as a game built outside this repository.

## Who owns what?

| Layer | Responsibility | Example |
|---|---|---|
| 1. Engine and subsystems | Provide reusable mechanisms for rendering, physics, animation, audio, navigation, simulation, AI and saves. Keep project IDs, story decisions and balance out of these systems. | Detect a collision and measure its impulse. |
| 2. Mod Kit (SDK) | Expose mechanisms through documented components, data schemas, Luau APIs, events and tools. Define validation, permissions and lifecycle. | Deliver a collision event to a component on a placed object. |
| 3. Games and mods | Supply content and decide what events mean, which rules apply and how players see the result. | Collapse a particular fortress wall above a chosen threshold and advance a quest. |

The collision example illustrates ownership. Check the [API](../sdk/v4/api.md) before assuming a particular event exists. A subsystem must work without the consuming game installed. Keep conversion of original Gothic formats in the importer. Never add a private shortcut for `base_gothic` or branch on a package ID in a shared subsystem to implement a game rule.

## Where to make a change

Start at the game and move down only as far as necessary.

1. **Use the SDK.** For a Gothic add-on, start with [a mod](../mods/examples/ember_smithing/) and patch existing entities. For a port or original game, start with [empty_game](../mods/examples/empty_game/) and supply your own world. Try data, components and Luau together. Keep the mechanic in the package if these suffice.
2. **Extend the Mod Kit.** If the engine already has the information or operation, expose the smallest reusable hook, component, schema field or API. Document its contract, update relevant types or schemas and show a small consumer. For example, if physics already reports the impulse internally, only the public event may be missing.
3. **Extend the engine only when the subsystem itself lacks a capability.** Explain why an SDK change alone cannot work. [Open or reuse an issue and submit a linked PR](../CONTRIBUTING.md#propose-an-sdk-or-engine-change) for the reusable mechanism. Expose it through the SDK and implement the game rule in the package. Verify the mechanism independently of the requesting project.

## Current implementation and limits

The application chooses the stack at link time. [engine-game](../OpenGothic/application/main.cpp) uses the platform and Mod Kit runtime. [Gothic2Notr](../OpenGothic/common/gothic.cpp) creates RPG sessions for stock and standalone games, including playerless ones. `@none` removes the player, independently of this build choice. The [optional RPG audit](../reports/engine/2026-12-26-optional-rpg/README.md) traces the dependencies. [Reproduce the CI checks](../reports/engine/2026-12-26-optional-rpg/README.md#проверка-независимой-сборки) to inspect the build graph, extracted objects and two games separately.

These are responsibilities. The [C++ layer rules](../scripts/engine_layers.py) place [manifest parsing and ordering](../OpenGothic/common/modkit/manifest.h) in `modkit`. [PackageHost](../OpenGothic/common/modkit/packagehost.h) in `engine-modkit-runtime` accepts one script-only game with `@none`, without dependencies or RPG services. It supports hotkey events, scalar state, clock changes and one text HUD. [Beacon Relay](modding.md#beacon-relay) keeps its puzzle rules and feedback in Luau. Both hosts share script discovery, VM budgets, state storage and common commands. Inventory, actors and RPG events remain in `rpg`. The shared reader preserves the raw archetype. The RPG entry point applies its player default and stock package priority. They cannot detect a game-specific rule hidden inside a shared function. Review that boundary in the diff.

SDK v4 supports standalone RPG packages and a [playerless camera and clock scene](modding.md#a-standalone-scene-without-a-player) without Gothic II data. Try [Ashvale](../mods/examples/ashvale_demo/) with `--game` and an engine core. Other genres may require new capabilities. Check [current limits and validation steps](modding.md) when planning a port.
