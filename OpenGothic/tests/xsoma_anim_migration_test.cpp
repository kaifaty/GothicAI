// Contract tests for M0 X-SOMA Animation Migration (V1-V7).
// Zero binary .glb files in git; all temporary OPENGOTHIC_CONTENT, .glb, .json, .parkourclips,
// and standalone world fixtures are generated at runtime in temp_directory_path() and cleaned up.

#include "commandline.h"
#include "game/gamesession.h"
#include "gothic.h"
#include "gothicglb.h"
#include "graphics/mdlvisual.h"
#include "graphics/mesh/anim_coverage.h"
#include "graphics/mesh/animation.h"
#include "graphics/mesh/animmath.h"
#include "graphics/mesh/animretarget.h"
#include "graphics/mesh/animationsolver.h"
#include "graphics/mesh/motionmatch.h"
#include "graphics/mesh/pose.h"
#include "graphics/mesh/protomesh.h"
#include "graphics/mesh/renderrig.h"
#include "graphics/mesh/skeleton.h"
#include "graphics/mesh/xsoma_pose.h"
#include "graphics/mesh/xsoma_sidecar.h"
#include "graphics/meshobjects.h"
#include "modeldata.h"
#include "resources.h"
#include "world/objects/npc.h"
#include "world/world.h"
#include "worldchunks.h"

#if defined(__GNUC__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wdeprecated-declarations"
#endif
#include <rapidjson/document.h>
#if defined(__GNUC__)
#pragma GCC diagnostic pop
#endif

#include <Tempest/Matrix4x4>
#include <Tempest/Vec>

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <limits>
#include <memory>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

#ifndef _WIN32
#include <unistd.h>
#endif

namespace fs = std::filesystem;

namespace {

int failCount = 0;
size_t checkCount = 0;

void expect(bool cond, const char* expr, int line) {
  ++checkCount;
  if(!cond) {
    std::fprintf(stderr, "FAIL line %d: %s\n", line, expr);
    ++failCount;
    }
  }

#define CHECK(expr) expect(bool(expr), #expr, __LINE__)

bool nearF(float a, float b, float eps = 1e-4f) {
  return std::fabs(a - b) <= eps;
  }

bool nearD(double a, double b, double eps = 1e-6) {
  return std::fabs(a - b) <= eps;
  }

struct TempDirGuard final {
  fs::path path;
  explicit TempDirGuard(fs::path p) : path(std::move(p)) {
    std::error_code ec;
    fs::remove_all(path, ec);
    fs::create_directories(path);
    }
  ~TempDirGuard() {
    std::error_code ec;
    fs::remove_all(path, ec);
    }
  TempDirGuard(const TempDirGuard&) = delete;
  TempDirGuard& operator=(const TempDirGuard&) = delete;
  };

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

struct EnvGuard final {
  std::string name;
  bool        had = false;
  std::string prev;
  explicit EnvGuard(std::string n) : name(std::move(n)) {
    if(const char* v = std::getenv(name.c_str())) {
      had  = true;
      prev = v;
      }
    }
  ~EnvGuard() {
    setEnvVar(name.c_str(), had ? prev.c_str() : nullptr);
    }
  EnvGuard(const EnvGuard&) = delete;
  EnvGuard& operator=(const EnvGuard&) = delete;
  };

void writeTextFile(const fs::path& path, std::string_view text) {
  if(path.has_parent_path())
    fs::create_directories(path.parent_path());
  std::ofstream out(path, std::ios::binary | std::ios::trunc);
  if(!out)
    throw std::runtime_error("cannot write " + path.string());
  out.write(text.data(), std::streamsize(text.size()));
  }

bool tryCreateSymlink(const fs::path& target, const fs::path& linkPath) {
  std::error_code ec;
  fs::create_directories(linkPath.parent_path(), ec);
  fs::remove(linkPath, ec);
  fs::create_symlink(target, linkPath, ec);
  return !ec;
  }

struct Quat4 {
  float x, y, z, w;
  };

Quat4 quatFromAxisAngle(float ax, float ay, float az, float rad) {
  const float len = std::sqrt(ax * ax + ay * ay + az * az);
  if(len <= 1e-6f)
    return {0.f, 0.f, 0.f, 1.f};
  const float half = rad * 0.5f;
  const float s    = std::sin(half) / len;
  return {ax * s, ay * s, az * s, std::cos(half)};
  }

Tempest::Matrix4x4 makeIdentityMat() {
  Tempest::Matrix4x4 m;
  m.identity();
  return m;
  }

asset::Mat4 toAssetMat4(const Tempest::Matrix4x4& m) {
  asset::Mat4 out;
  for(unsigned c = 0; c < 4; ++c) {
    out[c].x = m.at(int(c), 0);
    out[c].y = m.at(int(c), 1);
    out[c].z = m.at(int(c), 2);
    out[c].w = m.at(int(c), 3);
    }
  return out;
  }

float maxMatrixDiff(const Tempest::Matrix4x4& a, const Tempest::Matrix4x4& b) {
  float d = 0.f;
  for(int c = 0; c < 4; ++c)
    for(int r = 0; r < 4; ++r)
      d = std::max(d, std::fabs(a.at(c, r) - b.at(c, r)));
  return d;
  }

float posDistance(const Tempest::Matrix4x4& a, const Tempest::Matrix4x4& b) {
  const float dx = a.at(3, 0) - b.at(3, 0);
  const float dy = a.at(3, 1) - b.at(3, 1);
  const float dz = a.at(3, 2) - b.at(3, 2);
  return std::sqrt(dx * dx + dy * dy + dz * dz);
  }

float sampleRotAngleDeg(const asset::AnimationSample& a, const asset::AnimationSample& b) {
  const float dot = std::fabs(a.rotation.x * b.rotation.x +
                              a.rotation.y * b.rotation.y +
                              a.rotation.z * b.rotation.z +
                              a.rotation.w * b.rotation.w);
  const float clamped = std::clamp(dot, 0.f, 1.f);
  return 2.f * std::acos(clamped) * 180.f / 3.1415926535f;
  }

float rotAngleDegFromMatrices(const Tempest::Matrix4x4& a, const Tempest::Matrix4x4& b) {
  float trace = 0.f;
  for(int c = 0; c < 3; ++c) {
    float caLen = 0.f;
    float cbLen = 0.f;
    float dot = 0.f;
    for(int r = 0; r < 3; ++r) {
      caLen += a.at(c, r) * a.at(c, r);
      cbLen += b.at(c, r) * b.at(c, r);
      dot   += a.at(c, r) * b.at(c, r);
      }
    const float inv = (caLen > 1e-8f && cbLen > 1e-8f) ? (1.f / std::sqrt(caLen * cbLen)) : 0.f;
    trace += dot * inv;
    }
  const float cosA = std::clamp((trace - 1.f) * 0.5f, -1.f, 1.f);
  return std::acos(cosA) * 180.f / 3.1415926535f;
  }

// Builds a canonical 110-bone X-SOMA hierarchy matching HUM_RIG_SOMA.MDH (in cm, Y-up).
asset::ModelHierarchy buildXSomaHierarchy() {
  asset::ModelHierarchy h{};
  h.bbox           = {{-60.f, 0.f, -60.f}, {60.f, 190.f, 60.f}};
  h.collision_bbox = h.bbox;

  auto add = [&](const char* name, int16_t parent, float tx, float ty, float tz) -> int16_t {
    asset::ModelHierarchyNode n{};
    n.name         = name;
    n.parent_index = parent;
    Tempest::Matrix4x4 m = makeIdentityMat();
    m.translate(tx, ty, tz);
    n.transform       = toAssetMat4(m);
    const int16_t idx = int16_t(h.nodes.size());
    h.nodes.push_back(std::move(n));
    return idx;
    };

  const int16_t root  = add("Root", -1, 0.f, 0.f, 0.f);
  const int16_t hips  = add("Hips", root, 0.f, 100.f, 0.f);
  const int16_t s1    = add("Spine1", hips, 0.f, 8.f, 0.f);
  const int16_t s2    = add("Spine2", s1, 0.f, 10.f, 0.f);
  const int16_t chest = add("Chest", s2, 0.f, 12.f, 0.f);
  const int16_t neck1 = add("Neck1", chest, 0.f, 24.f, 0.f);
  add("Neck2", neck1, 0.f, 8.f, 0.f);
  const int16_t head  = add("Head", neck1, 0.f, 15.f, 0.f);
  add("HeadEnd", head, 0.f, 17.f, 0.f);
  add("Jaw", head, 0.f, 3.f, 0.f);
  add("LeftEye", head, -3.5f, 8.5f, 4.5f);
  add("RightEye", head, 3.5f, 8.5f, 4.5f);

  auto addArm = [&](const char* side, float sgn) {
    const int16_t sh = add((std::string(side) + "Shoulder").c_str(), chest, sgn * 5.f, 20.f, 0.f);
    const int16_t ar = add((std::string(side) + "Arm").c_str(), sh, sgn * 15.f, 0.f, 0.f);
    const int16_t fa = add((std::string(side) + "ForeArm").c_str(), ar, sgn * 28.f, 0.f, 0.f);
    const int16_t ha = add((std::string(side) + "Hand").c_str(), fa, sgn * 26.f, 0.f, 0.f);

    const int16_t t1 = add((std::string(side) + "HandThumb1").c_str(), ha, sgn * 2.f, 0.f, 2.f);
    const int16_t t2 = add((std::string(side) + "HandThumb2").c_str(), t1, sgn * 4.f, 0.f, 0.f);
    const int16_t t3 = add((std::string(side) + "HandThumb3").c_str(), t2, sgn * 3.f, 0.f, 0.f);
    add((std::string(side) + "HandThumbEnd").c_str(), t3, sgn * 3.f, 0.f, 0.f);

    for(const char* fn : {"Index", "Middle", "Ring", "Pinky"}) {
      int16_t p = ha;
      for(int k = 1; k <= 4; ++k)
        p = add((std::string(side) + "Hand" + fn + std::to_string(k)).c_str(), p, sgn * 3.f, 0.f, 0.f);
      add((std::string(side) + "Hand" + fn + "End").c_str(), p, sgn * 2.f, 0.f, 0.f);
      }
    for(int k = 1; k <= 4; ++k)
      add((std::string(side) + "ForeArmTwist" + std::to_string(k)).c_str(), fa, sgn * float(k) * 5.f, 0.f, 0.f);
    for(int k = 1; k <= 4; ++k)
      add((std::string(side) + "ArmTwist" + std::to_string(k)).c_str(), ar, sgn * float(k) * 5.f, 0.f, 0.f);
    };
  addArm("Left", -1.f);
  addArm("Right", 1.f);

  auto addLeg = [&](const char* side, float sgn) {
    const int16_t lg = add((std::string(side) + "Leg").c_str(), hips, sgn * 11.f, -8.f, 0.f);
    const int16_t sh = add((std::string(side) + "Shin").c_str(), lg, 0.f, -45.f, 0.f);
    const int16_t ft = add((std::string(side) + "Foot").c_str(), sh, 0.f, -43.f, 0.f);
    const int16_t tb = add((std::string(side) + "ToeBase").c_str(), ft, 0.f, -4.f, 13.f);
    add((std::string(side) + "ToeEnd").c_str(), tb, 0.f, 0.f, 7.f);
    for(int k = 1; k <= 4; ++k)
      add((std::string(side) + "ShinTwist" + std::to_string(k)).c_str(), sh, 0.f, -float(k) * 9.f, 0.f);
    for(int k = 1; k <= 4; ++k)
      add((std::string(side) + "LegTwist" + std::to_string(k)).c_str(), lg, 0.f, -float(k) * 9.f, 0.f);
    };
  addLeg("Left", -1.f);
  addLeg("Right", 1.f);

  CHECK(h.nodes.size() == 110);
  return h;
  }

// Builds a Gothic BIP01 hierarchy (HUMANS.MDH) with matching limb positions and ZS_* sockets.
asset::ModelHierarchy buildHumansHierarchy() {
  asset::ModelHierarchy h{};
  h.bbox           = {{-60.f, 0.f, -60.f}, {60.f, 190.f, 60.f}};
  h.collision_bbox = h.bbox;

  auto add = [&](const char* name, int16_t parent, float tx, float ty, float tz) -> int16_t {
    asset::ModelHierarchyNode n{};
    n.name         = name;
    n.parent_index = parent;
    Tempest::Matrix4x4 m = makeIdentityMat();
    m.translate(tx, ty, tz);
    n.transform       = toAssetMat4(m);
    const int16_t idx = int16_t(h.nodes.size());
    h.nodes.push_back(std::move(n));
    return idx;
    };

  const int16_t root   = add("BIP01", -1, 0.f, 0.f, 0.f);                  // 0
  const int16_t pelvis = add("BIP01 PELVIS", root, 0.f, 100.f, 0.f);       // 1
  const int16_t spine  = add("BIP01 SPINE", pelvis, 0.f, 8.f, 0.f);        // 2
  const int16_t spine1 = add("BIP01 SPINE1", spine, 0.f, 10.f, 0.f);       // 3
  const int16_t spine2 = add("BIP01 SPINE2", spine1, 0.f, 12.f, 0.f);      // 4
  const int16_t neck   = add("BIP01 NECK", spine2, 0.f, 24.f, 0.f);        // 5
  add("BIP01 HEAD", neck, 0.f, 15.f, 0.f);                                 // 6

  const int16_t lClav = add("BIP01 L CLAVICLE", spine2, -5.f, 20.f, 0.f);  // 7
  const int16_t lUp   = add("BIP01 L UPPERARM", lClav, -15.f, 0.f, 0.f);   // 8
  const int16_t lFa   = add("BIP01 L FOREARM", lUp, -28.f, 0.f, 0.f);      // 9
  const int16_t lHand = add("BIP01 L HAND", lFa, -26.f, 0.f, 0.f);         // 10
  add("BIP01 L FINGER0", lHand, -4.f, 0.f, 0.f);                           // 11
  add("ZS_LEFTHAND", lHand, 0.f, 0.f, 0.f);                                // 12
  add("ZS_LEFTARM", lFa, 0.f, 0.f, 0.f);                                   // 13

  const int16_t rClav = add("BIP01 R CLAVICLE", spine2, 5.f, 20.f, 0.f);   // 14
  const int16_t rUp   = add("BIP01 R UPPERARM", rClav, 15.f, 0.f, 0.f);    // 15
  const int16_t rFa   = add("BIP01 R FOREARM", rUp, 28.f, 0.f, 0.f);       // 16
  const int16_t rHand = add("BIP01 R HAND", rFa, 26.f, 0.f, 0.f);          // 17
  add("BIP01 R FINGER0", rHand, 4.f, 0.f, 0.f);                            // 18
  add("ZS_RIGHTHAND", rHand, 0.f, 0.f, 0.f);                               // 19

  const int16_t lTh = add("BIP01 L THIGH", pelvis, -11.f, -8.f, 0.f);      // 20
  const int16_t lCa = add("BIP01 L CALF", lTh, 0.f, -45.f, 0.f);           // 21
  const int16_t lFt = add("BIP01 L FOOT", lCa, 0.f, -43.f, 0.f);           // 22
  add("BIP01 L TOE0", lFt, 0.f, -4.f, 13.f);                               // 23

  const int16_t rTh = add("BIP01 R THIGH", pelvis, 11.f, -8.f, 0.f);       // 24
  const int16_t rCa = add("BIP01 R CALF", rTh, 0.f, -45.f, 0.f);           // 25
  const int16_t rFt = add("BIP01 R FOOT", rCa, 0.f, -43.f, 0.f);           // 26
  add("BIP01 R TOE0", rFt, 0.f, -4.f, 13.f);                               // 27

  add("ZS_SWORD", pelvis, -15.f, 0.f, 0.f);                                // 28
  add("ZS_BOW", spine2, 0.f, 5.f, -15.f);                                  // 29
  add("ZS_SHIELD", spine2, 0.f, 0.f, -15.f);                               // 30
  return h;
  }

// Builds a minimal ModelMesh for HUM_BODY_TEST.MDM with 1 submesh and <= 110 bones.
asset::ModelMesh buildMinimalBodyMesh() {
  asset::ModelMesh mm{};

  asset::SoftSkinMesh skin{};
  skin.mesh.bbox = {{-50.f, 0.f, -50.f}, {50.f, 180.f, 50.f}};
  skin.mesh.positions = {
    {-15.f, 0.f, -15.f},
    { 15.f, 0.f, -15.f},
    {  0.f, 175.f, 15.f},
    };
  skin.mesh.normals = {
    {0.f, 0.f, 1.f},
    {0.f, 0.f, 1.f},
    {0.f, 0.f, 1.f},
    };
  asset::SubMesh sub{};
  sub.mat.name  = "HUM_BODY_MAT";
  sub.mat.group = asset::MaterialGroup::NONE;
  sub.mat.color = {200, 170, 150, 255};
  sub.wedges = {
    {{0.f, 0.f, 1.f}, {0.f, 0.f}, 0},
    {{0.f, 0.f, 1.f}, {1.f, 0.f}, 1},
    {{0.f, 0.f, 1.f}, {0.5f, 1.f}, 2},
    };
  sub.triangles = {{{0, 1, 2}}};
  skin.mesh.sub_meshes.push_back(std::move(sub));

  skin.weights = {
    {{1.f, {0.f, 0.f, 0.f}, 0}},
    {{1.f, {0.f, 0.f, 0.f}, 1}},
    {{1.f, {0.f, 0.f, 0.f}, 6}},
    };

  mm.meshes.push_back(std::move(skin));
  return mm;
  }

void writeRenderRigsJson(const fs::path& outPath, const fs::path& meshKeyName) {
  static const std::pair<const char*, const char*> kMap[] = {
    {"Root", "BIP01"},
    {"Hips", "BIP01 PELVIS"},
    {"Spine1", "BIP01 SPINE"},
    {"Spine2", "BIP01 SPINE1"},
    {"Chest", "BIP01 SPINE2"},
    {"Neck1", "BIP01 NECK"},
    {"Head", "BIP01 HEAD"},
    {"LeftShoulder", "BIP01 L CLAVICLE"},
    {"LeftArm", "BIP01 L UPPERARM"},
    {"LeftForeArm", "BIP01 L FOREARM"},
    {"LeftHand", "BIP01 L HAND"},
    {"RightShoulder", "BIP01 R CLAVICLE"},
    {"RightArm", "BIP01 R UPPERARM"},
    {"RightForeArm", "BIP01 R FOREARM"},
    {"RightHand", "BIP01 R HAND"},
    {"LeftLeg", "BIP01 L THIGH"},
    {"LeftShin", "BIP01 L CALF"},
    {"LeftFoot", "BIP01 L FOOT"},
    {"LeftToeBase", "BIP01 L TOE0"},
    {"RightLeg", "BIP01 R THIGH"},
    {"RightShin", "BIP01 R CALF"},
    {"RightFoot", "BIP01 R FOOT"},
    {"RightToeBase", "BIP01 R TOE0"},
    };

  std::ostringstream oss;
  oss << "{\n"
      << "  \"format\": \"gothic-render-rigs\",\n"
      << "  \"version\": 1,\n"
      << "  \"rigs\": {\n"
      << "    \"HUM_RIG_SOMA\": {\n"
      << "      \"skeleton\": \"HUM_RIG_SOMA.MDH\",\n"
      << "      \"source\": \"HUMANS.MDH\",\n"
      << "      \"bones\": [\n";
  for(size_t i = 0; i < sizeof(kMap) / sizeof(kMap[0]); ++i) {
    if(i > 0)
      oss << ",\n";
    oss << "        {\"name\": \"" << kMap[i].first << "\", \"source\": \"" << kMap[i].second << "\"}";
    }
  oss << "\n      ],\n"
      << "      \"root\": {\"bone\": \"Hips\", \"source\": \"BIP01 PELVIS\"},\n"
      << "      \"legs\": [\n"
      << "        {\"thigh\": \"LeftLeg\", \"calf\": \"LeftShin\", \"foot\": \"LeftFoot\", \"ball\": \"LeftToeBase\",\n"
      << "         \"source_foot\": \"BIP01 L FOOT\", \"source_knee\": \"BIP01 L CALF\", \"ankle\": [0, 0, 0]},\n"
      << "        {\"thigh\": \"RightLeg\", \"calf\": \"RightShin\", \"foot\": \"RightFoot\", \"ball\": \"RightToeBase\",\n"
      << "         \"source_foot\": \"BIP01 R FOOT\", \"source_knee\": \"BIP01 R CALF\", \"ankle\": [0, 0, 0]}\n"
      << "      ],\n"
      << "      \"arms\": [\n"
      << "        {\"upper\": \"LeftArm\", \"lower\": \"LeftForeArm\", \"hand\": \"LeftHand\", \"source_hand\": \"BIP01 L HAND\"},\n"
      << "        {\"upper\": \"RightArm\", \"lower\": \"RightForeArm\", \"hand\": \"RightHand\", \"source_hand\": \"BIP01 R HAND\"}\n"
      << "      ],\n"
      << "      \"sockets\": {\n"
      << "        \"ZS_RIGHTHAND\": {\"bone\": \"RightHand\", \"offset\": [1,0,0,0, 0,1,0,0, 0,0,1,0, 0,0,0,1]},\n"
      << "        \"ZS_LEFTHAND\":  {\"bone\": \"LeftHand\",  \"offset\": [1,0,0,0, 0,1,0,0, 0,0,1,0, 0,0,0,1]}\n"
      << "      }\n"
      << "    }\n"
      << "  },\n"
      << "  \"meshes\": {\n"
      << "    \"" << meshKeyName.string() << "\": \"HUM_RIG_SOMA\"\n"
      << "  }\n"
      << "}\n";
  writeTextFile(outPath, oss.str());
  }

void writeManClip(const fs::path& outPath,
                  const asset::ModelHierarchy& hier,
                  const std::string& clipName,
                  uint32_t layer,
                  uint32_t frames,
                  float fps,
                  size_t animBoneIdx,
                  Quat4 endRot,
                  float forwardMoveZCm = 0.f,
                  float swayXCm = 0.f,
                  bool onlyAnimBone = false) {
  asset::ModelAnimation man{};
  man.name        = clipName;
  man.layer       = layer;
  man.frame_count = frames;
  man.fps         = fps;
  man.fps_source  = fps;
  man.bbox        = hier.bbox;
  if(onlyAnimBone && animBoneIdx < hier.nodes.size()) {
    man.node_count   = 1u;
    man.node_indices = {uint32_t(animBoneIdx)};
    man.samples.resize(size_t(frames));
    for(uint32_t f = 0; f < frames; ++f) {
      const float u = frames > 1 ? float(f) / float(frames - 1) : 0.f;
      auto& s = man.samples[size_t(f)];
      const auto& tr = hier.nodes[animBoneIdx].transform;
      s.position = {tr[3].x, tr[3].y, tr[3].z};
      const float w = 1.f + (endRot.w - 1.f) * u;
      const float x = endRot.x * u;
      const float y = endRot.y * u;
      const float z = endRot.z * u;
      const float inv = 1.f / std::sqrt(w * w + x * x + y * y + z * z);
      s.rotation = {w * inv, x * inv, y * inv, z * inv};
      }
    } else {
    man.node_count  = uint32_t(hier.nodes.size());
    man.node_indices.resize(hier.nodes.size());
    for(size_t i = 0; i < hier.nodes.size(); ++i)
      man.node_indices[i] = uint32_t(i);
    man.samples.resize(size_t(frames) * hier.nodes.size());
    for(uint32_t f = 0; f < frames; ++f) {
      const float u = frames > 1 ? float(f) / float(frames - 1) : 0.f;
      for(size_t n = 0; n < hier.nodes.size(); ++n) {
        auto& s = man.samples[size_t(f) * hier.nodes.size() + n];
        const auto& tr = hier.nodes[n].transform;
        s.position = {tr[3].x, tr[3].y, tr[3].z};
        s.rotation = {1.f, 0.f, 0.f, 0.f};
        if(n == 0) {
          if(forwardMoveZCm != 0.f)
            s.position.z += forwardMoveZCm * u;
          if(swayXCm != 0.f)
            s.position.x += swayXCm * std::sin(u * 2.f * 3.14159265f);
          }
        if(n == animBoneIdx) {
          const float w = 1.f + (endRot.w - 1.f) * u;
          const float x = endRot.x * u;
          const float y = endRot.y * u;
          const float z = endRot.z * u;
          const float inv = 1.f / std::sqrt(w * w + x * x + y * y + z * z);
          s.rotation = {w * inv, x * inv, y * inv, z * inv};
          }
        }
      }
    }
  ModelData::writeAnimation(man, outPath);
  }

struct XsJointSpec {
  const char* name;
  int         parent;
  float       lx, ly, lz;
  };

// Writes a compact JSON animation library v1 with X-SOMA joint names (meters in glTF JSON, scaled to cm on load).
void writeXsomaJsonClip(const fs::path& outPath,
                        const std::string& clipName,
                        uint32_t frames,
                        float fps,
                        bool fullBody,
                        const char* animBoneName,
                        Quat4 endRot,
                        float rootMoveZMeters = 0.f,
                        bool holdConstant = false) {
  static constexpr XsJointSpec kFullJoints[] = {
    {"Root",          -1,  0.00f,  0.00f, 0.00f},
    {"Hips",           0,  0.00f,  1.00f, 0.00f},
    {"Spine1",         1,  0.00f,  0.08f, 0.00f},
    {"Spine2",         2,  0.00f,  0.10f, 0.00f},
    {"Chest",          3,  0.00f,  0.12f, 0.00f},
    {"Neck1",          4,  0.00f,  0.24f, 0.00f},
    {"Head",           5,  0.00f,  0.15f, 0.00f},
    {"LeftShoulder",   4, -0.05f,  0.20f, 0.00f},
    {"LeftArm",        7, -0.15f,  0.00f, 0.00f},
    {"LeftForeArm",    8, -0.28f,  0.00f, 0.00f},
    {"LeftHand",       9, -0.26f,  0.00f, 0.00f},
    {"RightShoulder",  4,  0.05f,  0.20f, 0.00f},
    {"RightArm",      11,  0.15f,  0.00f, 0.00f},
    {"RightForeArm",  12,  0.28f,  0.00f, 0.00f},
    {"RightHand",     13,  0.26f,  0.00f, 0.00f},
    {"LeftLeg",        1, -0.11f, -0.08f, 0.00f},
    {"LeftShin",      15,  0.00f, -0.45f, 0.00f},
    {"LeftFoot",      16,  0.00f, -0.43f, 0.00f},
    {"RightLeg",       1,  0.11f, -0.08f, 0.00f},
    {"RightShin",     18,  0.00f, -0.45f, 0.00f},
    {"RightFoot",     19,  0.00f, -0.43f, 0.00f},
    };
  // Partial/fingerless upper-body skeleton (only 5 bones, well below MinJoints=60).
  static constexpr XsJointSpec kPartialJoints[] = {
    {"Spine1",       -1,  0.00f, 1.08f, 0.00f},
    {"Chest",         0,  0.00f, 0.22f, 0.00f},
    {"Head",          1,  0.00f, 0.39f, 0.00f},
    {"LeftArm",       1, -0.20f, 0.20f, 0.00f},
    {"RightArm",      1,  0.20f, 0.20f, 0.00f},
    };

  const XsJointSpec* joints = fullBody ? kFullJoints : kPartialJoints;
  const size_t       nJoints = fullBody ? (sizeof(kFullJoints) / sizeof(kFullJoints[0]))
                                        : (sizeof(kPartialJoints) / sizeof(kPartialJoints[0]));

  std::ostringstream out;
  out << "{\"format\":1,\"fps\":" << gothicglb::jsonFloat(fps) << ",\"skeleton\":[";
  for(size_t i = 0; i < nJoints; ++i) {
    if(i > 0) out << ",";
    out << "{\"name\":\"" << joints[i].name << "\",\"parent\":" << joints[i].parent
        << ",\"translation\":[" << gothicglb::jsonFloat(joints[i].lx) << ","
        << gothicglb::jsonFloat(joints[i].ly) << "," << gothicglb::jsonFloat(joints[i].lz) << "]}";
    }
  out << "],\"clips\":[{\"name\":\"" << clipName << "\",\"fps\":" << gothicglb::jsonFloat(fps)
      << ",\"tracks\":[";

  out << "{\"bone\":\"" << animBoneName << "\",\"times\":[";
  for(uint32_t f = 0; f < frames; ++f) {
    if(f > 0) out << ",";
    const float t = (f + 1 == frames && frames > 1) ? ((float(f) - 1e-3f) / fps) : (float(f) / fps);
    out << gothicglb::jsonFloat(t);
    }
  out << "],\"rotation\":[";
  for(uint32_t f = 0; f < frames; ++f) {
    if(f > 0) out << ",";
    const float u = holdConstant ? 1.f : (frames > 1 ? float(f) / float(frames - 1) : 0.f);
    const float x = endRot.x * u;
    const float y = endRot.y * u;
    const float z = endRot.z * u;
    const float w = 1.f + (endRot.w - 1.f) * u;
    const float inv = 1.f / std::sqrt(x * x + y * y + z * z + w * w);
    out << "[" << gothicglb::jsonFloat(x * inv) << "," << gothicglb::jsonFloat(y * inv) << ","
        << gothicglb::jsonFloat(z * inv) << "," << gothicglb::jsonFloat(w * inv) << "]";
    }
  out << "]}";

  if(fullBody && std::string_view(animBoneName) != "Hips") {
    const float endT = frames > 1 ? ((float(frames - 1) - 1e-3f) / fps) : 0.f;
    out << ",{\"bone\":\"Hips\",\"times\":[0," << gothicglb::jsonFloat(endT)
        << "],\"rotation\":[[0,0,0,1],[0,0,0,1]]}";
    }

  if(fullBody && rootMoveZMeters != 0.f) {
    out << ",{\"bone\":\"Root\",\"times\":[";
    for(uint32_t f = 0; f < frames; ++f) {
      if(f > 0) out << ",";
      const float t = (f + 1 == frames && frames > 1) ? ((float(f) - 1e-3f) / fps) : (float(f) / fps);
      out << gothicglb::jsonFloat(t);
      }
    out << "],\"translation\":[";
    for(uint32_t f = 0; f < frames; ++f) {
      if(f > 0) out << ",";
      const float u = frames > 1 ? float(f) / float(frames - 1) : 0.f;
      out << "[0,0," << gothicglb::jsonFloat(rootMoveZMeters * u) << "]";
      }
    out << "]}";
    }

  out << "]}]}";
  writeTextFile(outPath, out.str());
  }

// Writes a minimal animation-only glTF 2.0 (.glb) at runtime (zero committed .glb files in git).
void writeXsomaAnimGlb(const fs::path& outPath,
                       const std::string& clipName,
                       uint32_t frames,
                       float fps,
                       Quat4 endRot) {
  std::vector<float> times(frames);
  std::vector<float> rots(size_t(frames) * 4);
  std::vector<float> hipsRots(size_t(frames) * 4);
  for(uint32_t f = 0; f < frames; ++f) {
    times[f] = float(f) / fps;
    const float u = frames > 1 ? float(f) / float(frames - 1) : 0.f;
    const float x = endRot.x * u;
    const float y = endRot.y * u;
    const float z = endRot.z * u;
    const float w = 1.f + (endRot.w - 1.f) * u;
    const float inv = 1.f / std::sqrt(x * x + y * y + z * z + w * w);
    rots[size_t(f) * 4 + 0] = x * inv;
    rots[size_t(f) * 4 + 1] = y * inv;
    rots[size_t(f) * 4 + 2] = z * inv;
    rots[size_t(f) * 4 + 3] = w * inv;
    hipsRots[size_t(f) * 4 + 0] = 0.f;
    hipsRots[size_t(f) * 4 + 1] = 0.f;
    hipsRots[size_t(f) * 4 + 2] = 0.f;
    hipsRots[size_t(f) * 4 + 3] = 1.f;
    }

  gothicglb::GlbBuilder glb;
  const size_t aT = glb.accessor(times, 5126, "SCALAR", 1, false, 0,
                                 ",\"min\":[0],\"max\":[" + gothicglb::jsonFloat(times.back()) + "]");
  const size_t aQ = glb.accessor(rots, 5126, "VEC4", 4, false, 0);
  const size_t aQHips = glb.accessor(hipsRots, 5126, "VEC4", 4, false, 0);

  const std::string json =
      "{\"asset\":{\"version\":\"2.0\",\"generator\":\"xsoma_anim_migration_test\"},"
      "\"scene\":0,\"scenes\":[{\"nodes\":[0]}],"
      "\"nodes\":["
        "{\"name\":\"Root\",\"translation\":[0,0,0],\"children\":[1]},"
        "{\"name\":\"Hips\",\"translation\":[0,1,0],\"children\":[2,5,6]},"
        "{\"name\":\"Spine1\",\"translation\":[0,0.08,0],\"children\":[3]},"
        "{\"name\":\"Chest\",\"translation\":[0,0.22,0],\"children\":[4,7]},"
        "{\"name\":\"Head\",\"translation\":[0,0.39,0]},"
        "{\"name\":\"LeftLeg\",\"translation\":[-0.11,-0.08,0]},"
        "{\"name\":\"RightLeg\",\"translation\":[0.11,-0.08,0]},"
        "{\"name\":\"RightArm\",\"translation\":[0.20,0.20,0]}"
      "],"
      "\"animations\":[{"
        "\"name\":\"" + clipName + "\","
        "\"samplers\":["
          "{\"input\":" + std::to_string(aT) + ",\"output\":" + std::to_string(aQHips) + ",\"interpolation\":\"LINEAR\"},"
          "{\"input\":" + std::to_string(aT) + ",\"output\":" + std::to_string(aQ) + ",\"interpolation\":\"LINEAR\"}"
        "],"
        "\"channels\":["
          "{\"sampler\":0,\"target\":{\"node\":1,\"path\":\"rotation\"}},"
          "{\"sampler\":1,\"target\":{\"node\":7,\"path\":\"rotation\"}}"
        "]"
      "}],"
      "\"accessors\":" + glb.accessorsJson() + ","
      "\"bufferViews\":" + glb.viewsJson() + ","
      "\"buffers\":[{\"byteLength\":" + std::to_string(glb.bin.size()) + "}]}";

  if(outPath.has_parent_path())
    fs::create_directories(outPath.parent_path());
  const auto bytes = glb.finish(json);
  gothicglb::writeFile(outPath, bytes.data(), bytes.size());
  }

// Writes a valid locomatch.v1 .parkourclips bank with 65 X-SOMA joints and two clips.
void writeSyntheticParkourBank(const fs::path& outPath, size_t framesPerClip = 48,
                               bool useBip01Names = false, const char* secondClipName = "T_1HATTACKL",
                               bool variableRootDelta = false) {
  constexpr size_t J = 65;
  constexpr size_t D = MotionMatchBank::FeatDim;
  const size_t numClips  = 2;
  const size_t numFrames = framesPerClip * numClips;
  const size_t numBlocks = (numFrames + MotionMatchBank::BlockSize - 1) / MotionMatchBank::BlockSize;

  static const char* kBones[J] = {
    "Hips", "Spine1", "Spine2", "Chest", "Neck1", "Neck2", "Head", "HeadEnd", "Jaw",
    "LeftShoulder", "LeftArm", "LeftForeArm", "LeftHand",
    "LeftHandThumb1", "LeftHandThumb2", "LeftHandThumb3",
    "LeftHandIndex1", "LeftHandIndex2", "LeftHandIndex3", "LeftHandIndex4",
    "LeftHandMiddle1", "LeftHandMiddle2", "LeftHandMiddle3", "LeftHandMiddle4",
    "LeftHandRing1", "LeftHandRing2", "LeftHandRing3", "LeftHandRing4",
    "LeftHandPinky1", "LeftHandPinky2", "LeftHandPinky3", "LeftHandPinky4",
    "RightShoulder", "RightArm", "RightForeArm", "RightHand",
    "RightHandThumb1", "RightHandThumb2", "RightHandThumb3",
    "RightHandIndex1", "RightHandIndex2", "RightHandIndex3", "RightHandIndex4",
    "RightHandMiddle1", "RightHandMiddle2", "RightHandMiddle3", "RightHandMiddle4",
    "RightHandRing1", "RightHandRing2", "RightHandRing3", "RightHandRing4",
    "RightHandPinky1", "RightHandPinky2", "RightHandPinky3", "RightHandPinky4",
    "LeftLeg", "LeftShin", "LeftFoot", "LeftToeBase", "LeftToeEnd",
    "RightLeg", "RightShin", "RightFoot", "RightToeBase", "RightToeEnd",
    };

  std::vector<float> metaFps    = {60.f};
  std::vector<float> clipRanges = {0.f, float(framesPerClip), float(framesPerClip), float(framesPerClip)};
  std::vector<float> clipFlags  = {
    float(MotionMatchBank::Loop | MotionMatchBank::Idle),
    float(MotionMatchBank::Loop | MotionMatchBank::Walk)
    };
  std::vector<float> rd(numFrames * 4, 0.f);
  std::vector<float> hips(numFrames * 3, 0.f);
  std::vector<float> quats(numFrames * J * 4, 0.f);
  std::vector<float> contacts(numFrames * 4, 0.f);
  std::vector<float> feats(numFrames * D, 0.f);
  std::vector<float> fmean(D, 0.f);
  std::vector<float> fstd(D, 1.f);
  std::vector<float> bmin(numBlocks * D, std::numeric_limits<float>::max());
  std::vector<float> bmax(numBlocks * D, std::numeric_limits<float>::lowest());

  for(size_t f = 0; f < numFrames; ++f) {
    const bool isWalk = f >= framesPerClip;
    const size_t localF = f % framesPerClip;
    const float phase = float(localF) / float(std::max<size_t>(framesPerClip - 1, 1));
    if(isWalk && variableRootDelta) {
      if(localF == 0) {
        rd[f * 4 + 2] = 10.f;
        rd[f * 4 + 3] = 0.5f;
        } else if(localF + 1 == framesPerClip) {
        rd[f * 4 + 2] = 999.f; // terminal extrapolated interval: must NOT be consumed for sample f-1
        } else {
        rd[f * 4 + 2] = 2.f;
        }
      } else {
      rd[f * 4 + 2] = isWalk ? 2.5f : 0.f;
      }
    hips[f * 3 + 1] = 100.f;
    for(size_t j = 0; j < J; ++j)
      quats[(f * J + j) * 4 + 0] = 1.f;
    // Rotate RightArm (j == 33) smoothly in clip 1
    if(isWalk) {
      const float ang = 0.6f * phase;
      quats[(f * J + 33) * 4 + 0] = std::cos(ang * 0.5f);
      quats[(f * J + 33) * 4 + 1] = std::sin(ang * 0.5f);
      }
    contacts[f * 4 + 0] = 1.f;
    contacts[f * 4 + 2] = 1.f;
    for(size_t d = 0; d < D; ++d) {
      const float v = isWalk ? (1.0f + 0.05f * float(d)) : 0.f;
      feats[f * D + d] = v;
      const size_t b = f / MotionMatchBank::BlockSize;
      bmin[b * D + d] = std::min(bmin[b * D + d], v);
      bmax[b * D + d] = std::max(bmax[b * D + d], v);
      }
    }

  struct TSpec { const char* name; std::vector<size_t> shape; const std::vector<float>* data; };
  const std::vector<TSpec> specs = {
    {"meta_fps", {1}, &metaFps},
    {"clip_ranges", {numClips, 2}, &clipRanges},
    {"clip_flags", {numClips}, &clipFlags},
    {"root_delta", {numFrames, 4}, &rd},
    {"hips_local_pos", {numFrames, 3}, &hips},
    {"joint_quats", {numFrames, J, 4}, &quats},
    {"foot_contacts", {numFrames, 4}, &contacts},
    {"features", {numFrames, D}, &feats},
    {"feat_mean", {D}, &fmean},
    {"feat_std", {D}, &fstd},
    {"block_min", {numBlocks, D}, &bmin},
    {"block_max", {numBlocks, D}, &bmax},
    };

  size_t offset = 0;
  std::string hdr = "{\"format\":\"locomatch.v1\",\"meta_magic\":1280136241,\"fps\":60.0,"
                    "\"num_clips\":2,\"num_frames\":" + std::to_string(numFrames) +
                    ",\"num_joints\":65,\"block_size\":16,\"bone_names\":[";
  for(size_t j = 0; j < J; ++j) {
    if(j > 0) hdr += ",";
    hdr += "\"";
    hdr += (useBip01Names && j == 0) ? "BIP01 PELVIS" : kBones[j];
    hdr += "\"";
    }
  hdr += std::string("],\"clip_names\":[\"MM_IDLE\",\"") + secondClipName + "\"],\"byte_order\":\"little\","
         "\"offset_origin\":\"first byte after JSON header newline\",\"tensors\":[";
  for(size_t i = 0; i < specs.size(); ++i) {
    if(i > 0) hdr += ",";
    const size_t nbytes = specs[i].data->size() * sizeof(float);
    hdr += "{\"name\":\"" + std::string(specs[i].name) + "\",\"dtype\":\"float32\",\"shape\":[";
    for(size_t s = 0; s < specs[i].shape.size(); ++s) {
      if(s > 0) hdr += ",";
      hdr += std::to_string(specs[i].shape[s]);
      }
    hdr += "],\"offset\":" + std::to_string(offset) + ",\"nbytes\":" + std::to_string(nbytes) + "}";
    offset += nbytes;
    }
  hdr += "],\"data_nbytes\":" + std::to_string(offset) + "}\n";

  if(outPath.has_parent_path())
    fs::create_directories(outPath.parent_path());
  std::ofstream out(outPath, std::ios::binary | std::ios::trunc);
  out.write(hdr.data(), std::streamsize(hdr.size()));
  for(const auto& sp : specs)
    out.write(reinterpret_cast<const char*>(sp.data->data()), std::streamsize(sp.data->size() * sizeof(float)));
  }

asset::WorldMesh buildMeadowMesh() {
  asset::WorldMesh mesh{};
  mesh.name = "MEADOW.ZEN";

  asset::Material grass{};
  grass.name              = "MEADOW_GRASS";
  grass.group             = asset::MaterialGroup::EARTH;
  grass.color             = asset::Color{76, 118, 62, 255};
  grass.texture           = "DEFAULT.TGA";
  grass.disable_collision = false;
  mesh.materials.push_back(grass);

  constexpr int   N    = 32;
  constexpr float Half = 6400.f;
  constexpr float Step = (2.f * Half) / float(N);
  mesh.vertices.reserve(size_t((N + 1) * (N + 1)));
  mesh.features.reserve(size_t((N + 1) * (N + 1)));

  for(int iz = 0; iz <= N; ++iz) {
    for(int ix = 0; ix <= N; ++ix) {
      const float x = -Half + float(ix) * Step;
      const float z = -Half + float(iz) * Step;
      mesh.vertices.push_back(asset::Vec3{x, 0.f, z});
      asset::VertexFeature f{};
      f.texture = asset::Vec2{float(ix) * 0.5f, float(iz) * 0.5f};
      f.light   = 0xFFFFFFFFu;
      f.normal  = asset::Vec3{0.f, 1.f, 0.f};
      mesh.features.push_back(f);
      }
    }
  mesh.bbox = asset::Aabb{{-Half, -10.f, -Half}, {Half, 10.f, Half}};

  const int stride = N + 1;
  for(int iz = 0; iz < N; ++iz) {
    for(int ix = 0; ix < N; ++ix) {
      const uint32_t v00 = uint32_t(iz * stride + ix);
      const uint32_t v10 = uint32_t(iz * stride + ix + 1);
      const uint32_t v01 = uint32_t((iz + 1) * stride + ix);
      const uint32_t v11 = uint32_t((iz + 1) * stride + ix + 1);
      auto addTri = [&](uint32_t a, uint32_t b, uint32_t c) {
        mesh.polygons.vertex_indices.push_back(a);
        mesh.polygons.vertex_indices.push_back(b);
        mesh.polygons.vertex_indices.push_back(c);
        mesh.polygons.feature_indices.push_back(a);
        mesh.polygons.feature_indices.push_back(b);
        mesh.polygons.feature_indices.push_back(c);
        mesh.polygons.material_indices.push_back(0);
        mesh.polygons.lightmap_indices.push_back(-1);
        asset::PolygonFlagSet flg{};
        flg.is_outdoor   = 1;
        flg.sector_index = -1;
        mesh.polygons.flags.push_back(flg);
        };
      addTri(v00, v11, v01);
      addTri(v00, v10, v11);
      }
    }
  return mesh;
  }

struct PilotFixtures final {
  fs::path gameDir;
  fs::path parkourDir;
  asset::ModelHierarchy xsomaHier;
  asset::ModelHierarchy humansHier;
  };

PilotFixtures preparePilotFixtures(const fs::path& repoRoot, const fs::path& root) {
  PilotFixtures fx{};
  fx.gameDir    = root / "pilot_game";
  fx.parkourDir = root / "parkour";
  fx.xsomaHier  = buildXSomaHierarchy();
  fx.humansHier = buildHumansHierarchy();

  fs::create_directories(fx.gameDir);
  fs::copy(repoRoot / "mods" / "examples" / "empty_game", fx.gameDir,
           fs::copy_options::recursive | fs::copy_options::overwrite_existing);

  const fs::path worldDir = fx.gameDir / "content" / "worlds" / "meadow";
  writeWorldChunks(buildMeadowMesh(), WorldChunkSource{"MEADOW.ZEN", 0, 0}, worldDir, 6400);

  const fs::path modelsDir = fx.gameDir / "content" / "models";
  fs::create_directories(modelsDir);
  ModelData::writeHierarchy(fx.xsomaHier, modelsDir / "HUM_RIG_SOMA.MDH.json");
  ModelData::writeHierarchy(fx.humansHier, modelsDir / "HUMANS.MDH.json");
  ModelData::writeMesh(buildMinimalBodyMesh(), modelsDir / "HUM_BODY_TEST.MDM.json");
  writeRenderRigsJson(modelsDir / "render-rigs.json", "HUM_BODY_TEST.MDM");

  // Base BIP01 clips (25 fps, 20 frames)
  const Quat4 qBipRun   = quatFromAxisAngle(1.f, 0.f, 0.f, 0.25f);
  const Quat4 qBipAtk   = quatFromAxisAngle(0.f, 1.f, 0.f, 0.8f);
  const Quat4 qBipGest  = quatFromAxisAngle(0.f, 0.f, 1.f, 0.9f);
  const Quat4 qBipTorch = quatFromAxisAngle(0.f, 0.f, 1.f, -0.9f);
  const Quat4 qBipClimb = quatFromAxisAngle(1.f, 0.f, 0.f, 0.4f);

  writeManClip(modelsDir / "HUMANS-S_RUN.MAN.json", fx.humansHier, "S_RUN", 1, 20, 25.f, 6, qBipRun);
  writeManClip(modelsDir / "HUMANS-S_RUNL.MAN.json", fx.humansHier, "S_RUNL", 1, 20, 25.f, 20, qBipRun, 250.f);
  writeManClip(modelsDir / "HUMANS-S_FISTRUN.MAN.json", fx.humansHier, "S_FISTRUN", 1, 20, 25.f, 6, qBipRun);
  writeManClip(modelsDir / "HUMANS-T_DIALOGGESTURE_01.MAN.json", fx.humansHier, "T_DIALOGGESTURE_01", 2, 20, 25.f, 15, qBipGest, 0.f, 0.f, true);
  writeManClip(modelsDir / "HUMANS-S_LEGACY_IDLE.MAN.json", fx.humansHier, "S_LEGACY_IDLE", 1, 20, 25.f, 2, qBipRun);
  writeManClip(modelsDir / "HUMANS-S_LEGACY_WALK.MAN.json", fx.humansHier, "S_LEGACY_WALK", 1, 10, 10.f, 20, qBipRun, 100.f, 15.f);
  writeManClip(modelsDir / "HUMANS-S_PINGPONG_90.MAN.json", fx.humansHier, "S_PINGPONG_90", 1, 20, 25.f, 2, qBipRun);
  writeManClip(modelsDir / "HUMANS-S_JUMPUPMID.MAN.json", fx.humansHier, "S_JUMPUPMID", 1, 20, 25.f, 2, qBipClimb);
  writeManClip(modelsDir / "HUMANS-T_UNMIGRATED_OV.MAN.json", fx.humansHier, "T_UNMIGRATED_OV", 2, 20, 25.f, 15, qBipGest, 0.f, 0.f, true);
  writeManClip(modelsDir / "HUMANS-T_FULLBODY_OV_L2.MAN.json", fx.humansHier, "T_FULLBODY_OV_L2", 2, 20, 25.f, 8, qBipTorch, 0.f, 0.f, true);
  writeManClip(modelsDir / "HUMANS-T_INCOMPAT_SKEL.MAN.json", fx.humansHier, "T_INCOMPAT_SKEL", 1, 20, 25.f, 15, qBipGest);
  writeManClip(modelsDir / "HUMANS_1HST2-T_1HATTACKL.MAN.json", fx.humansHier, "T_1HATTACKL", 1, 20, 25.f, 15, qBipAtk, 60.f);
  writeManClip(modelsDir / "HUMANS_TORCH-S_TORCH.MAN.json", fx.humansHier, "S_TORCH", 3, 20, 25.f, 8, qBipTorch, 0.f, 0.f, true);

  auto makeMdsAnim = [](const char* name, uint32_t layer, asset::AnimationFlags flags, bool loop,
                        uint32_t frames, float fps, uint64_t blendInMs, uint64_t blendOutMs) {
    asset::MdsAnimation a{};
    a.name        = name;
    a.layer       = layer;
    a.next        = loop ? name : "S_RUN";
    a.flags       = flags;
    a.direction   = asset::AnimationDirection::FORWARD;
    a.first_frame = 0;
    a.last_frame  = int32_t(frames - 1);
    a.fps         = fps;
    a.speed       = 1.f;
    a.blend_in    = float(blendInMs) * 0.001f;
    a.blend_out   = float(blendOutMs) * 0.001f;
    a.collision_volume_scale = 1.f;
    return a;
    };

  // HUMANS.MSB
  {
    asset::ModelScript ms{};
    ms.skeleton.name = "HUMANS.MDH";
    ms.animations.push_back(makeMdsAnim("S_RUN", 1, asset::AnimationFlags::IDLE, true, 20, 25.f, 120, 120));
    ms.animations.push_back(makeMdsAnim("S_RUNL", 1, asset::AnimationFlags::MOVE, true, 20, 25.f, 120, 120));
    ms.animations.push_back(makeMdsAnim("S_FISTRUN", 1, asset::AnimationFlags::IDLE, true, 20, 25.f, 120, 120));
    ms.animations.push_back(makeMdsAnim("T_DIALOGGESTURE_01", 2, asset::AnimationFlags::NONE, false, 20, 25.f, 150, 250));
    ms.animations.push_back(makeMdsAnim("S_LEGACY_IDLE", 1, asset::AnimationFlags::IDLE, true, 20, 25.f, 220, 150));
    ms.animations.push_back(makeMdsAnim("S_LEGACY_WALK", 1, asset::AnimationFlags::MOVE, true, 10, 10.f, 150, 150));
    ms.animations.push_back(makeMdsAnim("S_PINGPONG_90", 1, asset::AnimationFlags::IDLE, true, 20, 25.f, 120, 120));
    ms.animations.push_back(makeMdsAnim("S_JUMPUPMID", 1, asset::AnimationFlags::FLY, false, 20, 25.f, 150, 150));
    ms.animations.push_back(makeMdsAnim("T_UNMIGRATED_OV", 2, asset::AnimationFlags::NONE, false, 20, 25.f, 150, 150));
    ms.animations.push_back(makeMdsAnim("T_FULLBODY_OV_L2", 2, asset::AnimationFlags::NONE, false, 20, 25.f, 150, 150));
    ms.animations.push_back(makeMdsAnim("T_INCOMPAT_SKEL", 1, asset::AnimationFlags::IDLE, true, 20, 25.f, 120, 120));
    ModelData::writeScript(ms, modelsDir / "HUMANS.MSB.json");
  }

  // HUMANS_1HST2.MSB (pilot combat clip: 25 fps, 20 frames with combat events)
  {
    asset::ModelScript ms{};
    ms.skeleton.name = "HUMANS.MDH";
    auto atk = makeMdsAnim("T_1HATTACKL", 1, asset::AnimationFlags::MOVE, false, 20, 25.f, 80, 100);
    atk.next = "S_RUN";
    {
      asset::MdsEventTag opt{};
      opt.type   = asset::MdsEventType::OPTIMAL_FRAME;
      opt.frame  = 5;
      opt.frames = {5};
      atk.events.push_back(opt);

      asset::MdsEventTag hit{};
      hit.type   = asset::MdsEventType::HIT_END;
      hit.frame  = 10;
      hit.frames = {10};
      atk.events.push_back(hit);

      asset::MdsEventTag parry{};
      parry.type   = asset::MdsEventType::PARRY_FRAME;
      parry.frame  = 2;
      parry.frames = {2, 8};
      atk.events.push_back(parry);

      asset::MdsEventTag combo{};
      combo.type   = asset::MdsEventType::COMBO_WINDOW;
      combo.frame  = 5;
      combo.frames = {5, 15};
      atk.events.push_back(combo);

      asset::MdsSoundEffect sfx{};
      sfx.frame = 5;
      sfx.name  = "WHOOSH";
      sfx.range = 1000.f;
      atk.sfx.push_back(sfx);

      asset::MdsParticleEffect pfx{};
      pfx.frame = 5;
      pfx.index = 0;
      pfx.name  = "PFX_SLASH";
      atk.pfx.push_back(pfx);
    }
    ms.animations.push_back(std::move(atk));
    ModelData::writeScript(ms, modelsDir / "HUMANS_1HST2.MSB.json");
  }

  // HUMANS_TORCH.MSB
  {
    asset::ModelScript ms{};
    ms.skeleton.name = "HUMANS.MDH";
    ms.animations.push_back(makeMdsAnim("S_TORCH", 3, asset::AnimationFlags::NONE, true, 20, 25.f, 150, 200));
    ModelData::writeScript(ms, modelsDir / "HUMANS_TORCH.MSB.json");
  }

  writeTextFile(modelsDir / "models.json", R"({
  "format": "gothic-models",
  "version": 1,
  "files": {
    "HUM_RIG_SOMA.MDH": "HUM_RIG_SOMA.MDH.json",
    "ORC_RIG_SOMA.MDH": "HUM_RIG_SOMA.MDH.json",
    "HUMANS.MDH": "HUMANS.MDH.json",
    "HUM_BODY_TEST.MDM": "HUM_BODY_TEST.MDM.json",
    "HUMANS.MSB": "HUMANS.MSB.json",
    "HUMANS_1HST2.MSB": "HUMANS_1HST2.MSB.json",
    "HUMANS_TORCH.MSB": "HUMANS_TORCH.MSB.json",
    "HUMANS-S_RUN.MAN": "HUMANS-S_RUN.MAN.json",
    "HUMANS-S_RUNL.MAN": "HUMANS-S_RUNL.MAN.json",
    "HUMANS-S_FISTRUN.MAN": "HUMANS-S_FISTRUN.MAN.json",
    "HUMANS-T_DIALOGGESTURE_01.MAN": "HUMANS-T_DIALOGGESTURE_01.MAN.json",
    "HUMANS-S_LEGACY_IDLE.MAN": "HUMANS-S_LEGACY_IDLE.MAN.json",
    "HUMANS-S_LEGACY_WALK.MAN": "HUMANS-S_LEGACY_WALK.MAN.json",
    "HUMANS-S_PINGPONG_90.MAN": "HUMANS-S_PINGPONG_90.MAN.json",
    "HUMANS-S_JUMPUPMID.MAN": "HUMANS-S_JUMPUPMID.MAN.json",
    "HUMANS-T_UNMIGRATED_OV.MAN": "HUMANS-T_UNMIGRATED_OV.MAN.json",
    "HUMANS-T_FULLBODY_OV_L2.MAN": "HUMANS-T_FULLBODY_OV_L2.MAN.json",
    "HUMANS-T_INCOMPAT_SKEL.MAN": "HUMANS-T_INCOMPAT_SKEL.MAN.json",
    "HUMANS_1HST2-T_1HATTACKL.MAN": "HUMANS_1HST2-T_1HATTACKL.MAN.json",
    "HUMANS_TORCH-S_TORCH.MAN": "HUMANS_TORCH-S_TORCH.MAN.json"
  }
})");

  // Native X-SOMA sidecar clips + manifest
  const fs::path xsomaDir = fx.gameDir / "content" / "animations" / "xsoma";
  writeXsomaJsonClip(xsomaDir / "pilot_run.json", "S_RUN", 48, 60.f, true, "Chest",
                     quatFromAxisAngle(0.f, 1.f, 0.f, 0.35f));
  writeXsomaJsonClip(xsomaDir / "pilot_1h_attack.json", "T_1HATTACKL", 48, 60.f, true, "RightArm",
                     quatFromAxisAngle(0.f, 0.f, 1.f, 1.35f), 1.2f);
  writeXsomaJsonClip(xsomaDir / "pilot_gesture.json", "T_DIALOGGESTURE_01", 24, 30.f, false, "RightArm",
                     quatFromAxisAngle(0.f, 0.f, 1.f, 1.25f));
  writeXsomaJsonClip(xsomaDir / "pilot_torch.json", "S_TORCH", 24, 30.f, false, "LeftArm",
                     quatFromAxisAngle(0.f, 0.f, 1.f, -1.1f));
  writeXsomaJsonClip(xsomaDir / "pilot_fullbody_ov_l2.json", "T_FULLBODY_OV_L2", 24, 30.f, true, "LeftArm",
                     quatFromAxisAngle(0.f, 0.f, 1.f, -1.2f));
  writeXsomaJsonClip(xsomaDir / "pilot_pingpong90.json", "S_PINGPONG_90", 48, 60.f, true, "RightArm",
                     quatFromAxisAngle(0.f, 0.f, 1.f, 1.57079633f), 0.f, true);

  writeTextFile(xsomaDir / "manifest.json", R"({
  "format": "gothic-xsoma-animations",
  "version": 1,
  "skeleton": "HUM_RIG_SOMA.MDH",
  "clips": {
    "HUMANS:S_RUN": {
      "file": "pilot_run.json",
      "clip": "S_RUN",
      "layer_mask": "full_body",
      "fps": 60.0
    },
    "HUMANS:S_PINGPONG_90": {
      "file": "pilot_pingpong90.json",
      "clip": "S_PINGPONG_90",
      "layer_mask": "full_body",
      "fps": 60.0
    },
    "HUMANS:T_FULLBODY_OV_L2": {
      "file": "pilot_fullbody_ov_l2.json",
      "clip": "T_FULLBODY_OV_L2",
      "layer_mask": "full_body",
      "fps": 30.0
    },
    "HUMANS_1HST2:T_1HATTACKL": {
      "file": "pilot_1h_attack.json",
      "clip": "T_1HATTACKL",
      "layer_mask": "full_body",
      "fps": 60.0,
      "blend_in_ms": 70,
      "blend_out_ms": 100,
      "root_motion": { "enabled": true, "scale": 1.0 },
      "events": {
        "parry_frame": []
      }
    },
    "HUMANS:T_DIALOGGESTURE_01": {
      "file": "pilot_gesture.json",
      "clip": "T_DIALOGGESTURE_01",
      "layer_mask": "upper_body",
      "mask_root": "Spine1",
      "fps": 30.0,
      "blend_in_ms": 120,
      "blend_out_ms": 250
    },
    "HUMANS_TORCH:S_TORCH": {
      "file": "pilot_torch.json",
      "clip": "S_TORCH",
      "layer_mask": "upper_body",
      "mask_root": "Spine1",
      "fps": 30.0
    }
  }
})");

  writeTextFile(xsomaDir / "incompat_sub.json", R"({
  "format": "gothic-xsoma-animations",
  "version": 1,
  "skeleton": "ORC_RIG_SOMA.MDH",
  "clips": {
    "HUMANS:T_INCOMPAT_SKEL": {
      "file": "pilot_run.json",
      "clip": "S_RUN",
      "layer_mask": "full_body",
      "fps": 60.0
    }
  }
})");

  // Parkour / MotionMatch bank + Layer 2C traversal bank for Path A / Parkour isolation tests
  writeSyntheticParkourBank(fx.parkourDir / "locomatch.parkourclips", 48, false, "T_1HATTACKL");
  writeSyntheticParkourBank(fx.parkourDir / "traversal_xsoma.parkourclips", 48, false, "T_ROLL_FORWARD");
  return fx;
  }

// ============================================================================
// V1 + V2 + V3: Manifest & Path Safety, Discovery, Standalone Guard,
//               Zero BIP01 Retargeting, scaleMdsEventsForClip & Overrides
// ============================================================================
void testV1V2V3WithoutCommandLine(const fs::path& tmpRoot) {
  CHECK(!CommandLine::hasInstance());

  EnvGuard envContent("OPENGOTHIC_CONTENT");
  EnvGuard envBase("OPENGOTHIC_BASE");
  EnvGuard envSidecar("OPENGOTHIC_XSOMA_SIDECAR");
  setEnvVar("OPENGOTHIC_BASE", nullptr);
  setEnvVar("OPENGOTHIC_XSOMA_SIDECAR", nullptr);

  const fs::path v1Root     = tmpRoot / "v1_suite";
  const fs::path baseRoot   = v1Root / "content_base";
  const fs::path extraLow   = v1Root / "content_extra_low";
  const fs::path extraHigh  = v1Root / "content_extra_high";
  const fs::path outsideDir = v1Root / "outside";
  fs::create_directories(baseRoot / "models");
  fs::create_directories(baseRoot / "animations" / "xsoma");
  fs::create_directories(extraLow / "animations" / "xsoma");
  fs::create_directories(extraHigh / "animations" / "xsoma");
  fs::create_directories(outsideDir);

  const auto xsomaHier  = buildXSomaHierarchy();
  const auto humansHier = buildHumansHierarchy();

  // Models in baseRoot (no render-rigs.json so Resources works without CommandLine!)
  ModelData::writeHierarchy(xsomaHier, baseRoot / "models" / "HUM_RIG_SOMA.MDH.json");
  ModelData::writeHierarchy(humansHier, baseRoot / "models" / "HUMANS.MDH.json");
  ModelData::writeHierarchy(humansHier, baseRoot / "models" / "TESTHUM.MDH.json");
  ModelData::writeHierarchy(humansHier, baseRoot / "models" / "OVERHUM.MDH.json");

  const Quat4 qBip = quatFromAxisAngle(0.f, 1.f, 0.f, 0.5f);
  writeManClip(baseRoot / "models" / "TESTHUM-T_COMBAT.MAN.json", humansHier, "T_COMBAT", 1, 20, 25.f, 15, qBip, 40.f);
  writeManClip(baseRoot / "models" / "TESTHUM-T_GESTURE.MAN.json", humansHier, "T_GESTURE", 2, 20, 25.f, 8, qBip);
  writeManClip(baseRoot / "models" / "TESTHUM-T_GLB_CLIP.MAN.json", humansHier, "T_GLB_CLIP", 1, 20, 25.f, 15, qBip);
  writeManClip(baseRoot / "models" / "TESTHUM-T_PARKOUR_CLIP.MAN.json", humansHier, "T_PARKOUR_CLIP", 1, 20, 25.f, 15, qBip);
  writeManClip(baseRoot / "models" / "TESTHUM-T_BAD_BIP.MAN.json", humansHier, "T_BAD_BIP", 1, 20, 25.f, 15, qBip);
  writeManClip(baseRoot / "models" / "TESTHUM-T_BAD_SYMLINK.MAN.json", humansHier, "T_BAD_SYMLINK", 1, 20, 25.f, 15, qBip);
  writeManClip(baseRoot / "models" / "TESTHUM-T_OVERRIDE.MAN.json", humansHier, "T_OVERRIDE", 1, 20, 25.f, 15, qBip);
  writeManClip(baseRoot / "models" / "TESTHUM-S_IDLE.MAN.json", humansHier, "S_IDLE", 1, 20, 25.f, 2, qBip);
  writeManClip(baseRoot / "models" / "NOHIER-T_NH.MAN.json", humansHier, "T_NH", 1, 20, 25.f, 15, qBip);
  writeManClip(baseRoot / "models" / "OVERHUM-T_OV.MAN.json", humansHier, "T_OV", 1, 20, 25.f, 15, qBip);
  writeManClip(baseRoot / "models" / "OVERHUM-S_RETGT.MAN.json", humansHier, "S_RETGT", 1, 20, 25.f, 15, qBip);

  auto mkCombatHdr = [](const char* name, uint32_t layer) {
    asset::MdsAnimation a{};
    a.name        = name;
    a.layer       = layer;
    a.next        = "S_IDLE";
    a.flags       = asset::AnimationFlags::MOVE;
    a.direction   = asset::AnimationDirection::FORWARD;
    a.first_frame = 0;
    a.last_frame  = 19;
    a.fps         = 25.f;
    a.speed       = 1.f;
    a.blend_in    = 0.1f;
    a.blend_out   = 0.1f;
    a.collision_volume_scale = 1.f;
    {
      asset::MdsEventTag opt{};
      opt.type = asset::MdsEventType::OPTIMAL_FRAME; opt.frame = 5; opt.frames = {5};
      a.events.push_back(opt);
      asset::MdsEventTag hit{};
      hit.type = asset::MdsEventType::HIT_END; hit.frame = 10; hit.frames = {10};
      a.events.push_back(hit);
      asset::MdsEventTag parry{};
      parry.type = asset::MdsEventType::PARRY_FRAME; parry.frame = 2; parry.frames = {2, 8};
      a.events.push_back(parry);
      asset::MdsEventTag combo{};
      combo.type = asset::MdsEventType::COMBO_WINDOW; combo.frame = 5; combo.frames = {5, 15};
      a.events.push_back(combo);
      asset::MdsSoundEffect sfx{};
      sfx.frame = 5; sfx.name = "WHOOSH"; sfx.range = 1000.f;
      a.sfx.push_back(sfx);
      asset::MdsParticleEffect pfx{};
      pfx.frame = 5; pfx.index = 0; pfx.name = "PFX_SPARK";
      a.pfx.push_back(pfx);
    }
    return a;
    };

  // TESTHUM.MSB (Path 1: matchingSpecs.empty(), with aliases)
  {
    asset::ModelScript ms{};
    ms.skeleton.name = "TESTHUM.MDH";
    ms.animations.push_back(mkCombatHdr("T_COMBAT", 1));
    auto gest = mkCombatHdr("T_GESTURE", 2);
    gest.flags = asset::AnimationFlags::NONE;
    ms.animations.push_back(gest);
    ms.animations.push_back(mkCombatHdr("T_GLB_CLIP", 1));
    ms.animations.push_back(mkCombatHdr("T_PARKOUR_CLIP", 1));
    ms.animations.push_back(mkCombatHdr("T_BAD_BIP", 1));
    ms.animations.push_back(mkCombatHdr("T_BAD_SYMLINK", 1));
    ms.animations.push_back(mkCombatHdr("T_OVERRIDE", 1));
    auto idle = mkCombatHdr("S_IDLE", 1);
    idle.flags = asset::AnimationFlags::IDLE;
    idle.events.clear();
    ms.animations.push_back(idle);
    ms.aliases.push_back({"T_ALIAS_COMBAT", 1, "S_IDLE", 0.1f, 0.1f, asset::AnimationFlags::MOVE, "T_COMBAT", asset::AnimationDirection::FORWARD});
    ms.aliases.push_back({"T_ALIAS_EXPLICIT", 1, "S_IDLE", 0.1f, 0.1f, asset::AnimationFlags::MOVE, "T_COMBAT", asset::AnimationDirection::FORWARD});
    ModelData::writeScript(ms, baseRoot / "models" / "TESTHUM.MSB.json");
  }
  // NOHIER.MSB (Path 2: !hasHierarchy, even when meshes.json requests a clip override)
  {
    asset::ModelScript ms{};
    ms.skeleton.name = "NOHIER_MISSING.MDH";
    ms.animations.push_back(mkCombatHdr("T_NH", 1));
    ModelData::writeScript(ms, baseRoot / "models" / "NOHIER.MSB.json");
  }
  // OVERHUM.MSB (Path 3: matchingSpecs non-empty AND hasHierarchy)
  {
    asset::ModelScript ms{};
    ms.skeleton.name = "OVERHUM.MDH";
    ms.animations.push_back(mkCombatHdr("T_OV", 1));
    ms.animations.push_back(mkCombatHdr("S_RETGT", 1));
    ModelData::writeScript(ms, baseRoot / "models" / "OVERHUM.MSB.json");
  }

  writeTextFile(baseRoot / "models" / "models.json", R"({
  "format": "gothic-models",
  "version": 1,
  "files": {
    "HUM_RIG_SOMA.MDH": "HUM_RIG_SOMA.MDH.json",
    "ORC_RIG_SOMA.MDH": "HUM_RIG_SOMA.MDH.json",
    "HUMANS.MDH": "HUMANS.MDH.json",
    "TESTHUM.MDH": "TESTHUM.MDH.json",
    "OVERHUM.MDH": "OVERHUM.MDH.json",
    "TESTHUM.MSB": "TESTHUM.MSB.json",
    "NOHIER.MSB": "NOHIER.MSB.json",
    "OVERHUM.MSB": "OVERHUM.MSB.json",
    "TESTHUM-T_COMBAT.MAN": "TESTHUM-T_COMBAT.MAN.json",
    "TESTHUM-T_GESTURE.MAN": "TESTHUM-T_GESTURE.MAN.json",
    "TESTHUM-T_GLB_CLIP.MAN": "TESTHUM-T_GLB_CLIP.MAN.json",
    "TESTHUM-T_PARKOUR_CLIP.MAN": "TESTHUM-T_PARKOUR_CLIP.MAN.json",
    "TESTHUM-T_BAD_BIP.MAN": "TESTHUM-T_BAD_BIP.MAN.json",
    "TESTHUM-T_BAD_SYMLINK.MAN": "TESTHUM-T_BAD_SYMLINK.MAN.json",
    "TESTHUM-T_OVERRIDE.MAN": "TESTHUM-T_OVERRIDE.MAN.json",
    "TESTHUM-S_IDLE.MAN": "TESTHUM-S_IDLE.MAN.json",
    "NOHIER-T_NH.MAN": "NOHIER-T_NH.MAN.json",
    "OVERHUM-T_OV.MAN": "OVERHUM-T_OV.MAN.json",
    "OVERHUM-S_RETGT.MAN": "OVERHUM-S_RETGT.MAN.json"
  }
})");

  // Trigger Path 2 (!hasHierarchy) and Path 3 (retargeted S_RETGT) via content/meshes/meshes.json
  writeXsomaJsonClip(baseRoot / "meshes" / "retgt_clip.json", "S_RETGT", 30, 60.f, true, "RightArm",
                     quatFromAxisAngle(0.f, 1.f, 0.f, 0.5f));
  writeTextFile(baseRoot / "meshes" / "meshes.json", R"({
  "NOHIER": { "overrides": { "T_NH_UNUSED": "retgt_clip.json" } },
  "OVERHUM": { "overrides": { "S_RETGT": "retgt_clip.json" } }
})");

  // Create X-SOMA clips in baseRoot + extra roots + outsideDir
  const Quat4 qCombat = quatFromAxisAngle(0.f, 0.f, 1.f, 1.1f);
  const Quat4 qGest   = quatFromAxisAngle(0.f, 0.f, 1.f, 0.9f);
  const Quat4 qGlb    = quatFromAxisAngle(0.f, 1.f, 0.f, 0.7f);
  const Quat4 qExtra  = quatFromAxisAngle(0.f, 1.f, 0.f, 0.4f);

  writeXsomaJsonClip(baseRoot / "animations" / "xsoma" / "combat.json", "T_COMBAT", 48, 60.f, true, "RightArm", qCombat, 1.0f);
  writeXsomaJsonClip(baseRoot / "animations" / "xsoma" / "gesture_partial.json", "T_GESTURE", 24, 30.f, false, "RightArm", qGest);
  writeXsomaAnimGlb(baseRoot / "animations" / "xsoma" / "combat_glb.glb", "T_GLB_CLIP", 48, 60.f, qGlb);
  writeXsomaAnimGlb(outsideDir / "evil.glb", "T_BAD_SYMLINK", 24, 30.f, qGlb);
  (void)tryCreateSymlink(outsideDir / "evil.glb", baseRoot / "animations" / "xsoma" / "sym_evil.glb");
  writeSyntheticParkourBank(baseRoot / "animations" / "xsoma" / "loco.parkourclips", 48, false);
  writeSyntheticParkourBank(baseRoot / "animations" / "xsoma" / "loco_var.parkourclips", 8, false, "T_1HATTACKL", true);

  // BIP01-named track masquerading as X-SOMA
  writeTextFile(baseRoot / "animations" / "xsoma" / "bad_bip.json", R"({
  "format": 1, "fps": 60,
  "skeleton": [
    {"name": "BIP01 PELVIS", "parent": -1, "translation": [0, 1, 0]},
    {"name": "BIP01 SPINE",  "parent":  0, "translation": [0, 0.2, 0]}
  ],
  "clips": [{"name": "T_BAD_BIP", "fps": 60, "tracks": [
    {"bone": "BIP01 SPINE", "times": [0, 0.5], "rotation": [[0,0,0,1],[0,0.5,0,0.8660254]]}
  ]}]
})");

  // Non-manifest JSON file in xsoma/ (clip library) must be skipped cleanly
  writeXsomaJsonClip(baseRoot / "animations" / "xsoma" / "not_a_manifest.json", "IGNORE_ME", 10, 30.f, true, "Chest", qExtra);

  // Sub-manifest a_sub.json vs manifest.json in baseRoot (manifest.json must win within same root!)
  writeTextFile(baseRoot / "animations" / "xsoma" / "a_sub.json", R"({
  "format": "gothic-xsoma-animations",
  "version": 1,
  "skeleton": "HUM_RIG_SOMA.MDH",
  "clips": {
    "TESTHUM:T_COMBAT": { "file": "gesture_partial.json", "clip": "T_GESTURE", "fps": 30.0 },
    "TESTHUM:T_ALIAS_EXPLICIT": { "file": "combat_glb.glb", "clip": "T_GLB_CLIP", "fps": 60.0 },
    "NOHIER:T_NH": { "file": "combat.json", "clip": "T_COMBAT", "fps": 60.0 },
    "OVERHUM:T_OV": { "file": "combat.json", "clip": "T_COMBAT", "fps": 60.0 }
  }
})");

  // Adversarial manifest tests via scanManifests directly
  {
    const fs::path advRoot = v1Root / "adv_root";
    fs::create_directories(advRoot / "animations" / "xsoma");
    writeXsomaJsonClip(advRoot / "animations" / "xsoma" / "ok.json", "OK", 10, 30.f, false, "RightArm", qGest);

    // Non-object JSON
    writeTextFile(advRoot / "animations" / "xsoma" / "bad_arr.json", "[1, 2, 3]");
    // Wrong format / version
    writeTextFile(advRoot / "animations" / "xsoma" / "bad_fmt.json",
                  R"({"format":"other","version":1,"clips":{}})");
    writeTextFile(advRoot / "animations" / "xsoma" / "bad_ver.json",
                  R"({"format":"gothic-xsoma-animations","version":2,"clips":{}})");

    std::string nulJson =
        "{\"format\":\"gothic-xsoma-animations\",\"version\":1,\"clips\":{"
        "\"TESTHUM:BAD_NUL\":{\"file\":\"a\\u0000b.json\"},"
        "\"TESTHUM:BAD_TRAV\":{\"file\":\"../outside/evil.glb\"},"
        "\"TESTHUM:BAD_ABS\":{\"file\":\"/tmp/evil.glb\"},"
        "\"TESTHUM:BAD_WIN\":{\"file\":\"C:\\\\evil.glb\"},"
        "\"TESTHUM:BAD_FPS_ZERO\":{\"file\":\"ok.json\",\"fps\":0},"
        "\"TESTHUM:BAD_FPS_NEG\":{\"file\":\"ok.json\",\"fps\":-30},"
        "\"TESTHUM:GOOD_EMPTY_EV\":{\"file\":\"ok.json\",\"events\":{\"parry_frame\":[]}}"
        "}}";
    writeTextFile(advRoot / "animations" / "xsoma" / "manifest.json", nulJson);

    XsomaSidecar::ManifestIndex idx;
    XsomaSidecar::scanManifests({advRoot}, {}, idx);
    CHECK(idx.indexed);
    CHECK(idx.find("TESTHUM:BAD_NUL") == nullptr);
    CHECK(idx.find("TESTHUM:BAD_TRAV") == nullptr);
    CHECK(idx.find("TESTHUM:BAD_ABS") == nullptr);
    CHECK(idx.find("TESTHUM:BAD_WIN") == nullptr);
    CHECK(idx.find("TESTHUM:BAD_FPS_ZERO") == nullptr);
    CHECK(idx.find("TESTHUM:BAD_FPS_NEG") == nullptr);
    const auto* good = idx.find("TESTHUM:GOOD_EMPTY_EV");
    CHECK(good != nullptr);
    CHECK(good != nullptr && good->events.hasParryFrame && good->events.parryFrame.empty());
  }

  // Main manifest in baseRoot (overrides TESTHUM:T_COMBAT from a_sub.json!)
  writeTextFile(baseRoot / "animations" / "xsoma" / "manifest.json", R"({
  "format": "gothic-xsoma-animations",
  "version": 1,
  "skeleton": "HUM_RIG_SOMA.MDH",
  "clips": {
    "TESTHUM:T_COMBAT": {
      "file": "combat.json",
      "clip": "T_COMBAT",
      "layer_mask": "full_body",
      "fps": 60.0,
      "events": {
        "parry_frame": []
      }
    },
    "TESTHUM:T_GESTURE": {
      "file": "gesture_partial.json",
      "clip": "T_GESTURE",
      "layer_mask": "upper_body",
      "mask_root": "Spine1",
      "fps": 30.0,
      "root_motion": { "enabled": true, "scale": 1.0 }
    },
    "TESTHUM:T_GLB_CLIP": {
      "file": "combat_glb.glb",
      "clip": "T_GLB_CLIP",
      "layer_mask": "full_body",
      "fps": 60.0
    },
    "TESTHUM:T_PARKOUR_CLIP": {
      "file": "loco.parkourclips",
      "clip": "T_1HATTACKL",
      "layer_mask": "full_body",
      "fps": 60.0
    },
    "TESTHUM:T_OVERRIDE": {
      "file": "combat.json",
      "clip": "T_COMBAT",
      "layer_mask": "full_body",
      "fps": 60.0,
      "events": {
        "opt_frame": [999],
        "parry_frame": [],
        "sfx": [{ "frame": 100, "id": "CUSTOM_SWING", "range": 1500.0 }]
      }
    },
    "TESTHUM:T_BAD_BIP": {
      "file": "bad_bip.json",
      "clip": "T_BAD_BIP"
    },
    "TESTHUM:T_BAD_SYMLINK": {
      "file": "sym_evil.glb",
      "clip": "T_BAD_SYMLINK"
    },
    "TESTHUM:BAD_TRAVERSAL": {
      "file": "../../outside/evil.glb",
      "clip": "T_BAD_SYMLINK"
    }
  }
})");

  // Extra content directories (for precedence + setExtraContentDirs cache invalidation)
  writeXsomaJsonClip(extraLow / "animations" / "xsoma" / "extra_low.json", "T_OVERRIDE", 24, 30.f, true, "Chest", qExtra);
  writeXsomaJsonClip(extraHigh / "animations" / "xsoma" / "extra_high.json", "T_OVERRIDE", 36, 45.f, true, "Chest", qExtra);
  writeTextFile(extraLow / "animations" / "xsoma" / "manifest.json", R"({
  "format": "gothic-xsoma-animations",
  "version": 1,
  "skeleton": "HUM_RIG_SOMA.MDH",
  "clips": {
    "TESTHUM:T_OVERRIDE": { "file": "extra_low.json", "clip": "T_OVERRIDE", "fps": 30.0 }
  }
})");
  writeTextFile(extraHigh / "animations" / "xsoma" / "manifest.json", R"({
  "format": "gothic-xsoma-animations",
  "version": 1,
  "skeleton": "HUM_RIG_SOMA.MDH",
  "clips": {
    "TESTHUM:T_OVERRIDE": { "file": "extra_high.json", "clip": "T_OVERRIDE", "fps": 45.0 }
  }
})");

  // Run Resources WITHOUT CommandLine instance!
  setEnvVar("OPENGOTHIC_CONTENT", baseRoot.string().c_str());
  Resources resources; // Note: Resources() resets standaloneMode based on CommandLine; enable standalone mode afterwards.
  Resources::setStandaloneMode(true);
  Resources::setExtraContentDirs({baseRoot});

  // First load with OPENGOTHIC_XSOMA_SIDECAR=0 to snapshot baseline BIP01 samples for V2
  XsomaSidecar::setEnabled(false);
  Resources::setExtraContentDirs({baseRoot});
  const Animation* baseAnimOff = Resources::loadAnimation("TESTHUM.MDS");
  CHECK(baseAnimOff != nullptr);
  const auto* baseCombatOff = baseAnimOff->sequence("T_COMBAT");
  CHECK(baseCombatOff != nullptr && baseCombatOff->xsoma == nullptr && baseCombatOff->data != nullptr);
  const std::vector<asset::AnimationSample> baselineSamples = baseCombatOff->data->samples;
  const std::vector<uint32_t>               baselineNodeIdx = baseCombatOff->data->nodeIndex;

  // Re-enable sidecars and reload via setExtraContentDirs (cache invalidation)
  XsomaSidecar::resetEnabled();
  Resources::setExtraContentDirs({baseRoot});

  const Animation* anim = Resources::loadAnimation("TESTHUM.MDS");
  CHECK(anim != nullptr);

  // V1: Path 1, Path 2, Path 3 attachment
  const Animation* noHierAnim = Resources::loadAnimation("NOHIER.MDS");
  CHECK(noHierAnim != nullptr);
  CHECK(noHierAnim->sequence("T_NH") != nullptr && noHierAnim->sequence("T_NH")->xsoma != nullptr);

  const Animation* overHumAnim = Resources::loadAnimation("OVERHUM.MDS");
  CHECK(overHumAnim != nullptr);
  CHECK(overHumAnim->sequence("T_OV") != nullptr && overHumAnim->sequence("T_OV")->xsoma != nullptr);
  CHECK(overHumAnim->sequence("S_RETGT") != nullptr && overHumAnim->sequence("S_RETGT")->data->numFrames == 30u);

  // V1: Alias attachment + explicit alias override
  const auto* aliasCombat = anim->sequence("T_ALIAS_COMBAT");
  const auto* aliasExp    = anim->sequence("T_ALIAS_EXPLICIT");
  const auto* combatSeq   = anim->sequence("T_COMBAT");
  const auto* glbSeq      = anim->sequence("T_GLB_CLIP");
  CHECK(combatSeq != nullptr && combatSeq->xsoma != nullptr);
  CHECK(glbSeq != nullptr && glbSeq->xsoma != nullptr);
  CHECK(aliasCombat != nullptr && aliasCombat->xsoma != nullptr);
  CHECK(aliasCombat->xsoma->xsomaSamples.size() == combatSeq->xsoma->xsomaSamples.size());
  CHECK(aliasExp != nullptr && aliasExp->xsoma != nullptr);
  CHECK(aliasExp->xsoma->key == "TESTHUM:T_ALIAS_EXPLICIT");

  // V1: Rejections (BIP01 track, symlink escape, traversal)
  CHECK(anim->sequence("T_BAD_BIP") != nullptr && anim->sequence("T_BAD_BIP")->xsoma == nullptr);
  CHECK(anim->sequence("T_BAD_SYMLINK") != nullptr && anim->sequence("T_BAD_SYMLINK")->xsoma == nullptr);
  CHECK(anim->sequence("BAD_TRAVERSAL") == nullptr);

  // V1: Partial/fingerless JSON (<60 joints) + .glb + .parkourclips
  const auto* gestSeq = anim->sequence("T_GESTURE");
  CHECK(gestSeq != nullptr && gestSeq->xsoma != nullptr);
  CHECK(gestSeq->xsoma->layerMask == Animation::XsomaClipData::LayerMask::UpperBody);
  CHECK(gestSeq->xsoma->xsomaNodeIndex.size() < 60);
  CHECK(!gestSeq->xsoma->timing.hasMoveTr); // V3: UpperBody must have hasMoveTr == false
  CHECK(gestSeq->xsoma->timing.tr.empty());

  const auto* parkSeq = anim->sequence("T_PARKOUR_CLIP");
  CHECK(parkSeq != nullptr && parkSeq->xsoma != nullptr);
  CHECK(parkSeq->xsoma->timing.numFrames == 48u);
  CHECK(nearF(parkSeq->xsoma->timing.fpsRate, 60.f));
  // Codex #4 regression: .parkourclips bank root_delta displacement is preserved in timing.moveTr / tr / speed
  CHECK(parkSeq->xsoma->timing.hasMoveTr);
  CHECK(parkSeq->xsoma->timing.tr.size() == 47u);
  CHECK(nearF(parkSeq->xsoma->timing.moveTr.z, 2.5f * 47.f, 0.5f));
  CHECK(parkSeq->speed(200, 100, true).z > 10.f);

  // Codex #2 follow-up regression: bank root_delta[f-1] is integrated into sample f (excludes terminal f=N-1 delta)
  {
    XsomaSidecar::ManifestClipEntry varEntry{};
    varEntry.key = "TESTHUM:T_VAR_BANK";
    varEntry.file = fs::weakly_canonical(baseRoot / "animations" / "xsoma" / "loco_var.parkourclips");
    varEntry.xsomaRootDir = fs::weakly_canonical(baseRoot / "animations" / "xsoma");
    varEntry.clip = "T_1HATTACKL";
    varEntry.skeletonName = "HUM_RIG_SOMA.MDH";
    varEntry.layerMask = Animation::XsomaClipData::LayerMask::FullBody;
    varEntry.fps = 60.f;
    const Skeleton varXsomaSkel(xsomaHier, nullptr, "HUM_RIG_SOMA.MDH");
    XsomaSidecar::LoadCallbacks cbs{};
    cbs.loadTargetSkeleton = [&](std::string_view) { return &varXsomaSkel; };
    cbs.loadMotionBank = [](const fs::path& p) {
      auto b = std::make_shared<MotionMatchBank>();
      return b->load(p) ? b : nullptr;
      };
    const auto varClip = XsomaSidecar::buildClipData(varEntry, "TESTHUM", "T_VAR_BANK", *parkSeq, cbs);
    CHECK(varClip != nullptr);
    if(varClip != nullptr) {
      CHECK(varClip->timing.hasMoveTr);
      CHECK(varClip->timing.tr.size() == 7u);
      // tr[r] is cumulative position at frame r (r=0..N-2):
      // frame 0: (0,0,0); frame 1 consumes delta[0] = (0,0,10) at accYaw=0 -> tr[1] == (0,0,10)
      CHECK(nearF(varClip->timing.tr[0].x, 0.f, 1e-3f));
      CHECK(nearF(varClip->timing.tr[0].z, 0.f, 1e-3f));
      CHECK(nearF(varClip->timing.tr[1].x, 0.f, 1e-3f));
      CHECK(nearF(varClip->timing.tr[1].z, 10.f, 1e-3f));
      // frame 2 consumes delta[1] = (0,0,2) rotated by accYaw=0.5 -> tr[2] == tr[1] + (sin(0.5)*2, 0, cos(0.5)*2)
      CHECK(nearF(varClip->timing.tr[2].x, std::sin(0.5f) * 2.f, 1e-3f));
      CHECK(nearF(varClip->timing.tr[2].z, 10.f + std::cos(0.5f) * 2.f, 1e-3f));
      // Terminal delta[7] = 999 MUST NOT be included in total moveTr!
      const float expectedX = std::sin(0.5f) * 2.f * 6.f;
      const float expectedZ = 10.f + std::cos(0.5f) * 2.f * 6.f;
      CHECK(nearF(varClip->timing.moveTr.x, expectedX, 1e-2f));
      CHECK(nearF(varClip->timing.moveTr.z, expectedZ, 1e-2f));
      }
  }

  // V2: Zero BIP01 retargeting — seq->data->samples & nodeIndex bit-identical; xsomaNodeIndex strictly HUM_RIG_SOMA
  CHECK(combatSeq->data->nodeIndex == baselineNodeIdx);
  CHECK(combatSeq->data->samples.size() == baselineSamples.size());
  CHECK(std::memcmp(combatSeq->data->samples.data(), baselineSamples.data(),
                    baselineSamples.size() * sizeof(asset::AnimationSample)) == 0);
  const Skeleton xsomaSkelObj(xsomaHier, nullptr, "HUM_RIG_SOMA.MDH");
  const Skeleton* xsomaSkel = &xsomaSkelObj;
  for(uint32_t idx : combatSeq->xsoma->xsomaNodeIndex) {
    CHECK(idx < xsomaSkel->nodes.size());
    CHECK(xsomaSkel->nodes[idx].name.rfind("BIP01", 0) != 0);
    }
  // Verify RightArm sample at last frame in xsomaSamples equals exact qCombat rotation (zero double retargeting!)
  {
    const size_t rightArmNode = xsomaSkel->findNode("RightArm");
    size_t col = size_t(-1);
    for(size_t c = 0; c < combatSeq->xsoma->xsomaNodeIndex.size(); ++c) {
      if(combatSeq->xsoma->xsomaNodeIndex[c] == rightArmNode) {
        col = c;
        break;
        }
      }
    CHECK(col != size_t(-1));
    const auto& lastSample = combatSeq->xsoma->xsomaSamples[47 * combatSeq->xsoma->xsomaNodeIndex.size() + col];
    const auto lib = AnimRetarget::loadLibrary(baseRoot / "animations" / "xsoma" / "combat.json");
    const size_t libLast = (lib.clips[0].frame_count - 1) * lib.clips[0].node_indices.size();
    size_t libCol = size_t(-1);
    for(size_t k = 0; k < lib.clips[0].node_indices.size(); ++k) {
      if(lib.hierarchy.nodes[lib.clips[0].node_indices[k]].name == "RightArm")
        libCol = k;
      }
    CHECK(libCol != size_t(-1));
    CHECK(sampleRotAngleDeg(lastSample, lib.clips[0].samples[libLast + libCol]) < 0.05f);
  }

  // V3: scaleMdsEventsForClip (25 fps 20f -> 60 fps 48f, ratio = 2.4) + explicit overrides + Sequence::*(preferXsoma)
  {
    // T_COMBAT: opt_frame [5]->[12], hit_end [10]->[24], combo_window [5,15]->[12,36], sfx [5]->[12], parry_frame cleared via []!
    const auto& xt = combatSeq->timingData(true);
    CHECK(xt.numFrames == 48u);
    CHECK(nearF(xt.fpsRate, 60.f));
    CHECK(xt.hasMoveTr);
    CHECK(xt.tr.size() == 47u);
    CHECK(nearF(xt.moveTr.z, 100.f, 0.5f)); // 1.0m -> 100 cm
    CHECK(xt.defParFrame.empty());           // cleared by "parry_frame": []!
    CHECK(xt.sfx.size() == 1 && xt.sfx[0].frame == 12);
    CHECK(xt.pfx.size() == 1 && xt.pfx[0].frame == 12);

    auto findEv = [&](asset::MdsEventType t) -> std::vector<int32_t> {
      for(const auto& e : xt.events)
        if(e.type == t)
          return e.frames;
      return {};
      };
    CHECK(findEv(asset::MdsEventType::OPTIMAL_FRAME) == (std::vector<int32_t>{12}));
    CHECK(findEv(asset::MdsEventType::HIT_END) == (std::vector<int32_t>{24}));
    CHECK(findEv(asset::MdsEventType::COMBO_WINDOW) == (std::vector<int32_t>{12, 36}));
    CHECK(findEv(asset::MdsEventType::PARRY_FRAME).empty());

    // Sequence::* timing routing
    // 48 frames @ 60 fps = 800 ms, 20 frames @ 25 fps = 800 ms; with T_OVERRIDE at 30/45 fps totalTime differs!
    CHECK(nearF(combatSeq->totalTime(true), 48.f * 1000.f / 60.f, 1.f));
    CHECK(combatSeq->isPrehit(1000, 1100, true));   // frame ~6 < 12
    CHECK(!combatSeq->isPrehit(1000, 1250, true));  // frame ~15 >= 12
    // scaled combo window [12, 36] @ 60 fps -> [200ms, 600ms]
    CHECK(!combatSeq->isInComboWindow(150, 0, true));
    CHECK(combatSeq->isInComboWindow(350, 0, true));
    // defWindow / defHitEnd
    CHECK(combatSeq->isDefWindow(300, true));
    CHECK(!combatSeq->isDefWindow(700, true));

    Animation::EvCount evCount{};
    combatSeq->processEvents(1000, 1000, 1300, evCount, nullptr, true);
    CHECK(evCount.def_opt_frame == 1);

    const Tempest::Vec3 spd = combatSeq->speed(200, 100, true);
    CHECK(spd.z > 5.f);

    // T_OVERRIDE: explicit opt_frame [999] clamped to 47, explicit sfx [100] clamped to 47, non-overridden hit_end scaled to 24
    const auto* ovSeq = anim->sequence("T_OVERRIDE");
    CHECK(ovSeq != nullptr && ovSeq->xsoma != nullptr);
    const auto& oxt = ovSeq->timingData(true);
    CHECK(oxt.sfx.size() == 1 && oxt.sfx[0].frame == 47 && oxt.sfx[0].name == "CUSTOM_SWING");
    bool sawOpt47 = false, sawHit24 = false;
    for(const auto& e : oxt.events) {
      if(e.type == asset::MdsEventType::OPTIMAL_FRAME && e.frames == (std::vector<int32_t>{47}))
        sawOpt47 = true;
      if(e.type == asset::MdsEventType::HIT_END && e.frames == (std::vector<int32_t>{24}))
        sawHit24 = true;
      }
    CHECK(sawOpt47 && sawHit24);
  }

  // V1: Precedence (lowest-to-highest content stack, matching Resources::contentDirs() / indexMeshOverrides()):
  // {baseRoot, extraLow, extraHigh} -> extraHigh wins over extraLow over baseRoot;
  // AND setExtraContentDirs invalidates/reloads sidecars!
  {
    Resources::setExtraContentDirs({baseRoot, extraLow, extraHigh});
    const Animation* reloaded = Resources::loadAnimation("TESTHUM.MDS");
    CHECK(reloaded != nullptr);
    const auto* ov = reloaded->sequence("T_OVERRIDE");
    CHECK(ov != nullptr && ov->xsoma != nullptr);
    if(ov != nullptr && ov->xsoma != nullptr) {
      CHECK(ov->xsoma->timing.numFrames == 36u);
      CHECK(nearF(ov->xsoma->timing.fpsRate, 45.f));
      CHECK(nearF(ov->totalTime(true), 36.f * 1000.f / 45.f, 1.f));
      }

    // Also verify lowest-to-highest merge via scanManifests (later layer overwrites earlier layer)
    XsomaSidecar::ManifestIndex precIdx;
    XsomaSidecar::scanManifests({baseRoot, extraLow, extraHigh}, {}, precIdx);
    const auto* e = precIdx.find("TESTHUM:T_OVERRIDE");
    CHECK(e != nullptr && e->fps.has_value() && nearF(*e->fps, 45.f));
    // And non-standalone Resources::contentDirs() puts OPENGOTHIC_CONTENT at back (highest priority)
    Resources::setStandaloneMode(false);
    const auto dirs = Resources::contentDirs();
    CHECK(dirs.size() >= 4);
    CHECK(dirs.front() == baseRoot);
    CHECK(dirs.back() == baseRoot); // OPENGOTHIC_CONTENT=baseRoot appended last (highest priority)
    Resources::setStandaloneMode(true);
  }

  // V3: Pose::seqData & Pose::animRelative via setXsomaShadowRig
  {
    const Skeleton* humSkel = Resources::loadSkeleton("TESTHUM.MDS");
    CHECK(humSkel != nullptr);

    // Build RenderRig directly via RenderRigIndex for shadow sampling verification
    const fs::path rigPath = v1Root / "shadow_rig.json";
    writeRenderRigsJson(rigPath, "HUM_BODY_TEST.MDM");
    RenderRigIndex rigIdx(
        [&](std::string_view rec, asset::ModelHierarchy& out) {
          if(rec == "HUM_RIG_SOMA.MDH") { out = xsomaHier; return true; }
          if(rec == "HUMANS.MDH") { out = humansHier; return true; }
          return false;
          },
        [](const std::string&) {});
    rigIdx.read(rigPath);
    const RenderRig* rig = rigIdx.rig("HUM_RIG_SOMA");
    CHECK(rig != nullptr);

    AnimationSolver solver;
    solver.setSkeleton(humSkel);
    Pose pose;
    pose.setSkeleton(humSkel);
    pose.setUseXsomaSidecars(true);
    pose.setXsomaShadowRig(rig, xsomaSkel);

    const auto* atkSeq = humSkel->sequence("T_COMBAT");
    CHECK(atkSeq != nullptr && atkSeq->xsoma != nullptr);
    CHECK(&pose.seqData(atkSeq) == &atkSeq->xsoma->timing);
    CHECK(pose.startAnim(solver, atkSeq, 0, BS_HIT, Pose::Force, 100));
    const size_t rootIdx = humSkel->findRootNode();
    const size_t rHandIdx = humSkel->findNode("ZS_RIGHTHAND");
    Tempest::Matrix4x4 m0, m1;
    CHECK(pose.animRelative("T_COMBAT", 0.0f, rootIdx, rHandIdx, m0));
    CHECK(pose.animRelative("T_COMBAT", 1.0f, rootIdx, rHandIdx, m1));
    CHECK(posDistance(m0, m1) > 10.f); // X-SOMA arm rotation visibly moves shadow ZS_RIGHTHAND!
  }

  Resources::setExtraContentDirs({});
  std::cout << "PASS: V1 (Manifest, safety, precedence, cache invalidation, no CommandLine), V2 (Zero BIP01 retarget), V3 (Event scaling & overrides)\n";
  }

// ============================================================================
// V4 + V5 + V6 + V7: Direct Evaluation, blowTime, Shadow Pose, Pilot Combat,
//                    Quintic Inertialization, Overlays (Path A/B/Hybrid/2C),
//                    and Coverage Telemetry
// ============================================================================
void testV4V5V6V7WithPilotWorld(const fs::path& repoRoot, const fs::path& tmpRoot) {
  EnvGuard envBase("OPENGOTHIC_BASE");
  EnvGuard envContent("OPENGOTHIC_CONTENT");
  EnvGuard envMods("OPENGOTHIC_MODS");
  EnvGuard envGame("OPENGOTHIC_GAME");
  EnvGuard envCore("OPENGOTHIC_ENGINE_CORE");
  EnvGuard envParkour("OPENGOTHIC_PARKOUR_DIR");
  EnvGuard envMotionMatch("OPENGOTHIC_MOTION_MATCHING");
  EnvGuard envSidecar("OPENGOTHIC_XSOMA_SIDECAR");
  EnvGuard envCovOut("OPENGOTHIC_ANIM_COVERAGE");
  EnvGuard envCovEn("OPENGOTHIC_ANIM_COVERAGE_ENABLED");

  const PilotFixtures fx = preparePilotFixtures(repoRoot, tmpRoot / "pilot_world");
  const fs::path covDumpPath = tmpRoot / "cov_dump" / "anim_coverage.json";

  setEnvVar("OPENGOTHIC_BASE", nullptr);
  setEnvVar("OPENGOTHIC_CONTENT", nullptr);
  setEnvVar("OPENGOTHIC_MODS", nullptr);
  setEnvVar("OPENGOTHIC_GAME", nullptr);
  setEnvVar("OPENGOTHIC_ENGINE_CORE", nullptr);
  setEnvVar("OPENGOTHIC_PARKOUR_DIR", fx.parkourDir.string().c_str());
  setEnvVar("OPENGOTHIC_MOTION_MATCHING", "1");
  setEnvVar("OPENGOTHIC_XSOMA_SIDECAR", nullptr);
  setEnvVar("OPENGOTHIC_ANIM_COVERAGE", covDumpPath.string().c_str());
  setEnvVar("OPENGOTHIC_ANIM_COVERAGE_ENABLED", "1");

  const std::string gameArg = fx.gameDir.string();
  const std::string coreArg = (repoRoot / "assets" / "engine-core").string();
  const char* argv[] = {
    "gothic-xsoma-anim-migration-test",
    "--game", gameArg.c_str(),
    "--engine-core", coreArg.c_str(),
    "-nomenu",
    "-nointro",
    };

  CommandLine cmd(int(sizeof(argv) / sizeof(argv[0])), argv);
  {
    Resources resources;
    Gothic gothic;
    gothic.setupGlobalScripts();

    auto session = std::make_unique<GameSession>("meadow.zen", gothic.createStandaloneRules());
    World* world = session->world();
    CHECK(world != nullptr);

    const Skeleton* humSkel   = Resources::loadSkeleton("HUMANS.MDS");
    const Skeleton* torchSkel = Resources::loadSkeleton("HUMANS_TORCH.MDS");
    const Skeleton* sk1hSt2   = Resources::loadSkeleton("HUMANS_1HST2.MDS");
    const ProtoMesh* bodyProto = Resources::loadMesh("HUM_BODY_TEST.ASC");
    const RenderRig* somaRig  = Resources::renderRigOfMesh("HUM_BODY_TEST.ASC");
    CHECK(humSkel != nullptr && torchSkel != nullptr && sk1hSt2 != nullptr);
    CHECK(bodyProto != nullptr && somaRig != nullptr);

    // ------------------------------------------------------------------
    // V4: Direct Evaluation, blowTime, Shadow Pose & Pilot Combat Clip
    // ------------------------------------------------------------------
    {
      MeshObjects cpuOwner;
      MdlVisual vis;
      vis.setVisual(humSkel);
      vis.setVisualBody(*world, MeshObjects::Mesh(cpuOwner, *bodyProto, 0, 0, 0, false));
      vis.addOverlay(sk1hSt2, 0);

      CHECK(vis.useXsomaSidecars());
      CHECK(vis.xsomaPose() == nullptr); // lazy: not allocated until first X-SOMA animation activates
      CHECK(vis.xsomaSkeleton() != nullptr);
      CHECK(vis.xsomaRig() == somaRig);

      // Cold-start (V5): skinPalette starts empty/unsolved before first updateAnimation; start pilot combat clip!
      const uint64_t tStart = world->tickCount();
      const auto* atkSeq = vis.startAnimAndGet("T_1HATTACKL", tStart, true);
      CHECK(atkSeq != nullptr && atkSeq->xsoma != nullptr);
      CHECK(nearF(vis.animTime("T_1HATTACKL"), 48.f * 1000.f / 60.f, 1.f));

      vis.updateAnimation(nullptr, nullptr, *world, 16, true, false);
      CHECK(vis.xsomaPose()->isActive());
      CHECK(vis.pose().usesXsomaSidecars());

      // Step through the scaled 60 fps combat clip & verify scaled events (opt_frame=12 -> 200ms, defWindow [200ms, 600ms], defHitEnd=400ms)
      uint64_t barrier = tStart;
      bool sawOptEvent = false;
      bool sawDefWin   = false;
      for(int step = 0; step < 30; ++step) {
        session->tick(16);
        vis.updateAnimation(nullptr, nullptr, *world, 16, false, false);
        Animation::EvCount ev{};
        if(vis.processEvents(*world, barrier, ev, nullptr) && ev.def_opt_frame > 0)
          sawOptEvent = true;
        if(vis.pose().isDefWindow(world->tickCount()))
          sawDefWin = true;
        }
      CHECK(sawOptEvent);
      CHECK(sawDefWin);

      // Shadow pose parity: Pose::transform() / mapBone / rayHitZone / hitZoneCenter / livingPose
      const auto* xp = vis.xsomaPose();
      CHECK(xp != nullptr && xp->isActive());
      Tempest::Matrix4x4 rigSock{};
      CHECK(somaRig->socket("ZS_RIGHTHAND", xp->transform(), rigSock));
      const size_t zsRight = humSkel->findNode("ZS_RIGHTHAND");
      CHECK(zsRight < vis.pose().boneCount());
      const Tempest::Vec3 mapPos = vis.mapBone(zsRight);
      const float sockErr = std::sqrt((mapPos.x - rigSock.at(3, 0)) * (mapPos.x - rigSock.at(3, 0)) +
                                      (mapPos.y - rigSock.at(3, 1)) * (mapPos.y - rigSock.at(3, 1)) +
                                      (mapPos.z - rigSock.at(3, 2)) * (mapPos.z - rigSock.at(3, 2)));
      CHECK(sockErr < 1.0f);

      size_t livCount = 0;
      const auto* livBones = vis.livingPose(livCount);
      CHECK(livBones != nullptr && livCount == humSkel->nodes.size());
      CHECK(maxMatrixDiff(livBones[zsRight], rigSock) < 1e-2f);

      Tempest::Vec3 headCenter{};
      CHECK(vis.hitZoneCenter(HitZones::Head, headCenter));
      float hitT = 0.f;
      size_t hitBone = size_t(-1);
      const auto zone = vis.rayHitZone(headCenter + Tempest::Vec3(0.f, 0.f, 100.f),
                                       headCenter - Tempest::Vec3(0.f, 0.f, 100.f),
                                       hitT, &hitBone);
      CHECK(zone == HitZones::Head);

      // Verify 80 ms blowTime clamping directly on XsomaPose::evaluateXsomaClip for attack anim (vs non-attack clip)
      {
        const auto* runSeq = humSkel->sequence("S_RUN");
        CHECK(runSeq != nullptr && runSeq->xsoma != nullptr);
        CHECK(atkSeq->isAttackAnim());
        CHECK(!runSeq->isAttackAnim());

        XsomaPose xpDirect;
        xpDirect.bind(somaRig, humSkel);
        const size_t rArmIdx = somaRig->skeleton().findNode("RightArm");
        CHECK(rArmIdx < xpDirect.boneCount());

        // Establish initial pose from S_RUN (RightArm = identity)
        xpDirect.evaluateXsomaClip(*runSeq, *runSeq->xsoma, 0, true, 100, makeIdentityMat(), 100);
        const auto startArm = xpDirect.composedSamples()[rArmIdx];

        // Switch into attack clip T_1HATTACKL at tick = 140 (localTime = 780 ms, rotated RightArm)
        xpDirect.evaluateXsomaClip(*atkSeq, *atkSeq->xsoma, 780, true, 140, makeIdentityMat(), 200);
        const auto armSwitch0 = xpDirect.composedSamples()[rArmIdx];
        xpDirect.evaluateXsomaClip(*atkSeq, *atkSeq->xsoma, 780, false, 180, makeIdentityMat(), 200); // +40 ms
        const auto armAt40 = xpDirect.composedSamples()[rArmIdx];
        xpDirect.evaluateXsomaClip(*atkSeq, *atkSeq->xsoma, 780, false, 225, makeIdentityMat(), 200); // +85 ms
        const auto armAt85 = xpDirect.composedSamples()[rArmIdx];
        xpDirect.evaluateXsomaClip(*atkSeq, *atkSeq->xsoma, 780, false, 440, makeIdentityMat(), 200); // settled
        const auto armSettled = xpDirect.composedSamples()[rArmIdx];

        CHECK(sampleRotAngleDeg(startArm, armSettled) > 60.f);
        CHECK(sampleRotAngleDeg(armSwitch0, startArm) < 0.5f);
        // +40 ms is strictly intermediate between startArm and armSettled
        CHECK(sampleRotAngleDeg(armAt40, startArm) > 10.f);
        CHECK(sampleRotAngleDeg(armAt40, armSettled) > 10.f);
        // +85 ms is past 80 ms blowTime clamp -> settled within < 1e-3f
        CHECK(maxMatrixDiff(mkMatrix(armAt85), mkMatrix(armSettled)) < 1e-3f);
        CHECK(sampleRotAngleDeg(armAt85, armSettled) < 0.05f);

        // Contrast with non-attack clip switch (attack -> S_RUN, longer blend without 80 ms blowTime clamp)
        xpDirect.evaluateXsomaClip(*runSeq, *runSeq->xsoma, 0, true, 500, makeIdentityMat(), 300);
        xpDirect.evaluateXsomaClip(*runSeq, *runSeq->xsoma, 0, false, 585, makeIdentityMat(), 300); // +85 ms
        const auto nonAtk85 = xpDirect.composedSamples()[rArmIdx];
        xpDirect.evaluateXsomaClip(*runSeq, *runSeq->xsoma, 0, false, 900, makeIdentityMat(), 300); // settled
        const auto nonAtkSettled = xpDirect.composedSamples()[rArmIdx];
        CHECK(sampleRotAngleDeg(nonAtk85, nonAtkSettled) > 5.f);
        CHECK(sampleRotAngleDeg(nonAtk85, armSettled) > 5.f);

        // Codex #5 regression: sidecar blendInMs / blendOutMs overrides are honored without mutating seq->blendIn/Out
        {
          const uint64_t origRunBlendIn  = runSeq->blendIn;
          const uint64_t origRunBlendOut = runSeq->blendOut;

          Animation::XsomaClipData slowRun = *runSeq->xsoma;
          slowRun.blendInMs  = 400;
          slowRun.blendOutMs = 400;

          XsomaPose xpOvr;
          xpOvr.bind(somaRig, humSkel);
          xpOvr.evaluateXsomaClip(*atkSeq, *atkSeq->xsoma, 780, true, 100, makeIdentityMat(), 200);
          xpOvr.evaluateXsomaClip(*atkSeq, *atkSeq->xsoma, 780, false, 400, makeIdentityMat(), 200);
          const auto preSlowArm = xpOvr.composedSamples()[rArmIdx];

          // Switch to slowRun (blendInMs=400 vs legacy runSeq->blendIn=120): at +180ms it MUST still be blending!
          xpOvr.evaluateXsomaClip(*runSeq, slowRun, 0, true, 500, makeIdentityMat(), 500);
          xpOvr.evaluateXsomaClip(*runSeq, slowRun, 0, false, 680, makeIdentityMat(), 500); // +180 ms
          const auto slowAt180 = xpOvr.composedSamples()[rArmIdx];
          xpOvr.evaluateXsomaClip(*runSeq, slowRun, 0, false, 950, makeIdentityMat(), 500); // +450 ms (settled)
          const auto slowSettled = xpOvr.composedSamples()[rArmIdx];
          CHECK(sampleRotAngleDeg(preSlowArm, slowSettled) > 60.f);
          CHECK(sampleRotAngleDeg(slowAt180, slowSettled) > 10.f);
          CHECK(sampleRotAngleDeg(slowAt180, preSlowArm) > 10.f);

          // Outgoing blendOutMs override (350ms vs legacy atkSeq->blendOut=100ms, incoming runSeq->blendIn=120ms):
          // at +180ms it MUST still be blending because std::max(in=120, out=350) == 350ms!
          Animation::XsomaClipData slowOutAtk = *atkSeq->xsoma;
          slowOutAtk.blendOutMs = 350;
          xpOvr.evaluateXsomaClip(*atkSeq, slowOutAtk, 780, true, 1000, makeIdentityMat(), 1000);
          xpOvr.evaluateXsomaClip(*atkSeq, slowOutAtk, 780, false, 1300, makeIdentityMat(), 1000);
          xpOvr.evaluateXsomaClip(*runSeq, *runSeq->xsoma, 0, true, 1400, makeIdentityMat(), 1400);
          xpOvr.evaluateXsomaClip(*runSeq, *runSeq->xsoma, 0, false, 1580, makeIdentityMat(), 1400); // +180 ms
          const auto outAt180 = xpOvr.composedSamples()[rArmIdx];
          CHECK(sampleRotAngleDeg(outAt180, slowSettled) > 10.f);
          CHECK(sampleRotAngleDeg(outAt180, preSlowArm) > 10.f);
          xpOvr.evaluateXsomaClip(*runSeq, *runSeq->xsoma, 0, false, 1850, makeIdentityMat(), 1400); // +450 ms (settled)
          CHECK(sampleRotAngleDeg(xpOvr.composedSamples()[rArmIdx], slowSettled) < 0.1f);

          // Shared Sequence blendIn / blendOut untouched
          CHECK(runSeq->blendIn == origRunBlendIn);
          CHECK(runSeq->blendOut == origRunBlendOut);
        }
      }

      // Codex #3 regression: incompatible base sidecar (ORC_RIG_SOMA.MDH on HUM_RIG_SOMA.MDH visual)
      // disables Pose sidecar skip so legacy BIP01 evaluates instead of freezing in bind pose.
      {
        const auto* incompatSeq = humSkel->sequence("T_INCOMPAT_SKEL");
        CHECK(incompatSeq != nullptr && incompatSeq->xsoma != nullptr);
        CHECK(incompatSeq->xsoma->skeletonName == "ORC_RIG_SOMA.MDH");

        MeshObjects ownerIncomp, ownerIdle;
        MdlVisual visIncomp, visIdle;
        visIncomp.setVisual(humSkel);
        visIncomp.setVisualBody(*world, MeshObjects::Mesh(ownerIncomp, *bodyProto, 0, 0, 0, false));
        visIdle.setVisual(humSkel);
        visIdle.setVisualBody(*world, MeshObjects::Mesh(ownerIdle, *bodyProto, 0, 0, 0, false));

        visIncomp.startAnimAndGet("T_INCOMPAT_SKEL", world->tickCount(), true);
        visIdle.startAnimAndGet("S_LEGACY_IDLE", world->tickCount(), true);
        for(int step = 0; step < 12; ++step) {
          session->tick(25);
          visIncomp.updateAnimation(nullptr, nullptr, *world, 25, step == 0, false);
          visIdle.updateAnimation(nullptr, nullptr, *world, 25, step == 0, false);
          }
        CHECK(visIncomp.useXsomaSidecars());
        CHECK(!visIncomp.pose().usesXsomaSidecars());
        CHECK(visIncomp.xsomaPose() == nullptr);
        const size_t rHandIdx = humSkel->findNode("BIP01 R HAND");
        CHECK(rHandIdx < humSkel->nodes.size());
        CHECK(posDistance(visIncomp.pose().bone(rHandIdx), visIdle.pose().bone(rHandIdx)) > 5.f);
      }

      // Codex #2 regression: effective animation backend (pose().usesXsomaSidecars()) tracks fallback
      // separately from visual.useXsomaSidecars() when an unmigrated overlay forces legacy evaluation.
      {
        MeshObjects ownerMelee;
        MdlVisual visMelee;
        visMelee.setVisual(humSkel);
        visMelee.setVisualBody(*world, MeshObjects::Mesh(ownerMelee, *bodyProto, 0, 0, 0, false));
        visMelee.addOverlay(sk1hSt2, 0);

        const auto* meleeSeq = visMelee.startAnimAndGet("T_1HATTACKL", world->tickCount(), true);
        CHECK(meleeSeq != nullptr && meleeSeq->xsoma != nullptr);
        visMelee.updateAnimation(nullptr, nullptr, *world, 16, true, false);
        CHECK(visMelee.useXsomaSidecars());
        CHECK(visMelee.pose().usesXsomaSidecars());
        CHECK(&visMelee.pose().seqData(meleeSeq) == &meleeSeq->xsoma->timing);

        // Start unmigrated BIP01 overlay on layer 2 -> Pose falls back to legacy BIP01 timing & bones
        CHECK(visMelee.startAnimAndGet("T_UNMIGRATED_OV", world->tickCount(), true) != nullptr);
        visMelee.updateAnimation(nullptr, nullptr, *world, 16, true, false);
        CHECK(visMelee.useXsomaSidecars());
        CHECK(!visMelee.pose().usesXsomaSidecars());
        CHECK(&visMelee.pose().seqData(meleeSeq) == meleeSeq->data.get());

        // Codex #3 follow-up regression: MdlVisual::animTime(sq) & usesXsomaTimingFor(sq) track effective backend
        CHECK(!visMelee.usesXsomaTimingFor(meleeSeq));
        Animation::Sequence shortSeq = *meleeSeq;
        auto shortClip = std::make_shared<Animation::XsomaClipData>(*meleeSeq->xsoma);
        shortClip->timing.numFrames = 24u; // 24 @ 60 fps = 400 ms (vs legacy 20 @ 25 fps = 800 ms)
        shortSeq.xsoma = shortClip;
        CHECK(nearF(visMelee.animTime(&shortSeq), 800.f, 1.f)); // unmigrated overlay active -> legacy 800 ms!

        visMelee.pose().stopAnim("T_UNMIGRATED_OV");
        visMelee.updateAnimation(nullptr, nullptr, *world, 16, true, false);
        CHECK(visMelee.usesXsomaTimingFor(&shortSeq));
        CHECK(nearF(visMelee.animTime(&shortSeq), 400.f, 1.f)); // native X-SOMA active -> 400 ms!
      }

      // Bug 6: Root-motion cancellation in XsomaPose::sampleShadowPose & sampleRelative(..., cancelRootMotion=true)
      {
        const size_t humRoot = humSkel->findNode("BIP01");
        CHECK(humRoot < humSkel->nodes.size());

        std::vector<Tempest::Matrix4x4> shadowRaw(humSkel->nodes.size(), makeIdentityMat());
        std::vector<Tempest::Matrix4x4> shadowCancel(humSkel->nodes.size(), makeIdentityMat());
        CHECK(XsomaPose::sampleShadowPose(*somaRig, *vis.xsomaSkeleton(), *humSkel, *atkSeq->xsoma, 1.0f, false,
                                          shadowRaw.data(), shadowRaw.size()));
        CHECK(XsomaPose::sampleShadowPose(*somaRig, *vis.xsomaSkeleton(), *humSkel, *atkSeq->xsoma, 1.0f, true,
                                          shadowCancel.data(), shadowCancel.size()));

        // Raw clip has +1.2m (120 cm) root Z travel; cancelled shadow pose has root XZ near 0
        CHECK(shadowRaw[humRoot].at(3, 2) > 100.f);
        CHECK(std::fabs(shadowCancel[humRoot].at(3, 0)) < 1e-3f);
        CHECK(std::fabs(shadowCancel[humRoot].at(3, 2)) < 1e-3f);

        // Matches runtime evaluateXsomaClip shadow pose at t=1.0 once initial blend settles (zero root-motion double-counting)
        XsomaPose xpRoot;
        xpRoot.bind(somaRig, humSkel);
        xpRoot.evaluateXsomaClip(*atkSeq, *atkSeq->xsoma, 800, true, 100, makeIdentityMat(), 200);
        xpRoot.evaluateXsomaClip(*atkSeq, *atkSeq->xsoma, 800, false, 400, makeIdentityMat(), 200);
        xpRoot.flushSkeleton();
        CHECK(maxMatrixDiff(xpRoot.shadowBone(humRoot), shadowCancel[humRoot]) < 1e-2f);
        CHECK(maxMatrixDiff(xpRoot.shadowBone(zsRight), shadowCancel[zsRight]) < 1e-2f);

        // sampleRelative from model frame (size_t(-1)) to ZS_RIGHTHAND honors cancelRootMotion
        Tempest::Matrix4x4 relRaw{}, relCancel{};
        CHECK(XsomaPose::sampleRelative(*somaRig, *vis.xsomaSkeleton(), *humSkel, *atkSeq->xsoma,
                                        1.0f, size_t(-1), zsRight, relRaw, false));
        CHECK(XsomaPose::sampleRelative(*somaRig, *vis.xsomaSkeleton(), *humSkel, *atkSeq->xsoma,
                                        1.0f, size_t(-1), zsRight, relCancel, true));
        CHECK(relRaw.at(3, 2) - relCancel.at(3, 2) > 100.f);
        CHECK(maxMatrixDiff(relCancel, shadowCancel[zsRight]) < 1e-2f);

        // Codex round 3 P2 regression: (numFrames - 1) / fps normalization matches evaluateXsomaClip mid-swing
        {
          const uint64_t midMs = 400;
          const auto& xsT = atkSeq->xsoma->timing;
          const float intervalMs = float(xsT.numFrames - 1) * 1000.f / xsT.fpsRate;
          const float midAt = std::clamp(float(midMs) / intervalMs, 0.f, 1.f);
          Tempest::Matrix4x4 midRel{};
          CHECK(XsomaPose::sampleRelative(*somaRig, *vis.xsomaSkeleton(), *humSkel, *atkSeq->xsoma,
                                          midAt, size_t(-1), zsRight, midRel, true));
          XsomaPose xpMid;
          xpMid.bind(somaRig, humSkel);
          xpMid.evaluateXsomaClip(*atkSeq, *atkSeq->xsoma, midMs, true, 100, makeIdentityMat(), 200);
          xpMid.evaluateXsomaClip(*atkSeq, *atkSeq->xsoma, midMs, false, 400, makeIdentityMat(), 200);
          xpMid.flushSkeleton();
          CHECK(maxMatrixDiff(xpMid.shadowBone(zsRight), midRel) < 1e-2f);
        }

        // Regression: transitioning from a hasMoveTr X-SOMA clip (e.g. T_1HJUMPB, -127 cm) back into
        // a stationary X-SOMA clip (hasMoveTr == false, e.g. S_1HRUN) must NOT replay the accumulated
        // root offset through blend.apply() as a backwards teleport + forward slide.
        {
          Animation::XsomaClipData idleClip = *atkSeq->xsoma;
          idleClip.timing.hasMoveTr = false;
          idleClip.timing.tr.clear();
          idleClip.timing.moveTr = {};
          const size_t rigRootIdx = somaRig->skeleton().findNode("Root");
          size_t rootCol = size_t(-1);
          for(size_t c = 0; c < idleClip.xsomaNodeIndex.size(); ++c)
            if(idleClip.xsomaNodeIndex[c] == rigRootIdx)
              rootCol = c;
          CHECK(rootCol != size_t(-1));
          const size_t stride = idleClip.xsomaNodeIndex.size();
          for(uint32_t f = 0; f < idleClip.timing.numFrames; ++f)
            idleClip.xsomaSamples[size_t(f) * stride + rootCol].position = {0.f, 0.f, 0.f};

          Animation::Sequence idleSeq = *atkSeq;
          idleSeq.name = "S_1HRUN_SYNTH";
          idleSeq.xsoma = std::make_shared<Animation::XsomaClipData>(idleClip);

          XsomaPose xpTrans;
          xpTrans.bind(somaRig, humSkel);
          // Drive hasMoveTr clip near its end (accumulated root Z > 100 cm)
          xpTrans.evaluateXsomaClip(*atkSeq, *atkSeq->xsoma, 800, true,  100, makeIdentityMat(), 200);
          xpTrans.evaluateXsomaClip(*atkSeq, *atkSeq->xsoma, 800, false, 400, makeIdentityMat(), 200);
          xpTrans.flushSkeleton();
          const float zBefore = xpTrans.shadowBone(humRoot).at(3, 2);
          // Switch to stationary clip and step through its blend-in window (420..620 ms)
          for(uint64_t step = 0; step < 10; ++step) {
            const uint64_t tick = 420 + step * 20;
            xpTrans.evaluateXsomaClip(idleSeq, *idleSeq.xsoma, step * 20, step == 0, tick, makeIdentityMat(), 201);
            xpTrans.flushSkeleton();
            const float zCur = xpTrans.shadowBone(humRoot).at(3, 2);
            CHECK(std::fabs(zCur - zBefore) < 5.f);
            }
        }

        // Codex round 5 P2 regression: BS_CLIMB vertical root travel cancellation prevents double-rising
        {
          Animation::XsomaClipData climbClip = *atkSeq->xsoma;
          const size_t rigRootIdx = somaRig->skeleton().findNode("Root");
          size_t rootCol = size_t(-1);
          for(size_t c = 0; c < climbClip.xsomaNodeIndex.size(); ++c)
            if(climbClip.xsomaNodeIndex[c] == rigRootIdx)
              rootCol = c;
          CHECK(rootCol != size_t(-1));
          const size_t stride = climbClip.xsomaNodeIndex.size();
          for(uint32_t f = 0; f < climbClip.timing.numFrames; ++f) {
            const float u = float(f) / float(std::max<uint32_t>(climbClip.timing.numFrames - 1, 1));
            climbClip.xsomaSamples[size_t(f) * stride + rootCol].position.y = 120.f * u;
            }

          XsomaPose xpNoCancelY, xpCancelY;
          xpNoCancelY.bind(somaRig, humSkel);
          xpCancelY.bind(somaRig, humSkel);
          xpNoCancelY.evaluateXsomaClip(*atkSeq, climbClip, 800, true, 100, makeIdentityMat(), 200, nullptr, 0.f, false);
          xpNoCancelY.evaluateXsomaClip(*atkSeq, climbClip, 800, false, 400, makeIdentityMat(), 200, nullptr, 0.f, false);
          xpNoCancelY.flushSkeleton();

          xpCancelY.evaluateXsomaClip(*atkSeq, climbClip, 800, true, 100, makeIdentityMat(), 200, nullptr, 0.f, true);
          xpCancelY.evaluateXsomaClip(*atkSeq, climbClip, 800, false, 400, makeIdentityMat(), 200, nullptr, 0.f, true);
          xpCancelY.flushSkeleton();

          CHECK(xpNoCancelY.bone(rigRootIdx).at(3, 1) > 100.f);
          CHECK(std::fabs(xpCancelY.bone(rigRootIdx).at(3, 1)) < 1e-2f);
          CHECK(xpNoCancelY.shadowBone(humRoot).at(3, 1) - xpCancelY.shadowBone(humRoot).at(3, 1) > 100.f);

          // Codex round 6 P2 regression: hips-only clip with timing.translate=(0,0,0) (e.g. .parkourclips bank)
          // preserves frame-0 hips height (~100 cm) instead of shifting the body downward by 100 cm!
          Animation::XsomaClipData bankClimbClip = *atkSeq->xsoma;
          bankClimbClip.timing.translate = Tempest::Vec3(0.f, 0.f, 0.f);
          const size_t rigHipsIdx = somaRig->skeleton().findNode("Hips");
          size_t hipsCol = size_t(-1);
          for(size_t c = 0; c < bankClimbClip.xsomaNodeIndex.size(); ++c)
            if(bankClimbClip.xsomaNodeIndex[c] == rigHipsIdx)
              hipsCol = c;
          CHECK(hipsCol != size_t(-1));
          for(uint32_t f = 0; f < bankClimbClip.timing.numFrames; ++f) {
            const float u = float(f) / float(std::max<uint32_t>(bankClimbClip.timing.numFrames - 1, 1));
            bankClimbClip.xsomaSamples[size_t(f) * stride + rootCol].position = {0.f, 0.f, 0.f};
            bankClimbClip.xsomaSamples[size_t(f) * stride + hipsCol].position = {0.f, 100.f + 80.f * u, 0.f};
            }
          XsomaPose xpBankClimb;
          xpBankClimb.bind(somaRig, humSkel);
          xpBankClimb.evaluateXsomaClip(*atkSeq, bankClimbClip, 800, true, 100, makeIdentityMat(), 200, nullptr, 0.f, true);
          xpBankClimb.evaluateXsomaClip(*atkSeq, bankClimbClip, 800, false, 400, makeIdentityMat(), 200, nullptr, 0.f, true);
          xpBankClimb.flushSkeleton();
          // Hips world Y stays at frame-0 baseline (100 cm), NOT 0 cm and NOT 180 cm!
          CHECK(nearF(xpBankClimb.bone(rigHipsIdx).at(3, 1), 100.f, 0.5f));
        }
      }

      // Codex round 3 P2 regression: Pose honors sidecar loop override in hasTransitions & processLayers
      {
        const auto* runSeq = humSkel->sequence("S_RUN");
        CHECK(runSeq != nullptr && runSeq->xsoma != nullptr && runSeq->animCls == Animation::Loop);
        CHECK(atkSeq != nullptr && atkSeq->xsoma != nullptr && atkSeq->animCls == Animation::Transition);

        AnimationSolver loopSolver;
        loopSolver.setSkeleton(humSkel);

        // 1) Legacy Transition with sidecar loop=true: stays active past duration & hasAnimTransitions() == false
        Animation::Sequence loopOverrideSeq = *atkSeq;
        auto loopTrueClip = std::make_shared<Animation::XsomaClipData>(*atkSeq->xsoma);
        loopTrueClip->loop = true;
        loopOverrideSeq.xsoma = loopTrueClip;
        Pose pLoop;
        pLoop.setSkeleton(humSkel);
        pLoop.setUseXsomaSidecars(true);
        CHECK(pLoop.startAnim(loopSolver, &loopOverrideSeq, 0, BS_NONE, Pose::Force, 100));
        CHECK(!pLoop.hasAnimTransitions());
        pLoop.processLayers(loopSolver, 5000);
        CHECK(pLoop.isInAnim(&loopOverrideSeq));

        // 2) Legacy Loop with sidecar loop=false: counted in hasAnimTransitions() & finishes past duration
        Animation::Sequence transOverrideSeq = *runSeq;
        transOverrideSeq.next.clear();
        transOverrideSeq.nextPtr = nullptr;
        auto loopFalseClip = std::make_shared<Animation::XsomaClipData>(*runSeq->xsoma);
        loopFalseClip->loop = false;
        transOverrideSeq.xsoma = loopFalseClip;
        Pose pTrans;
        pTrans.setSkeleton(humSkel);
        pTrans.setUseXsomaSidecars(true);
        CHECK(pTrans.startAnim(loopSolver, &transOverrideSeq, 0, BS_NONE, Pose::Force, 100));
        CHECK(pTrans.hasAnimTransitions());
        pTrans.processLayers(loopSolver, 5000);
        CHECK(!pTrans.isInAnim(&transOverrideSeq));
      }

      // Codex round 3 P2 regression: wall-halt with unmigrated stand clip falls back to legacy BIP01
      {
        const auto* legacyIdleSeq = humSkel->sequence("S_LEGACY_IDLE");
        const auto* runSeq        = humSkel->sequence("S_RUN");
        CHECK(legacyIdleSeq != nullptr && legacyIdleSeq->xsoma == nullptr);
        CHECK(runSeq != nullptr && runSeq->xsoma != nullptr);

        MeshObjects ownerHalt;
        MdlVisual visHalt;
        visHalt.setVisual(humSkel);
        visHalt.setVisualBody(*world, MeshObjects::Mesh(ownerHalt, *bodyProto, 0, 0, 0, false));
        visHalt.startAnimAndGet("S_RUN", world->tickCount(), true);
        visHalt.updateAnimation(nullptr, nullptr, *world, 16, true, false);
        CHECK(visHalt.xsomaPose()->isActive());
        CHECK(visHalt.pose().usesXsomaSidecars());

        visHalt.pose().setHalt(legacyIdleSeq, 0.8f);
        session->tick(16);
        visHalt.updateAnimation(nullptr, nullptr, *world, 16, false, false);
        CHECK(!visHalt.xsomaPose()->isActive());
        CHECK(!visHalt.pose().usesXsomaSidecars());
        CHECK(!visHalt.usesXsomaTimingFor(runSeq));

        visHalt.pose().setHalt(nullptr, 0.f);
        session->tick(16);
        visHalt.updateAnimation(nullptr, nullptr, *world, 16, false, false);
        CHECK(visHalt.xsomaPose()->isActive());
        CHECK(visHalt.pose().usesXsomaSidecars());
      }

      // OPENGOTHIC_XSOMA_SIDECAR=0 fallback to legacy BIP01 -> RenderRig
      XsomaSidecar::setEnabled(false);
      vis.updateAnimation(nullptr, nullptr, *world, 16, true, false);
      CHECK(!vis.useXsomaSidecars());
      CHECK(!vis.pose().usesXsomaSidecars());
      CHECK(!vis.xsomaPose()->isActive());
      XsomaSidecar::resetEnabled();
    }

    // ------------------------------------------------------------------
    // V5: Quintic Inertialization Across X-SOMA <-> BIP01
    // ------------------------------------------------------------------
    {
      MeshObjects cpuOwner;
      MdlVisual vis;
      vis.setVisual(humSkel);
      vis.setVisualBody(*world, MeshObjects::Mesh(cpuOwner, *bodyProto, 0, 0, 0, false));

      // 1. Start on legacy BIP01 (S_LEGACY_IDLE has no X-SOMA sidecar, blendIn = 220 ms)
      vis.startAnimAndGet("S_LEGACY_IDLE", world->tickCount(), true);
      for(int i = 0; i < 6; ++i) {
        session->tick(16);
        vis.updateAnimation(nullptr, nullptr, *world, 16, false, false);
        }
      CHECK(vis.xsomaPose() == nullptr);
      size_t palCount = 0;
      const Tempest::Matrix4x4* palPre = vis.skinPalette(palCount);
      CHECK(palPre != nullptr && palCount == somaRig->bones());
      std::vector<Tempest::Matrix4x4> snapBipToXsoma(palPre, palPre + palCount);

      // Switch BIP01 -> X-SOMA (S_RUN)
      vis.startAnimAndGet("S_RUN", world->tickCount(), true);
      vis.updateAnimation(nullptr, nullptr, *world, 16, true, false);
      CHECK(vis.xsomaPose()->isActive());
      const Tempest::Matrix4x4* palPost0 = vis.skinPalette(palCount);
      float maxJumpBipToXsoma = 0.f;
      for(size_t b = 0; b < palCount; ++b)
        maxJumpBipToXsoma = std::max(maxJumpBipToXsoma, maxMatrixDiff(palPost0[b], snapBipToXsoma[b]));
      CHECK(maxJumpBipToXsoma < 1e-2f);

      // Advance into S_RUN so X-SOMA Chest rotation diverges from legacy BIP01
      for(int i = 0; i < 15; ++i) {
        session->tick(16);
        vis.updateAnimation(nullptr, nullptr, *world, 16, false, false);
        }
      const Tempest::Matrix4x4* palBeforeReturn = vis.skinPalette(palCount);
      std::vector<Tempest::Matrix4x4> snapXsomaToBip(palBeforeReturn, palBeforeReturn + palCount);

      // Switch X-SOMA -> BIP01 (S_LEGACY_IDLE, blendIn = 220 ms clamped in [120, 300] ms)
      vis.startAnimAndGet("S_LEGACY_IDLE", world->tickCount(), true);
      vis.updateAnimation(nullptr, nullptr, *world, 16, true, false);
      CHECK(!vis.xsomaPose()->isActive());
      CHECK(vis.xsomaPose()->isReturning());
      const Tempest::Matrix4x4* palRet0 = vis.skinPalette(palCount);
      float maxJumpXsomaToBip = 0.f;
      for(size_t b = 0; b < palCount; ++b)
        maxJumpXsomaToBip = std::max(maxJumpXsomaToBip, maxMatrixDiff(palRet0[b], snapXsomaToBip[b]));
      CHECK(maxJumpXsomaToBip < 1e-2f);

      // Step through blend window (220 ms) and confirm return finishes cleanly
      for(int i = 0; i < 18; ++i) {
        session->tick(16);
        vis.updateAnimation(nullptr, nullptr, *world, 16, false, false);
        }
      CHECK(!vis.xsomaPose()->isReturning());

      // Also verify blendIn clamping [120, 300] ms directly on XsomaPose::beginReturnToLayer2B
      {
        XsomaPose xpClamp;
        xpClamp.bind(somaRig, humSkel);
        const auto* runSeq = humSkel->sequence("S_RUN");
        xpClamp.evaluateXsomaClip(*runSeq, *runSeq->xsoma, 0, true, 100, makeIdentityMat(), 100);
        // blendIn = 50 ms -> clamped to 120 ms (still returning at +100ms, finished at +130ms)
        xpClamp.beginReturnToLayer2B(200, false, 50);
        std::vector<Tempest::Matrix4x4> target(somaRig->bones(), makeIdentityMat());
        for(size_t i = 0; i < somaRig->bones(); ++i)
          target[i] = xpClamp.bone(i);
        CHECK(xpClamp.blendReturnPalette(makeIdentityMat(), target.data(), target.size(), 300));
        CHECK(!xpClamp.blendReturnPalette(makeIdentityMat(), target.data(), target.size(), 330));

        // blendIn = 500 ms -> clamped to 300 ms (still returning at +260ms, finished at +310ms)
        xpClamp.evaluateXsomaClip(*runSeq, *runSeq->xsoma, 0, true, 400, makeIdentityMat(), 400);
        xpClamp.beginReturnToLayer2B(500, false, 500);
        CHECK(xpClamp.blendReturnPalette(makeIdentityMat(), target.data(), target.size(), 760));
        CHECK(!xpClamp.blendReturnPalette(makeIdentityMat(), target.data(), target.size(), 810));
      }

      // Ping-pong regression (mdlvisual_xsoma.cpp:256-259): X-SOMA (90 deg RightArm) -> BIP01 (1 tick) -> X-SOMA (1 tick)
      // Must NOT snap back to raw BIP01 (0 deg RightArm) on the return-to-X-SOMA frame!
      {
        const size_t rArmIdx = somaRig->skeleton().findNode("RightArm");
        CHECK(rArmIdx < somaRig->bones());
        const Tempest::Matrix4x4 idMat = makeIdentityMat();

        auto runPingPong = [&](const char* returnXsomaClip) {
          MeshObjects cpuOwner;
          MdlVisual visPing;
          visPing.setVisual(humSkel);
          visPing.setVisualBody(*world, MeshObjects::Mesh(cpuOwner, *bodyProto, 0, 0, 0, false));

          // Settle on X-SOMA 90 deg RightArm clip
          visPing.startAnimAndGet("S_PINGPONG_90", world->tickCount(), true);
          for(int i = 0; i < 16; ++i) {
            session->tick(16);
            visPing.updateAnimation(nullptr, nullptr, *world, 16, i == 0, false);
            }
          CHECK(visPing.xsomaPose()->isActive());
          size_t pCnt = 0;
          const auto* pSettled = visPing.skinPalette(pCnt);
          CHECK(pSettled != nullptr && rArmIdx < pCnt);
          const Tempest::Matrix4x4 armSettled = pSettled[rArmIdx];
          CHECK(rotAngleDegFromMatrices(armSettled, idMat) > 85.f);

          // Switch to legacy BIP01 (0 deg RightArm) for 1 tick (16 ms, enters isReturning())
          session->tick(16);
          visPing.startAnimAndGet("S_LEGACY_IDLE", world->tickCount(), true);
          visPing.updateAnimation(nullptr, nullptr, *world, 16, true, false);
          CHECK(!visPing.xsomaPose()->isActive());
          CHECK(visPing.xsomaPose()->isReturning());
          const auto* pBip1 = visPing.skinPalette(pCnt);
          const Tempest::Matrix4x4 armBip1 = pBip1[rArmIdx];
          CHECK(rotAngleDegFromMatrices(armBip1, armSettled) < 5.f);
          CHECK(rotAngleDegFromMatrices(armBip1, idMat) > 80.f);

          // Immediately switch back to X-SOMA for 1 tick (16 ms): must stay smoothly near return pose (no 90 deg snap to raw BIP01!)
          session->tick(16);
          visPing.startAnimAndGet(returnXsomaClip, world->tickCount(), true);
          visPing.updateAnimation(nullptr, nullptr, *world, 16, true, false);
          CHECK(visPing.xsomaPose()->isActive());
          CHECK(!visPing.xsomaPose()->isReturning());
          const auto* pBack1 = visPing.skinPalette(pCnt);
          const Tempest::Matrix4x4 armBack1 = pBack1[rArmIdx];
          CHECK(rotAngleDegFromMatrices(armBack1, armBip1) < 5.f);
          CHECK(rotAngleDegFromMatrices(armBack1, idMat) > 75.f);
          };

        runPingPong("S_RUN");
        runPingPong("S_PINGPONG_90");
      }

      // Gate 2 regression: evaluateXsomaClip -> evaluateMotionMatch & evaluateClipSamples mode switch
      // + same-(seq, seqOrigin) restart without second switch on the next frame
      {
        MotionMatchBank mmBank;
        CHECK(mmBank.load(fx.parkourDir / "locomatch.parkourclips"));
        MotionMatcher mm;
        CHECK(mm.bind(&mmBank, somaRig->skeleton()));
        MotionMatchQuery q{};
        q.desiredVelCmS = Tempest::Vec2(0.f, 0.f);
        q.futurePosCm   = {Tempest::Vec2(0.f, 0.f), Tempest::Vec2(0.f, 0.f), Tempest::Vec2(0.f, 0.f)};
        CHECK(mm.step(1.f / 60.f, q, true).valid);
        const auto mmSteady = mm.step(1.f / 60.f, q, false);
        CHECK(!mmSteady.switched);

        const auto* atkSeq = sk1hSt2->sequence("T_1HATTACKL");
        const auto* runSeq = humSkel->sequence("S_RUN");
        CHECK(atkSeq != nullptr && atkSeq->xsoma != nullptr);
        CHECK(runSeq != nullptr && runSeq->xsoma != nullptr);
        const size_t rArmIdx  = somaRig->skeleton().findNode("RightArm");
        const size_t chestIdx = somaRig->skeleton().findNode("Chest");
        CHECK(rArmIdx < somaRig->bones() && chestIdx < somaRig->bones());

        // 1) evaluateXsomaClip (attack with 80 ms blowTime) -> evaluateMotionMatch (step.switched == false)
        XsomaPose xpModeMm;
        xpModeMm.bind(somaRig, humSkel);
        xpModeMm.evaluateXsomaClip(*atkSeq, *atkSeq->xsoma, 780, true, 100, makeIdentityMat(), 200);
        xpModeMm.evaluateXsomaClip(*atkSeq, *atkSeq->xsoma, 780, false, 400, makeIdentityMat(), 200);
        const auto preMmArm = xpModeMm.composedSamples()[rArmIdx];
        xpModeMm.evaluateMotionMatch(mm, mmSteady, 420, makeIdentityMat());
        const auto postMm0 = xpModeMm.composedSamples()[rArmIdx];
        CHECK(sampleRotAngleDeg(postMm0, preMmArm) < 1.0f); // smooth transition even when step.switched == false
        xpModeMm.evaluateMotionMatch(mm, mmSteady, 505, makeIdentityMat()); // +85 ms: stale attack blowTime cleared
        const auto postMm85 = xpModeMm.composedSamples()[rArmIdx];
        CHECK(sampleRotAngleDeg(postMm85, preMmArm) > 5.f);
        for(int s = 1; s <= 25; ++s)
          xpModeMm.evaluateMotionMatch(mm, mmSteady, 505 + uint64_t(s) * 20, makeIdentityMat());
        std::vector<asset::AnimationSample> mmPose(somaRig->bones());
        mm.samplePose(mmPose.data(), mmPose.size());
        CHECK(sampleRotAngleDeg(xpModeMm.composedSamples()[rArmIdx], mmPose[rArmIdx]) < 0.1f);

        // 2) evaluateXsomaClip (attack with 80 ms blowTime) -> evaluateClipSamples(switched=false)
        XsomaPose xpModeClip;
        xpModeClip.bind(somaRig, humSkel);
        xpModeClip.evaluateXsomaClip(*atkSeq, *atkSeq->xsoma, 780, true, 100, makeIdentityMat(), 300);
        xpModeClip.evaluateXsomaClip(*atkSeq, *atkSeq->xsoma, 780, false, 400, makeIdentityMat(), 300);
        const auto preClipArm = xpModeClip.composedSamples()[rArmIdx];

        std::vector<asset::AnimationSample> bindTarget(somaRig->bones());
        for(size_t b = 0; b < somaRig->bones(); ++b) {
          bindTarget[b].position = {somaRig->skeleton().nodes[b].tr.at(3, 0),
                                    somaRig->skeleton().nodes[b].tr.at(3, 1),
                                    somaRig->skeleton().nodes[b].tr.at(3, 2)};
          bindTarget[b].rotation = {1.f, 0.f, 0.f, 0.f};
          }
        CHECK(sampleRotAngleDeg(preClipArm, bindTarget[rArmIdx]) > 60.f);
        xpModeClip.evaluateClipSamples(bindTarget.data(), bindTarget.size(), false, 420, makeIdentityMat());
        CHECK(sampleRotAngleDeg(xpModeClip.composedSamples()[rArmIdx], preClipArm) < 1.0f);
        xpModeClip.evaluateClipSamples(bindTarget.data(), bindTarget.size(), false, 505, makeIdentityMat());
        // Stale attack driver was cleared: at +85 ms it is still blending smoothly (not snapped via 80 ms blowTime)
        CHECK(sampleRotAngleDeg(xpModeClip.composedSamples()[rArmIdx], bindTarget[rArmIdx]) > 5.f);
        for(int s = 1; s <= 25; ++s)
          xpModeClip.evaluateClipSamples(bindTarget.data(), bindTarget.size(), false, 505 + uint64_t(s) * 20, makeIdentityMat());
        CHECK(sampleRotAngleDeg(xpModeClip.composedSamples()[rArmIdx], bindTarget[rArmIdx]) < 0.1f);

        // 3) Same-(seq, seqOrigin) restart increments activeClipDriveGen once and does NOT re-trigger on switched==false
        XsomaPose xpRestart;
        xpRestart.bind(somaRig, humSkel);
        xpRestart.evaluateXsomaClip(*runSeq, *runSeq->xsoma, 0, true, 100, makeIdentityMat(), 500);
        xpRestart.evaluateXsomaClip(*runSeq, *runSeq->xsoma, 780, false, 400, makeIdentityMat(), 500);
        const auto preRestartChest = xpRestart.composedSamples()[chestIdx];
        const auto identityChest = bindTarget[chestIdx];
        CHECK(sampleRotAngleDeg(preRestartChest, identityChest) > 15.f);

        // Restart exact same (runSeq, origin=500) with switched=true at localMs=0
        xpRestart.evaluateXsomaClip(*runSeq, *runSeq->xsoma, 0, true, 420, makeIdentityMat(), 500);
        const auto atRestart0 = xpRestart.composedSamples()[chestIdx];
        CHECK(sampleRotAngleDeg(atRestart0, preRestartChest) < 1.0f);
        // Next frame has switched=false, same (runSeq, origin=500) -> must keep advancing smoothly without re-restarting
        xpRestart.evaluateXsomaClip(*runSeq, *runSeq->xsoma, 0, false, 436, makeIdentityMat(), 500);
        const auto atRestart16 = xpRestart.composedSamples()[chestIdx];
        xpRestart.evaluateXsomaClip(*runSeq, *runSeq->xsoma, 0, false, 460, makeIdentityMat(), 500);
        const auto atRestart40 = xpRestart.composedSamples()[chestIdx];
        CHECK(sampleRotAngleDeg(atRestart40, identityChest) < sampleRotAngleDeg(atRestart16, identityChest));
        for(int s = 1; s <= 20; ++s)
          xpRestart.evaluateXsomaClip(*runSeq, *runSeq->xsoma, 0, false, 460 + uint64_t(s) * 20, makeIdentityMat(), 500);
        CHECK(sampleRotAngleDeg(xpRestart.composedSamples()[chestIdx], identityChest) < 0.2f);
      }

      // Bug 3: BIP01 -> X-SOMA transition after actor move inside beginBodyPoseBatch()
      {
        MeshObjects cpuOwner;
        MdlVisual visBatch;
        visBatch.setVisual(humSkel);
        visBatch.setVisualBody(*world, MeshObjects::Mesh(cpuOwner, *bodyProto, 0, 0, 0, false));
        visBatch.startAnimAndGet("S_LEGACY_IDLE", world->tickCount(), true);
        for(int i = 0; i < 4; ++i) {
          session->tick(16);
          visBatch.updateAnimation(nullptr, nullptr, *world, 16, false, false);
          }
        CHECK(visBatch.xsomaPose() == nullptr);

        const size_t rigRootIdx = somaRig->skeleton().findNode("Root");
        const size_t humRootIdx = humSkel->findNode("BIP01");
        CHECK(rigRootIdx < somaRig->bones() && humRootIdx < humSkel->nodes.size());

        visBatch.beginBodyPoseBatch();
        Tempest::Matrix4x4 moved = makeIdentityMat();
        moved.translate(Tempest::Vec3(100.f, 0.f, 0.f));
        visBatch.setObjMatrix(moved, false);
        visBatch.startAnimAndGet("S_RUN", world->tickCount(), true);
        visBatch.updateAnimation(nullptr, nullptr, *world, 16, true, false);
        visBatch.endBodyPoseBatch(nullptr);

        CHECK(visBatch.xsomaPose()->isActive());
        CHECK(std::fabs(visBatch.xsomaPose()->bone(rigRootIdx).at(3, 0) - 100.f) < 0.1f);
        size_t pCnt = 0;
        const auto* pal = visBatch.skinPalette(pCnt);
        CHECK(pal != nullptr && rigRootIdx < pCnt);
        CHECK(std::fabs(pal[rigRootIdx].at(3, 0) - 100.f) < 0.1f);
        CHECK(std::fabs(visBatch.xsomaPose()->shadowBone(humRootIdx).at(3, 0) - 100.f) < 0.1f);
      }

      // Bug 4: X-SOMA + UpperBody -> BIP01 + UpperBody overlay continuity (no dip toward base pose)
      {
        MeshObjects cpuOwner;
        MdlVisual visCont;
        visCont.setVisual(humSkel);
        visCont.setVisualBody(*world, MeshObjects::Mesh(cpuOwner, *bodyProto, 0, 0, 0, false));
        const size_t rArmIdx = somaRig->skeleton().findNode("RightArm");
        CHECK(rArmIdx < somaRig->bones());

        visCont.startAnimAndGet("S_RUN", world->tickCount(), true);
        visCont.startAnimAndGet("T_DIALOGGESTURE_01", world->tickCount(), true);
        for(int i = 0; i < 20; ++i) {
          session->tick(20);
          visCont.updateAnimation(nullptr, nullptr, *world, 20, false, false);
          }
        CHECK(visCont.xsomaPose()->isActive());
        CHECK(visCont.xsomaPose()->hasActiveOverlays());

        size_t palCnt = 0;
        const auto* pal0 = visCont.skinPalette(palCnt);
        CHECK(pal0 != nullptr && rArmIdx < palCnt);
        const Tempest::Matrix4x4 armPreSwitch = pal0[rArmIdx];
        const Tempest::Matrix4x4 idMat = makeIdentityMat();
        CHECK(rotAngleDegFromMatrices(armPreSwitch, idMat) > 25.f);

        // Switch base from X-SOMA S_RUN to legacy BIP01 S_LEGACY_IDLE while UpperBody remains active
        visCont.startAnimAndGet("S_LEGACY_IDLE", world->tickCount(), true);
        Tempest::Matrix4x4 armPrev = armPreSwitch;
        for(int step = 0; step < 10; ++step) {
          session->tick(16);
          visCont.updateAnimation(nullptr, nullptr, *world, 16, step == 0, false);
          CHECK(!visCont.xsomaPose()->isActive());
          CHECK(visCont.xsomaPose()->hasActiveOverlays());
          const auto* palNow = visCont.skinPalette(palCnt);
          CHECK(rotAngleDegFromMatrices(palNow[rArmIdx], armPrev) < 6.f);
          CHECK(rotAngleDegFromMatrices(palNow[rArmIdx], idMat) > 25.f);
          armPrev = palNow[rArmIdx];
          }
      }
    }

    // ------------------------------------------------------------------
    // V6: upper-body Overlay on Path A, Path B, Hybrid & Parkour 2C Isolation
    // ------------------------------------------------------------------
    {
      const auto* gestSeq  = humSkel->sequence("T_DIALOGGESTURE_01");
      const auto* torchSeq = torchSkel->sequence("S_TORCH");
      const auto* runSeq   = humSkel->sequence("S_RUN");
      CHECK(gestSeq != nullptr && gestSeq->xsoma != nullptr);
      CHECK(torchSeq != nullptr && torchSeq->xsoma != nullptr);
      CHECK(runSeq != nullptr && runSeq->xsoma != nullptr);

      const size_t rootIdx  = somaRig->skeleton().findNode("Root");
      const size_t hipsIdx  = somaRig->skeleton().findNode("Hips");
      const size_t lLegIdx  = somaRig->skeleton().findNode("LeftLeg");
      const size_t rLegIdx  = somaRig->skeleton().findNode("RightLeg");
      const size_t rArmIdx  = somaRig->skeleton().findNode("RightArm");
      const size_t lArmIdx  = somaRig->skeleton().findNode("LeftArm");

      // 6a. Direct XsomaPose buffer isolation & multi-slot overlays on X-SOMA base
      XsomaPose xpBaseOnly, xpWithOv;
      xpBaseOnly.bind(somaRig, humSkel);
      xpWithOv.bind(somaRig, humSkel);

      CHECK(!xpWithOv.isUpperBodyBone(rootIdx));
      CHECK(!xpWithOv.isUpperBodyBone(hipsIdx));
      CHECK(!xpWithOv.isUpperBodyBone(lLegIdx));
      CHECK(!xpWithOv.isUpperBodyBone(rLegIdx));
      CHECK(xpWithOv.isUpperBodyBone(rArmIdx));
      CHECK(xpWithOv.isUpperBodyBone(lArmIdx));

      // Step base + concurrent layer-2 (T_DIALOGGESTURE_01) & layer-3 (S_TORCH) overlays
      for(int step = 0; step < 15; ++step) {
        const uint64_t tick = 100 + uint64_t(step) * 20;
        const uint64_t localMs = uint64_t(step) * 20;
        xpBaseOnly.evaluateXsomaClip(*runSeq, *runSeq->xsoma, localMs, step == 0, tick, makeIdentityMat(), 100);
        xpWithOv.evaluateXsomaClip(*runSeq, *runSeq->xsoma, localMs, step == 0, tick, makeIdentityMat(), 100);

        const std::array<XsomaPose::OverlayInput, 2> ovs = {{
          {gestSeq, gestSeq->xsoma.get(), 100, localMs, 1.f},
          {torchSeq, torchSeq->xsoma.get(), 100, localMs, 1.f},
          }};
        xpWithOv.evaluateOverlays(ovs.data(), ovs.size(), tick);

        // baseSamples() MUST NEVER be mutated by overlays!
        for(size_t b = 0; b < xpBaseOnly.boneCount(); ++b) {
          CHECK(posDistance(mkMatrix(xpWithOv.baseSamples()[b]), mkMatrix(xpBaseOnly.baseSamples()[b])) < 1e-5f);
          CHECK(sampleRotAngleDeg(xpWithOv.baseSamples()[b], xpBaseOnly.baseSamples()[b]) < 1e-4f);
          }

        // Lower-body bones (Root, Hips, LeftLeg, RightLeg) stay locked to base pose (< 1e-5)!
        for(size_t lb : {rootIdx, hipsIdx, lLegIdx, rLegIdx}) {
          CHECK(maxMatrixDiff(xpWithOv.bone(lb), xpBaseOnly.bone(lb)) < 1e-5f);
          }
        }
      // After 300ms, both upper-body arms must visibly track overlays
      CHECK(sampleRotAngleDeg(xpWithOv.composedSamples()[rArmIdx], xpBaseOnly.composedSamples()[rArmIdx]) > 5.f);
      CHECK(sampleRotAngleDeg(xpWithOv.composedSamples()[lArmIdx], xpBaseOnly.composedSamples()[lArmIdx]) > 5.f);

      // Fade out overlays smoothly on stop
      xpWithOv.clearOverlays(false, 400);
      for(int step = 1; step <= 20; ++step) {
        const uint64_t tick = 400 + uint64_t(step) * 20;
        xpBaseOnly.evaluateXsomaClip(*runSeq, *runSeq->xsoma, 300 + uint64_t(step) * 20, false, tick, makeIdentityMat(), 100);
        xpWithOv.evaluateXsomaClip(*runSeq, *runSeq->xsoma, 300 + uint64_t(step) * 20, false, tick, makeIdentityMat(), 100);
        xpWithOv.evaluateOverlays(nullptr, 0, tick);
        }
      CHECK(!xpWithOv.hasActiveOverlays());
      CHECK(sampleRotAngleDeg(xpWithOv.composedSamples()[rArmIdx], xpBaseOnly.composedSamples()[rArmIdx]) < 0.1f);
      CHECK(sampleRotAngleDeg(xpWithOv.composedSamples()[lArmIdx], xpBaseOnly.composedSamples()[lArmIdx]) < 0.1f);

      // Codex #6 regression: switching a partial overlay on the same layer to a clip that keys a different
      // bone set (RightArm -> LeftArm) smoothly fades out the outgoing RightArm track instead of snapping!
      {
        Animation::Sequence torchLayer2 = *torchSeq;
        torchLayer2.layer = gestSeq->layer; // same overlay slot (layer 2)
        Animation::XsomaClipData torchClip2 = *torchSeq->xsoma;
        torchClip2.blendInMs  = 120;
        torchClip2.blendOutMs = 200;

        XsomaPose xpSw, xpRef;
        xpSw.bind(somaRig, humSkel);
        xpRef.bind(somaRig, humSkel);

        // Settle RightArm overlay (gestSeq) on layer 2
        for(int step = 0; step < 15; ++step) {
          const uint64_t tick = 100 + uint64_t(step) * 20;
          xpRef.evaluateXsomaClip(*runSeq, *runSeq->xsoma, 0, step == 0, tick, makeIdentityMat(), 100);
          xpSw.evaluateXsomaClip(*runSeq, *runSeq->xsoma, 0, step == 0, tick, makeIdentityMat(), 100);
          const XsomaPose::OverlayInput ov{gestSeq, gestSeq->xsoma.get(), 100, uint64_t(step) * 20, 1.f};
          xpSw.evaluateOverlays(&ov, 1, tick);
          }
        const auto baseRightArm = xpRef.composedSamples()[rArmIdx];
        const auto baseLeftArm  = xpRef.composedSamples()[lArmIdx];
        const auto preSwitchRightArm = xpSw.composedSamples()[rArmIdx];
        CHECK(sampleRotAngleDeg(preSwitchRightArm, baseRightArm) > 25.f);

        // Switch same slot (layer 2) from RightArm-only gestSeq to LeftArm-only torchLayer2 at tick=400
        xpRef.evaluateXsomaClip(*runSeq, *runSeq->xsoma, 0, false, 400, makeIdentityMat(), 100);
        xpSw.evaluateXsomaClip(*runSeq, *runSeq->xsoma, 0, false, 400, makeIdentityMat(), 100);
        const XsomaPose::OverlayInput ovIn0{&torchLayer2, &torchClip2, 400, 0, 1.f};
        xpSw.evaluateOverlays(&ovIn0, 1, 400);
        const auto rightAtSwitch0 = xpSw.composedSamples()[rArmIdx];
        CHECK(sampleRotAngleDeg(rightAtSwitch0, preSwitchRightArm) < 1.0f); // zero snap on switch frame!
        CHECK(sampleRotAngleDeg(rightAtSwitch0, baseRightArm) > 20.f);

        // Mid-fade (+100 ms of 200 ms blendOutMs): RightArm strictly intermediate between preSwitch and base
        xpSw.evaluateXsomaClip(*runSeq, *runSeq->xsoma, 0, false, 500, makeIdentityMat(), 100);
        const XsomaPose::OverlayInput ovIn100{&torchLayer2, &torchClip2, 400, 100, 1.f};
        xpSw.evaluateOverlays(&ovIn100, 1, 500);
        const auto rightAt100 = xpSw.composedSamples()[rArmIdx];
        CHECK(sampleRotAngleDeg(rightAt100, preSwitchRightArm) > 5.f);
        CHECK(sampleRotAngleDeg(rightAt100, baseRightArm) > 5.f);

        // Post-fade (+220 ms..+400 ms): RightArm smoothly returns to base while LeftArm tracks incoming overlay
        for(int step = 1; step <= 10; ++step) {
          const uint64_t tick = 520 + uint64_t(step) * 20;
          xpSw.evaluateXsomaClip(*runSeq, *runSeq->xsoma, 0, false, tick, makeIdentityMat(), 100);
          const XsomaPose::OverlayInput ovIn{&torchLayer2, &torchClip2, 400, tick - 400, 1.f};
          xpSw.evaluateOverlays(&ovIn, 1, tick);
          }
        CHECK(sampleRotAngleDeg(xpSw.composedSamples()[rArmIdx], baseRightArm) < 0.2f);
        CHECK(sampleRotAngleDeg(xpSw.composedSamples()[lArmIdx], baseLeftArm) > 15.f);

        // Codex round 4 P2 regression: explicit zero blendInMs / blendOutMs enters and stops immediately
        {
          Animation::XsomaClipData zeroBlendGest = *gestSeq->xsoma;
          zeroBlendGest.blendInMs  = 0;
          zeroBlendGest.blendOutMs = 0;

          XsomaPose xpZero;
          xpZero.bind(somaRig, humSkel);
          xpZero.evaluateXsomaClip(*runSeq, *runSeq->xsoma, 0, true, 100, makeIdentityMat(), 100);
          const auto baseArm0 = xpZero.composedSamples()[rArmIdx];

          // Enter at localTimeMs=700 (rotated RightArm) with blendInMs=0 -> applied immediately on frame 0!
          const XsomaPose::OverlayInput ovZero{gestSeq, &zeroBlendGest, 100, 700, 1.f};
          xpZero.evaluateOverlays(&ovZero, 1, 100);
          CHECK(xpZero.hasActiveOverlays());
          CHECK(sampleRotAngleDeg(xpZero.composedSamples()[rArmIdx], baseArm0) > 40.f);

          // Stop with blendOutMs=0 -> cleared immediately on stop tick!
          xpZero.evaluateXsomaClip(*runSeq, *runSeq->xsoma, 0, false, 116, makeIdentityMat(), 100);
          xpZero.evaluateOverlays(nullptr, 0, 116);
          CHECK(!xpZero.hasActiveOverlays());
          CHECK(sampleRotAngleDeg(xpZero.composedSamples()[rArmIdx], baseArm0) < 0.1f);
        }

        // Codex round 5 P2 regression: reusing an active overlay slot refreshes blendInMs for the incoming clip
        {
          Animation::XsomaClipData fastOv = *gestSeq->xsoma;
          fastOv.blendInMs  = 100;
          fastOv.blendOutMs = 100;

          Animation::XsomaClipData slowIncoming = *gestSeq->xsoma;
          slowIncoming.blendInMs  = 400;
          slowIncoming.blendOutMs = 100;
          // Make slowIncoming target identity RightArm so we can measure blend duration from settled fastOv
          const size_t stride = slowIncoming.xsomaNodeIndex.size();
          for(size_t f = 0; f < slowIncoming.timing.numFrames; ++f)
            for(size_t c = 0; c < stride; ++c)
              slowIncoming.xsomaSamples[f * stride + c].rotation = {1.f, 0.f, 0.f, 0.f};

          XsomaPose xpReuse;
          xpReuse.bind(somaRig, humSkel);
          for(int step = 0; step < 12; ++step) {
            const uint64_t tick = 100 + uint64_t(step) * 20;
            xpReuse.evaluateXsomaClip(*runSeq, *runSeq->xsoma, 0, step == 0, tick, makeIdentityMat(), 100);
            const XsomaPose::OverlayInput ovA{gestSeq, &fastOv, 100, 700, 1.f};
            xpReuse.evaluateOverlays(&ovA, 1, tick);
            }
          const auto preReuseArm = xpReuse.composedSamples()[rArmIdx];

          // Replace in-place on the same layer (origin 500) with slowIncoming (blendInMs=400 vs previous 100)
          xpReuse.evaluateXsomaClip(*runSeq, *runSeq->xsoma, 0, false, 500, makeIdentityMat(), 100);
          const XsomaPose::OverlayInput ovB0{gestSeq, &slowIncoming, 500, 0, 1.f};
          xpReuse.evaluateOverlays(&ovB0, 1, 500);
          // At +180 ms (past old 100 ms, before new 400 ms): must STILL be blending!
          xpReuse.evaluateXsomaClip(*runSeq, *runSeq->xsoma, 0, false, 680, makeIdentityMat(), 100);
          const XsomaPose::OverlayInput ovB180{gestSeq, &slowIncoming, 500, 180, 1.f};
          xpReuse.evaluateOverlays(&ovB180, 1, 680);
          const auto midArm = xpReuse.composedSamples()[rArmIdx];
          // At +460 ms: settled
          xpReuse.evaluateXsomaClip(*runSeq, *runSeq->xsoma, 0, false, 960, makeIdentityMat(), 100);
          const XsomaPose::OverlayInput ovB460{gestSeq, &slowIncoming, 500, 460, 1.f};
          xpReuse.evaluateOverlays(&ovB460, 1, 960);
          const auto settledArm = xpReuse.composedSamples()[rArmIdx];
          CHECK(sampleRotAngleDeg(preReuseArm, settledArm) > 40.f);
          CHECK(sampleRotAngleDeg(midArm, settledArm) > 10.f);
          CHECK(sampleRotAngleDeg(midArm, preReuseArm) > 10.f);
        }
      }

      // 6b. Real Npc (Path A MotionMatcher + upper_body overlay + Parkour 2C isolation + Hybrid mode)
      auto* player = session->player();
      CHECK(player != nullptr);
      player->setVisual("HUMANS.MDS");
      player->setVisualBody(0, 0, 0, 0, "HUM_BODY_TEST", "");
      player->addOverlay(torchSkel, 0);

      // Drive Path A MotionMatcher via applyMotionMatchControl + session->tick + session->updateAnimation
      AnimCoverage::reset();
      for(int i = 0; i < 6; ++i) {
        player->applyMotionMatchControl(16, 1.f, 0.f, false, false, false, 0.f);
        session->tick(16);
        session->updateAnimation(16);
        }
      CHECK(player->isMotionMatchActive());
      {
        const auto mmSnap = AnimCoverage::snapshot();
        bool sawLocomatch = false;
        for(const auto& e : mmSnap.entries) {
          if(e.key == "LOCOMATCH:locomatch" && e.path == AnimBackendPath::MotionMatch)
            sawLocomatch = true;
          }
        CHECK(sawLocomatch);
      }

      // Direct MotionMatcher + R3 upper-body overlay verification
      {
        MotionMatchBank mmBank;
        CHECK(mmBank.load(fx.parkourDir / "locomatch.parkourclips"));
        MotionMatcher mm;
        CHECK(mm.bind(&mmBank, somaRig->skeleton()));
        MotionMatchQuery q{};
        q.desiredVelCmS = Tempest::Vec2(0.f, 150.f);
        q.futurePosCm   = {Tempest::Vec2(0.f, 30.f), Tempest::Vec2(0.f, 60.f), Tempest::Vec2(0.f, 90.f)};
        const auto step = mm.step(1.f / 60.f, q, true);
        CHECK(step.valid);

        XsomaPose xpMmBase, xpMmOv;
        xpMmBase.bind(somaRig, humSkel);
        xpMmOv.bind(somaRig, humSkel);
        for(int s = 0; s < 12; ++s) {
          const uint64_t tick = 200 + uint64_t(s) * 16;
          const auto st = mm.step(1.f / 60.f, q, false);
          xpMmBase.evaluateMotionMatch(mm, st, tick, makeIdentityMat());
          xpMmOv.evaluateMotionMatch(mm, st, tick, makeIdentityMat());
          const XsomaPose::OverlayInput ov{gestSeq, gestSeq->xsoma.get(), 200, uint64_t(s) * 16, 1.f};
          xpMmOv.evaluateOverlays(&ov, 1, tick);
          for(size_t lb : {rootIdx, hipsIdx, lLegIdx, rLegIdx})
            CHECK(maxMatrixDiff(xpMmOv.bone(lb), xpMmBase.bone(lb)) < 1e-5f);
          }
        CHECK(sampleRotAngleDeg(xpMmOv.composedSamples()[rArmIdx], xpMmBase.composedSamples()[rArmIdx]) > 5.f);
      }

      // Hybrid mode (Legacy BIP01 base + X-SOMA upper_body overlay) on standalone MdlVisual
      {
        MeshObjects cpuOwner, idleOwner;
        MdlVisual visHybrid, visIdleOnly;
        visHybrid.setVisual(humSkel);
        visHybrid.setVisualBody(*world, MeshObjects::Mesh(cpuOwner, *bodyProto, 0, 0, 0, false));
        visIdleOnly.setVisual(humSkel);
        visIdleOnly.setVisualBody(*world, MeshObjects::Mesh(idleOwner, *bodyProto, 0, 0, 0, false));
        visHybrid.startAnimAndGet("S_LEGACY_IDLE", world->tickCount(), true);
        visHybrid.startAnimAndGet("T_DIALOGGESTURE_01", world->tickCount(), true);
        visIdleOnly.startAnimAndGet("S_LEGACY_IDLE", world->tickCount(), true);
        for(int i = 0; i < 15; ++i) {
          session->tick(20);
          visHybrid.updateAnimation(nullptr, nullptr, *world, 20, false, false);
          visIdleOnly.updateAnimation(nullptr, nullptr, *world, 20, false, false);
          }
        // In hybrid mode, xsomaPose->isActive() is false (base is BIP01), but overlay is active and published
        // to both the render palette and the gameplay BIP01 shadow pose (Codex #1 regression).
        CHECK(!visHybrid.xsomaPose()->isActive());
        CHECK(visHybrid.xsomaPose()->hasActiveOverlays());
        CHECK(visHybrid.isHybridOverlayActive());
        {
          const size_t zsRight = humSkel->findNode("ZS_RIGHTHAND");
          CHECK(zsRight < humSkel->nodes.size());
          CHECK(posDistance(visHybrid.pose().bone(zsRight), visIdleOnly.pose().bone(zsRight)) > 5.f);
          CHECK(maxMatrixDiff(visHybrid.renderedBone(zsRight), visHybrid.pose().bone(zsRight)) < 1e-2f);
          Tempest::Matrix4x4 rigSock{};
          CHECK(somaRig->socket("ZS_RIGHTHAND", visHybrid.xsomaPose()->transform(), rigSock));
          size_t livCount = 0;
          const auto* livBones = visHybrid.livingPose(livCount);
          CHECK(livBones != nullptr && livCount == humSkel->nodes.size());
          CHECK(maxMatrixDiff(livBones[zsRight], rigSock) < 1e-2f);

          // Moving the actor in hybrid mode (syncAttach=true) updates shadow pose cleanly without losing overlay
          const float oldX = visHybrid.pose().bone(zsRight).at(3, 0);
          Tempest::Matrix4x4 moved = makeIdentityMat();
          moved.translate(Tempest::Vec3(100.f, 0.f, 0.f));
          visHybrid.setObjMatrix(moved, true);
          CHECK(std::fabs((visHybrid.pose().bone(zsRight).at(3, 0) - oldX) - 100.f) < 0.2f);
          visHybrid.setObjMatrix(makeIdentityMat(), true);

          // Codex #1 follow-up regression: Living physical delta applies cleanly to hybrid overlay render palette
          const size_t rArmBip = humSkel->findNode("BIP01 R UPPERARM");
          const size_t rigRHand = somaRig->skeleton().findNode("RightHand");
          CHECK(rArmBip < humSkel->nodes.size() && rigRHand < somaRig->bones());
          size_t palBeforeCnt = 0;
          const auto* palBefore = visHybrid.skinPalette(palBeforeCnt);
          CHECK(palBefore != nullptr && rigRHand < palBeforeCnt);
          const Tempest::Matrix4x4 handBeforePhys = palBefore[rigRHand];

          std::vector<Tempest::Matrix4x4> physPose(livBones, livBones + livCount);
          physPose[rArmBip].rotateOZ(45.f);
          CHECK(visHybrid.setPhysicalPose(physPose, {rArmBip}, 1.f));
          CHECK(visHybrid.xsomaPose()->hasPhysicalDelta());
          size_t palAfterCnt = 0;
          const auto* palAfter = visHybrid.skinPalette(palAfterCnt);
          CHECK(palAfter != nullptr && rigRHand < palAfterCnt);
          CHECK(posDistance(palAfter[rigRHand], handBeforePhys) > 10.f);
          CHECK(visHybrid.clearPhysicalPose());
          CHECK(!visHybrid.xsomaPose()->hasPhysicalDelta());
        }

        // Codex round 3 P1 regression: native->legacy switch with upper-body overlay away from origin
        // inside beginBodyPoseBatch() + syncXsomaShadowPose() keeps actor at world pos (no jump to origin!)
        {
          MeshObjects ownerOff;
          MdlVisual visOff;
          visOff.setVisual(humSkel);
          visOff.setVisualBody(*world, MeshObjects::Mesh(ownerOff, *bodyProto, 0, 0, 0, false));
          Tempest::Matrix4x4 farPos = makeIdentityMat();
          farPos.translate(Tempest::Vec3(500.f, 0.f, -300.f));
          visOff.setObjMatrix(farPos, true);
          visOff.startAnimAndGet("S_RUN", world->tickCount(), true);
          visOff.startAnimAndGet("T_DIALOGGESTURE_01", world->tickCount(), true);
          for(int i = 0; i < 10; ++i) {
            session->tick(20);
            visOff.updateAnimation(nullptr, nullptr, *world, 20, i == 0, false);
            }
          CHECK(visOff.xsomaPose()->isActive());

          const size_t humRoot = humSkel->findNode("BIP01");
          const size_t rigRoot = somaRig->skeleton().findNode("Root");
          CHECK(humRoot < humSkel->nodes.size() && rigRoot < somaRig->bones());

          visOff.beginBodyPoseBatch();
          visOff.startAnimAndGet("S_LEGACY_IDLE", world->tickCount(), true);
          session->tick(16);
          visOff.updateAnimation(nullptr, nullptr, *world, 16, true, false);
          visOff.syncXsomaShadowPose();
          visOff.endBodyPoseBatch(nullptr);

          CHECK(visOff.isHybridOverlayActive());
          CHECK(visOff.xsomaPose()->isReturning());
          CHECK(std::fabs(visOff.pose().bone(humRoot).at(3, 0) - 500.f) < 5.f);
          CHECK(std::fabs(visOff.pose().bone(humRoot).at(3, 2) - (-300.f)) < 5.f);
          size_t offPalCnt = 0;
          const auto* offPal = visOff.skinPalette(offPalCnt);
          CHECK(offPal != nullptr && rigRoot < offPalCnt);
          CHECK(std::fabs(offPal[rigRoot].at(3, 0) - 500.f) < 5.f);
          CHECK(std::fabs(offPal[rigRoot].at(3, 2) - (-300.f)) < 5.f);
        }

        // Bug 5: Hybrid sparse BIP01 base + X-SOMA UpperBody overlay preserves sparse rootNow.shift (BIP01 L FOOT matches)
        {
          const size_t humRootIdx = humSkel->findNode("BIP01");
          const size_t humFootIdx = humSkel->findNode("BIP01 L FOOT");
          CHECK(humRootIdx < humSkel->nodes.size() && humFootIdx < humSkel->nodes.size());
          const uint64_t tWalk = world->tickCount();

          MeshObjects ownerBase, ownerHyb;
          MdlVisual visSparseBase, visSparseHyb;
          visSparseBase.setVisual(humSkel);
          visSparseBase.setVisualBody(*world, MeshObjects::Mesh(ownerBase, *bodyProto, 0, 0, 0, false));
          visSparseHyb.setVisual(humSkel);
          visSparseHyb.setVisualBody(*world, MeshObjects::Mesh(ownerHyb, *bodyProto, 0, 0, 0, false));

          const auto* swSeq = visSparseBase.startAnimAndGet("S_LEGACY_WALK", tWalk, true);
          CHECK(swSeq != nullptr && swSeq->data != nullptr && swSeq->data->sparse);
          CHECK(visSparseHyb.startAnimAndGet("S_LEGACY_WALK", tWalk, true) != nullptr);
          CHECK(visSparseHyb.startAnimAndGet("T_DIALOGGESTURE_01", tWalk, true) != nullptr);

          bool sawNonZeroShift = false;
          for(int step = 0; step < 8; ++step) {
            session->tick(25);
            visSparseBase.updateAnimation(nullptr, nullptr, *world, 25, step == 0, false);
            visSparseHyb.updateAnimation(nullptr, nullptr, *world, 25, step == 0, false);
            if(std::fabs(visSparseBase.pose().bone(humRootIdx).at(3, 0)) > 0.05f)
              sawNonZeroShift = true;
            CHECK(posDistance(visSparseBase.pose().bone(humRootIdx), visSparseHyb.pose().bone(humRootIdx)) < 1e-3f);
            CHECK(posDistance(visSparseBase.pose().bone(humFootIdx), visSparseHyb.pose().bone(humFootIdx)) < 1e-3f);
            }
          CHECK(sawNonZeroShift);
        }

        // Bug 1 / M3 layer > 1 FullBody support: layer 2 FullBody X-SOMA sidecar (e.g. HUMANS:T_1HSFREE)
        // overrides the lower base layer natively on XsomaPose so full-body footwork is NOT silently dropped or truncated.
        {
          MeshObjects ownerB1, ownerBase;
          MdlVisual visB1, visBase;
          visB1.setVisual(humSkel);
          visB1.setVisualBody(*world, MeshObjects::Mesh(ownerB1, *bodyProto, 0, 0, 0, false));
          visBase.setVisual(humSkel);
          visBase.setVisualBody(*world, MeshObjects::Mesh(ownerBase, *bodyProto, 0, 0, 0, false));
          const size_t lHandIdx = humSkel->findNode("BIP01 L HAND");
          const size_t rigLHandIdx = somaRig->skeleton().findNode("LeftHand");
          CHECK(lHandIdx < humSkel->nodes.size() && rigLHandIdx < somaRig->bones());

          visBase.startAnimAndGet("S_LEGACY_IDLE", world->tickCount(), true);
          visB1.startAnimAndGet("S_LEGACY_IDLE", world->tickCount(), true);
          const auto* fbOv = visB1.startAnimAndGet("T_FULLBODY_OV_L2", world->tickCount(), true);
          CHECK(fbOv != nullptr && fbOv->xsoma != nullptr && fbOv->layer == 2u);
          for(int i = 0; i < 12; ++i) {
            session->tick(20);
            visBase.updateAnimation(nullptr, nullptr, *world, 20, i == 0, false);
            visB1.updateAnimation(nullptr, nullptr, *world, 20, i == 0, false);
            }
          CHECK(visB1.pose().usesXsomaSidecars());
          CHECK(visB1.xsomaPose()->isActive());
          CHECK(posDistance(visB1.pose().bone(lHandIdx), visBase.pose().bone(lHandIdx)) > 5.f);
          size_t c1 = 0, c0 = 0;
          const auto* p1 = visB1.skinPalette(c1);
          const auto* p0 = visBase.skinPalette(c0);
          CHECK(posDistance(p1[rigLHandIdx], p0[rigLHandIdx]) > 5.f);
        }

        // Bug 2: BIP01 base + unmigrated BIP01 layer 2 + X-SOMA UpperBody layer 3 keeps BOTH layer 2 and layer 3 active
        {
          MeshObjects ownerB2, ownerBase;
          MdlVisual visB2, visBase;
          visB2.setVisual(humSkel);
          visB2.setVisualBody(*world, MeshObjects::Mesh(ownerB2, *bodyProto, 0, 0, 0, false));
          visB2.addOverlay(torchSkel, 0);
          visBase.setVisual(humSkel);
          visBase.setVisualBody(*world, MeshObjects::Mesh(ownerBase, *bodyProto, 0, 0, 0, false));

          const size_t rHandIdx = humSkel->findNode("BIP01 R HAND");
          const size_t lHandIdx = humSkel->findNode("BIP01 L HAND");
          const size_t rigRHandIdx = somaRig->skeleton().findNode("RightHand");
          const size_t rigLHandIdx = somaRig->skeleton().findNode("LeftHand");
          CHECK(rHandIdx < humSkel->nodes.size() && lHandIdx < humSkel->nodes.size());

          visBase.startAnimAndGet("S_LEGACY_IDLE", world->tickCount(), true);
          visB2.startAnimAndGet("S_LEGACY_IDLE", world->tickCount(), true);
          CHECK(visB2.startAnimAndGet("T_UNMIGRATED_OV", world->tickCount(), true) != nullptr);
          CHECK(visB2.startAnimAndGet("S_TORCH", world->tickCount(), true) != nullptr);
          for(int i = 0; i < 12; ++i) {
            session->tick(20);
            visBase.updateAnimation(nullptr, nullptr, *world, 20, i == 0, false);
            visB2.updateAnimation(nullptr, nullptr, *world, 20, i == 0, false);
            }
          CHECK(!visB2.pose().usesXsomaSidecars());
          CHECK(visB2.xsomaPose() == nullptr);
          // Layer 2 (T_UNMIGRATED_OV -> RightHand) AND Layer 3 (S_TORCH -> LeftHand) both visibly animate!
          CHECK(posDistance(visB2.pose().bone(rHandIdx), visBase.pose().bone(rHandIdx)) > 5.f);
          CHECK(posDistance(visB2.pose().bone(lHandIdx), visBase.pose().bone(lHandIdx)) > 5.f);
          size_t c2 = 0, c0 = 0;
          const auto* p2 = visB2.skinPalette(c2);
          const auto* p0 = visBase.skinPalette(c0);
          CHECK(posDistance(p2[rigRHandIdx], p0[rigRHandIdx]) > 5.f);
          CHECK(posDistance(p2[rigLHandIdx], p0[rigLHandIdx]) > 5.f);
        }

        // Case #4: X-SOMA base + unmigrated BIP01 layer > 1 overlay falls back cleanly to BIP01 -> RenderRig
        visHybrid.startAnimAndGet("S_RUN", world->tickCount(), true);
        visHybrid.startAnimAndGet("T_UNMIGRATED_OV", world->tickCount(), true);
        session->tick(16);
        visHybrid.updateAnimation(nullptr, nullptr, *world, 16, true, false);
        CHECK(!visHybrid.pose().usesXsomaSidecars());
        CHECK(!visHybrid.xsomaPose()->isActive());
      }

      // Parkour 2C isolation: when player->isInParkourTraversal() is true (RollForward / traversal X-SOMA), R3 overlay is suppressed!
      {
        player->bufferTraversalRoll();
        CHECK(player->tryStartTraversalRoll(true));
        CHECK(player->isInParkourTraversal());

        // Verify MdlVisual::updateAnimation with player (in Layer 2C traversal) suppresses R3 overlay even when
        // an upper_body sequence is active on Pose!
        MeshObjects cpuOwner;
        MdlVisual visPark;
        visPark.setVisual(humSkel);
        visPark.setVisualBody(*world, MeshObjects::Mesh(cpuOwner, *bodyProto, 0, 0, 0, false));
        visPark.startAnimAndGet("T_DIALOGGESTURE_01", world->tickCount(), true);
        visPark.updateAnimation(player, nullptr, *world, 16, true, false);
        CHECK(visPark.xsomaPose() == nullptr || !visPark.xsomaPose()->hasActiveOverlays());

        AnimCoverage::reset();
        session->tick(16);
        session->updateAnimation(16);
        const auto snap = AnimCoverage::snapshot();
        bool sawParkourEntry = false;
        for(const auto& e : snap.entries) {
          if(e.key.rfind("PARKOUR:", 0) == 0 && e.path == AnimBackendPath::MotionMatch)
            sawParkourEntry = true;
          }
        CHECK(sawParkourEntry);
      }
    }

    // ------------------------------------------------------------------
    // V7: Coverage Telemetry Accuracy, Thread Safety & OPENGOTHIC_ANIM_COVERAGE
    // ------------------------------------------------------------------
    {
      AnimCoverage::reset();
      AnimCoverage::setEnabled(true);

      // Multi-threaded record() + recordFramePath() + recordClip() concurrently with snapshot()/reset(),
      // including worker threads exiting BEFORE final snapshot().
      constexpr int NumWorkers = 6;
      constexpr int Iters      = 200;
      std::atomic<bool> stopReaders{false};

      std::thread reader([&]() {
        while(!stopReaders.load(std::memory_order_relaxed)) {
          const auto s = AnimCoverage::snapshot();
          const double sum = s.pathVisibleSec[0] + s.pathVisibleSec[1] + s.pathVisibleSec[2];
          if(std::fabs(sum - s.totalVisibleSec) > 1e-9)
            ++failCount;
          }
        });

      std::vector<std::thread> workers;
      workers.reserve(NumWorkers);
      for(int t = 0; t < NumWorkers; ++t) {
        workers.emplace_back([t]() {
          const auto path = static_cast<AnimBackendPath>(t % 3);
          const char* key = (t % 3 == 0) ? "LOCOMATCH:locomatch"
                          : (t % 3 == 1) ? "HUMANS_1HST2:T_1HATTACKL"
                                         : "HUMANS:S_LEGACY_IDLE";
          for(int i = 0; i < Iters; ++i) {
            const bool visible = (i % 4) != 0; // 150 visible, 50 deferred/off-screen
            AnimCoverage::record(path, key, 0.010, visible);
            }
          });
        }
      for(auto& w : workers)
        w.join();
      stopReaders.store(true, std::memory_order_relaxed);
      reader.join();

      const auto snap = AnimCoverage::snapshot();
      const double sumVis = snap.pathVisibleSec[0] + snap.pathVisibleSec[1] + snap.pathVisibleSec[2];
      CHECK(nearD(sumVis, snap.totalVisibleSec, 1e-9));
      // Each path had 2 threads * 200 evals = 400 evals (4.0s active), 2 * 150 = 300 visible frames (3.0s visible)
      for(size_t p = 0; p < 3; ++p) {
        CHECK(snap.pathVisibleFrames[p] == 300u);
        CHECK(nearD(snap.pathActiveSec[p], 4.0, 1e-6));
        CHECK(nearD(snap.pathVisibleSec[p], 3.0, 1e-6));
        }
      CHECK(snap.entries.size() == 3);
      for(const auto& e : snap.entries) {
        CHECK(e.evalCount == 400u);
        CHECK(e.visibleFrames == 300u);
        CHECK(nearD(e.activeTimeSec, 4.0, 1e-6));
        CHECK(nearD(e.visibleTimeSec, 3.0, 1e-6));
        }

      // Deterministic JSON formatting & writeToFile()
      const std::string jsonA = AnimCoverage::toJson(snap);
      const std::string jsonB = AnimCoverage::toJson(AnimCoverage::snapshot());
      CHECK(jsonA == jsonB);
      rapidjson::Document doc;
      doc.Parse(jsonA.c_str(), jsonA.size());
      CHECK(!doc.HasParseError() && doc.IsObject());
      CHECK(std::string_view(doc["format"].GetString()) == "gothic-anim-coverage");
      CHECK(doc["paths"].HasMember("motionmatch") && doc["paths"].HasMember("xsoma-native") &&
            doc["paths"].HasMember("legacy-bip01"));

      const fs::path directOut = tmpRoot / "cov_direct.json";
      CHECK(AnimCoverage::writeToFile(directOut));
      CHECK(fs::is_regular_file(directOut));

      // Verify deferred dt (visibleOnScreen=false) excluded from visibleTimeSec via MdlVisual::recordAnimCoverage
      AnimCoverage::reset();
      {
        MeshObjects cpuOwner;
        MdlVisual visCov;
        visCov.setVisual(humSkel);
        visCov.setVisualBody(*world, MeshObjects::Mesh(cpuOwner, *bodyProto, 0, 0, 0, false));
        visCov.addOverlay(sk1hSt2, 0);
        CHECK(visCov.startAnimAndGet("T_1HATTACKL", world->tickCount(), true) != nullptr);
        session->tick(16);
        visCov.updateAnimation(nullptr, nullptr, *world, 16, true, false);
        visCov.recordAnimCoverage(16, true);
        visCov.recordAnimCoverage(80, false); // deferred LOD catch-up
      }
      const auto cov2 = AnimCoverage::snapshot();
      CHECK(nearD(cov2.totalVisibleSec, 0.016, 1e-6));
      CHECK(nearD(cov2.pathVisibleSec[size_t(AnimBackendPath::XsomaNative)], 0.016, 1e-6));
      CHECK(nearD(cov2.pathActiveSec[size_t(AnimBackendPath::XsomaNative)], 0.096, 1e-6));
    }

    // ------------------------------------------------------------------
    // V8: Lazy GroomRigState (xsomaPose & rigPalette) lifecycle and safety
    // ------------------------------------------------------------------
    {
      MeshObjects cpuOwner;
      MdlVisual visLazy;
      visLazy.setVisual(humSkel);

      // 1) Deferred bindBodyRig() leaves both xsomaPose and rigPalette unallocated while rig metadata is ready
      visLazy.beginBodyPoseBatch();
      visLazy.setVisualBody(*world, MeshObjects::Mesh(cpuOwner, *bodyProto, 0, 0, 0, false));
      CHECK(visLazy.useXsomaSidecars());
      CHECK(visLazy.xsomaRig() == somaRig);
      CHECK(visLazy.xsomaSkeleton() == &somaRig->skeleton());
      CHECK(visLazy.xsomaPose() == nullptr);
      size_t palCnt = 999;
      CHECK(visLazy.skinPalette(palCnt) == nullptr && palCnt == 0);
      // Exercise attachMatrix() and skinPalette() paths before first pushBodyPose() without dereferencing empty rigPalette
      const Tempest::Vec3 preEyes = visLazy.mapEyes();
      CHECK(std::isfinite(preEyes.x) && std::isfinite(preEyes.y) && std::isfinite(preEyes.z));
      visLazy.syncAttaches();
      Tempest::Vec3 minPt{};
      CHECK(!visLazy.minSkinnedVertex(0.f, minPt));

      // Ending the batch populates rigPalette on demand while keeping xsomaPose unallocated
      visLazy.endBodyPoseBatch(nullptr);
      CHECK(visLazy.skinPalette(palCnt) != nullptr && palCnt == somaRig->bones());
      CHECK(visLazy.xsomaPose() == nullptr);

      // 2) Legacy-only animation and OPENGOTHIC_XSOMA_SIDECAR=0 must never allocate xsomaPose
      visLazy.startAnimAndGet("S_LEGACY_IDLE", world->tickCount(), true);
      for(int i = 0; i < 4; ++i) {
        session->tick(16);
        visLazy.updateAnimation(nullptr, nullptr, *world, 16, i == 0, false);
        }
      CHECK(visLazy.xsomaPose() == nullptr);

      XsomaSidecar::setEnabled(false);
      visLazy.startAnimAndGet("S_RUN", world->tickCount(), true);
      session->tick(16);
      visLazy.updateAnimation(nullptr, nullptr, *world, 16, true, false);
      CHECK(visLazy.xsomaPose() == nullptr);
      XsomaSidecar::resetEnabled();

      // 3) updateLean() on legacy BIP01 with xsomaPose==nullptr must NOT eagerly allocate xsomaPose,
      //    yet must cache lean input for handoff when X-SOMA native activates
      auto* player = session->player();
      CHECK(player != nullptr);
      for(int i = 0; i < 120 && (player->isTraversalActive() || player->isInAir()); ++i)
        session->tick(50);
      CHECK(!player->isTraversalActive() && !player->isInAir());
      player->setWalkMode(WalkBit::WM_Run);
      CHECK(player->setAnim(Npc::Anim::Move));
      CHECK((player->bodyStateMasked() & BS_MAX) == BS_RUN);
      CHECK(!player->isDown() && !player->isSwim() && !player->isDive() && !player->isSlide());

      visLazy.startAnimAndGet("S_LEGACY_IDLE", world->tickCount(), true);
      session->tick(16);
      visLazy.updateAnimation(nullptr, nullptr, *world, 16, true, false);
      (void)visLazy.updateLean(*player, 16);
      CHECK(visLazy.xsomaPose() == nullptr);

      // 4) Entering X-SOMA native allocates xsomaPose on demand and hands off cached lean input
      visLazy.startAnimAndGet("S_RUN", world->tickCount(), true);
      session->tick(16);
      visLazy.updateAnimation(nullptr, nullptr, *world, 16, true, false);
      CHECK(visLazy.xsomaPose() != nullptr && visLazy.xsomaPose()->isBound() && visLazy.xsomaPose()->isActive());
      CHECK(visLazy.xsomaPose()->hasGroundIkAllocated());
      CHECK(visLazy.skinPalette(palCnt) != nullptr && palCnt == somaRig->bones());

      // 5) clearVisualBody() releases xsomaPose, rig metadata, and rigPalette safely
      visLazy.clearVisualBody();
      CHECK(visLazy.xsomaPose() == nullptr);
      CHECK(visLazy.xsomaRig() == nullptr);
      CHECK(visLazy.xsomaSkeleton() == nullptr);
      CHECK(!visLazy.useXsomaSidecars());
      const Tempest::Vec3 postEyes = visLazy.mapEyes();
      CHECK(std::isfinite(postEyes.x) && std::isfinite(postEyes.y) && std::isfinite(postEyes.z));
      visLazy.syncAttaches();

      // 6) Re-attaching body and entering Hybrid Mode allocates xsomaPose on demand cleanly
      visLazy.setVisualBody(*world, MeshObjects::Mesh(cpuOwner, *bodyProto, 0, 0, 0, false));
      CHECK(visLazy.xsomaPose() == nullptr);
      visLazy.startAnimAndGet("S_LEGACY_IDLE", world->tickCount(), true);
      visLazy.startAnimAndGet("T_DIALOGGESTURE_01", world->tickCount(), true);
      session->tick(16);
      visLazy.updateAnimation(nullptr, nullptr, *world, 16, true, false);
      CHECK(visLazy.xsomaPose() != nullptr && visLazy.xsomaPose()->isBound());
      CHECK(visLazy.isHybridOverlayActive());
    }

    session.reset();
    // Resources::~Resources() invokes writeCensus() -> writeAnimCoverage() into OPENGOTHIC_ANIM_COVERAGE
  }
  CHECK(fs::is_regular_file(covDumpPath));
  std::cout << "PASS: V4 (Direct eval, blowTime, shadow pose), V5 (Quintic inertialization), V6 (Overlays & Parkour isolation), V7 (Coverage telemetry)\n";
  }

} // namespace

int main() {
  const fs::path repoRoot(MODKIT_REPO_ROOT);
#ifdef _WIN32
  const std::string pidStr = "win";
#else
  const std::string pidStr = std::to_string(long(getpid()));
#endif
  TempDirGuard tmp(fs::temp_directory_path() / ("gothic_xsoma_anim_migration_test_" + pidStr));

  try {
    // Must run BEFORE constructing CommandLine so V1 verifies CommandLine-free safety!
    testV1V2V3WithoutCommandLine(tmp.path);
    testV4V5V6V7WithPilotWorld(repoRoot, tmp.path);
    }
  catch(const std::exception& e) {
    std::fprintf(stderr, "UNCAUGHT EXCEPTION: %s\n", e.what());
    ++failCount;
    }

  if(failCount != 0) {
    std::fprintf(stderr, "gothic-xsoma-anim-migration-test: %d failure(s) (%zu checks)\n", failCount, checkCount);
    return 1;
    }
  std::printf("gothic-xsoma-anim-migration-test: ALL PASSED (%zu checks)\n", checkCount);
  return 0;
  }
