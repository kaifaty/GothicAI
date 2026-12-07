#pragma once

#include <filesystem>

namespace BaseGothicAi {

// Optional explicit override (e.g. from `--ai-gamedata <dir>`).
void setGamedataDir(const std::filesystem::path& dir);

// Resolves `--ai-gamedata` override, `GOTHIC_AI_GAMEDATA`, or nearby `server/src/gothic_ai/gamedata`.
std::filesystem::path resolveGamedataDir();

// Copies authored `server/src/gothic_ai/gamedata/*.json` into `<out>/ai/` cleanly (no-op if none).
void exportAi(const std::filesystem::path& out);
void exportAi(const std::filesystem::path& out, const std::filesystem::path& sourceDir);

} // namespace BaseGothicAi
