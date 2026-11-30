-- Minimal standalone RPG entry script (zero Gothic II assets required).
-- Demonstrates persistent HUD, Mod Hub (F11) registration, and UTF-8 Latin + Cyrillic text.

if ui and ui.register_panel then
  ui.register_panel({
    id = "empty_game:codex",
    title = "Empty RPG Codex",
    description = "Standalone RPG status & UTF-8 test panel (Кириллица + Latin)",
    category = "Game",
  })
end

local function show_codex(tx)
  tx:show_panel({
    id = "empty_game:codex",
    title = "Empty RPG Template — Кодекс",
    subtitle = "Standalone engine-rpg + engine-core (0 Gothic II files)",
    width = 500,
    body = {
      {
        kind = "card",
        title = "Runtime Status",
        children = {
          { kind = "kv", label = "Engine", value = "engine-platform + engine-rpg", tone = "accent" },
          { kind = "kv", label = "Font", value = "UTF-8 PT Serif (Привет, мир!)", tone = "good" },
          { kind = "kv", label = "Controls", value = "WASD move, Esc menu, F11 Mod Hub" },
        },
      },
    },
    actions = {
      { id = "close", label = "Close" },
    },
  })
end

events.on("ui:panel_open", function(evt)
  if evt.panel_id == "empty_game:codex" then
    world.transaction(function(tx)
      show_codex(tx)
    end)
  end
end)

events.on("ui:panel_action", function(evt)
  if evt.panel_id == "empty_game:codex" and evt.action_id == "close" then
    world.transaction(function(tx)
      tx:close_panel()
    end)
  end
end)

local hud_initialized = false
events.on("modkit:tick", function(_evt)
  if hud_initialized then
    return
  end
  hud_initialized = true
  world.transaction(function(tx)
    tx:set_hud({
      id = "empty_game:banner",
      anchor = "top_right",
      width = 260,
      title = "Empty RPG",
      body = {
        { kind = "text", text = "Standalone mode active", tone = "good" },
        { kind = "text", text = "Esc: Menu | F11: Mod Hub", tone = "muted" },
      },
    })
  end)
end)
