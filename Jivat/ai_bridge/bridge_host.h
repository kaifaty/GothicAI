#pragma once

#include <string>

namespace BridgeHost {

int protocolVersion();

inline constexpr const char* SaveEntry = "ai_bridge/session";  // own entry in save games
inline constexpr float       IntroCm   = 3000.f;               // -nointro: those this near the hero at the start

std::string newBranchId();

} // namespace BridgeHost
