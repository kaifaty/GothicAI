// Phase M1 modkit asset independence contract (`gothic-modkit-assets-contract`):
//   1. Standalone mode (zero G2 files, always runs):
//      - SFX & Sound buffers: .wav & .ogg, content/sfx.d/*.json, data/sfx.json, 2-layer override,
//        SoundDefinitions::operator[] case-sensitivity, SoundFx short-name ("X", "AB") no underflow,
//        path-traversal rejection in Resources::resolveContentFile.
//      - Music: content/music/*.ogg & *.wav, content/music.d/*.json, data/music.json, MusicDefinitions,
//        Resources::resolveMusicAsset, StreamMusicProvider (.opus, .ogg minivorbis + .wav PCM16), non-silent PCM,
//        loop wrap (loopStartMs/loopEndMs), crossfade (IMMEDIATE/BEAT/MEASURE), headless GameMusic, zero dmusic.
//      - VisualFX & Particles: content/vfx.d/*.json, content/particles.d/*.json, data/visualfx.json,
//        data/particles.json, standalone Catalog-optional loading, omitted "base", texture + SFX + sub-VFX
//        resolution, recursive emFXCreate cycle guard.
//      - Cameras: data/cameras.json overrides + custom modes + safe defaults.
//      - FightAi: data/fight_ai.json -> ModGameRules::fightAi -> GameHost::fightAi in standalone mode.
//      - Fonts: content/fonts/ .ttf (Roboto-Regular.ttf) + fonts.json + engine_font.json (ASCII + UTF-8 Cyrillic),
//        headless pixelSize()/textSize() non-zero.
//      - Video: content/video/*.gvideo synthetic GVIDEO2 container via Resources::loadVideo without videoBase.
//      - Animation overrides: content/meshes/meshes.json glTF clip override + synthetic .MDH/.MDS/.MAN
//        clip replacement with proportional frame-event scaling and graceful invalid-file fallback.
//   2. Live `ashvale_demo` overlay check: mounts `mods/examples/ashvale_demo` + temp overlay mod.
//   3. Optional G2 overlay mode (`--g2 <gothic_or_base_dir>`):
//      - Preserves `ORIGINAL_HI.tga` empty font contract in G2 mode.
//      - Verifies G2 BaseStore + mod overlay overrides SFX/music/VFX/camera/FightAi/font/video/anim cleanly.
//   4. Installed game (`--prepared-scene MODS ENGINE_CORE FRAMES MATERIAL`): standalone session and GPU bindings.

#define MINIZ_NO_ZLIB_COMPATIBLE_NAMES
#include "miniz.h"

#include "baseidentity.h"
#include "commandline.h"
#include "game/definitions/cameradefinitions.h"
#include "game/definitions/fightaidefinitions.h"
#include "game/definitions/musicdefinitions.h"
#include "game/definitions/particlecontent.h"
#include "game/definitions/particlesdefinitions.h"
#include "game/definitions/sounddefinitions.h"
#include "game/definitions/visualfxdefinitions.h"
#include "game/gamesession.h"
#include "gamemusic.h"
#include "gothic.h"
#include "gothicglb.h"
#include "graphics/mesh/animation.h"
#include "graphics/mesh/animretarget.h"
#include "graphics/mesh/protomesh.h"
#include "graphics/mesh/skeleton.h"
#include "graphics/pfx/particlefx.h"
#include "graphics/visualfx.h"
#include "modeldata.h"
#include "modkit/modgamerules.h"
#include "modkit/worldadapter.h"
#include "resources.h"
#include "sha256.h"
#include "sound/soundfx.h"
#include <Tempest/SoundDevice>
#include "utils/gthfont.h"
#include "videodata.h"
#include "world/objects/npc.h"

#include <Tempest/Log>
#include <Tempest/Sound>
#ifdef __APPLE__
#include <Tempest/MetalApi>
#else
#include <Tempest/VulkanApi>
#endif

#if defined(__GNUC__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wdeprecated-declarations"
#endif
#include <rapidjson/document.h>
#include <rapidjson/stringbuffer.h>
#include <rapidjson/writer.h>
#if defined(__GNUC__)
#pragma GCC diagnostic pop
#endif

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <limits>
#include <sstream>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

namespace fs = std::filesystem;

namespace {

int failCount = 0;

void expect(bool cond, const char* expr, int line) {
  if(!cond) {
    std::fprintf(stderr, "FAIL line %d: %s\n", line, expr);
    ++failCount;
    }
  }

#define CHECK(expr) expect(bool(expr), #expr, __LINE__)

void setEnvVar(const char* name, const char* value) {
#if defined(_WIN32)
  _putenv_s(name, value ? value : "");
#else
  if(value != nullptr)
    setenv(name, value, 1);
  else
    unsetenv(name);
#endif
  }

void writeTextFile(const fs::path& path, std::string_view text) {
  if(path.has_parent_path())
    fs::create_directories(path.parent_path());
  std::ofstream out(path, std::ios::binary | std::ios::trunc);
  if(!out)
    throw std::runtime_error("cannot write " + path.string());
  out.write(text.data(), std::streamsize(text.size()));
  }

void writeBinaryFile(const fs::path& path, const uint8_t* data, size_t size) {
  if(path.has_parent_path())
    fs::create_directories(path.parent_path());
  std::ofstream out(path, std::ios::binary | std::ios::trunc);
  if(!out)
    throw std::runtime_error("cannot write " + path.string());
  out.write(reinterpret_cast<const char*>(data), std::streamsize(size));
  }

// Tiny valid CC0 Ogg Vorbis stream (440 Hz stereo sine, 44100 Hz, ~0.4 s, 5257 bytes).
static constexpr uint8_t kTestOgg440[] = {
  0x4f,0x67,0x67,0x53,0x00,0x02,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x3a,0x16,
  0x62,0xef,0x00,0x00,0x00,0x00,0x1e,0x4d,0xa6,0x11,0x01,0x1e,0x01,0x76,0x6f,0x72,
  0x62,0x69,0x73,0x00,0x00,0x00,0x00,0x02,0x44,0xac,0x00,0x00,0x00,0x00,0x00,0x00,
  0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0xbb,0x01,0x4f,0x67,0x67,0x53,0x00,0x00,
  0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x3a,0x16,0x62,0xef,0x01,0x00,0x00,0x00,
  0x0a,0x34,0x06,0xea,0x0e,0x3b,0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff,
  0xff,0xff,0xbb,0x03,0x76,0x6f,0x72,0x62,0x69,0x73,0x0c,0x00,0x00,0x00,0x4c,0x61,
  0x76,0x66,0x36,0x33,0x2e,0x31,0x2e,0x31,0x30,0x32,0x01,0x00,0x00,0x00,0x1b,0x00,
  0x00,0x00,0x65,0x6e,0x63,0x6f,0x64,0x65,0x72,0x3d,0x4c,0x61,0x76,0x63,0x36,0x33,
  0x2e,0x31,0x2e,0x31,0x30,0x32,0x20,0x76,0x6f,0x72,0x62,0x69,0x73,0x01,0x05,0x76,
  0x6f,0x72,0x62,0x69,0x73,0x1c,0x42,0x43,0x56,0x02,0x00,0x10,0x00,0x00,0x84,0x74,
  0x9a,0x59,0xaa,0x01,0x22,0xcc,0x40,0x86,0x81,0xd0,0x90,0x95,0x00,0x00,0x02,0x00,
  0x00,0x60,0x84,0x22,0x0c,0x31,0x20,0x34,0x64,0x25,0x00,0x00,0x10,0x00,0x00,0x20,
  0x86,0x92,0x83,0x68,0x42,0x6b,0xce,0x37,0xe7,0x38,0x68,0x96,0x83,0xa6,0x52,0x6c,
  0x4e,0x07,0x27,0x52,0x6d,0x9e,0xe4,0xa6,0x62,0x6e,0xce,0x39,0xe7,0x9c,0x73,0xb2,
  0x39,0x67,0x8c,0x73,0xce,0x39,0xa7,0x28,0x67,0x16,0x83,0x66,0x42,0x6b,0xce,0x39,
  0x27,0x31,0x68,0x96,0x82,0x66,0x42,0x6b,0xce,0x39,0xe7,0x49,0x6c,0x1e,0xb4,0xa6,
  0x4a,0x6b,0xce,0x39,0x67,0x9c,0x73,0x3a,0x18,0x67,0x84,0x71,0xce,0x39,0xa7,0x49,
  0x6b,0x1e,0xa4,0x66,0x63,0x6d,0xce,0x39,0x67,0x41,0x6b,0x9a,0xa3,0xe6,0x52,0x6c,
  0xce,0x39,0x27,0x52,0x6e,0x9e,0xd4,0xe6,0x52,0x6d,0xce,0x39,0xe7,0x9c,0x73,0xce,
  0x39,0xe7,0x9c,0x73,0xce,0x39,0xa7,0x7a,0x71,0x3a,0x07,0xe7,0x84,0x73,0xce,0x39,
  0x27,0x6a,0x6f,0xae,0xe5,0x26,0x74,0x71,0xce,0x39,0xe7,0x93,0x71,0xba,0x37,0x27,
  0x84,0x73,0xce,0x39,0xe7,0x9c,0x73,0xce,0x39,0xe7,0x9c,0x73,0xce,0x39,0x27,0x08,
  0x0d,0x59,0x09,0x00,0x00,0x01,0x00,0x10,0x84,0x61,0x63,0x18,0x77,0x0a,0x82,0xf4,
  0x39,0x1a,0x88,0x51,0x84,0x98,0x86,0x4c,0x7a,0xd0,0x3d,0x3a,0x4c,0x82,0xc6,0x20,
  0xa7,0x90,0x7a,0x34,0x3a,0x1a,0x29,0xa5,0x0e,0x42,0x49,0x65,0x9c,0x94,0xd2,0x09,
  0x42,0x43,0x56,0x02,0x00,0x80,0x00,0x00,0x10,0x42,0x48,0x21,0x85,0x14,0x52,0x48,
  0x21,0x85,0x14,0x52,0x48,0x21,0x85,0x18,0x62,0x88,0x21,0x86,0x9c,0x72,0xca,0x29,
  0xa8,0xa0,0x92,0x4a,0x2a,0xaa,0x28,0xa3,0xcc,0x32,0xcb,0x2c,0xb3,0xcc,0x32,0xcb,
  0x2c,0xb3,0x0e,0x3b,0xeb,0xac,0xc3,0x0e,0x43,0x0c,0x31,0xc4,0xd0,0x4a,0x2b,0xb1,
  0xd4,0x54,0x5b,0x8d,0x35,0xd6,0x9a,0x7b,0xce,0xb9,0xe6,0x20,0xad,0x95,0xd6,0x5a,
  0x6b,0xad,0x94,0x52,0x4a,0x29,0xa5,0x94,0x82,0xd0,0x90,0x95,0x00,0x00,0x08,0x00,
  0x00,0x81,0x90,0x41,0x06,0x19,0x64,0x14,0x52,0x48,0x21,0x85,0x18,0x62,0xca,0x29,
  0xa7,0x9c,0x82,0x0a,0x2a,0x20,0x34,0x64,0x25,0x00,0x00,0x06,0x00,0xc0,0x21,0x67,
  0xa0,0x81,0x06,0x1a,0x68,0xa0,0x81,0x06,0x1a,0x68,0xa0,0x71,0xc6,0x19,0x88,0x20,
  0x82,0x08,0x22,0xa8,0xa4,0x92,0x4c,0x3a,0x0a,0x29,0xb5,0xd8,0x6a,0xcc,0x31,0xd7,
  0x5e,0x83,0x0e,0x3a,0xf7,0x9e,0x7b,0xef,0xb9,0xf8,0x1c,0x84,0x52,0x4a,0x29,0xa5,
  0x94,0x52,0x4a,0x29,0xa5,0x94,0x52,0x4a,0x29,0x25,0x08,0x0d,0x59,0x09,0x00,0x80,
  0x00,0x00,0x00,0x08,0x21,0x84,0x10,0x52,0x48,0x21,0x85,0x14,0x52,0x8a,0x31,0xc6,
  0x1c,0x73,0x0e,0x3a,0x09,0x25,0x04,0x42,0x43,0x56,0x02,0x00,0x60,0x00,0x00,0x0c,
  0x31,0xc4,0x18,0x64,0x90,0x41,0x48,0x21,0x85,0x18,0x62,0x8a,0x29,0xc7,0x1c,0x73,
  0x0c,0x3a,0x08,0x21,0x94,0x52,0x52,0x68,0xa1,0x85,0x5c,0x6a,0x88,0x25,0x96,0x56,
  0x5a,0x89,0xa5,0xa5,0x98,0x6a,0x8b,0xb1,0xd6,0x58,0x73,0xed,0x31,0xd6,0xde,0x7b,
  0xef,0xbd,0xf7,0xde,0x7b,0xef,0xbd,0xf7,0xde,0x7b,0xce,0x81,0xd0,0x90,0x95,0x00,
  0x40,0x04,0x00,0x00,0x83,0x0c,0x22,0x88,0x20,0x82,0x8c,0x31,0x06,0x21,0x04,0x84,
  0x86,0xac,0x04,0x00,0x40,0x00,0x00,0x10,0x62,0x88,0x31,0xc6,0x20,0x84,0x10,0x52,
  0x88,0x21,0xa7,0x9c,0x82,0x4c,0x32,0xe9,0xa4,0xa3,0x90,0x02,0xa1,0x21,0x2b,0x01,
  0x00,0x27,0x00,0x00,0x84,0x11,0x47,0x24,0x71,0x04,0x12,0x67,0xa0,0x81,0x08,0x2a,
  0xa9,0x20,0xa3,0xcc,0x42,0x2c,0xb1,0xb5,0xd6,0x5a,0x6b,0xad,0xb5,0xd6,0x5a,0x6b,
  0xad,0xb5,0xd6,0x5a,0x6b,0xad,0xb5,0xd6,0x5a,0x6b,0xad,0xb5,0xd6,0x5a,0x6b,0xad,
  0xb5,0xd6,0x5a,0x6b,0x2d,0x10,0x1a,0xb2,0x12,0x00,0x88,0x00,0x00,0x60,0x90,0x41,
  0x06,0x19,0x44,0x10,0x41,0x04,0x19,0x64,0x80,0xd0,0x90,0x95,0x00,0x00,0x08,0x00,
  0x00,0x23,0x8c,0x40,0x04,0x19,0xa5,0x14,0x63,0x8e,0x39,0xe6,0x18,0x74,0xd0,0x41,
  0x27,0x1d,0x85,0x16,0x5a,0x20,0x34,0x64,0x25,0x00,0xe0,0x04,0x00,0x40,0x20,0xa1,
  0x88,0x32,0xcc,0x30,0x04,0x11,0x55,0x54,0x51,0x46,0x15,0x55,0x14,0x52,0x47,0x29,
  0xa5,0x94,0x52,0x4a,0x29,0xa5,0x94,0x52,0x4a,0x29,0xa5,0x94,0x52,0x4a,0x29,0xa5,
  0x94,0x52,0x4a,0x29,0xa5,0x94,0x52,0x4a,0x29,0xa5,0x54,0x4a,0x29,0xa5,0x04,0x42,
  0x43,0x56,0x02,0x00,0x64,0x00,0x00,0x90,0xa2,0x94,0x52,0x29,0x2d,0x45,0x82,0x22,
  0xa5,0x18,0xa4,0x18,0x4b,0x46,0x15,0x73,0x50,0x5a,0x8a,0xa8,0x72,0x0c,0x52,0xcd,
  0xa9,0x52,0xce,0x20,0xe6,0x24,0x96,0x88,0x31,0x84,0x94,0x93,0x54,0x32,0xe6,0x14,
  0x42,0x0c,0x42,0xea,0x1c,0x75,0x4c,0x29,0x06,0x2d,0x95,0x18,0x42,0xc6,0x18,0xa4,
  0xd8,0x72,0x4b,0xa1,0x73,0x0e,0x08,0x0d,0x59,0x21,0x00,0x84,0x66,0x00,0x38,0x1c,
  0x07,0x90,0x2c,0x0b,0x90,0x2c,0x0b,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x24,0x4d,
  0x03,0x34,0xcf,0x03,0x2c,0xcd,0x03,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x49,0xd3,
  0x00,0xcb,0xd3,0x00,0xcd,0xf3,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,
  0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,
  0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,
  0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,
  0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x90,0x34,0x0d,0xd0,0x3c,0x0f,
  0xd0,0x3c,0x0f,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x34,0xcf,0x03,0x3c,0x4f,0x04,
  0x3c,0x51,0x04,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0xcb,0xf3,0x00,0x4d,0xf4,0x00,
  0x4f,0x14,0x01,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,
  0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,
  0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,
  0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,
  0x00,0x00,0x00,0x00,0x00,0x00,0x90,0x34,0x0d,0xd0,0x3c,0x0f,0xd0,0x3c,0x0f,0x00,
  0x00,0x00,0x00,0x00,0x00,0x00,0x2c,0xcf,0x03,0x3c,0x51,0x04,0x34,0x4f,0x04,0x00,
  0x00,0x00,0x00,0x00,0x00,0x00,0xcb,0xf3,0x00,0x4f,0x14,0x01,0x4f,0xf4,0x00,0x00,
  0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,
  0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,
  0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,
  0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,
  0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,
  0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,
  0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,
  0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,
  0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,
  0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,
  0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,
  0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,
  0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,
  0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,
  0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,
  0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,
  0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,
  0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,
  0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,
  0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,
  0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,
  0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,
  0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,
  0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,
  0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,
  0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,
  0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,
  0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,
  0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,
  0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,
  0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,
  0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,
  0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,
  0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,
  0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,
  0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,
  0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,
  0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,
  0x00,0x00,0x00,0x00,0x00,0x04,0x00,0x00,0x0a,0x38,0x00,0x00,0x0a,0x58,0x08,0x85,
  0x86,0xac,0x08,0x00,0xe2,0x04,0x00,0x1c,0x92,0x04,0x49,0x82,0x24,0x41,0xf3,0x00,
  0x92,0x65,0x41,0xd3,0xa0,0x69,0x30,0x4d,0x80,0x64,0x59,0xd0,0x34,0x68,0x1a,0x4c,
  0x13,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x49,0xd3,0xa0,0x69,0xd0,
  0x34,0x88,0x22,0x40,0xd2,0x34,0x68,0x1a,0x34,0x0d,0xa2,0x08,0x00,0x00,0x00,0x00,
  0x00,0x00,0x00,0x00,0x00,0x80,0xa4,0x69,0xd0,0x34,0x68,0x1a,0x44,0x11,0x20,0x69,
  0x1a,0x34,0x0d,0x9a,0x06,0x51,0x04,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,
  0xc0,0x33,0x4d,0x88,0x22,0x44,0x11,0xa6,0x09,0xf0,0x4c,0x13,0xa2,0x08,0x51,0x84,
  0x69,0x02,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,
  0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x02,0x00,0x00,0x09,0x1c,0x00,0x00,0x05,
  0x4c,0x28,0x03,0x85,0x86,0xac,0x08,0x00,0xe2,0x04,0x00,0x1c,0x8e,0x62,0x59,0x00,
  0x00,0xe0,0x38,0x8e,0x65,0x01,0x00,0x80,0xe3,0x38,0x96,0x05,0x00,0x00,0x96,0x65,
  0x89,0x22,0x00,0x00,0x58,0x96,0x26,0x8a,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,
  0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,
  0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,
  0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,
  0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x02,0x00,0x00,0x09,0x1c,0x00,0x00,
  0x05,0x4c,0x28,0x03,0x85,0x86,0xac,0x04,0x00,0xa2,0x00,0x00,0x1c,0x8a,0x62,0x59,
  0xc0,0x71,0x2c,0x0b,0x38,0x8e,0x65,0x01,0x49,0xb2,0x2c,0x80,0x65,0x01,0x34,0x0f,
  0xa0,0x69,0x00,0x51,0x04,0x00,0x02,0x00,0x00,0x0d,0x1c,0x00,0x00,0x05,0x6c,0xd0,
  0x94,0x58,0x1c,0xa0,0xd0,0x90,0x95,0x00,0x40,0x14,0x00,0x80,0x41,0x71,0x2c,0x4b,
  0xd3,0x44,0x91,0x24,0x69,0x9a,0xe6,0x89,0x22,0x49,0xd2,0x34,0xcf,0x13,0x45,0x9a,
  0xe6,0x79,0x9e,0x67,0x9a,0xf0,0x3c,0xcf,0x33,0x4d,0x88,0xa2,0x28,0x9a,0x26,0x44,
  0x51,0x14,0x4d,0x13,0xa6,0x69,0x9a,0xaa,0x0a,0x4c,0x53,0x55,0x05,0x00,0x00,0x1a,
  0x38,0x00,0x00,0x0a,0xd8,0xa0,0x29,0xb1,0x38,0x40,0xa1,0x21,0x2b,0x01,0x80,0x90,
  0x00,0x00,0x87,0xa2,0x58,0x96,0xa6,0x79,0x9e,0xe7,0x89,0xa2,0x69,0xaa,0x26,0x49,
  0xd2,0x34,0xcf,0x13,0x45,0x51,0x34,0x4d,0xd3,0x54,0x55,0x92,0xa4,0x69,0x9e,0x27,
  0x8a,0xa2,0x68,0x9a,0xa6,0xa9,0xaa,0x2c,0x4b,0xd3,0x3c,0x4f,0x14,0x45,0xd1,0x34,
  0x55,0x55,0x55,0xa1,0x69,0x9e,0x27,0x8a,0xa2,0x68,0x9a,0xaa,0xaa,0xba,0xf0,0x3c,
  0xcf,0x13,0x45,0x51,0x34,0x4d,0x55,0x75,0x5d,0x78,0x9e,0xe7,0x89,0xa2,0x28,0x9a,
  0xa6,0xaa,0xba,0x2e,0x44,0x51,0x14,0x4d,0xd3,0x34,0x55,0x53,0x55,0x5d,0x17,0x88,
  0xa2,0x69,0x9a,0xa6,0xaa,0xaa,0xaa,0xeb,0x02,0xd1,0x13,0x45,0xd3,0x54,0x55,0xd7,
  0x75,0x5d,0xe0,0x79,0xa2,0x68,0x9a,0xaa,0xea,0xaa,0xae,0x0b,0x44,0xd3,0x34,0x55,
  0x55,0x55,0x5d,0x57,0x96,0x01,0xa6,0x69,0x9a,0xaa,0xea,0xba,0xb2,0x0c,0x50,0x55,
  0x55,0x75,0x5d,0xd7,0x95,0x65,0x80,0xaa,0xaa,0xaa,0xeb,0xba,0xae,0x2c,0x03,0x54,
  0xd5,0x75,0x5d,0x57,0x96,0x65,0x19,0x80,0xeb,0xba,0xae,0x2c,0xcb,0xb2,0x00,0x00,
  0x40,0x04,0x07,0x00,0x40,0x01,0x23,0xe8,0x24,0xa3,0xca,0x22,0x6c,0x34,0xe1,0xc2,
  0x03,0x50,0x68,0xc8,0x8a,0x00,0x20,0x0a,0x00,0x00,0x30,0x86,0x29,0xc5,0x94,0x32,
  0x8c,0x49,0x08,0x29,0x84,0x86,0x31,0x09,0x21,0x85,0x90,0x49,0x49,0xa9,0xb4,0x94,
  0x2a,0x08,0xa9,0x94,0x54,0x4a,0x05,0x21,0x95,0x92,0x4a,0xc9,0x28,0xa5,0x94,0x5a,
  0x4a,0x15,0x84,0x54,0x4a,0x2a,0xa5,0x82,0x90,0x4a,0x49,0xa5,0x14,0x00,0x00,0x8b,
  0xe0,0x00,0x00,0x8b,0x60,0x21,0x14,0x1a,0xb2,0x12,0x00,0xc8,0x03,0x00,0x20,0x8c,
  0x51,0x8a,0x31,0xc6,0x9c,0x93,0x08,0x29,0xc5,0x98,0x73,0xce,0x49,0x84,0x94,0x62,
  0xcc,0x39,0xe7,0xa4,0x52,0x8c,0x39,0xe7,0x9c,0x73,0x52,0x4a,0xc6,0x1c,0x73,0xce,
  0x39,0x29,0xa5,0x73,0xce,0x39,0xe7,0x9c,0x94,0x92,0x39,0xe7,0x9c,0x73,0x4e,0x4a,
  0xe9,0x9c,0x73,0xce,0x39,0x27,0xa5,0x94,0xd2,0x39,0xe7,0x9c,0x93,0x52,0x4a,0x09,
  0xa1,0x73,0xd0,0x49,0x29,0xa5,0x74,0xce,0x39,0xe7,0x04,0x00,0x80,0x1a,0x38,0x00,
  0x00,0x0a,0xd8,0x28,0xb2,0x39,0xc1,0x48,0x50,0xa1,0x21,0x2b,0x01,0x80,0x54,0x00,
  0x00,0x83,0xe3,0x58,0x96,0xa6,0x79,0x9e,0x28,0x9a,0xa6,0x25,0x49,0x9a,0xe6,0x79,
  0x9e,0x27,0x8a,0xa6,0xa9,0x49,0x92,0xa6,0x79,0x9e,0xe7,0x89,0xa2,0x6a,0xf2,0x3c,
  0xcf,0x13,0x45,0x51,0x34,0x4d,0x55,0xe5,0x79,0x9e,0x27,0x8a,0xa2,0x68,0x9a,0xaa,
  0xca,0x75,0x45,0xd1,0x34,0x4d,0x53,0x55,0x55,0x97,0x2c,0x8b,0xa2,0x69,0x9a,0xa6,
  0xaa,0xba,0x2e,0x4c,0xd3,0x34,0x55,0xd5,0x75,0x5d,0x17,0xa6,0x69,0x9a,0xaa,0xea,
  0xba,0xae,0x0b,0xdb,0x56,0x55,0x55,0x75,0x5d,0x59,0x86,0x6d,0xab,0xaa,0xaa,0xba,
  0xae,0x2c,0x03,0xd7,0x75,0x5d,0x59,0xb6,0x65,0x20,0xcb,0xae,0x2b,0xbb,0xb6,0x2c,
  0x00,0x00,0x5e,0xc1,0x01,0x00,0xd4,0xc0,0x86,0xd5,0x11,0x4e,0x8a,0xc6,0x02,0x0b,
  0x0d,0x59,0x09,0x00,0x64,0x00,0x00,0x10,0xc6,0x20,0xa4,0x10,0x42,0x48,0x19,0x84,
  0x90,0x42,0x08,0x21,0xa5,0x14,0x42,0x02,0x00,0x00,0x09,0x1c,0x00,0x00,0x05,0x4c,
  0x28,0x03,0x85,0x86,0xac,0x04,0x00,0x52,0x01,0x00,0x00,0x63,0xac,0xb5,0xd6,0x5a,
  0x6b,0xad,0x35,0xd0,0x59,0x6b,0xad,0xb5,0xd6,0x5a,0x2b,0x20,0xb3,0xd6,0x5a,0x6b,
  0xad,0xb5,0xd6,0x5a,0x6b,0xad,0xb5,0xd6,0x5a,0x6b,0xad,0xb5,0xd4,0x5a,0x6b,0xad,
  0xb5,0xd6,0x5a,0x6b,0xad,0xb5,0xd6,0x5a,0x6b,0xad,0xb5,0xd6,0x5a,0x6b,0xad,0xb5,
  0xd6,0x5a,0x6b,0xad,0xb5,0xd6,0x5a,0x6b,0xad,0xb5,0xd6,0x5a,0x6b,0xad,0xb5,0xd6,
  0x5a,0x6b,0xad,0xb5,0xd6,0x5a,0x6b,0xad,0xb5,0xd6,0x5a,0x6b,0xad,0xb5,0xd6,0x5a,
  0x4b,0x29,0xa5,0x94,0x52,0x4a,0x29,0xa5,0x94,0x52,0x4a,0x29,0xa5,0x94,0x52,0x4a,
  0x29,0xa5,0x94,0x52,0x01,0x40,0xbf,0x16,0x0e,0x00,0xff,0x10,0x36,0xac,0x8e,0x70,
  0x52,0x34,0x16,0x58,0x68,0xc8,0x4a,0x00,0x20,0x1c,0x00,0x00,0x30,0x46,0x29,0xc6,
  0x1c,0x83,0x50,0x4a,0x29,0x15,0x42,0x8c,0x39,0x27,0x1d,0x95,0xd6,0x62,0xac,0x10,
  0x62,0xcc,0x39,0x09,0x29,0xb5,0x16,0x5b,0xf1,0x9c,0x73,0x10,0x4a,0x48,0xa5,0xb5,
  0x18,0x8b,0xe7,0x9c,0x83,0x50,0x4a,0x4a,0xb1,0xd5,0x58,0x54,0x0a,0xa1,0x94,0x94,
  0x52,0x8b,0x2d,0xd6,0xa2,0x52,0xe8,0xa8,0xa4,0x94,0x52,0x6b,0x35,0x16,0x63,0x4c,
  0x2a,0xa9,0xb5,0xd6,0x62,0xab,0xb1,0x18,0x63,0x52,0x0a,0x2d,0xb5,0xd6,0x62,0x8c,
  0xc5,0x08,0x5b,0x53,0x6a,0x2d,0xb6,0xda,0x6a,0x2c,0xc6,0xd8,0x9a,0x4a,0x0b,0x2d,
  0xc6,0x18,0x63,0x31,0xc2,0x17,0x19,0x5b,0x8b,0xa9,0xb6,0x5a,0x83,0x31,0xc2,0xc8,
  0x16,0x4b,0x4b,0xb5,0xd6,0x1a,0x8c,0x31,0x46,0xf7,0xd6,0x62,0xa9,0xad,0xe6,0x62,
  0x8c,0x0f,0xbe,0xb6,0x14,0x4b,0x8c,0x35,0x17,0x00,0xe0,0xee,0xe0,0x00,0x80,0xa8,
  0x60,0xe3,0x0c,0x2b,0x49,0x67,0x85,0xa3,0xc1,0x85,0x86,0xac,0x04,0x00,0x42,0x02,
  0x00,0x08,0x84,0x94,0x62,0x8c,0x31,0xc6,0x9c,0x73,0xce,0x39,0xa9,0x14,0x63,0x8e,
  0x39,0xe7,0x9c,0x83,0x10,0x42,0x28,0x95,0x62,0x8c,0x31,0xe7,0x9c,0x83,0x10,0x42,
  0x08,0x25,0x63,0x8c,0x39,0xe7,0x1c,0x84,0x10,0x42,0x08,0xa1,0x94,0x92,0x31,0xe7,
  0x1c,0x84,0x10,0x42,0x08,0x21,0xa4,0x94,0x3a,0xe7,0x1c,0x84,0x10,0x42,0x08,0x21,
  0x84,0x52,0x4a,0xe7,0x9c,0x83,0x10,0x42,0x08,0x21,0x84,0x50,0x4a,0xe9,0x20,0x84,
  0x10,0x42,0x08,0x21,0x84,0x12,0x4a,0x29,0x29,0x85,0x10,0x42,0x08,0x21,0x84,0x10,
  0x42,0x2a,0x29,0xa5,0x10,0x42,0x08,0xa1,0x94,0x10,0x4a,0x48,0x25,0xa5,0x14,0x42,
  0x08,0x21,0x84,0x50,0x4a,0x09,0x29,0xa5,0x94,0x42,0x08,0xa1,0x94,0x10,0x42,0x28,
  0x21,0xa5,0x94,0x52,0x4a,0x21,0x84,0x10,0x42,0x29,0xa5,0xa4,0x94,0x52,0x4a,0xa9,
  0x84,0x52,0x42,0x09,0xa1,0x84,0x54,0x4a,0x4a,0x29,0x85,0x12,0x42,0x08,0xa5,0x94,
  0x92,0x52,0x4a,0x29,0x95,0x52,0x42,0x28,0xa1,0x84,0x52,0x4a,0x49,0x29,0xa5,0x94,
  0x52,0x08,0x21,0x84,0x52,0x4a,0x01,0x00,0x80,0x08,0x0e,0x00,0x80,0x02,0x46,0xd0,
  0x49,0x46,0x95,0x45,0xd8,0x68,0xc2,0x85,0x07,0x20,0x00,0x00,0x00,0x04,0x00,0x20,
  0x08,0x91,0x19,0x22,0x51,0xb0,0x00,0x0c,0x0e,0x54,0x00,0x42,0xc2,0x14,0x00,0x50,
  0x58,0x60,0x90,0x03,0x00,0x0d,0x0e,0x0f,0x69,0x17,0x17,0xd0,0x65,0x80,0x0b,0xba,
  0xb8,0xeb,0x40,0x08,0x41,0x08,0x42,0x10,0x8b,0x03,0x28,0x20,0x01,0x07,0x27,0xdc,
  0xf0,0xc4,0x1b,0x9e,0x70,0x83,0x13,0x74,0x8a,0x4a,0x0d,0x08,0x00,0x00,0x00,0x00,
  0x00,0x19,0x00,0x7c,0x00,0x00,0x24,0x0f,0x40,0x44,0x44,0x34,0x73,0x10,0x11,0x12,
  0x13,0x14,0x15,0x16,0x17,0x18,0x19,0x1a,0x1b,0x1c,0x00,0x00,0x80,0x00,0x02,0x00,
  0x00,0x10,0x00,0x00,0x00,0x00,0x00,0x08,0x00,0x00,0x00,0x00,0x10,0x4f,0x67,0x67,
  0x53,0x00,0x04,0x00,0x45,0x00,0x00,0x00,0x00,0x00,0x00,0x3a,0x16,0x62,0xef,0x02,
  0x00,0x00,0x00,0xbd,0x60,0xf3,0xe1,0x13,0xb6,0x4c,0x4f,0x52,0x4d,0x55,0x4a,0x4e,
  0x4c,0x4b,0x4a,0x53,0x50,0x4b,0x4a,0x4d,0x4a,0xaf,0xd2,0xbe,0xb7,0xf2,0x81,0x46,
  0x74,0x15,0x42,0x0b,0x52,0x08,0x17,0x32,0x8e,0x43,0x08,0x65,0x84,0x84,0xf6,0x56,
  0x3e,0xd0,0x88,0xae,0x42,0x68,0x41,0x0a,0xe1,0x42,0xc6,0x71,0x08,0xa1,0x8c,0x90,
  0xd0,0x8f,0xa2,0x2c,0x8b,0xa2,0x2c,0x8b,0xa2,0x2c,0x8b,0xa2,0x2c,0x0b,0x00,0x80,
  0xcd,0x72,0x15,0x01,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x6b,0xc4,
  0x5a,0x63,0xac,0x0a,0x88,0x5a,0x89,0xcc,0xa8,0xd4,0x84,0x04,0xe8,0x75,0x7a,0x4b,
  0x8d,0xb9,0x85,0xb9,0x85,0x99,0x85,0xa9,0xb9,0x89,0x89,0x31,0x61,0x5c,0x5c,0x7c,
  0x7c,0x4c,0x5c,0x6c,0x6c,0x4c,0x4c,0x6c,0x6c,0x24,0x26,0xda,0xb3,0xd3,0xa3,0xdb,
  0xed,0x74,0xba,0xdd,0x4e,0xa7,0xed,0x36,0x9d,0xf6,0xe5,0xab,0x97,0xaf,0x5e,0xbe,
  0x7a,0xf9,0xea,0xe5,0xab,0x97,0xaf,0xf4,0x43,0x3f,0xf4,0x43,0x3f,0xf4,0x43,0x3f,
  0x1e,0x3f,0x7e,0xfc,0xf8,0xf1,0xe3,0xc7,0x8f,0x1f,0x3f,0x7e,0xfc,0xf8,0xf1,0xe3,
  0xc7,0x8f,0x1f,0x3f,0x7e,0x1c,0x1f,0x8d,0x46,0xa3,0xd1,0x68,0x34,0x1a,0x8d,0x46,
  0xa3,0x9e,0x13,0xc2,0x9b,0x06,0x0a,0xd6,0xff,0x09,0x88,0xff,0x12,0x31,0xf6,0x47,
  0xec,0x7b,0xd1,0x08,0x3b,0x65,0xa2,0x9c,0x10,0xde,0x34,0x50,0xb0,0xfe,0x4f,0x40,
  0xfc,0x97,0x88,0xb1,0x3f,0x62,0xdf,0x8b,0x46,0xd8,0x29,0x13,0xc1,0x12,0x02,0x00,
  0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x44,
  0xd1,0x70,0x19,0x00,0x84,0xc6,0xd4,0xc2,0x4c,0x6a,0x25,0x00,0x00,0xde,0x03,0x62,
  0x1f,0x50,0xb0,0xfd,0x9f,0x08,0x29,0xff,0x4f,0x42,0x8c,0x0f,0xe5,0x29,0x1d,0x8c,
  0x90,0x28,0x13,0xf5,0x80,0xd8,0x07,0x14,0x6c,0xff,0x27,0x42,0xca,0xff,0x93,0x10,
  0xe3,0x43,0x79,0x4a,0x07,0x23,0x24,0xca,0x44,0xb0,0x04,0x00,0x00,0x00,0x41,0x00,
  0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x80,0x06,0xea,0x75,0x00,
  0xa4,0x89,0xa9,0x56,0x6b,0x69,0x2e,0x01,0x00,0x00,0xc1,0x00,0x9e,0x03,0xa2,0x1f,
  0x40,0xb0,0xfd,0x9f,0x20,0xa5,0x7f,0x89,0xe8,0x57,0xc4,0x7e,0xfb,0xd1,0x18,0x05,
  0x51,0x26,0xca,0x01,0xd1,0x0f,0x20,0xd8,0xfe,0x4f,0x90,0xd2,0xbf,0x44,0xf4,0x2b,
  0x62,0xbf,0xfd,0x68,0x8c,0x82,0x28,0x13,0xc1,0x22,0x48,0x00,0x00,0x80,0x20,0x00,
  0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x20,0xb3,0x88,0x04,0x40,
  0x34,0x1a,0x55,0x25,0x3a,0x33,0x73,0x2d,0x20,0x11,0x48,0x00,0x1f,0x03,0x9e,0x03,
  0x62,0x6f,0x28,0xd8,0xfe,0x7b,0xa0,0xfe,0x4f,0x62,0xcc,0x0f,0xfc,0x61,0x37,0xc2,
  0x88,0x10,0xe5,0x80,0xd8,0x1b,0x0a,0xb6,0xff,0x1e,0xa8,0xff,0x93,0x18,0xf3,0x03,
  0x7f,0xd8,0x8d,0x30,0x22,0x44,0xb0,0x08,0x09,0x00,0x00,0x20,0x00,0x00,0x00,0x00,
  0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x68,0x28,0x1b,0x00,0x80,0x7e,0xbf,
  0x8f,0xa5,0xaa,0x18,0x85,0xaa,0x20,0x00,0x90,0x80,0x0d,0xfe,0x13,0x12,0x9b,0x06,
  0x0a,0xf6,0xff,0x53,0x02,0xe1,0x5f,0x20,0xfb,0x15,0xb1,0xdf,0x5e,0x1c,0x42,0x28,
  0x13,0x0a,0xe2,0x9f,0x90,0xd8,0x34,0x50,0xb0,0xff,0x9f,0x12,0x08,0xff,0x02,0xd9,
  0xaf,0x88,0xfd,0xf6,0xe2,0x10,0x42,0x99,0x50,0x10,0xc3,0x22,0x08,0x00,0x00,0x80,
  0x20,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x20,0xca,0x7a,
  0x04,0x00,0x72,0x2e,0x28,0xaa,0xd6,0xc2,0xa8,0x01,0x00,0x89,0x00,0x10,0x1c,0x00,
  0x7e,0x13,0x82,0x1f,0x50,0x30,0xfe,0xfb,0x02,0xf9,0x5f,0x21,0xc6,0xfe,0x88,0xbf,
  0x3c,0x0e,0x23,0xe4,0xc4,0x4d,0x08,0x7e,0x40,0xc1,0xf8,0xef,0x0b,0xe4,0x7f,0x85,
  0x18,0xfb,0x23,0xfe,0xf2,0x38,0x8c,0x90,0x13,0xb0,0x04,0x00,0x00,0x00,0x00,0x00,
  0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x40,0xad,0x5a,0xf5,0x00,
  0x20,0x0c,0x66,0x7a,0x13,0xc5,0x52,0x02,0x00,0x00,0xfe,0x13,0x12,0x9b,0x06,0x0a,
  0xb6,0xff,0x13,0x21,0xc5,0x7f,0x89,0x1c,0x1f,0xf8,0x77,0xa2,0x31,0x76,0xca,0x44,
  0x3f,0x21,0xb1,0x69,0xa0,0x60,0xfb,0x3f,0x11,0x52,0xfc,0x97,0xc8,0xf1,0x81,0x7f,
  0x27,0x1a,0x63,0xa7,0x4c,0x04,0x4b,0x48,0x00,0x00,0x00,0x20,0x00,0x00,0x00,0x00,
  0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x20,0x2b,0x0d,0x55,0x13,0x80,0xd4,0x98,
  0x29,0x16,0x16,0x06,0x09,0x00,0x80,0x01,0x3e,0x13,0x42,0x9b,0x06,0x0a,0xfa,0xff,
  0x29,0x90,0xff,0x02,0x31,0xf6,0x47,0xfc,0x3b,0xd1,0x18,0x91,0x89,0x66,0x42,0x68,
  0xd3,0x40,0x41,0xff,0x3f,0x05,0xf2,0x5f,0x20,0xc6,0xfe,0x88,0x7f,0x27,0x1a,0x23,
  0x32,0x11,0x2c,0x21,0x01,0x00,0x00,0x02,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,
  0x00,0x00,0x00,0x00,0x40,0x56,0x1b,0x2a,0x12,0x80,0xd4,0x9a,0x09,0x8d,0x99,0x4e,
  0x00,0x00,0x00,0x02,0xfe,0x13,0x12,0x1f,0x50,0xb0,0xfd,0x9f,0x08,0xe4,0x7f,0x49,
  0x88,0xf1,0x81,0xbf,0xe5,0x46,0x08,0x21,0xf8,0x09,0x89,0x0f,0x28,0xd8,0xfe,0x4f,
  0x04,0xf2,0xbf,0x24,0xc4,0xf8,0xc0,0xdf,0x72,0x23,0x84,0x10,0xc0,0x12,0x00,0x00,
  0x00,0x04,0x01,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x6a,
  0xd7,0xaa,0x01,0x40,0x18,0x4d,0x14,0x2d,0x16,0x02,0x00,0x00,0x50,0x1c,0x00,0x9e,
  0x13,0xc2,0x9b,0x06,0x0b,0xb6,0xff,0x53,0xc0,0xbf,0x82,0xfc,0x2b,0xe2,0xbf,0xbd,
  0x68,0x84,0x10,0xe5,0x84,0xf0,0xa6,0xc1,0x82,0xed,0xff,0x14,0xf0,0xaf,0x20,0xff,
  0x8a,0xf8,0x6f,0x2f,0x1a,0x21,0x44,0xb0,0x08,0x02,0x00,0x00,0x00,0x00,0x00,0x00,
  0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x44,0xd4,0x33,0x00,0x90,0x0b,
  0x05,0x45,0x68,0x0d,0x2a,0x00,0x20,0x11,0x00,0x9e,0xf3,0x61,0x9b,0x02,0x04,0xeb,
  0xbf,0x2f,0xa4,0xfa,0x2f,0x10,0xf5,0x47,0xe5,0x61,0xd1,0x08,0x39,0x15,0x22,0xca,
  0xf9,0xb0,0x4d,0x01,0x82,0xf5,0xdf,0x17,0x52,0xfd,0x17,0x88,0xfa,0xa3,0xf2,0xb0,
  0x68,0x84,0x9c,0x0a,0x11,0xc1,0x22,0x04,0x00,0x00,0x80,0x20,0x00,0x00,0x00,0x00,
  0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x40,0xc3,0x1a,0x04,0x80,0xe3,0xf1,0x88,
  0x85,0x54,0x2d,0x2d,0xa5,0x8a,0x44,0x20,0x11,0x80,0x60,0x00,0xfe,0x13,0x12,0x1f,
  0x50,0xb0,0xff,0x9f,0x08,0xa4,0x7f,0x89,0x18,0x7f,0x45,0xfc,0x73,0x2f,0x0e,0x23,
  0xe4,0x24,0xf4,0x13,0x12,0x1f,0x50,0xb0,0xff,0x9f,0x08,0xa4,0x7f,0x89,0x18,0x7f,
  0x45,0xfc,0x73,0x2f,0x0e,0x23,0xe4,0x24,0x04,0x8b,0x20,0x01,0x00,0x00,0x02,0x00,
  0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x40,0x46,0x4d,0x26,0x00,
  0x42,0x34,0xaa,0x0a,0x45,0xa2,0x91,0x80,0x44,0x20,0x01,0x7c,0x7e,0x13,0xc2,0x1f,
  0x40,0x30,0xfe,0x4f,0x40,0xfe,0x97,0x88,0xfa,0xa3,0xf2,0x94,0x68,0x84,0x45,0x41,
  0x74,0x13,0xc2,0x1f,0x40,0x30,0xfe,0x4f,0x40,0xfe,0x97,0x88,0xfa,0xa3,0xf2,0x94,
  0x68,0x84,0x45,0x41,0x04,0x4b,0x00,0x00,0x00,0x00,0x04,0x00,0x00,0x00,0x00,0x00,
  0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x68,0xb0,0x76,0x0d,0x00,0xd2,0xd4,0xd4,0xa0,
  0x31,0x31,0x17,0x00,0x00,0x38,0x00,0x1e,0x14,0x92,0x9b,0x06,0x0a,0xf6,0xff,0x13,
  0xe0,0x5f,0x22,0xc6,0x07,0xfe,0x9d,0x68,0x8c,0xc9,0x44,0x41,0x21,0xb9,0x69,0xa0,
  0x60,0xff,0x3f,0x01,0xfe,0x25,0x62,0x7c,0xe0,0xdf,0x89,0xc6,0x98,0x4c,0x04,0x4b,
  0x08,0x00,0x00,0x80,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,
  0x00,0x10,0xd5,0x86,0x8b,0x00,0x20,0xb4,0xa6,0x06,0x8d,0x46,0x2b,0x00,0x00,0x00,
  0x01,0x5e,0x13,0x02,0x9b,0x06,0x0a,0xfa,0xff,0x89,0x90,0xf2,0xbf,0x44,0x8e,0x0f,
  0xfc,0x3b,0xd1,0x08,0x91,0x89,0x6a,0x42,0x60,0xd3,0x40,0x41,0xff,0x3f,0x11,0x52,
  0xfe,0x97,0xc8,0xf1,0x81,0x7f,0x27,0x1a,0x21,0x32,0x11,0x2c,0x01,0x00,0x00,0x40,
  0x10,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x10,0x95,0x86,
  0xaa,0x01,0x40,0xe8,0x2c,0x0d,0x8a,0xc1,0x28,0x01,0x00,0x00,0xc5,0x00,0xde,0x13,
  0x12,0x9b,0x06,0x08,0xd6,0x7f,0x5f,0x22,0xfe,0x4f,0xa2,0xf8,0xc0,0xdf,0x72,0x23,
  0x8c,0x08,0xa7,0x9e,0x90,0xd8,0x34,0x40,0xb0,0xfe,0xfb,0x12,0xf1,0x7f,0x12,0xc5,
  0x07,0xfe,0x96,0x1b,0x61,0x44,0x38,0xc1,0x12,0x00,0x00,0x00,0x00,0x00,0x00,0x00,
  0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0xb5,0x1a,0xac,0x27,0x00,0x69,
  0xb0,0x34,0x57,0x2c,0x2c,0x24,0x00,0x00,0xbe,0xb7,0xf2,0xa1,0x46,0xa7,0x0a,0xa1,
  0x05,0x29,0x38,0x61,0x71,0x18,0xa1,0x8c,0x10,0x7b,0x2b,0x1f,0x6a,0x74,0xaa,0x10,
  0x5a,0x90,0x82,0x13,0x16,0x87,0x11,0xca,0x08,0xf1,0xa3,0xcc,0x28,0x0a,0x65,0x35,
  0xa3,0xa8,0x44,0x59,0x2d,0x01,0x00,0xf6,0x60,0x55,0x04,0x00,0x00,0x00,0x00,0x00,
  0x00,0x00,0x00,0x00,0x00,0xd4,0x88,0x51,0x30,0x56,0x8d,0x55,0xa3,0x56,0x44,0x34,
  0x58,0x41,0x12,0x01,0xaa,0x82,0x99,0xce,0xc2,0x60,0x6a,0x66,0x8e,0xa5,0xa5,0x41,
  0x9b,0x78,0xa2,0x61,0x4c,0x22,0x71,0xc4,0x27,0x1a,0x0d,0xe2,0xe2,0x14,0x8d,0xef,
  0xea,0xd1,0xa3,0xa9,0x9e,0x3d,0xab,0xe9,0xd1,0xd1,0xed,0xd9,0xa6,0xd3,0x49,0xdb,
  0x6d,0x35,0x9d,0x54,0xb7,0x5b,0x4d,0xa7,0xd1,0x76,0x2b,0x4d,0x93,0x6a,0x5b,0x4d,
  0x33,0xaf,0x43,0xfb,0xce,0x5b,0x79,0xfb,0x9e,0xd7,0xa1,0xf5,0x94,0xb7,0xd1,0xdf,
  0x63,0x7f,0x71,0xb5,0x71,0x83,0x27,0x83,0x6f,0xa3,0xdf,0x58,0x35,0x56,0x6b,0x0d,
  0x9e,0x74,0xde,0x46,0xbf,0xb1,0x2a,0xde,0xb5,0x89,0x9c,0x84,0x70,0x21,0x86,0x20,
  0x84,0x10,0x8b,0x74,0x23,0x84,0x90,0x23,0xa1,0xae,0x4d,0xe4,0x24,0x84,0x0b,0x31,
  0x04,0x21,0x84,0x58,0xa4,0x1b,0x21,0x84,0x1c,0x09,0x7d,0xa3,0x5a,0x51,0xad,0x94,
  0x59,0xa9,0x46,0xa5,0x6e,0xa5,0xa8,0x5b,0x13,0x75,0x6b,0xa2,0x6e,0x4d,0xd4,0x56,
  0x54,0x2b,0xca,0xe2,0xce,0x9e,0xf6,0xc6,0xe4,0x68,0xb2,0xaa,0x08,0x00,0x00,0x00,
  0x00,0x00,0x00,0x00,0x00,0x00,0x22,0xd6,0x1a,0x23,0x22,0x16,0x2b,0xa0,0x6a,0x44,
  0x41,0x51,0x63,0xac,0x58,0x31,0x36,0xd3,0x14,0x8b,0x83,0x61,0xc7,0xc1,0x6a,0x37,
  0xed,0x36,0x23,0x26,0xd1,0x38,0xe2,0x13,0x89,0x86,0x09,0xe2,0x15,0x49,0x18,0x43,
  0x6c,0x8f,0xb6,0xed,0xd1,0x33,0x9d,0x9e,0x9d,0xf4,0xec,0xd1,0xb6,0x3d,0x7a,0xa6,
  0xd3,0xb3,0x93,0x6e,0x8f,0xb6,0x3a,0x5d,0x4d,0xb7,0xd1,0xed,0x54,0x75,0x5a,0x4d,
  0xb7,0xd1,0x76,0xaa,0x3a,0xea,0x2b,0xe5,0xe5,0xbe,0xba,0xf4,0xef,0x78,0xd4,0x5f,
  0x5e,0xee,0xab,0xd0,0xbf,0xe3,0xf1,0x3f,0xfd,0x6a,0xf9,0xac,0xa4,0x7e,0x0d,0x9c,
  0x4e,0x5f,0x4f,0x3f,0x97,0x49,0x25,0x75,0x3a,0x70,0x3a,0x7d,0x3d,0xfd,0x5c,0x26,
  0x95,0xd4,0xe9,0xc0,0x61,0xfa,0x7a,0xbe,0x4b,
};

void writeWav16(const fs::path& path, double freqHz, double durationSec, uint32_t sampleRate, uint16_t channels) {
  const uint32_t frames   = uint32_t(std::llround(durationSec * double(sampleRate)));
  const uint32_t dataSize = frames * uint32_t(channels) * 2u;
  const uint32_t riffSize = 36u + dataSize;
  const uint32_t byteRate = sampleRate * uint32_t(channels) * 2u;
  const uint16_t blockAlign = uint16_t(channels * 2u);

  std::vector<uint8_t> buf;
  buf.reserve(44u + dataSize);
  auto putBytes = [&](const void* p, size_t n) {
    const auto* b = static_cast<const uint8_t*>(p);
    buf.insert(buf.end(), b, b + n);
    };
  auto put16 = [&](uint16_t v) {
    buf.push_back(uint8_t(v & 0xFFu));
    buf.push_back(uint8_t((v >> 8) & 0xFFu));
    };
  auto put32 = [&](uint32_t v) {
    buf.push_back(uint8_t(v & 0xFFu));
    buf.push_back(uint8_t((v >> 8) & 0xFFu));
    buf.push_back(uint8_t((v >> 16) & 0xFFu));
    buf.push_back(uint8_t((v >> 24) & 0xFFu));
    };

  putBytes("RIFF", 4);
  put32(riffSize);
  putBytes("WAVE", 4);
  putBytes("fmt ", 4);
  put32(16u);
  put16(1u); // PCM
  put16(channels);
  put32(sampleRate);
  put32(byteRate);
  put16(blockAlign);
  put16(16u);
  putBytes("data", 4);
  put32(dataSize);

  constexpr double twoPi = 6.28318530717958647692;
  for(uint32_t i = 0; i < frames; ++i) {
    const double s = std::sin(twoPi * freqHz * double(i) / double(sampleRate));
    const int16_t pcm = int16_t(std::lround(s * 16000.0));
    const uint16_t u = uint16_t(pcm);
    for(uint16_t c = 0; c < channels; ++c)
      put16(u);
    }
  writeBinaryFile(path, buf.data(), buf.size());
  }

struct WavSegment {
  uint32_t frames;
  double   freqHz;
  int16_t  amplitude;
  };

void writeSegmentedWav16(const fs::path& path,
                         uint32_t sampleRate,
                         uint16_t channels,
                         const std::vector<WavSegment>& segments) {
  uint32_t totalFrames = 0;
  for(const auto& seg : segments)
    totalFrames += seg.frames;

  const uint32_t dataSize   = totalFrames * uint32_t(channels) * 2u;
  const uint32_t riffSize   = 36u + dataSize;
  const uint32_t byteRate   = sampleRate * uint32_t(channels) * 2u;
  const uint16_t blockAlign = uint16_t(channels * 2u);

  std::vector<uint8_t> buf;
  buf.reserve(44u + dataSize);
  auto putBytes = [&](const void* p, size_t n) {
    const auto* b = static_cast<const uint8_t*>(p);
    buf.insert(buf.end(), b, b + n);
    };
  auto put16 = [&](uint16_t v) {
    buf.push_back(uint8_t(v & 0xFFu));
    buf.push_back(uint8_t((v >> 8) & 0xFFu));
    };
  auto put32 = [&](uint32_t v) {
    buf.push_back(uint8_t(v & 0xFFu));
    buf.push_back(uint8_t((v >> 8) & 0xFFu));
    buf.push_back(uint8_t((v >> 16) & 0xFFu));
    buf.push_back(uint8_t((v >> 24) & 0xFFu));
    };

  putBytes("RIFF", 4);
  put32(riffSize);
  putBytes("WAVE", 4);
  putBytes("fmt ", 4);
  put32(16u);
  put16(1u);
  put16(channels);
  put32(sampleRate);
  put32(byteRate);
  put16(blockAlign);
  put16(16u);
  putBytes("data", 4);
  put32(dataSize);

  constexpr double twoPi = 6.28318530717958647692;
  uint32_t cursor = 0;
  for(const auto& seg : segments) {
    for(uint32_t i = 0; i < seg.frames; ++i, ++cursor) {
      int16_t pcm = 0;
      if(seg.amplitude != 0) {
        const double s = std::sin(twoPi * seg.freqHz * double(cursor) / double(sampleRate));
        pcm = int16_t(std::lround(s * double(seg.amplitude)));
        if(pcm == 0)
          pcm = seg.amplitude > 0 ? 1 : -1;
        }
      const uint16_t u = uint16_t(pcm);
      for(uint16_t c = 0; c < channels; ++c)
        put16(u);
      }
    }
  writeBinaryFile(path, buf.data(), buf.size());
  }

void writeMalformedWav84(const fs::path& path, uint32_t fmtChunkSize, uint32_t dataChunkSize) {
  std::vector<uint8_t> buf(84u, 0);
  auto put4 = [&](size_t off, const char* tag) {
    std::memcpy(buf.data() + off, tag, 4);
    };
  auto put16 = [&](size_t off, uint16_t v) {
    buf[off + 0] = uint8_t(v & 0xFFu);
    buf[off + 1] = uint8_t((v >> 8) & 0xFFu);
    };
  auto put32 = [&](size_t off, uint32_t v) {
    buf[off + 0] = uint8_t(v & 0xFFu);
    buf[off + 1] = uint8_t((v >> 8) & 0xFFu);
    buf[off + 2] = uint8_t((v >> 16) & 0xFFu);
    buf[off + 3] = uint8_t((v >> 24) & 0xFFu);
    };
  put4(0, "RIFF");
  put32(4, 76u);
  put4(8, "WAVE");
  put4(12, "fmt ");
  put32(16, fmtChunkSize);
  put16(20, 1u);
  put16(22, 2u);
  put32(24, 44100u);
  put32(28, 176400u);
  put16(32, 4u);
  put16(34, 16u);
  put4(36, "data");
  put32(40, dataChunkSize);
  writeBinaryFile(path, buf.data(), buf.size());
  }

bool tryCreateSymlink(const fs::path& target, const fs::path& linkPath) {
  std::error_code ec;
  if(linkPath.has_parent_path())
    fs::create_directories(linkPath.parent_path(), ec);
  fs::remove(linkPath, ec);
  fs::create_symlink(target, linkPath, ec);
  return !ec;
  }

void writeSyntheticTga(const fs::path& path, uint16_t width, uint16_t height, uint8_t r, uint8_t g, uint8_t b, uint8_t a) {
  std::vector<uint8_t> tga(18u + size_t(width) * size_t(height) * 4u, 0);
  tga[2]  = 2; // uncompressed true-color
  tga[12] = uint8_t(width & 0xFFu);
  tga[13] = uint8_t((width >> 8) & 0xFFu);
  tga[14] = uint8_t(height & 0xFFu);
  tga[15] = uint8_t((height >> 8) & 0xFFu);
  tga[16] = 32;
  tga[17] = 8; // 8-bit alpha
  for(size_t i = 18; i < tga.size(); i += 4) {
    tga[i + 0] = b;
    tga[i + 1] = g;
    tga[i + 2] = r;
    tga[i + 3] = a;
    }
  writeBinaryFile(path, tga.data(), tga.size());
  }

void writeSyntheticGvideo2(const fs::path& path, uint32_t width, uint32_t height, uint32_t frames,
                           uint32_t sampleRate, uint32_t channels) {
  if(path.has_parent_path())
    fs::create_directories(path.parent_path());

  constexpr uint64_t HeaderSize      = 128;
  constexpr uint32_t fpsNum          = 24;
  constexpr uint32_t fpsDen          = 1;
  constexpr uint32_t tracks          = 1;
  constexpr uint32_t samplesPerFrame = 64;

  auto aligned = [](uint32_t n) -> uint32_t { return ((n + 15u) / 16u) * 16u; };
  auto writeBytes = [](std::ostream& out, const void* data, size_t size) {
    out.write(static_cast<const char*>(data), std::streamsize(size));
    if(!out)
      throw std::runtime_error("synthetic GVIDEO2 write failed");
    };
  auto put32 = [&](std::ostream& out, uint32_t value) {
    uint8_t b[4];
    for(size_t i = 0; i < 4; ++i)
      b[i] = uint8_t(value >> (i * 8u));
    writeBytes(out, b, 4);
    };
  auto put64 = [&](std::ostream& out, uint64_t value) {
    uint8_t b[8];
    for(size_t i = 0; i < 8; ++i)
      b[i] = uint8_t(value >> (i * 8u));
    writeBytes(out, b, 8);
    };
  auto frameHash = [](uint32_t flags, std::string_view data) -> std::string {
    uint8_t bytes[4];
    for(size_t i = 0; i < 4; ++i)
      bytes[i] = uint8_t(flags >> (i * 8u));
    Sha256 hash;
    hash.update(bytes, sizeof(bytes));
    hash.update(data.data(), data.size());
    return hash.finish();
    };

  std::array<VideoData::PlaneInfo, 4> planes{};
  for(size_t p = 0; p < 4; ++p) {
    const bool chroma = (p == 1 || p == 2);
    planes[p].stride = aligned(chroma ? width / 2u : width);
    planes[p].rows   = aligned(chroma ? height / 2u : height);
    }

  const uint32_t payloadStart = uint32_t(HeaderSize + 32u + 16u * tracks + 84u * frames);

  struct EncodedFrame {
    std::string bytes;
    std::string sha256;
    uint32_t    flags = 0;
    };
  std::vector<EncodedFrame> encodedFrames(frames);

  auto appendU32 = [](std::string& dst, uint32_t v) {
    for(int i = 0; i < 4; ++i)
      dst.push_back(char((v >> (i * 8)) & 0xFFu));
    };

  for(uint32_t f = 0; f < frames; ++f) {
    std::string frameBytes;
    for(size_t p = 0; p < 4; ++p) {
      const size_t planeBytes = size_t(planes[p].stride) * size_t(planes[p].rows);
      std::vector<uint8_t> plain(planeBytes, uint8_t(32u + f * 40u + uint32_t(p) * 16u));
      std::vector<uint8_t> delta(planeBytes);
      for(size_t i = 0; i < planeBytes; ++i) {
        delta[i] = (i < planes[p].stride) ? plain[i] : uint8_t(plain[i] - plain[i - planes[p].stride]);
        }
      mz_ulong compCap = mz_compressBound(mz_ulong(delta.size()));
      std::vector<uint8_t> compressed(compCap);
      const int rc = mz_compress(compressed.data(), &compCap, delta.data(), mz_ulong(delta.size()));
      if(rc != MZ_OK)
        throw std::runtime_error("mz_compress failed in synthetic GVIDEO2");
      appendU32(frameBytes, uint32_t(compCap));
      frameBytes.append(reinterpret_cast<const char*>(compressed.data()), size_t(compCap));
      }
    const uint32_t totalSamples = samplesPerFrame * channels;
    appendU32(frameBytes, totalSamples);
    for(uint32_t s = 0; s < totalSamples; ++s) {
      const int16_t pcm = int16_t(((int32_t(f) + 1) * 500) + int32_t(s % 16u) * 100);
      const uint16_t u  = uint16_t(pcm);
      frameBytes.push_back(char(u & 0xFFu));
      frameBytes.push_back(char((u >> 8) & 0xFFu));
      }
    encodedFrames[f].bytes  = std::move(frameBytes);
    encodedFrames[f].flags  = 0;
    encodedFrames[f].sha256 = frameHash(0u, encodedFrames[f].bytes);
    }

  Sha256 payloadHash;
  uint64_t totalPayloadSize = 0;
  for(const auto& ef : encodedFrames) {
    payloadHash.update(ef.bytes.data(), ef.bytes.size());
    totalPayloadSize += ef.bytes.size();
    }
  const std::string payloadSha = payloadHash.finish();
  const uint64_t fileSize = uint64_t(payloadStart) + totalPayloadSize;

  std::ofstream out(path, std::ios::binary | std::ios::trunc);
  if(!out)
    throw std::runtime_error("cannot write synthetic GVIDEO2: " + path.string());

  static constexpr char kMagic[8] = {'G','V','I','D','E','O','2','\0'};
  writeBytes(out, kMagic, 8);
  put32(out, 2u);
  put32(out, payloadStart);
  put64(out, fileSize);
  writeBytes(out, payloadSha.data(), 64);
  put32(out, width);
  put32(out, height);
  put32(out, frames);
  put32(out, fpsNum);
  put32(out, fpsDen);
  put32(out, tracks);
  static constexpr uint8_t kReserved[16] = {};
  writeBytes(out, kReserved, 16);

  for(size_t p = 0; p < 4; ++p) {
    put32(out, planes[p].stride);
    put32(out, planes[p].rows);
    }
  put32(out, sampleRate);
  put32(out, channels);
  put64(out, uint64_t(frames) * uint64_t(samplesPerFrame));

  uint64_t offset = payloadStart;
  for(uint32_t f = 0; f < frames; ++f) {
    put64(out, offset);
    put64(out, uint64_t(encodedFrames[f].bytes.size()));
    put32(out, encodedFrames[f].flags);
    writeBytes(out, encodedFrames[f].sha256.data(), 64);
    offset += encodedFrames[f].bytes.size();
    }
  for(uint32_t f = 0; f < frames; ++f)
    writeBytes(out, encodedFrames[f].bytes.data(), encodedFrames[f].bytes.size());
  }

struct Quat4 {
  float x = 0.f, y = 0.f, z = 0.f, w = 1.f;
  };

Quat4 quatFromEuler(float rx, float ry, float rz) {
  const float cx = std::cos(rx * 0.5f), sx = std::sin(rx * 0.5f);
  const float cy = std::cos(ry * 0.5f), sy = std::sin(ry * 0.5f);
  const float cz = std::cos(rz * 0.5f), sz = std::sin(rz * 0.5f);
  Quat4 q{
    sx * cy * cz + cx * sy * sz,
    cx * sy * cz - sx * cy * sz,
    cx * cy * sz + sx * sy * cz,
    cx * cy * cz - sx * sy * sz,
    };
  const float len = std::sqrt(q.x * q.x + q.y * q.y + q.z * q.z + q.w * q.w);
  return {q.x / len, q.y / len, q.z / len, q.w / len};
  }

// Writes a minimal humanoid skinned GLB (16 standard joints) with an embedded animation clip.
void writeSyntheticHumanoidSkinnedGlb(const fs::path& path,
                                      const std::string& clipName,
                                      uint32_t frames,
                                      float armAngleRad) {
  struct JointDef {
    const char* name;
    int         parent;
    float       lx, ly, lz;
    float       wx, wy, wz;
    };
  static constexpr JointDef kJoints[16] = {
    {"root",       -1,  0.00f,  0.00f, 0.0f,  0.00f, 0.00f, 0.0f}, // 0
    {"pelvis",      0,  0.00f,  0.90f, 0.0f,  0.00f, 0.90f, 0.0f}, // 1
    {"spine_01",    1,  0.00f,  0.40f, 0.0f,  0.00f, 1.30f, 0.0f}, // 2
    {"head",        2,  0.00f,  0.25f, 0.0f,  0.00f, 1.55f, 0.0f}, // 3
    {"upperarm_l",  2, -0.18f,  0.10f, 0.0f, -0.18f, 1.40f, 0.0f}, // 4
    {"lowerarm_l",  4,  0.00f, -0.28f, 0.0f, -0.18f, 1.12f, 0.0f}, // 5
    {"hand_l",      5,  0.00f, -0.24f, 0.0f, -0.18f, 0.88f, 0.0f}, // 6
    {"upperarm_r",  2,  0.18f,  0.10f, 0.0f,  0.18f, 1.40f, 0.0f}, // 7
    {"lowerarm_r",  7,  0.00f, -0.28f, 0.0f,  0.18f, 1.12f, 0.0f}, // 8
    {"hand_r",      8,  0.00f, -0.24f, 0.0f,  0.18f, 0.88f, 0.0f}, // 9
    {"thigh_l",     1, -0.12f, -0.04f, 0.0f, -0.12f, 0.86f, 0.0f}, // 10
    {"calf_l",     10,  0.00f, -0.40f, 0.0f, -0.12f, 0.46f, 0.0f}, // 11
    {"foot_l",     11,  0.00f, -0.40f, 0.0f, -0.12f, 0.06f, 0.0f}, // 12
    {"thigh_r",     1,  0.12f, -0.04f, 0.0f,  0.12f, 0.86f, 0.0f}, // 13
    {"calf_r",     13,  0.00f, -0.40f, 0.0f,  0.12f, 0.46f, 0.0f}, // 14
    {"foot_r",     14,  0.00f, -0.40f, 0.0f,  0.12f, 0.06f, 0.0f}, // 15
    };

  const std::vector<float> pos = {
    -0.2f, 0.9f, 0.0f,   0.2f, 0.9f, 0.0f,   0.2f, 1.6f, 0.0f,  -0.2f, 1.6f, 0.0f,
    -0.1f, 0.9f, 0.1f,   0.1f, 0.9f, 0.1f,   0.1f, 1.6f, 0.1f,  -0.1f, 1.6f, 0.1f,
    };
  const std::vector<float> nrm = {
    0,0,1, 0,0,1, 0,0,1, 0,0,1,
    0,0,-1, 0,0,-1, 0,0,-1, 0,0,-1,
    };
  const std::vector<float> uv = {
    0,0, 1,0, 1,1, 0,1,
    0,0, 1,0, 1,1, 0,1,
    };
  const std::vector<uint8_t> jnt = {
    1,0,0,0, 1,0,0,0, 2,0,0,0, 2,0,0,0,
    3,0,0,0, 3,0,0,0, 7,0,0,0, 4,0,0,0,
    };
  const std::vector<float> wgt = {
    1,0,0,0, 1,0,0,0, 1,0,0,0, 1,0,0,0,
    1,0,0,0, 1,0,0,0, 1,0,0,0, 1,0,0,0,
    };
  const std::vector<uint32_t> idx = {0,1,2, 0,2,3, 4,6,5, 4,7,6};

  std::vector<float> ibms;
  ibms.reserve(16u * 16u);
  for(const auto& j : kJoints) {
    const float m[16] = {
      1,0,0,0, 0,1,0,0, 0,0,1,0, -j.wx, -j.wy, -j.wz, 1,
      };
    ibms.insert(ibms.end(), m, m + 16);
    }

  const float maxT = frames > 1 ? float(frames - 1) / 30.f : 0.f;
  std::vector<float> times(frames);
  std::vector<float> rots(size_t(frames) * 4u);
  for(uint32_t f = 0; f < frames; ++f) {
    const float t = frames > 1 ? float(f) / float(frames - 1) : 0.f;
    times[f] = t * maxT;
    const Quat4 q = quatFromEuler(armAngleRad * t, 0.f, 0.f);
    rots[size_t(f) * 4u + 0] = q.x;
    rots[size_t(f) * 4u + 1] = q.y;
    rots[size_t(f) * 4u + 2] = q.z;
    rots[size_t(f) * 4u + 3] = q.w;
    }

  gothicglb::GlbBuilder glb;
  const size_t aPos = glb.accessor(pos, 5126, "VEC3", 3, false, 34962, ",\"min\":[-0.2,0.9,0],\"max\":[0.2,1.6,0.1]");
  const size_t aNrm = glb.accessor(nrm, 5126, "VEC3", 3, false, 34962);
  const size_t aUv  = glb.accessor(uv,  5126, "VEC2", 2, false, 34962);
  const size_t aJnt = glb.accessor(jnt, 5121, "VEC4", 4, false, 34962);
  const size_t aWgt = glb.accessor(wgt, 5126, "VEC4", 4, false, 34962);
  const size_t aIdx = glb.accessor(idx, 5125, "SCALAR", 1, false, 34963);
  const size_t aIbm = glb.accessor(ibms, 5126, "MAT4", 16, false, 0);
  const std::string tMinMax = ",\"min\":[0],\"max\":[" + gothicglb::jsonFloat(maxT) + "]";
  const size_t aT   = glb.accessor(times, 5126, "SCALAR", 1, false, 0, tMinMax);
  const size_t aR   = glb.accessor(rots,  5126, "VEC4",   4, false, 0);

  std::vector<std::vector<int>> children(16);
  for(size_t i = 0; i < 16; ++i) {
    if(kJoints[i].parent >= 0)
      children[size_t(kJoints[i].parent)].push_back(int(i));
    }

  std::ostringstream nodesJson;
  nodesJson << "[";
  for(size_t i = 0; i < 16; ++i) {
    nodesJson << "{\"name\":\"" << kJoints[i].name << "\",\"translation\":["
              << gothicglb::jsonFloat(kJoints[i].lx) << ","
              << gothicglb::jsonFloat(kJoints[i].ly) << ","
              << gothicglb::jsonFloat(kJoints[i].lz) << "]";
    if(!children[i].empty()) {
      nodesJson << ",\"children\":[";
      for(size_t c = 0; c < children[i].size(); ++c) {
        if(c > 0) nodesJson << ",";
        nodesJson << children[i][c];
        }
      nodesJson << "]";
      }
    nodesJson << "},";
    }
  nodesJson << "{\"name\":\"MeshNode\",\"mesh\":0,\"skin\":0}]";

  const std::string json =
    "{\"asset\":{\"version\":\"2.0\",\"generator\":\"modkit_assets_contract\"},"
    "\"scene\":0,\"scenes\":[{\"nodes\":[0,16]}],"
    "\"nodes\":" + nodesJson.str() + ","
    "\"skins\":[{\"inverseBindMatrices\":" + std::to_string(aIbm) + ",\"skeleton\":0,"
      "\"joints\":[0,1,2,3,4,5,6,7,8,9,10,11,12,13,14,15]}],"
    "\"meshes\":[{\"primitives\":[{\"attributes\":{\"POSITION\":" + std::to_string(aPos) +
      ",\"NORMAL\":" + std::to_string(aNrm) +
      ",\"TEXCOORD_0\":" + std::to_string(aUv) +
      ",\"JOINTS_0\":" + std::to_string(aJnt) +
      ",\"WEIGHTS_0\":" + std::to_string(aWgt) +
      "},\"indices\":" + std::to_string(aIdx) + ",\"material\":0}]}],"
    "\"materials\":[{\"name\":\"MOD_BODY\"}],"
    "\"animations\":[{\"name\":\"" + clipName + "\","
      "\"samplers\":[{\"input\":" + std::to_string(aT) + ",\"output\":" + std::to_string(aR) + "}],"
      "\"channels\":[{\"sampler\":0,\"target\":{\"node\":7,\"path\":\"rotation\"}}]}],"
    "\"accessors\":" + glb.accessorsJson() + ","
    "\"bufferViews\":" + glb.viewsJson() + ","
    "\"buffers\":[{\"byteLength\":" + std::to_string(glb.bin.size()) + "}]}";

  if(path.has_parent_path())
    fs::create_directories(path.parent_path());
  const auto bytes = glb.finish(json);
  gothicglb::writeFile(path, bytes.data(), bytes.size());
  }

void writeSyntheticAnimOnlyGlb(const fs::path& path,
                               const std::string& clipName,
                               uint32_t frames,
                               float armAngleRad) {
  struct JointDef {
    const char* name;
    int         parent;
    float       lx, ly, lz;
    };
  static constexpr JointDef kJoints[16] = {
    {"root",       -1,  0.00f,  0.00f, 0.0f},
    {"pelvis",      0,  0.00f,  0.90f, 0.0f},
    {"spine_01",    1,  0.00f,  0.40f, 0.0f},
    {"head",        2,  0.00f,  0.25f, 0.0f},
    {"upperarm_l",  2, -0.18f,  0.10f, 0.0f},
    {"lowerarm_l",  4,  0.00f, -0.28f, 0.0f},
    {"hand_l",      5,  0.00f, -0.24f, 0.0f},
    {"upperarm_r",  2,  0.18f,  0.10f, 0.0f},
    {"lowerarm_r",  7,  0.00f, -0.28f, 0.0f},
    {"hand_r",      8,  0.00f, -0.24f, 0.0f},
    {"thigh_l",     1, -0.12f, -0.04f, 0.0f},
    {"calf_l",     10,  0.00f, -0.40f, 0.0f},
    {"foot_l",     11,  0.00f, -0.40f, 0.0f},
    {"thigh_r",     1,  0.12f, -0.04f, 0.0f},
    {"calf_r",     13,  0.00f, -0.40f, 0.0f},
    {"foot_r",     14,  0.00f, -0.40f, 0.0f},
    };

  const float maxT = frames > 1 ? float(frames - 1) / 30.f : 0.f;
  std::vector<float> times(frames);
  std::vector<float> rots(size_t(frames) * 4u);
  for(uint32_t f = 0; f < frames; ++f) {
    const float t = frames > 1 ? float(f) / float(frames - 1) : 0.f;
    times[f] = t * maxT;
    const Quat4 q = quatFromEuler(armAngleRad * t, 0.25f * t, 0.f);
    rots[size_t(f) * 4u + 0] = q.x;
    rots[size_t(f) * 4u + 1] = q.y;
    rots[size_t(f) * 4u + 2] = q.z;
    rots[size_t(f) * 4u + 3] = q.w;
    }

  gothicglb::GlbBuilder glb;
  const std::string tMinMax = ",\"min\":[0],\"max\":[" + gothicglb::jsonFloat(maxT) + "]";
  const size_t aT = glb.accessor(times, 5126, "SCALAR", 1, false, 0, tMinMax);
  const size_t aR = glb.accessor(rots,  5126, "VEC4",   4, false, 0);

  std::vector<std::vector<int>> children(16);
  for(size_t i = 0; i < 16; ++i) {
    if(kJoints[i].parent >= 0)
      children[size_t(kJoints[i].parent)].push_back(int(i));
    }

  std::ostringstream nodesJson;
  nodesJson << "[";
  for(size_t i = 0; i < 16; ++i) {
    if(i > 0) nodesJson << ",";
    nodesJson << "{\"name\":\"" << kJoints[i].name << "\",\"translation\":["
              << gothicglb::jsonFloat(kJoints[i].lx) << ","
              << gothicglb::jsonFloat(kJoints[i].ly) << ","
              << gothicglb::jsonFloat(kJoints[i].lz) << "]";
    if(!children[i].empty()) {
      nodesJson << ",\"children\":[";
      for(size_t c = 0; c < children[i].size(); ++c) {
        if(c > 0) nodesJson << ",";
        nodesJson << children[i][c];
        }
      nodesJson << "]";
      }
    nodesJson << "}";
    }
  nodesJson << "]";

  const std::string json =
    "{\"asset\":{\"version\":\"2.0\",\"generator\":\"modkit_assets_contract\"},"
    "\"scene\":0,\"scenes\":[{\"nodes\":[0]}],"
    "\"nodes\":" + nodesJson.str() + ","
    "\"animations\":[{\"name\":\"" + clipName + "\","
      "\"samplers\":[{\"input\":" + std::to_string(aT) + ",\"output\":" + std::to_string(aR) + "}],"
      "\"channels\":[{\"sampler\":0,\"target\":{\"node\":7,\"path\":\"rotation\"}}]}],"
    "\"accessors\":" + glb.accessorsJson() + ","
    "\"bufferViews\":" + glb.viewsJson() + ","
    "\"buffers\":[{\"byteLength\":" + std::to_string(glb.bin.size()) + "}]}";

  if(path.has_parent_path())
    fs::create_directories(path.parent_path());
  const auto bytes = glb.finish(json);
  gothicglb::writeFile(path, bytes.data(), bytes.size());
  }

void writeSyntheticCustomTimesGlb(const fs::path& path,
                                  const std::string& clipName,
                                  const std::vector<float>& times) {
  struct JointDef {
    const char* name;
    int         parent;
    float       lx, ly, lz;
    };
  static constexpr JointDef kJoints[16] = {
    {"root",       -1,  0.00f,  0.00f, 0.0f},
    {"pelvis",      0,  0.00f,  0.90f, 0.0f},
    {"spine_01",    1,  0.00f,  0.40f, 0.0f},
    {"head",        2,  0.00f,  0.25f, 0.0f},
    {"upperarm_l",  2, -0.18f,  0.10f, 0.0f},
    {"lowerarm_l",  4,  0.00f, -0.28f, 0.0f},
    {"hand_l",      5,  0.00f, -0.24f, 0.0f},
    {"upperarm_r",  2,  0.18f,  0.10f, 0.0f},
    {"lowerarm_r",  7,  0.00f, -0.28f, 0.0f},
    {"hand_r",      8,  0.00f, -0.24f, 0.0f},
    {"thigh_l",     1, -0.12f, -0.04f, 0.0f},
    {"calf_l",     10,  0.00f, -0.40f, 0.0f},
    {"foot_l",     11,  0.00f, -0.40f, 0.0f},
    {"thigh_r",     1,  0.12f, -0.04f, 0.0f},
    {"calf_r",     13,  0.00f, -0.40f, 0.0f},
    {"foot_r",     14,  0.00f, -0.40f, 0.0f},
    };

  const size_t count = times.size();
  float minT = times.front();
  float maxT = times.front();
  for(float t : times) {
    minT = std::min(minT, t);
    maxT = std::max(maxT, t);
    }

  std::vector<float> rots(count * 4u, 0.f);
  for(size_t f = 0; f < count; ++f) {
    const float u = count > 1 ? float(f) / float(count - 1) : 0.f;
    const Quat4 q = quatFromEuler(0.8f * u, 0.2f * u, 0.f);
    rots[f * 4u + 0] = q.x;
    rots[f * 4u + 1] = q.y;
    rots[f * 4u + 2] = q.z;
    rots[f * 4u + 3] = q.w;
    }

  gothicglb::GlbBuilder glb;
  const std::string tMinMax = ",\"min\":[" + gothicglb::jsonFloat(minT) + "],\"max\":[" + gothicglb::jsonFloat(maxT) + "]";
  const size_t aT = glb.accessor(times, 5126, "SCALAR", 1, false, 0, tMinMax);
  const size_t aR = glb.accessor(rots,  5126, "VEC4",   4, false, 0);

  std::vector<std::vector<int>> children(16);
  for(size_t i = 0; i < 16; ++i) {
    if(kJoints[i].parent >= 0)
      children[size_t(kJoints[i].parent)].push_back(int(i));
    }

  std::ostringstream nodesJson;
  nodesJson << "[";
  for(size_t i = 0; i < 16; ++i) {
    if(i > 0) nodesJson << ",";
    nodesJson << "{\"name\":\"" << kJoints[i].name << "\",\"translation\":["
              << gothicglb::jsonFloat(kJoints[i].lx) << ","
              << gothicglb::jsonFloat(kJoints[i].ly) << ","
              << gothicglb::jsonFloat(kJoints[i].lz) << "]";
    if(!children[i].empty()) {
      nodesJson << ",\"children\":[";
      for(size_t c = 0; c < children[i].size(); ++c) {
        if(c > 0) nodesJson << ",";
        nodesJson << children[i][c];
        }
      nodesJson << "]";
      }
    nodesJson << "}";
    }
  nodesJson << "]";

  const std::string json =
    "{\"asset\":{\"version\":\"2.0\",\"generator\":\"modkit_assets_contract\"},"
    "\"scene\":0,\"scenes\":[{\"nodes\":[0]}],"
    "\"nodes\":" + nodesJson.str() + ","
    "\"animations\":[{\"name\":\"" + clipName + "\","
      "\"samplers\":[{\"input\":" + std::to_string(aT) + ",\"output\":" + std::to_string(aR) + "}],"
      "\"channels\":[{\"sampler\":0,\"target\":{\"node\":7,\"path\":\"rotation\"}}]}],"
    "\"accessors\":" + glb.accessorsJson() + ","
    "\"bufferViews\":" + glb.viewsJson() + ","
    "\"buffers\":[{\"byteLength\":" + std::to_string(glb.bin.size()) + "}]}";

  if(path.has_parent_path())
    fs::create_directories(path.parent_path());
  const auto bytes = glb.finish(json);
  gothicglb::writeFile(path, bytes.data(), bytes.size());
  }

void writeSyntheticAnimJson(const fs::path& path,
                            const std::string& clipName,
                            uint32_t frames,
                            float fps,
                            bool withAuthoredEvents) {
  struct JointDef {
    const char* name;
    int         parent;
    float       lx, ly, lz;
    };
  static constexpr JointDef kJoints[16] = {
    {"root",       -1,  0.00f,  0.00f, 0.0f},
    {"pelvis",      0,  0.00f,  0.90f, 0.0f},
    {"spine_01",    1,  0.00f,  0.40f, 0.0f},
    {"head",        2,  0.00f,  0.25f, 0.0f},
    {"upperarm_l",  2, -0.18f,  0.10f, 0.0f},
    {"lowerarm_l",  4,  0.00f, -0.28f, 0.0f},
    {"hand_l",      5,  0.00f, -0.24f, 0.0f},
    {"upperarm_r",  2,  0.18f,  0.10f, 0.0f},
    {"lowerarm_r",  7,  0.00f, -0.28f, 0.0f},
    {"hand_r",      8,  0.00f, -0.24f, 0.0f},
    {"thigh_l",     1, -0.12f, -0.04f, 0.0f},
    {"calf_l",     10,  0.00f, -0.40f, 0.0f},
    {"foot_l",     11,  0.00f, -0.40f, 0.0f},
    {"thigh_r",     1,  0.12f, -0.04f, 0.0f},
    {"calf_r",     13,  0.00f, -0.40f, 0.0f},
    {"foot_r",     14,  0.00f, -0.40f, 0.0f},
    };

  const float maxT = frames > 1 ? float(frames - 1) / fps : 0.f;
  const Quat4 q1 = quatFromEuler(1.1f, 0.25f, 0.f);

  std::ostringstream out;
  out << "{\"format\":1,\"fps\":" << gothicglb::jsonFloat(fps) << ",\"skeleton\":[";
  for(size_t i = 0; i < 16; ++i) {
    if(i > 0) out << ",";
    out << "{\"name\":\"" << kJoints[i].name << "\",\"parent\":" << kJoints[i].parent
        << ",\"translation\":[" << gothicglb::jsonFloat(kJoints[i].lx) << ","
        << gothicglb::jsonFloat(kJoints[i].ly) << "," << gothicglb::jsonFloat(kJoints[i].lz) << "]}";
    }
  out << "],\"clips\":[{\"name\":\"" << clipName << "\",\"fps\":" << gothicglb::jsonFloat(fps)
      << ",\"move\":true,\"replace\":true";
  if(withAuthoredEvents) {
    out << ",\"events\":{"
        << "\"opt_frame\":[12],"
        << "\"hit_end\":[12,24],"
        << "\"parry_frame\":[6,18],"
        << "\"combo_window\":[20,35]"
        << "}";
    }
  out << ",\"tracks\":[{\"bone\":\"upperarm_r\",\"times\":[0," << gothicglb::jsonFloat(maxT) << "],"
      << "\"rotation\":[[0,0,0,1],[" << gothicglb::jsonFloat(q1.x) << ","
      << gothicglb::jsonFloat(q1.y) << "," << gothicglb::jsonFloat(q1.z) << ","
      << gothicglb::jsonFloat(q1.w) << "]]}]}]}";
  writeTextFile(path, out.str());
  }

void writeSyntheticMdhMdsMan(const fs::path& modelsDir) {
  fs::create_directories(modelsDir);
  struct BipBone {
    const char* name;
    int16_t     parent;
    float       lx, ly, lz;
    };
  static constexpr BipBone kBones[16] = {
    {"BIP01",            -1,   0.f,   0.f, 0.f}, // 0
    {"BIP01 PELVIS",      0,   0.f,  90.f, 0.f}, // 1
    {"BIP01 SPINE",       1,   0.f,  40.f, 0.f}, // 2
    {"BIP01 HEAD",        2,   0.f,  25.f, 0.f}, // 3
    {"BIP01 L UPPERARM",  2, -18.f,  10.f, 0.f}, // 4
    {"BIP01 L FOREARM",   4,   0.f, -28.f, 0.f}, // 5
    {"BIP01 L HAND",      5,   0.f, -24.f, 0.f}, // 6
    {"BIP01 R UPPERARM",  2,  18.f,  10.f, 0.f}, // 7
    {"BIP01 R FOREARM",   7,   0.f, -28.f, 0.f}, // 8
    {"BIP01 R HAND",      8,   0.f, -24.f, 0.f}, // 9
    {"BIP01 L THIGH",     1, -12.f,  -4.f, 0.f}, // 10
    {"BIP01 L CALF",     10,   0.f, -40.f, 0.f}, // 11
    {"BIP01 L FOOT",     11,   0.f, -40.f, 0.f}, // 12
    {"BIP01 R THIGH",     1,  12.f,  -4.f, 0.f}, // 13
    {"BIP01 R CALF",     13,   0.f, -40.f, 0.f}, // 14
    {"BIP01 R FOOT",     14,   0.f, -40.f, 0.f}, // 15
    };

  asset::ModelHierarchy hier{};
  hier.bbox = {{-50.f, 0.f, -50.f}, {50.f, 180.f, 50.f}};
  hier.collision_bbox = hier.bbox;
  for(const auto& b : kBones) {
    asset::ModelHierarchyNode n{};
    n.name = b.name;
    n.parent_index = b.parent;
    n.transform[0][0] = 1.f; n.transform[1][1] = 1.f;
    n.transform[2][2] = 1.f; n.transform[3][3] = 1.f;
    n.transform[3][0] = b.lx; n.transform[3][1] = b.ly; n.transform[3][2] = b.lz;
    hier.nodes.push_back(std::move(n));
    }
  ModelData::writeHierarchy(hier, modelsDir / "TESTHUM.MDH.json");
  ModelData::writeHierarchy(hier, modelsDir / "SKEL_BASE.MDH.json");

  auto makeMan = [&](const std::string& prefix, const char* clipName, uint32_t frames) {
    asset::ModelAnimation man{};
    man.name        = clipName;
    man.layer       = 1;
    man.frame_count = frames;
    man.node_count  = 16;
    man.fps         = 25.f;
    man.fps_source  = 25.f;
    man.bbox        = hier.bbox;
    man.node_indices.resize(16);
    for(uint32_t i = 0; i < 16; ++i)
      man.node_indices[i] = i;
    man.samples.resize(size_t(frames) * 16u);
    for(uint32_t f = 0; f < frames; ++f) {
      for(uint32_t n = 0; n < 16; ++n) {
        auto& s = man.samples[size_t(f) * 16u + n];
        s.position = {kBones[n].lx, kBones[n].ly, kBones[n].lz};
        s.rotation = {1.f, 0.f, 0.f, 0.f};
        }
      }
    ModelData::writeAnimation(man, modelsDir / (prefix + "-" + clipName + ".MAN.json"));
    };

  makeMan("TESTHUM", "S_1HATTACK", 10);
  makeMan("TESTHUM", "S_2HATTACK", 10);
  makeMan("TESTHUM", "S_KEEP", 8);
  makeMan("TESTHUM", "S_CROSSPREC", 10);
  makeMan("TESTHUM", "S_AUTHORED_EV", 10);
  makeMan("TESTHUM", "S_SYMLINK_ESC", 10);
  makeMan("SKEL_BASE", "S_CROSS_KEY", 10);

  asset::ModelScript script{};
  script.skeleton.name = "TESTHUM.MDH";

  asset::MdsAnimation atk{};
  atk.name       = "S_1HATTACK";
  atk.layer      = 1;
  atk.next       = "S_KEEP";
  atk.flags      = asset::AnimationFlags::MOVE;
  atk.direction  = asset::AnimationDirection::FORWARD;
  atk.first_frame = 0;
  atk.last_frame  = 9;
  atk.fps         = 25.f;
  atk.speed       = 1.f;
  atk.collision_volume_scale = 1.f;

  asset::MdsSoundEffect sfxEv{};
  sfxEv.frame = 5;
  sfxEv.name  = "SFX_LAYER_TEST";
  sfxEv.range = 1000.f;
  atk.sfx.push_back(sfxEv);

  asset::MdsParticleEffect pfxEv{};
  pfxEv.frame = 4;
  pfxEv.index = 0;
  pfxEv.name  = "PFX_STANDALONE_ROOT";
  atk.pfx.push_back(pfxEv);

  asset::MdsEventTag hitEnd{};
  hitEnd.type   = asset::MdsEventType::HIT_END;
  hitEnd.frame  = 6;
  hitEnd.frames = {6};
  atk.events.push_back(hitEnd);

  asset::MdsEventTag parry{};
  parry.type   = asset::MdsEventType::PARRY_FRAME;
  parry.frame  = 2;
  parry.frames = {2, 8};
  atk.events.push_back(parry);

  asset::MdsEventTag combo{};
  combo.type   = asset::MdsEventType::COMBO_WINDOW;
  combo.frame  = 5;
  combo.frames = {5, 9};
  atk.events.push_back(combo);

  asset::MdsEventTag opt{};
  opt.type   = asset::MdsEventType::OPTIMAL_FRAME;
  opt.frame  = 6;
  opt.frames = {6};
  atk.events.push_back(opt);

  asset::MdsAnimation atk2{};
  atk2.name        = "S_2HATTACK";
  atk2.layer       = 2;
  atk2.next        = "S_KEEP";
  atk2.flags       = asset::AnimationFlags::MOVE;
  atk2.direction   = asset::AnimationDirection::FORWARD;
  atk2.first_frame = 0;
  atk2.last_frame  = 9;
  atk2.fps         = 25.f;
  atk2.speed       = 1.f;
  atk2.collision_volume_scale = 1.f;
  asset::MdsSoundEffect sfxEv2{};
  sfxEv2.frame = 3;
  sfxEv2.name  = "SFX_LAYER_TEST";
  sfxEv2.range = 1000.f;
  atk2.sfx.push_back(sfxEv2);

  asset::MdsAnimation keep{};
  keep.name        = "S_KEEP";
  keep.layer       = 1;
  keep.next        = "S_KEEP";
  keep.flags       = asset::AnimationFlags::IDLE;
  keep.direction   = asset::AnimationDirection::FORWARD;
  keep.first_frame = 0;
  keep.last_frame  = 7;
  keep.fps         = 25.f;
  keep.speed       = 1.f;
  keep.collision_volume_scale = 1.f;

  asset::MdsAnimation crossPrec{};
  crossPrec.name        = "S_CROSSPREC";
  crossPrec.layer       = 1;
  crossPrec.next        = "S_KEEP";
  crossPrec.flags       = asset::AnimationFlags::MOVE;
  crossPrec.direction   = asset::AnimationDirection::FORWARD;
  crossPrec.first_frame = 0;
  crossPrec.last_frame  = 9;
  crossPrec.fps         = 25.f;
  crossPrec.speed       = 1.f;
  crossPrec.collision_volume_scale = 1.f;

  asset::MdsAnimation authoredEv{};
  authoredEv.name        = "S_AUTHORED_EV";
  authoredEv.layer       = 1;
  authoredEv.next        = "S_KEEP";
  authoredEv.flags       = asset::AnimationFlags::MOVE;
  authoredEv.direction   = asset::AnimationDirection::FORWARD;
  authoredEv.first_frame = 0;
  authoredEv.last_frame  = 9;
  authoredEv.fps         = 25.f;
  authoredEv.speed       = 1.f;
  authoredEv.collision_volume_scale = 1.f;

  asset::MdsAnimation symEsc{};
  symEsc.name        = "S_SYMLINK_ESC";
  symEsc.layer       = 1;
  symEsc.next        = "S_KEEP";
  symEsc.flags       = asset::AnimationFlags::IDLE;
  symEsc.direction   = asset::AnimationDirection::FORWARD;
  symEsc.first_frame = 0;
  symEsc.last_frame  = 9;
  symEsc.fps         = 25.f;
  symEsc.speed       = 1.f;
  symEsc.collision_volume_scale = 1.f;

  script.animations.push_back(std::move(atk));
  script.animations.push_back(std::move(atk2));
  script.animations.push_back(std::move(keep));
  script.animations.push_back(std::move(crossPrec));
  script.animations.push_back(std::move(authoredEv));
  script.animations.push_back(std::move(symEsc));
  ModelData::writeScript(script, modelsDir / "TESTHUM.MSB.json");

  // Second .MDS whose filename stem (SCRIPT_STEM) differs from its defaultMesh/skeleton (SKEL_BASE)
  {
    asset::ModelScript stemScript{};
    stemScript.skeleton.name = "SKEL_BASE.MDH";

    asset::MdsAnimation crossKey{};
    crossKey.name        = "S_CROSS_KEY";
    crossKey.layer       = 1;
    crossKey.flags       = asset::AnimationFlags::IDLE;
    crossKey.direction   = asset::AnimationDirection::FORWARD;
    crossKey.first_frame = 0;
    crossKey.last_frame  = 9;
    crossKey.fps         = 25.f;
    crossKey.speed       = 1.f;
    crossKey.collision_volume_scale = 1.f;
    stemScript.animations.push_back(std::move(crossKey));
    ModelData::writeScript(stemScript, modelsDir / "SCRIPT_STEM.MSB.json");
  }

  writeTextFile(modelsDir / "models.json", R"({
  "format": "gothic-models",
  "version": 1,
  "files": {
    "TESTHUM.MDH": "TESTHUM.MDH.json",
    "TESTHUM.MSB": "TESTHUM.MSB.json",
    "TESTHUM-S_1HATTACK.MAN": "TESTHUM-S_1HATTACK.MAN.json",
    "TESTHUM-S_2HATTACK.MAN": "TESTHUM-S_2HATTACK.MAN.json",
    "TESTHUM-S_KEEP.MAN": "TESTHUM-S_KEEP.MAN.json",
    "TESTHUM-S_CROSSPREC.MAN": "TESTHUM-S_CROSSPREC.MAN.json",
    "TESTHUM-S_AUTHORED_EV.MAN": "TESTHUM-S_AUTHORED_EV.MAN.json",
    "TESTHUM-S_SYMLINK_ESC.MAN": "TESTHUM-S_SYMLINK_ESC.MAN.json",
    "SKEL_BASE.MDH": "SKEL_BASE.MDH.json",
    "SCRIPT_STEM.MSB": "SCRIPT_STEM.MSB.json",
    "SKEL_BASE-S_CROSS_KEY.MAN": "SKEL_BASE-S_CROSS_KEY.MAN.json"
  }
})");
  }

void writeModAFixture(const fs::path& modADir) {
  fs::create_directories(modADir / "content" / "sounds");
  fs::create_directories(modADir / "content" / "sfx.d");
  fs::create_directories(modADir / "content" / "music");
  fs::create_directories(modADir / "content" / "music.d");
  fs::create_directories(modADir / "data");

  writeTextFile(modADir / "mod.json", R"({"id":"mod_a","version":"1.0.0","sdk_api":"^4.0","state_schema":1})");
  writeWav16(modADir / "content" / "sounds" / "layer_a.wav", 400.0, 0.15, 44100, 1);
  writeWav16(modADir / "content" / "sounds" / "data_a.wav",  480.0, 0.15, 44100, 1);
  writeBinaryFile(modADir / "content" / "sounds" / "mod_a_tone.ogg", kTestOgg440, sizeof(kTestOgg440));
  writeTextFile(modADir / "content" / "sfx.d" / "01_a.json", R"({
  "SFX_LAYER_TEST": { "file": "layer_a.wav", "vol": 80 },
  "SFX_MOD_A_OGG":  {
    "file": "mod_a_tone.ogg",
    "vol": 100,
    "loop": true,
    "loopStartOffset": 10,
    "loopEndOffset": 200,
    "reverbLevel": 0.5,
    "pfxName": "PFX_TEST"
  }
})");
  writeTextFile(modADir / "data" / "sfx.json", R"({
  "SFX_DATA_A":        { "file": "data_a.wav", "vol": 110 },
  "SFX_DATA_OVERRIDE": { "file": "layer_a.wav", "vol": 90 }
})");

  writeBinaryFile(modADir / "content" / "music" / "theme_a.ogg", kTestOgg440, sizeof(kTestOgg440));
  writeTextFile(modADir / "content" / "music.d" / "01_a.json", R"({
  "MUS_MOD_A":    { "file": "theme_a.ogg", "vol": 0.8, "loop": true, "transSubType": "IMMEDIATE", "loopStartMs": 50, "loopEndMs": 250 },
  "MUS_SHARED":   { "file": "theme_a.ogg", "vol": 0.5, "loop": true },
  "MUS_PREC_B2A": { "file": "theme_a.ogg", "vol": 0.35, "loop": true }
})");
  writeTextFile(modADir / "data" / "music.json", R"({
  "MUS_PREC_A2B": { "file": "theme_a.ogg", "vol": 0.25, "loop": true }
})");
  writeTextFile(modADir / "data" / "cameras.json", R"({
  "CAMMODDIALOG": { "bestRange": 2.5, "targetOffsetY": 130.0 }
})");
  }

void writeOverlayAssetFixture(const fs::path& repoRoot,
                              const fs::path& modRoot,
                              bool includeG2Overrides) {
  // Sounds (.wav + .ogg + sfx.d + data/sfx.json)
  writeWav16(modRoot / "content" / "sounds" / "layer_a.wav", 440.0, 0.2, 44100, 1);
  writeBinaryFile(modRoot / "content" / "sounds" / "layer_b.ogg", kTestOgg440, sizeof(kTestOgg440));
  writeBinaryFile(modRoot / "content" / "sounds" / "x.ogg", kTestOgg440, sizeof(kTestOgg440));
  writeWav16(modRoot / "content" / "sounds" / "ab.wav", 520.0, 0.15, 44100, 1);
  writeBinaryFile(modRoot / "content" / "sounds" / "direct_ogg.ogg", kTestOgg440, sizeof(kTestOgg440));
  writeBinaryFile(modRoot / "content" / "sounds" / "direct_noext.ogg", kTestOgg440, sizeof(kTestOgg440));

  writeTextFile(modRoot / "content" / "sfx.d" / "02_overlay.json",
                includeG2Overrides
                    ? R"({
  "SFX_LAYER_TEST": { "file": "layer_b.ogg", "vol": 120, "pan": 0.25 },
  "LADDER_STEP":    { "file": "layer_b.ogg", "vol": 111 },
  "X":              { "file": "x.ogg", "vol": 95 },
  "AB":             { "file": "ab.wav", "vol": 90 },
  "SFX_UNSAFE_TRAV": { "file": "../evil.wav", "vol": 50 },
  "SFX_UNSAFE_ABS":  { "file": "/abs/path.wav", "vol": 50 }
})"
                    : R"({
  "SFX_LAYER_TEST": { "file": "layer_b.ogg", "vol": 120, "pan": 0.25 },
  "X":              { "file": "x.ogg", "vol": 95 },
  "AB":             { "file": "ab.wav", "vol": 90 },
  "SFX_UNSAFE_TRAV": { "file": "../evil.wav", "vol": 50 },
  "SFX_UNSAFE_ABS":  { "file": "/abs/path.wav", "vol": 50 }
})");

  writeTextFile(modRoot / "data" / "sfx.json", R"({
  "SFX_DATA_OVERRIDE": { "file": "layer_b.ogg", "vol": 127 }
})");

  // Music (.wav + .ogg + music.d + data/music.json)
  writeWav16(modRoot / "content" / "music" / "shared_theme.wav", 880.0, 1.2, 44100, 2);
  writeWav16(modRoot / "content" / "music" / "theme_b.wav", 660.0, 1.2, 44100, 2);
  writeBinaryFile(modRoot / "content" / "music" / "overlay_theme.ogg", kTestOgg440, sizeof(kTestOgg440));

  if(includeG2Overrides) {
    writeTextFile(modRoot / "content" / "music.d" / "01_g2_overlay.json", R"({
  "SYS_LOADING":  { "file": "overlay_theme.ogg", "vol": 0.85, "loop": true, "transSubType": "IMMEDIATE" },
  "MUS_PREC_A2B": { "file": "overlay_theme.ogg", "vol": 0.91, "loop": true }
})");
    } else {
    writeTextFile(modRoot / "content" / "music.d" / "02_prec.json", R"({
  "MUS_PREC_A2B": { "file": "overlay_theme.ogg", "vol": 0.91, "loop": true }
})");
    }

  writeTextFile(modRoot / "data" / "music.json", R"({
  "format": "gothic-music-defs",
  "version": 1,
  "MUS_SHARED": {
    "file": "shared_theme.wav",
    "vol": 0.9,
    "loop": true,
    "transType": "NONE",
    "transSubType": "BEAT",
    "loopStartMs": 100,
    "loopEndMs": 600
  },
  "MUS_DATA_B": {
    "file": "theme_b.wav",
    "vol": 0.75,
    "loop": true,
    "transSubType": "MEASURE"
  },
  "MUS_PREC_B2A": {
    "file": "theme_b.wav",
    "vol": 0.88,
    "loop": true
  }
})");

  // Textures + Particles + VisualFX (content/particles.d, data/particles.json, content/vfx.d, data/visualfx.json)
  writeSyntheticTga(modRoot / "content" / "textures" / "MOD_PARTICLE.TGA", 4, 4, 255, 160, 40, 255);

  writeTextFile(modRoot / "content" / "particles.d" / "01_mod_pfx.json", R"({
  "format": 1,
  "effects": [
    {
      "name": "PFX_STANDALONE_ROOT",
      "set": {
        "visName_S": "MOD_PARTICLE.TGA",
        "ppsValue": 42.0,
        "visAlphaFunc_S": "ADD",
        "lspPartAvg": 500.0
      }
    },
    {
      "name": "PFX_STANDALONE_CHILD",
      "base": "PFX_STANDALONE_ROOT",
      "set": {
        "ppsValue": 84.0
      }
    }
  ]
})");

  writeTextFile(modRoot / "data" / "particles.json", R"({
  "format": 1,
  "effects": [
    {
      "name": "PFX_DATA_SPARK",
      "set": {
        "visName_S": "MOD_PARTICLE.TGA",
        "ppsValue": 18.0
      }
    }
  ]
})");

  writeTextFile(modRoot / "content" / "vfx.d" / "01_mod_vfx.json", R"({
  "format": 1,
  "effects": {
    "VFX_MOD_CHILD": {
      "visName_S": "PFX_STANDALONE_CHILD",
      "sfxID": "SFX_LAYER_TEST",
      "emTrjMode_S": "NONE"
    },
    "VFX_MOD_COLL": {
      "visName_S": "PFX_DATA_SPARK",
      "sfxID": "SFX_DATA_OVERRIDE"
    },
    "VFX_MOD_MAIN": {
      "visName_S": "PFX_STANDALONE_ROOT",
      "visSize_S": "12 24",
      "visAlpha": 0.85,
      "visAlphaBlendFunc_S": "ADD",
      "emTrjMode_S": "LINE",
      "emFXCreate_S": "VFX_MOD_CHILD",
      "emFXCollDyn_S": "VFX_MOD_COLL",
      "sfxID": "SFX_LAYER_TEST",
      "sfxIsAmbient": true,
      "secsPerDamage": 1.5,
      "emKeyCast": {
        "visName_S": "PFX_STANDALONE_CHILD",
        "sfxID": "SFX_LAYER_TEST"
      },
      "emKeyInit": {
        "emCreateFXID": "VFX_MOD_CHILD"
      }
    },
    "VFX_CYCLE_A": {
      "visName_S": "PFX_STANDALONE_ROOT",
      "emFXCreate_S": "VFX_CYCLE_B"
    },
    "VFX_CYCLE_B": {
      "visName_S": "PFX_STANDALONE_ROOT",
      "emFXCreate_S": "VFX_CYCLE_A"
    }
  }
})");

  writeTextFile(modRoot / "data" / "visualfx.json", R"({
  "format": 1,
  "effects": {
    "VFX_DATA_ONLY": {
      "visName_S": "PFX_DATA_SPARK",
      "sfxID": "SFX_DATA_OVERRIDE",
      "emFXCreate_S": "VFX_MOD_CHILD"
    }
  }
})");

  // Cameras (data/cameras.json)
  writeTextFile(modRoot / "data" / "cameras.json", R"({
  "CAMMODDIALOG": {
    "bestRange": 4.25,
    "minRange": 2.0,
    "maxRange": 7.5,
    "targetOffsetY": 155.0
  },
  "CAMMODCUSTOM": {
    "bestRange": 6.0,
    "minRange": 3.0,
    "maxRange": 9.0,
    "translate": 1,
    "rotate": 1
  }
})");

  // FightAi (data/fight_ai.json)
  writeTextFile(modRoot / "data" / "fight_ai.json", R"({
  "tactics": {
    "42": {
      "my_w_focus": ["ATTACK", "PARRY"],
      "my_w_runto": ["RUN", "STRAFE"],
      "enemy_prehit": ["PARRY", "JUMPBACK"]
    }
  }
})");

  // Fonts (content/fonts/: Roboto-Regular.ttf + fonts.json + overridden engine_font.json)
  const fs::path robotoSrc = repoRoot / "Jivat" / "lib" / "Tempest" / "Engine" / "fonts" / "Roboto-Regular.ttf";
  if(!fs::is_regular_file(robotoSrc))
    throw std::runtime_error("missing Roboto-Regular.ttf at " + robotoSrc.string());
  fs::create_directories(modRoot / "content" / "fonts");
  fs::copy_file(robotoSrc, modRoot / "content" / "fonts" / "Roboto-Regular.ttf", fs::copy_options::overwrite_existing);
  // 0-byte and 8-byte truncated TTF fixtures + symlink escape outside mod root
  writeBinaryFile(modRoot / "content" / "fonts" / "empty.ttf", nullptr, 0u);
  static constexpr uint8_t kTruncTtf[8] = {0x00, 0x01, 0x00, 0x00, 0x00, 0x0f, 0x00, 0x80};
  writeBinaryFile(modRoot / "content" / "fonts" / "trunc.ttf", kTruncTtf, sizeof(kTruncTtf));
  const fs::path outsideDir = modRoot.parent_path().parent_path() / "outside_symlink_targets";
  fs::create_directories(outsideDir);
  fs::copy_file(robotoSrc, outsideDir / "outside_secret.ttf", fs::copy_options::overwrite_existing);
  (void)tryCreateSymlink(outsideDir / "outside_secret.ttf", modRoot / "content" / "fonts" / "symlink_esc.ttf");

  const fs::path coreFontJson = repoRoot / "assets" / "engine-core" / "fonts" / "engine_font.json";
  const fs::path coreFontPng  = repoRoot / "assets" / "engine-core" / "fonts" / "engine_font.png";
  if(!fs::is_regular_file(coreFontJson) || !fs::is_regular_file(coreFontPng))
    throw std::runtime_error("missing engine-core font assets");
  fs::copy_file(coreFontPng, modRoot / "content" / "fonts" / "engine_font.png", fs::copy_options::overwrite_existing);
  {
    std::ifstream in(coreFontJson, std::ios::binary);
    std::string fontJsonText{std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
    const auto pos = fontJsonText.find("\"height\":29");
    if(pos == std::string::npos)
      throw std::runtime_error("unexpected engine_font.json height format");
    fontJsonText.replace(pos, 11, "\"height\":34");
    writeTextFile(modRoot / "content" / "fonts" / "engine_font.json", fontJsonText);
  }

  writeTextFile(modRoot / "content" / "fonts" / "fonts.json",
                includeG2Overrides
                    ? R"({
  "MOD_TTF_FONT": { "file": "Roboto-Regular.ttf", "size": 20, "color": [1.0, 0.9, 0.7, 1.0] },
  "FONT_OLD_10_WHITE.TGA": { "file": "Roboto-Regular.ttf", "size": 22 },
  "EMPTY_TTF": { "file": "empty.ttf", "size": 18 },
  "TRUNC_TTF": { "file": "trunc.ttf", "size": 18 },
  "SYMLINK_ESC_FONT": { "file": "symlink_esc.ttf", "size": 18 },
  "UNSAFE_FONT": { "file": "../evil.ttf", "size": 16 }
})"
                    : R"({
  "MOD_TTF_FONT": { "file": "Roboto-Regular.ttf", "size": 20, "color": [1.0, 0.9, 0.7, 1.0] },
  "EMPTY_TTF": { "file": "empty.ttf", "size": 18 },
  "TRUNC_TTF": { "file": "trunc.ttf", "size": 18 },
  "SYMLINK_ESC_FONT": { "file": "symlink_esc.ttf", "size": 18 },
  "UNSAFE_FONT": { "file": "../evil.ttf", "size": 16 }
})");

  // Video (content/video/*.gvideo + videos.json + symlink escape outside mod root)
  writeSyntheticGvideo2(modRoot / "content" / "video" / "MOD_INTRO.gvideo", 16, 16, 2, 44100, 1);
  writeSyntheticGvideo2(outsideDir / "outside_secret.gvideo", 16, 16, 2, 44100, 1);
  (void)tryCreateSymlink(outsideDir / "outside_secret.gvideo", modRoot / "content" / "video" / "SYMLINK_ESC.gvideo");
  writeTextFile(modRoot / "content" / "video" / "videos.json", R"({
  "MOD_ALIASED.BIK": { "file": "MOD_INTRO.gvideo" },
  "UNSAFE_VIDEO.BIK": { "file": "../evil.gvideo" }
})");
  }

void testStreamMusicProvider(const fs::path& oggPath,
                             const fs::path& wavPath,
                             const fs::path& wav2Path,
                             const fs::path& scratchDir) {
  StreamMusicProvider provider(44100, 2);

  // 100 ms of a synthetic 530 Hz mono sine, 48 kHz Ogg Opus with pre-skip and end padding.
  {
    static constexpr uint8_t tone[] = {
    0x4f, 0x67, 0x67, 0x53, 0x00, 0x02, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x02, 0x28, 0xb5, 0x72, 0x01, 0x13, 0x4f, 0x70, 0x75, 0x73,
    0x48, 0x65, 0x61, 0x64, 0x01, 0x01, 0x38, 0x01, 0x80, 0xbb, 0x00, 0x00, 0x00, 0x00, 0x00, 0x4f,
    0x67, 0x67, 0x53, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x01, 0x00, 0x00, 0x00, 0x49, 0x95, 0xbe, 0x54, 0x01, 0x2e, 0x4f, 0x70, 0x75, 0x73, 0x54,
    0x61, 0x67, 0x73, 0x06, 0x00, 0x00, 0x00, 0x66, 0x66, 0x6d, 0x70, 0x65, 0x67, 0x01, 0x00, 0x00,
    0x00, 0x14, 0x00, 0x00, 0x00, 0x65, 0x6e, 0x63, 0x6f, 0x64, 0x65, 0x72, 0x3d, 0x4c, 0x61, 0x76,
    0x63, 0x20, 0x6c, 0x69, 0x62, 0x6f, 0x70, 0x75, 0x73, 0x4f, 0x67, 0x67, 0x53, 0x00, 0x04, 0xf8,
    0x13, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x02, 0x00, 0x00, 0x00, 0x2d,
    0x69, 0x2e, 0xcc, 0x06, 0x33, 0x31, 0x26, 0x25, 0x27, 0x1c, 0x48, 0x82, 0x5a, 0xde, 0xe0, 0x79,
    0x91, 0xd6, 0xdc, 0x20, 0x00, 0x71, 0x7c, 0x0f, 0xff, 0x63, 0x07, 0xef, 0x70, 0x0c, 0x04, 0x51,
    0x29, 0x2f, 0xea, 0xcc, 0x56, 0xeb, 0xce, 0x59, 0x64, 0x1c, 0xd1, 0x3f, 0xa7, 0x07, 0x9c, 0x04,
    0x03, 0x34, 0xf9, 0x6c, 0x7d, 0x31, 0xf6, 0x81, 0x7e, 0x2f, 0x4f, 0xc8, 0x60, 0x48, 0xa0, 0xb2,
    0xbf, 0x0c, 0xee, 0x11, 0x31, 0xf5, 0x17, 0x63, 0x4a, 0x6c, 0x85, 0x94, 0xab, 0x16, 0xbe, 0x7c,
    0xbc, 0x96, 0xb0, 0xfa, 0x77, 0x35, 0xa1, 0x00, 0xa9, 0x1d, 0x6d, 0xbe, 0x7f, 0x00, 0x10, 0xb1,
    0x46, 0x79, 0x00, 0x15, 0xd8, 0x43, 0xc5, 0xfd, 0x84, 0xc4, 0x7b, 0xf9, 0x35, 0xac, 0x48, 0x9c,
    0x1b, 0x91, 0xe4, 0x56, 0x7c, 0xc0, 0xd0, 0x05, 0xe2, 0xc8, 0x81, 0xe2, 0x76, 0x8a, 0xdb, 0x5f,
    0xcc, 0xd2, 0x16, 0xe1, 0x6c, 0x78, 0x49, 0x9a, 0x45, 0x29, 0x87, 0x64, 0xc2, 0x44, 0x6a, 0xfc,
    0xa8, 0x46, 0xf0, 0xfe, 0x48, 0x9c, 0x1b, 0x91, 0xe4, 0x56, 0x7c, 0xc0, 0xd0, 0x06, 0x5d, 0x1b,
    0xea, 0x72, 0xdf, 0xd7, 0x79, 0x41, 0x31, 0x35, 0x7e, 0x8e, 0xe2, 0x81, 0xef, 0x00, 0x65, 0x2b,
    0x95, 0xa3, 0xdf, 0xcd, 0x50, 0xac, 0x82, 0xda, 0xee, 0x48, 0x9c, 0x1b, 0x91, 0xd8, 0x87, 0xb7,
    0x56, 0x70, 0xb0, 0xbf, 0x84, 0x47, 0x62, 0xbf, 0xde, 0x2f, 0xbb, 0x42, 0x72, 0x34, 0x13, 0x6c,
    0xdd, 0xd3, 0x6e, 0x2e, 0xe5, 0x4d, 0xbe, 0x77, 0x60, 0x98, 0x5b, 0x93, 0x49, 0x43, 0x8c, 0x40,
    0x48, 0x06, 0x17, 0xf7, 0x3a, 0x2f, 0x09, 0x1b, 0xca, 0x91, 0xa2, 0x11, 0x1e, 0x83, 0x61, 0x1b,
    0x58, 0x3a, 0xf4, 0x90, 0xf0, 0xc3, 0x17, 0x1a, 0xcd, 0xec, 0x5c, 0xc0,
    };
    const auto path = scratchDir / "short.opus";
    writeBinaryFile(path, tone, sizeof(tone));
    StreamMusicProvider opus(44100, 2);
    std::vector<int16_t> audio(4410u * 2u);
    CHECK(opus.playFile(path, 1.f, false, Def::MusicTransitionType::IMMEDIATE, 0, 0));
    opus.renderSound(audio.data(), 4410);
    CHECK(std::any_of(audio.end()-200, audio.end(), [](auto s){ return std::abs(int(s)) > 100; }));
    opus.renderSound(audio.data(), 4410);
    CHECK(std::all_of(audio.begin(), audio.end(), [](auto s){ return s == 0; }));
    CHECK(opus.playFile(path, 1.f, true, Def::MusicTransitionType::IMMEDIATE, 20, 70));
    opus.renderSound(audio.data(), 4410);
    opus.renderSound(audio.data(), 4410);
    CHECK(std::any_of(audio.end()-200, audio.end(), [](auto s){ return std::abs(int(s)) > 100; }));
    }

  // 0. Malformed WAV bounds regression: 84-byte WAV with huge fmt/data chunkSize must reject cleanly without OOM/crash
  {
    const fs::path badFmt1 = scratchDir / "bad_fmt_7ffffff0.wav";
    const fs::path badFmt2 = scratchDir / "bad_fmt_ffffffff.wav";
    const fs::path badData = scratchDir / "bad_data_7ffffff0.wav";
    writeMalformedWav84(badFmt1, 0x7FFFFFF0u, 16u);
    writeMalformedWav84(badFmt2, 0xFFFFFFFFu, 16u);
    writeMalformedWav84(badData, 16u, 0x7FFFFFF0u);
    CHECK(!provider.playFile(badFmt1, 1.0f, true, Def::MusicTransitionType::IMMEDIATE, 0, 0));
    CHECK(!provider.playFile(badFmt2, 1.0f, true, Def::MusicTransitionType::IMMEDIATE, 0, 0));
    CHECK(!provider.playFile(badData, 1.0f, true, Def::MusicTransitionType::IMMEDIATE, 0, 0));
  }

  // 1. Decode Ogg Vorbis via minivorbis + loop wrap (50..250 ms) over 0.55 s (> 0.25 s loopEndMs)
  CHECK(provider.playFile(oggPath, 0.8f, true, Def::MusicTransitionType::IMMEDIATE, 50, 250));
  std::vector<int16_t> pcm(4096u * 2u, 0);
  int64_t energyLoop = 0;
  int64_t tailEnergy = 0;
  for(int chunk = 0; chunk < 6; ++chunk) {
    provider.renderSound(pcm.data(), 4096u);
    int64_t chunkSum = 0;
    for(int16_t s : pcm)
      chunkSum += std::abs(int32_t(s));
    energyLoop += chunkSum;
    if(chunk >= 4)
      tailEnergy += chunkSum;
    }
  CHECK(energyLoop > 100000);
  CHECK(tailEnergy > 10000); // looped cleanly past 250 ms loopEndMs!

  // 2. Non-looping Ogg stops cleanly after loopEndMs (120 ms = 5292 frames)
  CHECK(provider.playFile(oggPath, 0.8f, false, Def::MusicTransitionType::IMMEDIATE, 0, 120));
  for(int chunk = 0; chunk < 3; ++chunk)
    provider.renderSound(pcm.data(), 4096u);
  provider.renderSound(pcm.data(), 4096u);
  int64_t silentSum = 0;
  for(int16_t s : pcm)
    silentSum += std::abs(int32_t(s));
  CHECK(silentSum == 0);

  // 3. Crossfade Ogg -> WAV (BEAT) -> WAV2 (MEASURE) -> Ogg (IMMEDIATE)
  CHECK(provider.playFile(oggPath, 0.8f, true, Def::MusicTransitionType::IMMEDIATE, 0, 0));
  provider.renderSound(pcm.data(), 1024u);
  CHECK(provider.playFile(wavPath, 0.9f, true, Def::MusicTransitionType::BEAT, 100, 600));
  int64_t beatEnergy = 0;
  for(int i = 0; i < 6; ++i) {
    provider.renderSound(pcm.data(), 4096u);
    for(int16_t s : pcm)
      beatEnergy += std::abs(int32_t(s));
    }
  CHECK(beatEnergy > 100000);

  CHECK(provider.playFile(wav2Path, 0.75f, true, Def::MusicTransitionType::MEASURE, 0, 0));
  int64_t measureEnergy = 0;
  for(int i = 0; i < 6; ++i) {
    provider.renderSound(pcm.data(), 4096u);
    for(int16_t s : pcm)
      measureEnergy += std::abs(int32_t(s));
    }
  CHECK(measureEnergy > 100000);

  // 4. Disable -> silence, re-enable + playFile -> non-silent
  provider.setEnabled(false);
  provider.renderSound(pcm.data(), 1024u);
  int64_t disabledSum = 0;
  for(size_t i = 0; i < 2048u; ++i)
    disabledSum += std::abs(int32_t(pcm[i]));
  CHECK(disabledSum == 0);
  provider.setEnabled(true);
  CHECK(provider.playFile(wav2Path, 0.75f, true, Def::MusicTransitionType::IMMEDIATE, 0, 0));
  provider.renderSound(pcm.data(), 1024u);
  int64_t resumedSum = 0;
  for(size_t i = 0; i < 2048u; ++i)
    resumedSum += std::abs(int32_t(pcm[i]));
  CHECK(resumedSum > 1000);

  // 5. Codex P2: Normalized loop-bounds fast-path on same file with {0, 0} bounds updates volume in-place without restarting to frame 0
  {
    const fs::path sameFileWav = scratchDir / "same_file_loop.wav";
    // 0..250 ms (11025 fr): SILENCE amp 0
    // 250..1000 ms (33075 fr): 440 Hz tone amp 20000
    writeSegmentedWav16(sameFileWav, 44100u, 2u, {
      { 11025u,   0.0,     0 },
      { 33075u, 440.0, 20000 },
      });

    auto chunkPeak = [&](size_t frames) {
      provider.renderSound(pcm.data(), frames);
      int32_t peak = 0;
      for(size_t i = 0; i < frames * 2u; ++i)
        peak = std::max<int32_t>(peak, std::abs(int32_t(pcm[i])));
      return peak;
      };

    CHECK(provider.playFile(sameFileWav, 1.0f, true, Def::MusicTransitionType::IMMEDIATE, 0, 0));
    int32_t bodyPeak1 = 0;
    for(int c = 0; c < 4; ++c)
      bodyPeak1 = chunkPeak(4096u); // 4 * 4096 = 16384 frames (~371.5 ms, inside 250..1000 ms)
    CHECK(bodyPeak1 >= 17000);

    // Switch to vol=0.4f on exact same file with {0, 0} bounds -> must NOT crossfade or restart to frame 0
    CHECK(provider.playFile(sameFileWav, 0.4f, true, Def::MusicTransitionType::IMMEDIATE, 0, 0));
    const int32_t immediatePeak = chunkPeak(4096u); // 371.5..464.4 ms -> immediate drop to 20000 * 0.4 = 8000
    const int32_t followPeak    = chunkPeak(4096u); // 464.4..557.3 ms -> would be 0 if restarted to frame 0!
    CHECK(immediatePeak >= 6500 && immediatePeak <= 9500);
    CHECK(followPeak    >= 6500 && followPeak    <= 9500);
  }

  // The startup cue ends three frames into a block. Only the final area
  // request may follow, starting at its first sample without a crossfade.
  {
    const auto intro = scratchDir / "startup.wav";
    const auto area  = scratchDir / "area.wav";
    writeSegmentedWav16(intro, 44100, 2, {{7, 11025., 6000}});
    writeSegmentedWav16(area, 44100, 2, {{2, 0., 0}, {8, 11025., 9000}});
    StreamMusicProvider music;
    music.playStartup(intro);
    CHECK(music.playFile(wavPath));
    music.renderSound(pcm.data(), 4);
    CHECK(pcm[2]==6000 && pcm[6]==-6000);
    music.setEnabled(false);
    music.renderSound(pcm.data(), 4);
    CHECK(std::all_of(pcm.begin(), pcm.begin()+8, [](int16_t s) { return s==0; }));
    music.setEnabled(true);
    CHECK(music.playFile(area));
    music.renderSound(pcm.data(), 8);
    CHECK(pcm[2]==6000 && pcm[4]!=0);
    CHECK(pcm[6]==0 && pcm[8]==0 && pcm[12]==-9000 && pcm[13]==-9000);
  }

  std::cout << "PASS: StreamMusicProvider (.opus, .ogg minivorbis, .wav PCM16, startup, loop wrap, IMMEDIATE/BEAT/MEASURE crossfade)\n";
  }

void verifyLoadedOverlayDefinitions(Gothic& gothic,
                                    GameRules* rules,
                                    const fs::path& modARoot,
                                    const fs::path& modBRoot,
                                    bool isG2Mode) {
  // 1. SFX & Sound buffers
  {
    const auto& sfx = Gothic::sfx();
    const auto& layer = sfx["SFX_LAYER_TEST"];
    CHECK(layer.file == "layer_b.ogg");
    CHECK(layer.vol == 120);

    // Case-sensitivity preserved in SoundDefinitions::operator[]
    CHECK(sfx["sfx_layer_test"].file.empty());

    const auto& oggDef = sfx["SFX_MOD_A_OGG"];
    CHECK(oggDef.file == "mod_a_tone.ogg");
    CHECK(oggDef.loop == 1);
    CHECK(oggDef.loop_start_offset == 10);
    CHECK(oggDef.loop_end_offset == 200);
    CHECK(std::fabs(oggDef.reverb_level - 0.5f) < 1e-4f);
    CHECK(oggDef.pfx_name == "PFX_TEST");

    const auto& dataDef = sfx["SFX_DATA_OVERRIDE"];
    CHECK(dataDef.file == "layer_b.ogg");
    CHECK(dataDef.vol == 127);

    // Unsafe traversal paths rejected
    CHECK(sfx["SFX_UNSAFE_TRAV"].file.empty());
    CHECK(sfx["SFX_UNSAFE_ABS"].file.empty());
    CHECK(Resources::resolveContentFile("sounds", "../evil.wav").empty());
    CHECK(Resources::resolveContentFile("sounds", "/abs/path.wav").empty());
    CHECK(Resources::resolveContentFile("sounds", "sub\\..\\evil.wav").empty());
    CHECK(Resources::resolveContentFile("sounds", std::string_view("a\0b.wav", 7)).empty());

    // Direct buffer loads (.wav, .ogg, extensionless)
    CHECK(!Resources::loadSoundBuffer("layer_b.ogg").isEmpty());
    CHECK(!Resources::loadSoundBuffer("layer_b").isEmpty());
    CHECK(!Resources::loadSoundBuffer("data_a.wav").isEmpty());

    // SoundFx short-name no underflow + .ogg / extensionless + lowercase lookup
    SoundFx::Cache sounds;
    SoundFx fxX(sounds,"X");
    SoundFx fxAb(sounds,"AB");
    SoundFx fxMissingShort(sounds,"Z");
    SoundFx fxDirectOgg(sounds,"direct_ogg.ogg");
    SoundFx fxDirectNoExt(sounds,"direct_noext");
    SoundFx fxLower(sounds,"sfx_mod_a_ogg");
    CHECK(fxX.selectSample().sound != nullptr);
    CHECK(fxAb.selectSample().sound != nullptr);
    CHECK(fxMissingShort.selectSample().sound == nullptr);
    CHECK(fxDirectOgg.selectSample().sound != nullptr);
    CHECK(fxDirectNoExt.selectSample().sound != nullptr);
    CHECK(fxLower.selectSample().sound != nullptr);
    CHECK(fxLower.selectSample().loop);

    // Two 150 ms mono PCM files fit. Touch the first before loading a third.
    constexpr size_t pcmBytes=6615*2;
    SoundFx::Cache small(2*pcmBytes);
    SoundFx raw(small,"data_a.wav",SoundFx::Source::File);
    auto held=raw.selectSample();
    CHECK(held.sound && Tempest::SoundDevice::bufferSize(*held.sound)==pcmBytes);
    auto older=small.load("ab.wav");
    CHECK(older && raw.selectSample().sound==held.sound);
    CHECK(small.load("ab"));
    CHECK(raw.selectSample().sound==held.sound && small.load("ab.wav")!=older);
    CHECK(small.load("layer_a.wav"));
    CHECK(Tempest::SoundDevice::bufferSize(*older)==pcmBytes && held.sound->timeLength()==150);
    auto reloaded=raw.selectSample();
    CHECK(reloaded.sound && reloaded.sound!=held.sound && reloaded.sound->timeLength()==150);
    std::weak_ptr<const Tempest::Sound> retired=held.sound;
    held.sound.reset();
    CHECK(retired.expired());
    SoundFx::Cache tiny(pcmBytes-1);
    auto uncached=tiny.load("data_a.wav");
    auto again=tiny.load("data_a.wav");
    CHECK(uncached && again && again!=uncached);

    // #2715: Transparent string_view hits (non-null-terminated slices), empty/missing safety,
    // 1-slot & 3-slot flat LRU eviction order, and repeated slot-freelist reuse across cycles.
    {
      CHECK(small.load(std::string_view{}) == nullptr);
      CHECK(small.load("missing_file_for_cache_check.wav") == nullptr);

      // 1-slot budget: repeated touch + evict cycles exercise head==tail popBack & freeHead reuse.
      // All four keys ("data_a.wav", "ab.wav", "data_a", "ab") resolve to 0.15 s (pcmBytes) PCM.
      SoundFx::Cache single(pcmBytes);
      const std::string paddedA = "XXdata_a.wavYY";
      const std::string paddedB = "XXab.wavYY";
      const std::string paddedC = "XXdata_aYY";
      const std::string_view svA(paddedA.data() + 2, 10);
      const std::string_view svB(paddedB.data() + 2, 6);
      const std::string_view svC(paddedC.data() + 2, 6);

      for(int cycle = 0; cycle < 4; ++cycle) {
        auto bufA = single.load(svA);
        CHECK(bufA != nullptr && single.load(svA) == bufA);
        std::weak_ptr<const Tempest::Sound> weakA = bufA;
        auto bufB = single.load(svB);
        CHECK(bufB != nullptr && single.load(svB) == bufB);
        bufA.reset();
        CHECK(weakA.expired());
        std::weak_ptr<const Tempest::Sound> weakB = bufB;
        auto bufC = single.load(svC);
        CHECK(bufC != nullptr && single.load(svC) == bufC);
        bufB.reset();
        CHECK(weakB.expired());
        }

      // 3-slot budget: verify middle-slot moveToFront (A->B->C, touch B => order B,C,A, load D evicts A).
      SoundFx::Cache triple(3 * pcmBytes);
      auto tA = triple.load(svA);
      auto tB = triple.load(svB);
      auto tC = triple.load(svC);
      CHECK(tA && tB && tC);
      CHECK(triple.load(svB) == tB); // middle element promoted to head: B -> C -> A
      std::weak_ptr<const Tempest::Sound> weakTA = tA;
      auto tD = triple.load("ab");
      CHECK(tD != nullptr);
      CHECK(triple.load(svB) == tB);
      CHECK(triple.load(svC) == tC);
      tA.reset();
      CHECK(weakTA.expired());
    }

    if(isG2Mode) {
      CHECK(sfx["LADDER_STEP"].file == "layer_b.ogg");
      CHECK(sfx["LADDER_STEP"].vol == 111);
      CHECK(!sfx["NEWGAME"].file.empty());
      CHECK(!Resources::loadSoundBuffer(sfx["NEWGAME"].file).isEmpty());
      }
  }

  // 2. Music definitions & resolution & headless GameMusic
  {
    const auto& mus = Gothic::musicDef();
    const auto* modA = mus["MUS_MOD_A"];
    CHECK(modA != nullptr && modA->file == "theme_a.ogg");
    CHECK(mus.loopBounds("MUS_MOD_A") == std::make_pair(uint64_t(50), uint64_t(250)));

    const auto* shared = mus["MUS_SHARED"];
    CHECK(shared != nullptr);
    if(shared != nullptr) {
      CHECK(shared->file == "shared_theme.wav");
      CHECK(std::fabs(shared->vol - 0.9f) < 1e-4f);
      CHECK(shared->transsubtype == Def::MusicTransitionType::BEAT);
      CHECK(mus.loopBounds(*shared) == std::make_pair(uint64_t(100), uint64_t(600)));
      }

    const auto* dataB = mus["MUS_DATA_B"];
    CHECK(dataB != nullptr && dataB->file == "theme_b.wav");
    if(dataB != nullptr)
      CHECK(dataB->transsubtype == Def::MusicTransitionType::MEASURE);

    // Cross-mod MusicDefinitions precedence (mod_a/data/music.json vs mod_b/content/music.d/*.json
    // AND mod_a/content/music.d/*.json vs mod_b/data/music.json) + metadata keys ignored
    const auto* precA2B = mus["MUS_PREC_A2B"];
    CHECK(precA2B != nullptr && precA2B->file == "overlay_theme.ogg");
    if(precA2B != nullptr)
      CHECK(std::fabs(precA2B->vol - 0.91f) < 1e-4f);

    const auto* precB2A = mus["MUS_PREC_B2A"];
    CHECK(precB2A != nullptr && precB2A->file == "theme_b.wav");
    if(precB2A != nullptr)
      CHECK(std::fabs(precB2A->vol - 0.88f) < 1e-4f);

    CHECK(mus["format"] == nullptr && mus["FORMAT"] == nullptr);
    CHECK(mus["version"] == nullptr && mus["VERSION"] == nullptr);

    CHECK(Resources::resolveMusicAsset("theme_a.ogg") == modARoot / "content" / "music" / "theme_a.ogg");
    CHECK(Resources::resolveMusicAsset("theme_a") == modARoot / "content" / "music" / "theme_a.ogg");
    {
      const auto sgtResolved = Resources::resolveMusicAsset("THEME_A.SGT");
      CHECK(!sgtResolved.empty() && fs::equivalent(sgtResolved, modARoot / "content" / "music" / "theme_a.ogg"));
    }
    CHECK(Resources::resolveMusicAsset("shared_theme.wav") == modBRoot / "content" / "music" / "shared_theme.wav");
    CHECK(Resources::resolveMusicAsset("../evil.ogg").empty());

    if(isG2Mode) {
      const auto* sysLoading = mus["SYS_LOADING"];
      CHECK(sysLoading != nullptr && sysLoading->file == "overlay_theme.ogg");
      CHECK(Resources::resolveMusicAsset("SYS_LOADING.SGT").empty()); // file is overlay_theme.ogg
      CHECK(Resources::resolveMusicAsset("overlay_theme.ogg") == modBRoot / "content" / "music" / "overlay_theme.ogg");
      // Unoverridden stock G2 music resolves from MusicData v2 base/music/
      const auto* adwDay = mus["ADW_DAY_STD"];
      CHECK(adwDay != nullptr && !adwDay->file.empty());
      if(adwDay != nullptr) {
        std::string resolvedSrc;
        const auto p = Resources::resolveMusicAsset(adwDay->file, &resolvedSrc);
        CHECK(!p.empty() && fs::is_regular_file(p));
        CHECK(resolvedSrc.rfind("base/music/", 0) == 0);
        }
      }

    CHECK(Resources::isHeadless());
    GameMusic gm;
    if(shared != nullptr)
      gm.setMusic(*shared, GameMusic::mkTags(GameMusic::Day, GameMusic::Std));
    CHECK(gm.currentTheme().file == "shared_theme.wav");
  }

  // 3. VisualFX & Particles
  {
    const auto texResolved = Resources::resolveContentFile("textures", "MOD_PARTICLE.TGA");
    CHECK(!texResolved.empty() && fs::is_regular_file(texResolved));

    const auto* pfxRoot  = gothic.loadParticleFx("PFX_STANDALONE_ROOT");
    const auto* pfxChild = gothic.loadParticleFx("PFX_STANDALONE_CHILD");
    const auto* pfxData  = gothic.loadParticleFx("PFX_DATA_SPARK");
    CHECK(pfxRoot != nullptr);
    CHECK(pfxChild != nullptr);
    CHECK(pfxData != nullptr);
    if(pfxRoot != nullptr) {
      CHECK(pfxRoot->visTexName == "MOD_PARTICLE.TGA");
      CHECK(std::fabs(pfxRoot->ppsValue - 42.f) < 1e-4f);
      CHECK(pfxRoot->visTexIsQuadPoly == 1);
      }
    if(pfxChild != nullptr)
      CHECK(std::fabs(pfxChild->ppsValue - 84.f) < 1e-4f);

    // Direct Catalog-optional ParticleContent::load verification with omitted "base"
    if(Resources::isStandaloneMode()) {
      ParticleContent::Catalog emptyCatalog(EffectDefinitionData::Particles{});
      const auto directPfx = ParticleContent::load(emptyCatalog, Resources::contentDirs(), Resources::modDataDirs());
      CHECK(directPfx.errors.empty());
      CHECK(directPfx.effects.count("PFX_STANDALONE_ROOT") == 1);
      if(directPfx.effects.count("PFX_STANDALONE_ROOT") == 1)
        CHECK(directPfx.effects.at("PFX_STANDALONE_ROOT")->vis_tex_is_quadpoly == 1);
      } else {
      const auto stockCat = ParticleContent::openStockCatalog(Resources::baseDir());
      CHECK(stockCat.has_value());
      if(stockCat) {
        const auto directPfx = ParticleContent::load(*stockCat, Resources::contentDirs(), Resources::modDataDirs());
        CHECK(directPfx.errors.empty());
        CHECK(directPfx.effects.count("PFX_STANDALONE_ROOT") == 1);
        }
      }

    const auto* vfxMain = gothic.loadVisualFx("VFX_MOD_MAIN");
    CHECK(vfxMain != nullptr);
    if(vfxMain != nullptr) {
      CHECK(vfxMain->visName_S == "PFX_STANDALONE_ROOT");
      CHECK(vfxMain->sfxID == "SFX_LAYER_TEST");
      CHECK(vfxMain->sfxIsAmbient);
      CHECK(std::fabs(vfxMain->secsPerDamage - 1.5f) < 1e-4f);
      CHECK(vfxMain->emFXCreate != nullptr && vfxMain->emFXCreate->visName_S == "PFX_STANDALONE_CHILD");
      CHECK(vfxMain->emFXCollDyn != nullptr && vfxMain->emFXCollDyn->visName_S == "PFX_DATA_SPARK");
      const auto* kCast = vfxMain->key(SpellFxKey::Cast);
      CHECK(kCast != nullptr && kCast->visName == pfxChild && kCast->sfxID == "SFX_LAYER_TEST");
      const auto* kInit = vfxMain->key(SpellFxKey::Init);
      CHECK(kInit != nullptr && kInit->emCreateFXID == vfxMain->emFXCreate);
      }

    const auto* vfxData = gothic.loadVisualFx("VFX_DATA_ONLY");
    CHECK(vfxData != nullptr && vfxData->emFXCreate != nullptr);

    // Recursive emFXCreate cycle guard (must NOT hang or crash)
    const auto* vfxCycle = gothic.loadVisualFx("VFX_CYCLE_A");
    CHECK(vfxCycle != nullptr);
    if(vfxCycle != nullptr) {
      CHECK(vfxCycle->emFXCreate != nullptr);
      if(vfxCycle->emFXCreate != nullptr)
        CHECK(vfxCycle->emFXCreate->emFXCreate == nullptr); // cycle broken cleanly
      }

    if(isG2Mode) {
      const auto* thunder = gothic.loadVisualFx("SPELLFX_THUNDERSTORM");
      CHECK(thunder != nullptr);
      }
  }

  // 4. Cameras
  {
    const auto& cams = Gothic::cameraDef();
    CHECK(cams.dialogCam().best_range > 4.2f && cams.dialogCam().best_range < 4.3f);
    CHECK(std::fabs(cams.dialogCam().target_offset_y - 155.f) < 1e-4f);
    CHECK(cams.stdCam().max_range > 0.f);
    CHECK(cams.inventoryCam().max_range > 0.f);
    CHECK(cams.meleeCam().max_range > 0.f);
    CHECK(cams.mageCam().max_range > 0.f);
    CHECK(cams.rangeCam().max_range > 0.f);
    CHECK(cams.deathCam().max_range > 0.f);
  }

  // 5. FightAi (Gothic::fai() + ModGameRules::fightAi -> GameHost::fightAi)
  {
    const auto& tactic = Gothic::fai()[42];
    CHECK(tactic.my_w_focus.move[0] == Def::FightMove::ATTACK);
    CHECK(tactic.my_w_focus.move[1] == Def::FightMove::PARRY);
    CHECK(tactic.enemy_prehit.move[0] == Def::FightMove::PARRY);
    CHECK(tactic.enemy_prehit.move[1] == Def::FightMove::JUMP_BACK);

    if(rules != nullptr) {
      const auto& viaRules = rules->fightAi(42);
      CHECK(viaRules.my_w_focus.move[0] == Def::FightMove::ATTACK);
      CHECK(viaRules.my_w_focus.move[1] == Def::FightMove::PARRY);
      CHECK(viaRules.my_w_runto.move[0] == Def::FightMove::RUN);
      CHECK(viaRules.my_w_runto.move[1] == Def::FightMove::STRAFE);
      }
  }

  // 6. Fonts (mod .ttf + fonts.json + engine_font.json override, ASCII + UTF-8 Cyrillic)
  {
    const auto& ttf = Resources::font("MOD_TTF_FONT", Resources::FontType::Normal, 1.0f);
    CHECK(ttf.isUnicode());
    CHECK(ttf.pixelSize() == 20);
    CHECK(ttf.textSize("Hello").w > 0);
    CHECK(ttf.textSize("Привет Мир").w > 0);
    CHECK(ttf.lineCount(40, "Hello World Привет Мир") >= 2);

    const auto& ttfScaled = Resources::font("MOD_TTF_FONT", Resources::FontType::Normal, 1.5f);
    CHECK(ttfScaled.pixelSize() == 30);
    CHECK(ttfScaled.textSize("Привет").w > ttf.textSize("Привет").w);

    // Unsafe traversal, 0-byte/truncated TTF, and symlink-escape fonts rejected cleanly
    const auto& unsafeFont = Resources::font("UNSAFE_FONT", Resources::FontType::Normal, 1.0f);
    const auto& emptyTtf   = Resources::font("EMPTY_TTF", Resources::FontType::Normal, 1.0f);
    const auto& truncTtf   = Resources::font("TRUNC_TTF", Resources::FontType::Normal, 1.0f);
    const auto& symTtf     = Resources::font("SYMLINK_ESC_FONT", Resources::FontType::Normal, 1.0f);
    if(!Resources::isStandaloneMode()) {
      CHECK(unsafeFont.pixelSize() == 0);
      CHECK(emptyTtf.pixelSize() == 0);
      CHECK(truncTtf.pixelSize() == 0);
      CHECK(symTtf.pixelSize() == 0);
      } else {
      CHECK(unsafeFont.pixelSize() != 16 && unsafeFont.pixelSize() == 34);
      CHECK(emptyTtf.pixelSize() != 18 && emptyTtf.pixelSize() == 34);
      CHECK(truncTtf.pixelSize() != 18 && truncTtf.pixelSize() == 34);
      CHECK(symTtf.pixelSize() != 18 && symTtf.pixelSize() == 34);
      }

    if(Resources::isStandaloneMode()) {
      // Unmapped standalone font falls back to mod_b's overridden engine_font.json (height 34 instead of 29)
      const auto& utf8 = Resources::font("UNMAPPED_STANDALONE_FONT", Resources::FontType::Normal, 1.0f);
      CHECK(utf8.isUnicode());
      CHECK(utf8.pixelSize() == 34);
      CHECK(utf8.textSize("Привет").w > 0);
      } else {
      // CRITICAL G2 CONTRACT: missing Hi font must stay empty (`pixelSize() == 0`)
      const auto& missingHi = Resources::font("ORIGINAL_HI.tga", Resources::FontType::Hi, 3.f);
      CHECK(missingHi.pixelSize() == 0);
      CHECK(missingHi.textSize("A") == Tempest::Size(10, 0));

      // Overridden G2 stock font uses mod .ttf
      const auto& g2Ttf = Resources::font("FONT_OLD_10_WHITE.TGA", Resources::FontType::Normal, 1.0f);
      CHECK(g2Ttf.isUnicode() && g2Ttf.pixelSize() == 22);
      CHECK(g2Ttf.textSize("Привет").w > 0);

      // Unoverridden G2 stock font loads from baseFonts
      const auto& g2Stock = Resources::font("FONT_OLD_20_WHITE.TGA", Resources::FontType::Normal, 1.0f);
      CHECK(g2Stock.pixelSize() > 0);
      }
  }

  // 7. Video (GVIDEO2 without videoBase)
  {
    auto vid = Resources::loadVideo("MOD_INTRO.BIK");
    CHECK(vid != nullptr);
    if(vid != nullptr) {
      vid->verifyPayload();
      CHECK(vid->info().width == 16 && vid->info().height == 16 && vid->info().frames == 2);
      const auto f0 = vid->nextFrame();
      const auto f1 = vid->nextFrame();
      CHECK(f0.planes[0].size() == 16u * 16u && f0.planes[0][0] == 32u);
      CHECK(f1.planes[0].size() == 16u * 16u && f1.planes[0][0] == 72u);
      CHECK(f0.audio.size() == 1 && f0.audio[0].size() == 64);
      CHECK(f1.audio.size() == 1 && f1.audio[0].size() == 64);
      }
    auto aliased = Resources::loadVideo("MOD_ALIASED");
    CHECK(aliased != nullptr && aliased->info().frames == 2);
    Resources::videoFrameRead("MOD_INTRO.BIK");
    CHECK(Resources::loadVideo("../evil.gvideo") == nullptr);
    CHECK(Resources::loadVideo("SYMLINK_ESC.gvideo") == nullptr);
  }
  }

void testStandaloneMode(const fs::path& repoRoot, const fs::path& tmpRoot) {
  const fs::path root       = tmpRoot / "standalone_suite";
  const fs::path gameDir    = root / "standalone_game";
  const fs::path modsDir    = root / "mods";
  const fs::path modADir    = modsDir / "mod_a";
  const fs::path modBDir    = modsDir / "mod_b";
  const fs::path engineCore = repoRoot / "assets" / "engine-core";

  fs::remove_all(root);
  fs::create_directories(gameDir / "content" / "sounds");

  writeTextFile(gameDir / "mod.json", R"({
  "id": "assets_demo",
  "version": "1.0.0",
  "sdk_api": "^4.0",
  "kind": "game",
  "title": "Modkit Assets Demo",
  "game": {
    "entry_world": "MEADOW.ZEN",
    "start_waypoint": "WP_START"
  },
  "state_schema": 1
})");
  writeWav16(gameDir / "content" / "sounds" / "base_tone.wav", 330.0, 0.1, 44100, 1);

  writeModAFixture(modADir);
  // Lower-priority mod_a animation overrides:
  //  - S_CROSSPREC (overridden by mod_b/content/meshes/meshes.json)
  //  - S_STACKED_ADD (added by mod_a absent from base .MDS, then replaced by mod_b)
  //  - SKEL_BASE__S_CROSS_KEY (distinct skeletonKey overridden by mod_b under SCRIPT_STEM)
  writeSyntheticAnimJson(modADir / "content" / "animations" / "TESTHUM__S_CROSSPREC.json", "S_CROSSPREC", 15, 30.f, false);
  writeSyntheticAnimJson(modADir / "content" / "animations" / "TESTHUM__S_STACKED_ADD.json", "S_STACKED_ADD", 12, 30.f, false);
  writeSyntheticAnimJson(modADir / "content" / "animations" / "SKEL_BASE__S_CROSS_KEY.json", "S_CROSS_KEY", 32, 30.f, false);

  writeTextFile(modBDir / "mod.json",
                R"({"id":"mod_b","version":"1.0.0","sdk_api":"^4.0","dependencies":["mod_a"],"state_schema":1})");
  writeOverlayAssetFixture(repoRoot, modBDir, false);
  writeTextFile(modBDir / "content" / "music.d" / "03_road.json", R"({
    "themes": {
      "PATH_DAY_STD": {"file":"shared_theme.wav"},
      "PATH_NGT_STD": {"file":"theme_b.wav","vol":0,"transSubType":"IMMEDIATE"},
      "PATH_DAY_THR": {"file":"theme_b.wav"},
      "PATH_NGT_THR": {"file":"theme_b.wav"},
      "PATH_DAY_FGT": {"file":"theme_b.wav"},
      "PATH_NGT_FGT": {"file":"theme_b.wav"}
    },
    "areas": [{"world":"test.zen","tag":"path","min":[-50,0,20],"max":[50,100,70]}],
    "phraseEndsMs": {"shared_theme.wav":[1000],"theme_b.wav":[900]}
  })");
  // Same-file theme asset for StreamMusicProvider::playTheme {0, 0} fast-path verification
  writeSegmentedWav16(modBDir / "content" / "music" / "same_file_theme.wav", 44100u, 2u, {
    { 11025u,   0.0,     0 },
    { 33075u, 440.0, 20000 },
    });

  // Animation overrides in mod_b:
  // (a) Standalone glTF skinned model + clip override + adversarial paths via content/meshes/meshes.json
  //     AND explicit sourceClip selection+replacement on a skinned GLB mesh (HUMANS_GLB_TEST.glb)
  //     AND higher-priority meshes.json override winning over mod_a/content/animations/TESTHUM__S_CROSSPREC.json
  //     AND single-clip sourceClip rename hint ("Walk" -> "S_WALK_RENAME")
  writeSyntheticHumanoidSkinnedGlb(modBDir / "content" / "meshes" / "HUMANS_MOD.glb", "S_RUN", 4, 0.3f);
  writeSyntheticHumanoidSkinnedGlb(modBDir / "content" / "meshes" / "HUMANS_GLB_TEST.glb", "S_RUN", 4, 0.3f);
  writeSyntheticAnimOnlyGlb(modBDir / "content" / "meshes" / "override_s_run.glb", "IGNORED_SRC_NAME", 18, 1.4f);
  writeSyntheticAnimOnlyGlb(modBDir / "content" / "meshes" / "cross_prec_override.glb", "IGNORED_CROSS", 26, 1.0f);
  writeSyntheticAnimOnlyGlb(modBDir / "content" / "meshes" / "walk_single.glb", "Walk", 24, 1.1f);
  writeTextFile(modBDir / "content" / "meshes" / "meshes.json", R"({
  "HUMANS_MOD": {
    "glb": "HUMANS_MOD.glb",
    "animations": false,
    "overrides": {
      "S_RUN": "override_s_run.glb",
      "BAD_BS": "\\abs.glb",
      "BAD_WIN": "C:\\evil.glb",
      "BAD_MIXED": "a\\..\\evil.glb"
    }
  },
  "HUMANS_GLB_TEST": {
    "glb": "HUMANS_GLB_TEST.glb",
    "animations": false,
    "overrides": {
      "S_RUN": { "file": "walk_single.glb", "sourceClip": "Walk" }
    }
  },
  "TESTHUM": {
    "overrides": {
      "S_CROSSPREC": "cross_prec_override.glb",
      "S_WALK_RENAME": { "file": "walk_single.glb", "sourceClip": "Walk" }
    }
  }
})");

  // (b) Standalone .MDH / .MDS / .MAN skeleton clip replacement + proportional frame-event scaling
  //     + override-authored events (not double-scaled) + stacked add+replace + symlink escape + invalid fallback
  //     + global layer order across distinct scriptStem (SCRIPT_STEM) vs skeletonKey (SKEL_BASE)
  writeSyntheticMdhMdsMan(modBDir / "content" / "models");
  writeSyntheticAnimOnlyGlb(modBDir / "content" / "animations" / "TESTHUM__S_1HATTACK.glb", "S_1HATTACK", 30, 1.5f);
  writeSyntheticAnimOnlyGlb(modBDir / "content" / "animations" / "TESTHUM__S_2HATTACK.glb", "S_2HATTACK", 20, 1.2f);
  writeSyntheticAnimJson(modBDir / "content" / "animations" / "TESTHUM__S_AUTHORED_EV.json", "S_AUTHORED_EV", 40, 30.f, true);
  writeSyntheticAnimJson(modBDir / "content" / "animations" / "TESTHUM__S_STACKED_ADD.json", "S_STACKED_ADD", 22, 30.f, true);
  writeSyntheticAnimJson(modBDir / "content" / "animations" / "SCRIPT_STEM__S_CROSS_KEY.json", "S_CROSS_KEY", 16, 30.f, true);
  const fs::path outsideAnim = root / "outside_symlink_targets" / "outside_anim.glb";
  writeSyntheticAnimOnlyGlb(outsideAnim, "S_SYMLINK_ESC", 24, 1.3f);
  (void)tryCreateSymlink(outsideAnim, modBDir / "content" / "animations" / "TESTHUM__S_SYMLINK_ESC.glb");
  const char brokenGlb[] = "NOT_A_VALID_GLB";
  writeTextFile(modBDir / "content" / "animations" / "TESTHUM__S_KEEP.glb", brokenGlb);

  // (c) AnimRetarget bounds regression: negative timestamps & excessive duration rejected cleanly
  {
    const fs::path negTimeGlb = root / "anim_bounds" / "neg_time.glb";
    const fs::path hugeDurGlb = root / "anim_bounds" / "huge_dur.glb";
    writeSyntheticCustomTimesGlb(negTimeGlb, "NEG_CLIP", {-5.0f, -1.0f});
    writeSyntheticCustomTimesGlb(hugeDurGlb, "HUGE_CLIP", {0.0f, 10000.0f});

    bool negRejected = false;
    try { (void)AnimRetarget::loadLibraryGlb(negTimeGlb); } catch(const std::exception&) { negRejected = true; }
    CHECK(negRejected);

    bool durRejected = false;
    try { (void)AnimRetarget::loadLibraryGlb(hugeDurGlb); } catch(const std::exception&) { durRejected = true; }
    CHECK(durRejected);
  }

  testStreamMusicProvider(modADir / "content" / "music" / "theme_a.ogg",
                          modBDir / "content" / "music" / "shared_theme.wav",
                          modBDir / "content" / "music" / "theme_b.wav",
                          root / "wav_bounds_scratch");

  setEnvVar("JIVAT_BASE", nullptr);
  setEnvVar("JIVAT_CONTENT", nullptr);
  setEnvVar("JIVAT_MODS", nullptr);
  setEnvVar("JIVAT_GAME", nullptr);
  setEnvVar("JIVAT_ENGINE_CORE", nullptr);

  const std::string gameArg = gameDir.string();
  const std::string modsArg = modsDir.string();
  const std::string coreArg = engineCore.string();
  const char* argv[] = {
    "gothic-modkit-assets-contract",
    "--game", gameArg.c_str(),
    "--mods", modsArg.c_str(),
    "--engine-core", coreArg.c_str(),
    "-nomenu",
    "-nointro",
    };

  CommandLine cmd(int(sizeof(argv) / sizeof(argv[0])), argv);
  CHECK(cmd.isStandaloneGame());
  CHECK(cmd.rootPath().empty());

  Resources resources;
  Gothic gothic;
  gothic.setupGlobalScripts();

  CHECK(gothic.isStandaloneGame());
  CHECK(Resources::isStandaloneMode());

  auto rules = gothic.createStandaloneRules();
  verifyLoadedOverlayDefinitions(gothic, rules.get(), modADir, modBDir, false);

  // Verify standalone glTF clip override via meshes.json + adversarial path rejection
  {
    const Skeleton* sk = Resources::loadSkeleton("HUMANS_MOD.GLB");
    CHECK(sk != nullptr);
    if(sk != nullptr) {
      const auto* runSeq = sk->sequence("S_RUN");
      CHECK(runSeq != nullptr);
      if(runSeq != nullptr && runSeq->data != nullptr)
        CHECK(runSeq->data->numFrames == 18u);
      CHECK(sk->sequence("BAD_BS") == nullptr);
      CHECK(sk->sequence("BAD_WIN") == nullptr);
      CHECK(sk->sequence("BAD_MIXED") == nullptr);
      }

    // Codex P2: GLB mesh explicit sourceClip ("Walk") selection & replacement onto "S_RUN" without leaving "Walk" unrenamed
    CHECK(Resources::loadMesh("HUMANS_GLB_TEST.GLB") != nullptr);
    const Skeleton* skGlb = Resources::loadSkeleton("HUMANS_GLB_TEST.GLB");
    CHECK(skGlb != nullptr);
    if(skGlb != nullptr) {
      const auto* runSeq = skGlb->sequence("S_RUN");
      CHECK(runSeq != nullptr && runSeq->data != nullptr && runSeq->data->numFrames == 24u);
      CHECK(skGlb->sequence("Walk") == nullptr);
      CHECK(skGlb->sequence("WALK") == nullptr);
      }
  }

  // Verify standalone .MDH/.MDS/.MAN clip replacement + proportional event scaling + malformed fallback
  {
    const Animation* anim = Resources::loadAnimation("TESTHUM.MDS");
    CHECK(anim != nullptr);
    if(anim != nullptr) {
      const auto* atk = anim->sequence("S_1HATTACK");
      CHECK(atk != nullptr);
      if(atk != nullptr && atk->data != nullptr) {
        CHECK(atk->data->numFrames == 30u);
        CHECK(atk->layer == 1u);
        CHECK(atk->animCls == Animation::Transition); // COMBO_WINDOW sets Transition
        CHECK(bool(atk->flags & asset::AnimationFlags::MOVE));
        // Scale factor: 30 / 10 = 3.0 -> sfx frame 5 -> ~15, pfx frame 4 -> ~12, HIT_END 6 -> ~18, PARRY [2,8] -> [6,24], COMBO [5,9] -> [15,27]
        CHECK(atk->data->sfx.size() == 1 && atk->data->sfx[0].frame == 15);
        CHECK(atk->data->pfx.size() == 1 && atk->data->pfx[0].frame == 12);
        CHECK(!atk->data->defHitEnd.empty());
        CHECK(!atk->data->defParFrame.empty());
        CHECK(!atk->data->defWindow.empty());
        // Verify scaled event times stay within total clip duration
        const uint64_t clipDurMs = uint64_t(std::ceil(atk->totalTime())) + 50u;
        for(uint64_t t : atk->data->defHitEnd)
          CHECK(t <= clipDurMs);
        }
      const auto* atk2 = anim->sequence("S_2HATTACK");
      CHECK(atk2 != nullptr);
      if(atk2 != nullptr && atk2->data != nullptr) {
        CHECK(atk2->data->numFrames == 20u);
        CHECK(atk2->layer == 2u);
        CHECK(atk2->next == "S_KEEP");
        CHECK(bool(atk2->flags & asset::AnimationFlags::MOVE));
        CHECK(atk2->data->sfx.size() == 1 && atk2->data->sfx[0].frame == 6); // 3 * (20/10) = 6
        }
      // Malformed TESTHUM__S_KEEP.glb must fall back gracefully to base 8-frame S_KEEP clip
      const auto* keep = anim->sequence("S_KEEP");
      CHECK(keep != nullptr && keep->data != nullptr && keep->data->numFrames == 8u);

      // Cross-mod precedence: mod_b/content/meshes/meshes.json (26 frames) wins over mod_a/content/animations/TESTHUM__S_CROSSPREC.json (15 frames)
      const auto* crossPrec = anim->sequence("S_CROSSPREC");
      CHECK(crossPrec != nullptr && crossPrec->data != nullptr && crossPrec->data->numFrames == 26u);

      // Override-authored events on 40-frame S_AUTHORED_EV (vs 10-frame base .MDS) must NOT be double-scaled
      const auto* authoredEv = anim->sequence("S_AUTHORED_EV");
      CHECK(authoredEv != nullptr && authoredEv->data != nullptr);
      if(authoredEv != nullptr && authoredEv->data != nullptr) {
        CHECK(authoredEv->data->numFrames == 40u);
        auto findEventFrames = [&](asset::MdsEventType type) -> std::vector<int32_t> {
          for(const auto& ev : authoredEv->data->events) {
            if(ev.type == type)
              return ev.frames;
            }
          return {};
          };
        CHECK(findEventFrames(asset::MdsEventType::OPTIMAL_FRAME) == (std::vector<int32_t>{12}));
        CHECK(findEventFrames(asset::MdsEventType::HIT_END) == (std::vector<int32_t>{12, 24}));
        CHECK(findEventFrames(asset::MdsEventType::PARRY_FRAME) == (std::vector<int32_t>{6, 18}));
        CHECK(findEventFrames(asset::MdsEventType::COMBO_WINDOW) == (std::vector<int32_t>{20, 35}));
        }

      // Symlink pointing outside mod root in content/animations/ must be rejected, preserving 10-frame base clip
      const auto* symEsc = anim->sequence("S_SYMLINK_ESC");
      CHECK(symEsc != nullptr && symEsc->data != nullptr && symEsc->data->numFrames == 10u);

      // Codex #2095: stacked added+replaced MDS clip (mod_a adds S_STACKED_ADD 12f, mod_b replaces with 22f) -> zero OOB, mod_b wins
      const auto* stacked = anim->sequence("S_STACKED_ADD");
      CHECK(stacked != nullptr && stacked->data != nullptr && stacked->data->numFrames == 22u);

      // Codex #2095: sourceClip single-clip rename hint ("Walk" -> "S_WALK_RENAME", 24f)
      const auto* walkRenamed = anim->sequence("S_WALK_RENAME");
      CHECK(walkRenamed != nullptr && walkRenamed->data != nullptr && walkRenamed->data->numFrames == 24u);
      }

    // Codex P2: global layer order across distinct scriptStem (SCRIPT_STEM, mod_b 16f) vs skeletonKey (SKEL_BASE, mod_a 32f)
    const Animation* stemAnim = Resources::loadAnimation("SCRIPT_STEM.MDS");
    CHECK(stemAnim != nullptr);
    if(stemAnim != nullptr) {
      const auto* crossKey = stemAnim->sequence("S_CROSS_KEY");
      CHECK(crossKey != nullptr && crossKey->data != nullptr && crossKey->data->numFrames == 16u);
      }
  }

  // Codex P2: StreamMusicProvider::playTheme normalized loop-bounds fast-path ({0, 0} bounds across two themes on same file)
  {
    Def::MusicTheme themeA{};
    themeA.file         = "same_file_theme.wav";
    themeA.vol          = 1.0f;
    themeA.loop         = 1;
    themeA.transtype    = Def::MusicTransitionEffect::NONE;
    themeA.transsubtype = Def::MusicTransitionType::IMMEDIATE;

    Def::MusicTheme themeB = themeA;
    themeB.vol             = 0.4f;

    StreamMusicProvider themeProv(44100u, 2u);
    std::vector<int16_t> buf(4096u * 2u, 0);
    auto peakInChunk = [&](size_t frames) {
      themeProv.renderSound(buf.data(), frames);
      int32_t peak = 0;
      for(size_t i = 0; i < frames * 2u; ++i)
        peak = std::max<int32_t>(peak, std::abs(int32_t(buf[i])));
      return peak;
      };

    themeProv.playTheme(themeA, GameMusic::Day, 0u, 0u);
    bool started = false;
    for(int attempt = 0; attempt < 200; ++attempt) {
      if(peakInChunk(512u) > 0) {
        started = true;
        break;
        }
      std::this_thread::sleep_for(std::chrono::milliseconds(5));
      }
    CHECK(started);

    // Advance past 250 ms silent head into 250..1000 ms (amp 20000) body
    int32_t peakHigh = 0;
    for(int c = 0; c < 4; ++c)
      peakHigh = peakInChunk(4096u);
    CHECK(peakHigh >= 17000);

    // Switch to themeB (same file, {0, 0} bounds, vol=0.4f): must update volume in-place without restarting to frame 0
    themeProv.playTheme(themeB, GameMusic::Day, 0u, 0u);
    bool updatedInPlace = false;
    int32_t switchedPeak = 0;
    for(int attempt = 0; attempt < 200; ++attempt) {
      switchedPeak = peakInChunk(512u);
      if(switchedPeak >= 6500 && switchedPeak <= 9500) {
        updatedInPlace = true;
        break;
        }
      std::this_thread::sleep_for(std::chrono::milliseconds(5));
      }
    CHECK(updatedInPlace);
    const int32_t sustainPeak = peakInChunk(4096u);
    CHECK(sustainPeak >= 6500 && sustainPeak <= 9500);

    // At 44.1 kHz a quiet night track must wait for the 1 s daytime cadence.
    const auto& defs = Gothic::musicDef();
    CHECK(defs.areas().size()==1u && defs.areas().front().tag=="PATH" && defs.areas().front().world=="TEST.ZEN");
    const auto* day = defs["PATH_DAY_STD"];
    const auto* night = defs["PATH_NGT_STD"];
    CHECK(day!=nullptr && night!=nullptr);
    if(day==nullptr || night==nullptr)
      return;
    StreamMusicProvider path(44100u, 2u);
    path.playTheme(*day, GameMusic::Day);
    auto audible = [&]() {
      path.renderSound(buf.data(),441u);
      return std::any_of(buf.begin(),buf.begin()+882,[](int16_t v) { return v!=0; });
      };
    for(int attempt=0; attempt<200 && !audible(); ++attempt)
      std::this_thread::sleep_for(std::chrono::milliseconds(5));
    path.playTheme(*night, GameMusic::Ngt);
    for(int i=0; i<98; ++i) {
      CHECK(audible());
      if(i<15)
        std::this_thread::sleep_for(std::chrono::milliseconds(4));
      }
    bool quiet = false;
    for(int i=0; i<10 && !quiet; ++i)
      quiet = !audible();
    CHECK(quiet);
  }

  std::cout << "PASS: Standalone mode (zero G2 files: SFX, music, VFX, particles, cameras, FightAi, fonts, video, anim overrides)\n";
  }

// Codex #2095: low-priority data-only mod_a (no content/ dir) vs high-priority content-only mod_b (no data/ dir)
// via Resources::packageDirs() across SoundDefinitions, MusicDefinitions, CameraDefinitions, and FightAi.
void testPackageDirsDataVsContent(const fs::path& repoRoot, const fs::path& tmpRoot) {
  const fs::path root       = tmpRoot / "pkg_dirs_data_vs_content";
  const fs::path gameDir    = root / "game";
  const fs::path modsDir    = root / "mods";
  const fs::path modADir    = modsDir / "data_only_mod_a";
  const fs::path modBDir    = modsDir / "content_only_mod_b";
  const fs::path engineCore = repoRoot / "assets" / "engine-core";

  fs::remove_all(root);
  fs::create_directories(gameDir / "data");
  writeTextFile(gameDir / "mod.json", R"({
  "id": "pkg_prec_game",
  "version": "1.0.0",
  "sdk_api": "^4.0",
  "kind": "game",
  "title": "PackageDirs Precedence Test",
  "game": { "entry_world": "MEADOW.ZEN", "start_waypoint": "WP_START" },
  "state_schema": 1
})");

  // mod_a: data/ ONLY, zero content/ directory
  writeTextFile(modADir / "mod.json",
                R"({"id":"data_only_mod_a","version":"1.0.0","sdk_api":"^4.0","state_schema":1})");
  writeTextFile(modADir / "data" / "sfx.json", R"({
  "SFX_PKG_PREC": { "file": "mod_b_tone.wav", "vol": 40 }
})");
  writeTextFile(modADir / "data" / "music.json", R"({
  "MUS_PKG_PREC": { "file": "mod_b_theme.wav", "vol": 0.25 }
})");
  writeTextFile(modADir / "data" / "cameras.json", R"({
  "CAMMODDIALOG": { "bestRange": 2.0, "minRange": 1.0, "maxRange": 4.0, "targetOffsetY": 110.0 }
})");
  writeTextFile(modADir / "data" / "fight_ai.json", R"({
  "tactics": {
    "77": { "my_w_focus": ["NONE", "NONE"], "my_w_runto": ["NONE"] }
  }
})");
  CHECK(!fs::exists(modADir / "content"));

  // mod_b: content/ ONLY, depends on data_only_mod_a, zero data/ directory
  writeTextFile(modBDir / "mod.json",
                R"({"id":"content_only_mod_b","version":"1.0.0","sdk_api":"^4.0","dependencies":["data_only_mod_a"],"state_schema":1})");
  writeWav16(modBDir / "content" / "sounds" / "mod_b_tone.wav", 440.0, 0.1, 44100, 1);
  writeTextFile(modBDir / "content" / "sfx.d" / "01_pkg.json", R"({
  "SFX_PKG_PREC": { "file": "mod_b_tone.wav", "vol": 115 }
})");
  writeWav16(modBDir / "content" / "music" / "mod_b_theme.wav", 660.0, 0.2, 44100, 2);
  writeTextFile(modBDir / "content" / "music.d" / "01_pkg.json", R"({
  "MUS_PKG_PREC": { "file": "mod_b_theme.wav", "vol": 0.95 }
})");
  writeTextFile(modBDir / "content" / "cameras.json", R"({
  "CAMMODDIALOG": { "bestRange": 5.5, "minRange": 2.5, "maxRange": 8.5, "targetOffsetY": 175.0 }
})");
  writeTextFile(modBDir / "content" / "fight_ai.json", R"({
  "tactics": {
    "77": { "my_w_focus": ["ATTACK", "PARRY"], "my_w_runto": ["RUN", "STRAFE"] }
  }
})");
  CHECK(!fs::exists(modBDir / "data"));

  setEnvVar("JIVAT_BASE", nullptr);
  setEnvVar("JIVAT_CONTENT", nullptr);
  setEnvVar("JIVAT_MODS", nullptr);
  setEnvVar("JIVAT_GAME", nullptr);
  setEnvVar("JIVAT_ENGINE_CORE", nullptr);

  const std::string gameArg = gameDir.string();
  const std::string modsArg = modsDir.string();
  const std::string coreArg = engineCore.string();
  const char* argv[] = {
    "gothic-modkit-assets-contract",
    "--game", gameArg.c_str(),
    "--mods", modsArg.c_str(),
    "--engine-core", coreArg.c_str(),
    "-nomenu",
    "-nointro",
    };

  CommandLine cmd(int(sizeof(argv) / sizeof(argv[0])), argv);
  Resources resources;
  Gothic gothic;
  gothic.setupGlobalScripts();
  auto rules = gothic.createStandaloneRules();

  // Verify Resources::packageDirs() places data-only mod_a before content-only mod_b
  const auto& pkgs = Resources::packageDirs();
  size_t idxA = size_t(-1), idxB = size_t(-1);
  for(size_t i = 0; i < pkgs.size(); ++i) {
    std::error_code ec;
    if(fs::equivalent(pkgs[i], modADir, ec))
      idxA = i;
    else if(fs::equivalent(pkgs[i], modBDir, ec))
      idxB = i;
    }
  CHECK(idxA != size_t(-1) && idxB != size_t(-1) && idxA < idxB);

  // Content-only mod_b must win over data-only mod_a in ALL 4 domains
  CHECK(Gothic::sfx()["SFX_PKG_PREC"].vol == 115);
  const auto* mus = Gothic::musicDef()["MUS_PKG_PREC"];
  CHECK(mus != nullptr && std::fabs(mus->vol - 0.95f) < 1e-4f);
  CHECK(std::fabs(Gothic::cameraDef().dialogCam().best_range - 5.5f) < 1e-4f);
  CHECK(std::fabs(Gothic::cameraDef().dialogCam().target_offset_y - 175.f) < 1e-4f);
  CHECK(Gothic::fai()[77].my_w_focus.move[0] == Def::FightMove::ATTACK);
  CHECK(Gothic::fai()[77].my_w_focus.move[1] == Def::FightMove::PARRY);
  CHECK(rules != nullptr && rules->fightAi(77).my_w_focus.move[0] == Def::FightMove::ATTACK);

  std::cout << "PASS: Resources::packageDirs() precedence (data-only mod_a < content-only mod_b across SFX/music/cameras/FightAi)\n";
  }

void testAshvaleOverlayMode(const fs::path& repoRoot, const fs::path& tmpRoot) {
  const fs::path ashvaleDir = repoRoot / "mods" / "examples" / "ashvale_demo";
  const fs::path engineCore = repoRoot / "assets" / "engine-core";
  const fs::path modsDir    = tmpRoot / "ashvale_overlay_mods";
  const fs::path modADir    = modsDir / "mod_a";
  const fs::path modBDir    = modsDir / "ashvale_asset_overlay";

  fs::remove_all(modsDir);
  writeModAFixture(modADir);

  writeTextFile(modBDir / "mod.json",
                R"({"id":"ashvale_asset_overlay","version":"1.0.0","sdk_api":"^4.0","dependencies":["mod_a"],"state_schema":1})");
  writeOverlayAssetFixture(repoRoot, modBDir, false);

  setEnvVar("JIVAT_BASE", nullptr);
  setEnvVar("JIVAT_CONTENT", nullptr);
  setEnvVar("JIVAT_MODS", nullptr);
  setEnvVar("JIVAT_GAME", nullptr);
  setEnvVar("JIVAT_ENGINE_CORE", nullptr);

  const std::string gameArg = ashvaleDir.string();
  const std::string modsArg = modsDir.string();
  const std::string coreArg = engineCore.string();
  const char* argv[] = {
    "gothic-modkit-assets-contract",
    "--game", gameArg.c_str(),
    "--mods", modsArg.c_str(),
    "--engine-core", coreArg.c_str(),
    "-nomenu",
    "-nointro",
    };

  CommandLine cmd(int(sizeof(argv) / sizeof(argv[0])), argv);
  CHECK(cmd.isStandaloneGame());
  CHECK(cmd.rootPath().empty());

  Resources resources;
  Gothic gothic;
  gothic.setupGlobalScripts();

  CHECK(gothic.isStandaloneGame());
  CHECK(gothic.standaloneGameManifest() != nullptr && gothic.standaloneGameManifest()->id == "ashvale_demo");
  CHECK(Resources::isStandaloneMode());

  auto rules = gothic.createStandaloneRules();
  verifyLoadedOverlayDefinitions(gothic, rules.get(), modADir, modBDir, false);

  std::cout << "PASS: Live ashvale_demo + temp overlay mod (0 G2 files)\n";
  }

void testG2OverlayMode(const fs::path& repoRoot, const fs::path& tmpRoot, const fs::path& g2Arg) {
  const fs::path modsDir = tmpRoot / "g2_overlay_mods";
  const fs::path modADir = modsDir / "mod_a";
  const fs::path modBDir = modsDir / "g2_asset_overlay";

  fs::remove_all(modsDir);
  writeModAFixture(modADir);

  writeTextFile(modBDir / "mod.json",
                R"({"id":"g2_asset_overlay","version":"1.0.0","sdk_api":"^4.0","dependencies":["mod_a"],"state_schema":1})");
  writeOverlayAssetFixture(repoRoot, modBDir, true);

  // Override G2 HUMANS.MDS clip T_JUMPB with a 28-frame glTF clip (base G2 T_JUMPB is 14 frames -> 2x event scale)
  writeSyntheticAnimOnlyGlb(modBDir / "content" / "animations" / "HUMANS__T_JUMPB.glb", "T_JUMPB", 28, 1.1f);

  fs::path gothicDir = g2Arg;
  if(fs::is_regular_file(g2Arg / "base.json")) {
    setEnvVar("JIVAT_BASE", g2Arg.string().c_str());
    if(const char* envG2 = std::getenv("GOTHIC_DIR"); envG2 != nullptr && *envG2 != '\0')
      gothicDir = fs::path(envG2);
    } else {
    setEnvVar("JIVAT_BASE", nullptr);
    }
  setEnvVar("JIVAT_CONTENT", nullptr);
  setEnvVar("JIVAT_MODS", nullptr);
  setEnvVar("JIVAT_GAME", nullptr);
  setEnvVar("JIVAT_ENGINE_CORE", nullptr);

  const std::string g2Str   = gothicDir.string();
  const std::string modsStr = modsDir.string();
  const char* argv[] = {
    "gothic-modkit-assets-contract",
    "-g", g2Str.c_str(),
    "--mods", modsStr.c_str(),
    "-nomenu",
    "-nointro",
    };

  fs::path g2BaseDir;
  {
    CommandLine cmd(int(sizeof(argv) / sizeof(argv[0])), argv);
    CHECK(!cmd.isStandaloneGame());

    Resources resources;
    Gothic gothic;
    gothic.setupGlobalScripts();

    CHECK(!gothic.isStandaloneGame());
    CHECK(!Resources::isStandaloneMode());

    verifyLoadedOverlayDefinitions(gothic, nullptr, modADir, modBDir, true);

    // Verify G2 HUMANS.MDS T_JUMPB clip replacement + event scaling while keeping stock clips intact
    {
      const Animation* humans = Resources::loadAnimation("HUMANS.MDS");
      CHECK(humans != nullptr);
      if(humans != nullptr) {
        const auto* jumpB = humans->sequence("T_JUMPB");
        CHECK(jumpB != nullptr && jumpB->data != nullptr);
        if(jumpB != nullptr && jumpB->data != nullptr)
          CHECK(jumpB->data->numFrames == 28u);
        const auto* runS = humans->sequence("S_RUN");
        CHECK(runS != nullptr && runS->data != nullptr && runS->data->numFrames > 1u);
        }
    }

    g2BaseDir = Resources::baseDir();
    std::cout << "PASS: G2 BaseStore + mod overlay (ORIGINAL_HI.tga empty preserved, MusicData v2, SFX/VFX/camera/FightAi/font/video/HUMANS.MDS)\n";
  }

  // Codex #2095: StreamMusicProvider::prepareTheme applies imported MusicData::Track loopStartMs/loopEndMs
  // when MusicDefinitions theme loop bounds are {0, 0}, while explicit non-zero theme bounds still override.
  if(!g2BaseDir.empty() && fs::is_directory(g2BaseDir / "music")) {
    const fs::path srcBase = g2BaseDir;
    const fs::path clonedBase = srcBase.parent_path() / "gothic_modkit_loop_base_tmp";
    struct ClonedBaseGuard {
      fs::path dir;
      ~ClonedBaseGuard() { std::error_code ec; fs::remove_all(dir, ec); }
      } guard{clonedBase};
    fs::remove_all(clonedBase);
    fs::create_directories(clonedBase / "music");

    for(const auto& entry : fs::recursive_directory_iterator(srcBase)) {
      const auto rel = entry.path().lexically_relative(srcBase);
      if(rel == "base.json" || rel == "base-files.json" || rel == fs::path("music") / "music.json")
        continue;
      const auto dst = clonedBase / rel;
      std::error_code ec;
      if(entry.is_directory(ec)) {
        fs::create_directories(dst, ec);
        } else {
        fs::create_directories(dst.parent_path(), ec);
        fs::create_hard_link(entry.path(), dst, ec);
        if(ec) {
          ec.clear();
          fs::copy_file(entry.path(), dst, fs::copy_options::overwrite_existing, ec);
          }
        }
      }

    const fs::path tmpWav = tmpRoot / "imp_loop_track.wav";
    // 1.0 s WAV @ 44100 Hz stereo:
    //   0..150 ms   (6615 fr):  marker tone amp 2000
    //   150..350 ms (8820 fr):  loud tone amp 16000  <-- track.loopStartMs=150..loopEndMs=350
    //   350..600 ms (11025 fr): SILENCE amp 0
    //   600..850 ms (11025 fr): loud tone amp 16000  <-- explicit override 600..850
    //   850..1000ms (6615 fr):  SILENCE amp 0
    writeSegmentedWav16(tmpWav, 44100u, 2u, {
      { 6615u,  330.0,  2000 },
      { 8820u,  440.0, 16000 },
      { 11025u,   0.0,     0 },
      { 11025u, 880.0, 16000 },
      { 6615u,    0.0,     0 },
      });

    std::ifstream wavIn(tmpWav, std::ios::binary);
    const std::string wavBytes{std::istreambuf_iterator<char>(wavIn), std::istreambuf_iterator<char>()};
    Sha256 digest;
    digest.update(wavBytes.data(), wavBytes.size());
    const std::string sha = digest.finish();
    const std::string relPayload = sha.substr(0, 2) + "/" + sha + ".wav";
    const fs::path dstPayload = clonedBase / "music" / relPayload;
    fs::create_directories(dstPayload.parent_path());
    fs::copy_file(tmpWav, dstPayload, fs::copy_options::overwrite_existing);

    std::ifstream idxIn(srcBase / "music" / "music.json", std::ios::binary);
    std::string idxText{std::istreambuf_iterator<char>(idxIn), std::istreambuf_iterator<char>()};
    const auto tracksPos = idxText.find("\"tracks\":{");
    CHECK(tracksPos != std::string::npos);
    if(tracksPos != std::string::npos) {
      const std::string injected =
          "\"IMP_LOOP_TEST.SGT\":{\"file\":\"" + relPayload + "\",\"sha256\":\"" + sha + "\","
          "\"size\":" + std::to_string(wavBytes.size()) + ","
          "\"sampleRate\":44100,\"channels\":2,\"durationMs\":1000,"
          "\"loopStartMs\":150,\"loopEndMs\":350,\"origin\":\"archive\","
          "\"path\":\"MUSIC\\\\IMP_LOOP_TEST.SGT\",\"archive\":\"GOTHIC.VDF\","
          "\"sourceSize\":" + std::to_string(wavBytes.size()) + ","
          "\"sourceSha256\":\"" + sha + "\",\"failure\":null},";
      idxText.insert(tracksPos + 10u, injected);
      writeTextFile(clonedBase / "music" / "music.json", idxText);

      // Update cloned base-files.json and base.json manifest metadata in-place (zero 4 GB copy)
      {
        Sha256 idxHash;
        idxHash.update(idxText.data(), idxText.size());
        const std::string idxSha = idxHash.finish();

        std::ifstream bfIn(srcBase / "base-files.json", std::ios::binary);
        std::string bfText{std::istreambuf_iterator<char>(bfIn), std::istreambuf_iterator<char>()};
        rapidjson::Document bfDoc;
        bfDoc.Parse(bfText.data(), bfText.size());
        CHECK(!bfDoc.HasParseError() && bfDoc.IsObject() && bfDoc.HasMember("files") && bfDoc["files"].IsArray());
        for(auto& row : bfDoc["files"].GetArray()) {
          if(row.HasMember("path") && std::string_view(row["path"].GetString()) == "music/music.json") {
            row["size"].SetUint64(uint64_t(idxText.size()));
            row["sha256"].SetString(idxSha.c_str(), rapidjson::SizeType(idxSha.size()), bfDoc.GetAllocator());
            }
          }
        {
          rapidjson::Value added(rapidjson::kObjectType);
          const std::string rel = "music/" + relPayload;
          added.AddMember("path", rapidjson::Value(rel.c_str(), bfDoc.GetAllocator()), bfDoc.GetAllocator());
          added.AddMember("size", rapidjson::Value(uint64_t(wavBytes.size())), bfDoc.GetAllocator());
          added.AddMember("sha256", rapidjson::Value(sha.c_str(), bfDoc.GetAllocator()), bfDoc.GetAllocator());
          bfDoc["files"].PushBack(added, bfDoc.GetAllocator());
        }
        std::sort(bfDoc["files"].Begin(), bfDoc["files"].End(),
                  [](const rapidjson::Value& a, const rapidjson::Value& b) {
                    return std::string_view(a["path"].GetString(), a["path"].GetStringLength()) <
                           std::string_view(b["path"].GetString(), b["path"].GetStringLength());
                  });
        rapidjson::StringBuffer bfBuf;
        rapidjson::Writer<rapidjson::StringBuffer> bfWriter(bfBuf);
        bfDoc.Accept(bfWriter);
        const std::string_view bfOut(bfBuf.GetString(), bfBuf.GetSize());
        writeTextFile(clonedBase / "base-files.json", bfOut);

        Sha256 bfHash;
        bfHash.update(bfOut.data(), bfOut.size());
        const std::string bfSha = bfHash.finish();

        std::ifstream bIn(srcBase / "base.json", std::ios::binary);
        std::string bText{std::istreambuf_iterator<char>(bIn), std::istreambuf_iterator<char>()};
        rapidjson::Document bDoc;
        bDoc.Parse(bText.data(), bText.size());
        CHECK(!bDoc.HasParseError() && bDoc.IsObject() && bDoc.HasMember("manifest") && bDoc["manifest"].IsObject());
        bDoc["manifest"]["size"].SetUint64(uint64_t(bfOut.size()));
        bDoc["manifest"]["sha256"].SetString(bfSha.c_str(), rapidjson::SizeType(bfSha.size()), bDoc.GetAllocator());
        rapidjson::StringBuffer bBuf;
        rapidjson::Writer<rapidjson::StringBuffer> bWriter(bBuf);
        bDoc.Accept(bWriter);
        writeTextFile(clonedBase / "base.json", std::string_view(bBuf.GetString(), bBuf.GetSize()));
      }

      const fs::path loopCacheDir = tmpRoot / "loop_base_cache";
      fs::remove_all(loopCacheDir);
      fs::create_directories(loopCacheDir);
      const char* prevBaseCacheEnv = std::getenv("JIVAT_BASE_CACHE");
      const std::string prevBaseCache = prevBaseCacheEnv != nullptr ? std::string(prevBaseCacheEnv) : std::string();
      struct EnvRestoreGuard {
        bool hadCache;
        std::string cacheVal;
        ~EnvRestoreGuard() {
          setEnvVar("JIVAT_BASE", nullptr);
          setEnvVar("JIVAT_BASE_CACHE", hadCache ? cacheVal.c_str() : nullptr);
          }
        } envGuard{prevBaseCacheEnv != nullptr, prevBaseCache};

      setEnvVar("JIVAT_BASE_CACHE", loopCacheDir.string().c_str());
      setEnvVar("JIVAT_BASE", clonedBase.string().c_str());
      setEnvVar("JIVAT_CONTENT", nullptr);
      setEnvVar("JIVAT_MODS", nullptr);

      const char* loopArgv[] = {"gothic-modkit-assets-contract", "-g", g2Str.c_str(), "-nomenu", "-nointro"};
      CommandLine loopCmd(int(sizeof(loopArgv) / sizeof(loopArgv[0])), loopArgv);
      Resources loopResources;
      Gothic    loopGothic;

      uint32_t outStart = 0, outEnd = 0;
      std::string resolvedSrc;
      const fs::path resolved = Resources::resolveMusicAsset("IMP_LOOP_TEST.SGT", &resolvedSrc, &outStart, &outEnd);
      CHECK(!resolved.empty() && outStart == 150u && outEnd == 350u);

      Def::MusicTheme theme{};
      theme.file         = "IMP_LOOP_TEST.SGT";
      theme.vol          = 1.0f;
      theme.loop         = 1;
      theme.transtype    = Def::MusicTransitionEffect::NONE;
      theme.transsubtype = Def::MusicTransitionType::IMMEDIATE;

      auto waitForAudioStart = [](StreamMusicProvider& prov, std::vector<int16_t>& buf) {
        for(int attempt = 0; attempt < 200; ++attempt) {
          prov.renderSound(buf.data(), 512u);
          for(size_t i = 0; i < 1024u; ++i) {
            if(buf[i] != 0)
              return true;
            }
          std::this_thread::sleep_for(std::chrono::milliseconds(5));
          }
        return false;
        };

      StreamMusicProvider provider(44100u, 2u);
      std::vector<int16_t> chunk(4096u * 2u, 0);

      // Case A: theme bounds {0, 0} -> falls back to MusicData::Track 150..350 ms; zero silent windows over ~1.1 s.
      provider.playTheme(theme, GameMusic::Day, 0u, 0u);
      CHECK(waitForAudioStart(provider, chunk));
      int silentWindowsCaseA = 0;
      for(int w = 0; w < 12; ++w) {
        provider.renderSound(chunk.data(), 4096u);
        int32_t peak = 0;
        for(int16_t s : chunk)
          peak = std::max(peak, std::abs(int32_t(s)));
        if(peak == 0)
          ++silentWindowsCaseA;
        }
      CHECK(silentWindowsCaseA == 0);

      // Case B: stop & reload with explicit non-zero theme bounds {600, 850}.
      // Must observe the 350..600 ms silent gap (>= 1 silent window), then loop cleanly inside 600..850 ms (0 silent tail windows).
      provider.stopTheme();
      provider.renderSound(chunk.data(), 512u);
      provider.playTheme(theme, GameMusic::Day, 600u, 850u);
      CHECK(waitForAudioStart(provider, chunk));
      int silentWindowsGap = 0;
      for(int w = 0; w < 9; ++w) {
        provider.renderSound(chunk.data(), 4096u);
        int32_t peak = 0;
        for(int16_t s : chunk)
          peak = std::max(peak, std::abs(int32_t(s)));
        if(peak == 0)
          ++silentWindowsGap;
        }
      int silentWindowsTail = 0;
      for(int w = 0; w < 10; ++w) {
        provider.renderSound(chunk.data(), 4096u);
        int32_t peak = 0;
        for(int16_t s : chunk)
          peak = std::max(peak, std::abs(int32_t(s)));
        if(peak == 0)
          ++silentWindowsTail;
        }
      CHECK(silentWindowsGap >= 1);
      CHECK(silentWindowsTail == 0);

      std::cout << "PASS: Imported MusicData::Track loopStartMs/loopEndMs fallback & explicit theme override\n";
      }
    }
  }

void testPreparedScene(const char* mods, const char* core, unsigned long frames, std::string_view material) {
  if(!fs::is_regular_file(fs::path(core) / "fonts/engine_font.json"))
    throw std::runtime_error("Missing engine-core font manifest");
  const char* argv[] = {"gothic-modkit-assets-contract", "--game", "sample_game", "--mods", mods,
                        "--engine-core", core, "-nomenu", "-nointro"};
  CommandLine cmd(int(std::size(argv)), argv);
  CHECK(cmd.isStandaloneGame() && cmd.rootPath().empty());
  std::vector<fs::path> layers;
  {
    Resources resources;
    Gothic gothic;
    gothic.setupGlobalScripts();
    CHECK(Resources::baseDir().empty() && Resources::contentDir().empty());
    const auto game = fs::path(mods) / "sample_game";
    std::string generation;
    std::ifstream(game / "current") >> generation;
    CHECK(generation.size() == 32 && fs::equivalent(gothic.standaloneGameDir(), game / generation));
    CHECK(Resources::hasWorld("meadow.zen"));
    GameSession session("meadow.zen", gothic.createStandaloneRules());
    CHECK(session.world() && session.player());
    if(!session.world() || !session.player())
      return;
    auto& host = session.modHost();
    CHECK(host.activeGameId() == "sample_game");
    modkit::RealWorldAdapter world(*session.world());
    host.clearLogs();
    host.emitEvent(world, {"sample_game:probe", {}});
    const auto& logs = host.logs();
    CHECK(std::find(logs.begin(), logs.end(), "[info:sample_game] HERO.GLB") != logs.end());

    const auto* skeleton = Resources::loadSkeleton("HERO.GLB");
    CHECK(skeleton && session.player()->visualSkeleton() == skeleton);
    const auto* run = skeleton ? skeleton->sequence("S_RUN") : nullptr;
    CHECK(run && run->data && run->data->numFrames == frames && !run->data->samples.empty());
    layers = Resources::extraContentDirs();
  }

  // Headless sessions do not allocate textures. Bind the installed layers on a real device as well.
#ifdef __APPLE__
  Tempest::MetalApi api;
#else
  Tempest::VulkanApi api;
#endif
  Tempest::Device device(api);
  Resources resources(device, Resources::Audio::Off);
  Resources::setExtraContentDirs(std::move(layers));
  const auto* mesh = Resources::loadMesh("HERO.GLB");
  CHECK(mesh && mesh->skined.size() == 1 && mesh->skined.front().sub.size() == 1);
  if(!mesh || mesh->skined.empty() || mesh->skined.front().sub.empty())
    return;
  const auto& part = mesh->skined.front().sub.front();
  CHECK(part.texName == material);
  const auto maps = Resources::loadMaterialMaps(part.texName);
  CHECK(maps.hasAlbedo && maps.albedo && maps.albedo == part.material.tex);
  CHECK(maps.albedo && maps.albedo->w() == 4 && maps.albedo->h() == 4 &&
        maps.albedo->format() == Tempest::TextureFormat::DXT1);
  if(failCount == 0)
    std::cout << "PASS: sample_game meadow.zen player=HERO.GLB Luau=sample_game:probe S_RUN=" << frames
              << " material=" << part.texName << " albedo=DXT1/4x4\n";
  }

} // namespace

int main(int argc, char** argv) {
  if(argc > 1 && std::string_view(argv[1]) == "--prepared-scene") {
    try {
      if(argc != 6)
        throw std::runtime_error("Expected --prepared-scene MODS ENGINE_CORE FRAMES MATERIAL");
      testPreparedScene(argv[2], argv[3], std::stoul(argv[4]), argv[5]);
      return failCount == 0 ? 0 : 1;
      }
    catch(const std::exception& e) {
      std::cerr << "Prepared scene failed: " << e.what() << '\n';
      return 1;
      }
    }
  fs::path g2Path;
  bool g2Only = false;
  for(int i = 1; i + 1 < argc; ++i) {
    if(std::strcmp(argv[i], "--g2") == 0) {
      g2Path = argv[++i];
      } else if(std::strcmp(argv[i], "--g2-only") == 0) {
      g2Path = argv[++i];
      g2Only = true;
      }
    }

  const fs::path tmpRoot = fs::temp_directory_path() / "gothic_modkit_assets_contract";
  std::error_code ec;
  fs::remove_all(tmpRoot, ec);
  fs::create_directories(tmpRoot);

  try {
    const fs::path repoRoot(MODKIT_REPO_ROOT);

    if(!g2Only) {
      testStandaloneMode(repoRoot, tmpRoot);
      testPackageDirsDataVsContent(repoRoot, tmpRoot);
      testAshvaleOverlayMode(repoRoot, tmpRoot);
      }
    if(!g2Path.empty())
      testG2OverlayMode(repoRoot, tmpRoot, g2Path);
    }
  catch(const std::exception& ex) {
    std::fprintf(stderr, "UNHANDLED EXCEPTION: %s\n", ex.what());
    fs::remove_all(tmpRoot, ec);
    return 1;
    }

  fs::remove_all(tmpRoot, ec);
  if(failCount != 0) {
    std::fprintf(stderr, "gothic-modkit-assets-contract: %d failure(s)\n", failCount);
    return 1;
    }
  std::cout << "ALL PHASE M1 MODKIT ASSETS CONTRACT TESTS PASSED\n";
  return 0;
  }
