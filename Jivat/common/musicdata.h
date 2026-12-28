#pragma once

// M1-B: music/music.json v2 index and verified audio payloads (.wav / .ogg),
// with zero dmusic dependency at runtime.

#include "baseidentity.h"

#include <cstdint>
#include <filesystem>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace MusicData {

struct Track {
  std::string                file;         // "<two hex>/<sha256>.<wav|ogg>", empty on failure
  std::string                sha256;       // SHA-256 of payload bytes, empty on failure
  uint64_t                   size = 0;     // payload bytes (0 on failure)
  uint32_t                   sampleRate = 0;
  uint16_t                   channels = 0;
  uint64_t                   durationMs = 0;
  uint64_t                   loopStartMs = 0;
  uint64_t                   loopEndMs = 0;
  std::string                origin;       // "host" | "archive"
  std::string                path;         // host: relative to installation; archive: full VFS path
  std::string                archive;      // upper VDF name when origin=="archive"
  uint64_t                   sourceSize = 0;
  std::string                sourceSha256; // original .SGT bytes provenance
  std::optional<std::string> failure;      // non-null when offline render failed
  };

struct Index {
  std::filesystem::path              dir;
  BaseImport::Files                  archives;   // (upper name, size), sorted
  BaseImport::Files                  looseFiles; // (relative path, size) of every host source
  std::map<std::string, Track>       tracks;     // ASCII-upper .SGT basename -> Track
  std::map<std::string, std::string> byHostPath; // ASCII-upper host path -> key in tracks

  // Lookup by .SGT basename (case-insensitive, trailing whitespace trimmed) or host-relative path.
  const Track* find(std::string_view fileOrName) const;
  };

// Reads dir/music.json (format "gothic-music", version 2). Throws std::runtime_error on invalid JSON/schema.
Index readIndex(const std::filesystem::path& dir);

// Validates file existence, byte size and SHA-256 of track.file and reads payload bytes into `out`.
// Throws std::runtime_error on failure and clears `out`.
void readPayload(const Index& index, const Track& track, std::string_view request, std::vector<uint8_t>& out);

// Streams track.file to verify byte size and SHA-256 without retaining payload bytes in memory,
// returning the full verified file path. Throws std::runtime_error on failure.
std::filesystem::path verifyPayloadFile(const Index& index, const Track& track, std::string_view request);

void require(bool ok, const std::string& reason);

}
