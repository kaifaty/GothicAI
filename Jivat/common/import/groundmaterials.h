#pragma once

#include <array>
#include <string_view>

// Ground of the original worlds whose material belongs to no group. Every other ground material is in the stone,
// earth, snow or clay group. Full names only: parts of names once took water lilies for ground and lost real soil.
// Ropes and invisible barriers are ungrouped and collidable as well, so the group and the collision do not tell.
inline constexpr std::array<std::string_view, 5> UngroupedGround = {
  "NW_NATURE_DARKWOOD_FELS_VAR_01",
  "OW_FIREDRAGON_VOLCANO_01",
  "OW_SURFACE_DRYGROUND_01A",
  "OW_SURFACE_TRANS_DRYGROUND_01_TO_01A",
  "OW_VOLCANO_GROUND_01",
  };

// Original worlds whose water the solver carries (graphics/watersolver.h). The others keep their still sheets until
// their levels and currents are checked: issues 2623 and 2624.
inline constexpr std::array<std::string_view, 1> SimulatedWater = {
  "NEWWORLD",
  };

// Recordings of the original for the running water (world/watersound.h) and the sources that it stands for. Those by
// lakes and the sea keep playing: a source gives way only where a river or a fall is heard.
inline constexpr std::string_view ReachSound = "RIVER_01.WAV", RapidSound = "RIVERRAPID_01.WAV", FallSound = "WATERFALLS_02.WAV";
inline constexpr std::array<std::string_view, 9> ReplacedWaterSounds = {
  "OW_RIVER", "OW_RIVER2", "OW_RIVERRAPID1", "OW_RIVERRAPID2", "OW_RIVERTROUBLE",
  "OW_WATERFALL1", "OW_WATERFALL2", "OW_WATERFALL3", "OW_WATERHITSSTONE",
  };
