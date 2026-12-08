## Движок: мост

Часть реестра фич; [как читать столбцы](../features.md#как-читать-столбцы).

| Фича | Как выключить | Модуль | Проверка | Документ |
|---|---|---|---|---|
| Мост к ИИ-серверу | `GOTHIC_AI=0` | `ai_bridge/aibridge.cpp`, `ai_bridge/bridge_host.cpp` | `gothic-ai-bridge-contract` и e2e | [protocol.md](../protocol.md) |
| Изменение списка `body_watch` под lease или с заявкой на захват (v45) | нет; без владельцев остаётся полный сброс | `ai_bridge/aibridge.cpp`, `common/game/bodyobservations.*`, `common/game/bodycontroller.*` | `gothic-body-watch-test`; e2e `neural` | [npc-body-api.md](../npc-body-api.md), [npc-body-observations.md](../npc-body-observations.md) |
| Штатные условия, ответы и варианты диалога исполняются как подготовленные программы StoryGraph | В штатной игре включено постоянно | `ai_bridge/dialoggraph.cpp` | e2e `graph`, `programs` | [story-graph.md](../story-graph.md) |
