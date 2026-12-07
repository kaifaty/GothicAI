#pragma once

#include "physics/parkour_skill_router.h"

#include <cstdint>
#include <filesystem>
#include <memory>
#include <string>

// Lazily loads modular Parkour Skill Packs (.parkournet / .parkourclips) from
// OPENGOTHIC_PARKOUR_DIR or ~/.local/share/gothic-ai/parkour/.
// Missing weights never crash the game: isAvailable() returns false and vanilla traversal runs.
class ParkourRuntime final {
  public:
    static void initialize();
    static bool isEnabled();
    static bool isAvailable();
    static std::filesystem::path defaultDirectory();

    // Creates a per-actor SkillRouter sharing the immutable loaded nets and clip banks.
    static std::unique_ptr<Parkour::SkillRouter> createRouter(uint64_t enabledSkills);

    static std::string statusJson();
  };
