# Gothic AI

Gothic AI is an open-source fan project that brings free-form conversation, character memory and a changing story to *Gothic II: Night of the Raven*. It builds on [OpenGothic](https://github.com/Try/OpenGothic) and extends the engine with new physics, rendering, animation and tools for building role-playing games.

[Website and devlog](https://kaifaty.github.io/GothicAI/) · [Releases](https://github.com/kaifaty/GothicAI/releases) · [Project map](docs/README.md) · [Contributing](CONTRIBUTING.md)

## Life in Khorinis

**Conversations lead to action.** You can use the original dialogue choices or speak and type in your own words. Characters answer in their own voices, start conversations and join discussions. You can negotiate a trade, make a promise, arrange a meeting or talk your way out of a fight. The game tracks what both sides agreed to and whether they followed through.

**People know different things.** The game keeps a record of what happened. Each character forms beliefs from what they witnessed, what you told them and what they heard from others. A lie can hold up until a witness contradicts it. News can travel ahead of you and change how people treat you when you arrive.

**Your history shapes the story.** The story director draws on the original quests, your choices and the actions of other characters to create new quests and introduce new people. It can also adapt a quest when someone it depends on dies. Memories and story changes follow your saves, so returning to an earlier point restores what people knew at the time.

## The world and its engine

The engine connects what characters perceive to what happens in the physical world. A falling object can draw someone's attention, and the debris from a broken object can become evidence. [Character animation](docs/movement-architecture.md) and [physics](docs/physics.md) work together to convey weight, balance and reactions to contact.

The [visual overhaul](docs/remaster-pipeline.md) aims to preserve the atmosphere of Gothic while rebuilding environments and characters with modern materials, lighting and animation. [World streaming](docs/world-streaming.md) and levels of detail let the renderer concentrate work on the parts of the landscape closest to the player.

Our [architecture](docs/architecture.md) separates the engine, its public Mod Kit and the games built with it. Gothic II is one such game. Our goal is to support any genre. Today the SDK focuses on action RPGs. Authors can use data files and Luau scripts to change game rules, write quests and build interfaces. Standalone games can supply their own worlds and characters and run without Gothic II data.

## How the systems fit together

| System | Responsibility |
| --- | --- |
| [C++ game engine](docs/map/engine.md) | Runs the world simulation, applies game rules and manages rendering, physics and saves. |
| [Character AI](docs/npc-agent.md) | Handles immediate reactions and daily routines separately from longer conversations and decisions. |
| [Story and memory](docs/story-graph.md) | Connects the original quest logic to the [story director](docs/director.md) and records changes for each playthrough. |
| [Speech and dialogue](docs/map/server.md) | Turns speech into text, assembles each speaker's context and voices the reply. |
| [Modding tools](docs/modding.md) | Load and validate content for Gothic II mods and standalone games. |

The [launcher](docs/launcher.md) starts the game and its local services. The engine and the Python AI server exchange world events and action requests over a [WebSocket connection](docs/protocol.md). Language models generate dialogue and propose actions. The server and engine decide which actions the rules of the game allow.

## Getting started

Gothic AI is experimental. Features vary by build, hardware and configured services. The [feature registry](docs/features.md) covers current behavior, optional features and how to test them.

- **Play Gothic II.** You need your own copy of Gothic II Gold with Night of the Raven. The current source supports the Russian and Polish Steam editions. The default voice setup uses external services that may incur charges. For packaged builds, follow the instructions for your [release](https://github.com/kaifaty/GothicAI/releases).
- **Build from source.** The [build guide](CONTRIBUTING.md#build-and-run-the-game) covers Windows, macOS and Linux, including how to check startup without a model provider account.
- **Create a mod or game.** Start with the [English SDK v4 guide](sdk/v4/llms.txt), [API reference](sdk/v4/api.md), [JSON Schemas](sdk/v4/schemas/index.json) and [examples](mods/examples/).
- **Contribute.** Read the [contributor guide](CONTRIBUTING.md), browse [good first issues](https://github.com/kaifaty/GothicAI/issues?q=is%3Aissue%20is%3Aopen%20label%3A%22good%20first%20issue%22) or see [where help is needed](https://github.com/kaifaty/GothicAI/issues?q=is%3Aissue%20is%3Aopen%20label%3A%22help%20wanted%22). You can run many checks without the game or paid services.

## License and credits

Gothic AI is an independent fan project released under the [MIT License](LICENSE). [OpenGothic](OpenGothic/LICENSE) and [third-party libraries](OpenGothic/lib/VENDORED.md) retain their own licenses. The main menu uses the [Kurale](https://github.com/google/fonts/tree/main/ofl/kurale) font by The Kurale Project Authors under the [SIL Open Font License 1.1](assets/engine-core/fonts/Kurale-OFL.txt). Gothic II and its assets belong to their respective rights holders.

Please report security issues [privately](SECURITY.md).
