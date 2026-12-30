#pragma once

// Cooked binary chunks (.wcb, Jivat/common/worldchunkbinary.h), the set's index (chunks.wci,
// worldchunkindex.h) and its world cloth bundle (cloth.wcl, physics/worldclothbundle.h) from the converter:
//   cook-world <world dir> [--content <override world dir>] [--out <dir>]
//   cook-regions <worlds dir> [--content <override worlds dir>] --out <separate dir>
//   verify-cooked-world <world dir> [--content <dir>] [--out <dir>]
//   time-world <world dir> [--content <dir>] [--out <dir>]
// The game's per-cell reader takes a cell from its .wcb beside the GLB (worldchunkcookedsource.h); time-world
// times it next to the GLB read of the same Near cells, the world cloth island search next to reading and
// applying the bundle, and static collision's input from the chunk records (physics/worldcollisionmesh.h: read,
// check and build) with PackedMesh PK_Physic of it and of the stitched landscape (only in the build with the game,
// which has Tempest's graphics library). It also reports Near cluster hierarchy memory. verify-cooked-world checks
// the hierarchy bytes against a GLB rebuild and the bundle against a fresh island search.

#include <filesystem>
#include <optional>
#include <string>
#include <vector>

namespace WorldCook {

bool prepareWorlds(const std::filesystem::path& base, const std::string& fingerprint);

// The exit code, or nothing for other commands.
std::optional<int> run(const std::vector<std::string>& args);

extern const char* const usage;

// Cook dir (with overrideDir) into outDir, assemble and compare with readWorldChunks. Throws on a difference.
void roundTrip(const std::filesystem::path& dir, const std::filesystem::path& overrideDir,
               const std::filesystem::path& outDir);
// A world of one city banner across a cell border written to dir and cooked beside its GLBs: the world cloth
// bundle holds the banner, and extract takes it with the island search's result. Throws on a difference.
void clothRoundTrip(const std::filesystem::path& dir);

}
