#include "gothicglb.h"
#include "graphics/mesh/animation.h"
#include "graphics/mesh/animationsolver.h"
#include "graphics/mesh/animmath.h"
#include "graphics/mesh/footik.h"
#include "graphics/mesh/gaze.h"
#include "graphics/mesh/gltfskin.h"
#include "graphics/mesh/hitzones.h"
#include "graphics/mesh/lean.h"
#include "graphics/mesh/pose.h"
#include "graphics/mesh/skeleton.h"
#include "graphics/mesh/skeletonprofile.h"
#include "graphics/mesh/submesh/packedmesh.h"
#include "resources.h"

#include <cmath>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <iostream>
#include <string>
#include <unordered_map>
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

bool nearF(float a, float b, float eps = 1e-4f) {
  return std::fabs(a - b) <= eps;
  }

struct Quat4 {
  float x, y, z, w;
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

// Standard right-handed column-major 4x4 matrix from glTF T * R(x,y,z,w).
std::array<float, 16> gltfTrMatrix(float tx, float ty, float tz, Quat4 q) {
  const float x = q.x, y = q.y, z = q.z, w = q.w;
  return {
    1 - 2*(y*y + z*z), 2*(x*y + w*z),     2*(x*z - w*y),     0,
    2*(x*y - w*z),     1 - 2*(x*x + z*z), 2*(y*z + w*x),     0,
    2*(x*z + w*y),     2*(y*z - w*x),     1 - 2*(x*x + y*y), 0,
    tx,                ty,                tz,                1,
    };
  }

void testSkeletonProfiles() {
  // 1. Gothic II BIP01 + ZS_* sockets
  {
    const std::vector<std::string> names = {
      "BIP01", "BIP01 PELVIS", "BIP01 SPINE", "BIP01 SPINE1", "BIP01 SPINE2",
      "BIP01 NECK", "BIP01 HEAD", "BIP01 KIEFER",
      "BIP01 L CLAVICLE", "BIP01 L UPPERARM", "BIP01 L FOREARM", "BIP01 L HAND", "BIP01 L FINGER0",
      "BIP01 R CLAVICLE", "BIP01 R UPPERARM", "BIP01 R FOREARM", "BIP01 R HAND", "BIP01 R FINGER0",
      "BIP01 L THIGH", "BIP01 L CALF", "BIP01 L FOOT", "BIP01 L TOE0",
      "BIP01 R THIGH", "BIP01 R CALF", "BIP01 R FOOT", "BIP01 R TOE0",
      "ZS_RIGHTHAND", "ZS_LEFTHAND", "ZS_SWORD", "ZS_BOW",
      };
    const auto p = SkeletonProfile::detect(names);
    CHECK(p.find(BoneRole::Root)            == 0);
    CHECK(p.find(BoneRole::Pelvis)          == 1);
    CHECK(p.find(BoneRole::Spine)           == 2);
    CHECK(p.find(BoneRole::Spine1)          == 3);
    CHECK(p.find(BoneRole::Chest)           == 4);
    CHECK(p.find(BoneRole::Neck)            == 5);
    CHECK(p.find(BoneRole::Head)            == 6);
    CHECK(p.find(BoneRole::Jaw)             == 7);
    CHECK(p.find(BoneRole::LeftUpperArm)    == 9);
    CHECK(p.find(BoneRole::RightHand)       == 16);
    CHECK(p.find(BoneRole::LeftThigh)       == 18);
    CHECK(p.find(BoneRole::RightToe)        == 25);
    CHECK(p.find(BoneRole::FrontLeftUpper)  == 9); // BIP01 quadruped fallback
    CHECK(p.find(BoneRole::RightHandSocket) == 26);
    CHECK(p.find(BoneRole::SwordSocket)     == 28);
    CHECK(p.find(BoneRole::BowSocket)       == 29);
    CHECK(p.hasHumanoidLegs());
    CHECK(p.hasFrontLegs());
  }

  // 2. Canonical UE/MPFB 2 game_engine naming
  {
    const std::vector<std::string> names = {
      "root", "pelvis", "spine_01", "spine_02", "spine_03", "neck_01", "head",
      "clavicle_l", "upperarm_l", "lowerarm_l", "hand_l", "index_01_l",
      "clavicle_r", "upperarm_r", "lowerarm_r", "hand_r", "index_01_r",
      "thigh_l", "calf_l", "foot_l", "ball_l",
      "thigh_r", "calf_r", "foot_r", "ball_r",
      "ZS_RIGHTHAND",
      };
    const auto p = SkeletonProfile::detect(names);
    CHECK(p.find(BoneRole::Root)            == 0);
    CHECK(p.find(BoneRole::Pelvis)          == 1);
    CHECK(p.find(BoneRole::Spine)           == 2);
    CHECK(p.find(BoneRole::Spine1)          == 3);
    CHECK(p.find(BoneRole::Chest)           == 4);
    CHECK(p.find(BoneRole::Neck)            == 5);
    CHECK(p.find(BoneRole::Head)            == 6);
    CHECK(p.find(BoneRole::LeftClavicle)    == 7);
    CHECK(p.find(BoneRole::LeftLowerArm)    == 9);
    CHECK(p.find(BoneRole::RightHand)       == 15);
    CHECK(p.find(BoneRole::LeftThigh)       == 17);
    CHECK(p.find(BoneRole::LeftToe)         == 20);
    CHECK(p.find(BoneRole::RightFoot)       == 23);
    CHECK(p.find(BoneRole::RightHandSocket) == 25);
    CHECK(p.hasHumanoidLegs());
  }

  // 3. Mixamo naming with namespace prefix
  {
    const std::vector<std::string> names = {
      "mixamorig:Hips", "mixamorig:Spine", "mixamorig:Spine1", "mixamorig:Spine2",
      "mixamorig:Neck", "mixamorig:Head",
      "mixamorig:LeftShoulder", "mixamorig:LeftArm", "mixamorig:LeftForeArm", "mixamorig:LeftHand",
      "mixamorig:RightShoulder", "mixamorig:RightArm", "mixamorig:RightForeArm", "mixamorig:RightHand",
      "mixamorig:LeftUpLeg", "mixamorig:LeftLeg", "mixamorig:LeftFoot", "mixamorig:LeftToeBase",
      "mixamorig:RightUpLeg", "mixamorig:RightLeg", "mixamorig:RightFoot", "mixamorig:RightToeBase",
      };
    const auto p = SkeletonProfile::detect(names);
    CHECK(p.find(BoneRole::Pelvis)       == 0);
    CHECK(p.find(BoneRole::Spine)        == 1);
    CHECK(p.find(BoneRole::Spine1)       == 2);
    CHECK(p.find(BoneRole::Chest)        == 3);
    CHECK(p.find(BoneRole::Head)         == 5);
    CHECK(p.find(BoneRole::LeftUpperArm) == 7);
    CHECK(p.find(BoneRole::RightLowerArm)== 12);
    CHECK(p.find(BoneRole::LeftThigh)    == 14);
    CHECK(p.find(BoneRole::RightToe)     == 21);
    CHECK(p.hasHumanoidLegs());
  }

  // 4. VRM 1.0 / Godot SkeletonProfileHumanoid
  {
    const std::vector<std::string> names = {
      "hips", "spine", "chest", "upperChest", "neck", "head",
      "leftUpperArm", "leftLowerArm", "leftHand",
      "rightUpperArm", "rightLowerArm", "rightHand",
      "leftUpperLeg", "leftLowerLeg", "leftFoot", "leftToes",
      "rightUpperLeg", "rightLowerLeg", "rightFoot", "rightToes",
      };
    const auto p = SkeletonProfile::detect(names);
    CHECK(p.find(BoneRole::Pelvis)       == 0);
    CHECK(p.find(BoneRole::Chest)        == 2);
    CHECK(p.find(BoneRole::UpperChest)   == 3);
    CHECK(p.find(BoneRole::Head)         == 5);
    CHECK(p.find(BoneRole::LeftLowerArm) == 7);
    CHECK(p.find(BoneRole::RightFoot)    == 18);
    CHECK(p.hasHumanoidLegs());
  }

  // 5. Quadruped creature + explicit override
  {
    const std::vector<std::string> names = {
      "root", "pelvis", "spine_01", "spine_02", "neck", "head", "jaw", "tail_01",
      "leg_bl_upper", "leg_bl_lower", "leg_bl_paw",
      "leg_br_upper", "leg_br_lower", "leg_br_paw",
      "leg_fl_upper", "leg_fl_lower", "leg_fl_paw",
      "leg_fr_upper", "leg_fr_lower", "leg_fr_paw",
      "custom_skull",
      };
    auto p = SkeletonProfile::detect(names);
    CHECK(p.find(BoneRole::Head)            == 5);
    CHECK(p.find(BoneRole::Jaw)             == 6);
    CHECK(p.find(BoneRole::Tail)            == 7);
    CHECK(p.find(BoneRole::LeftThigh)       == 8);
    CHECK(p.find(BoneRole::FrontLeftUpper)  == 14);
    CHECK(p.find(BoneRole::FrontRightPaw)   == 19);
    CHECK(p.hasHumanoidLegs());
    CHECK(p.hasFrontLegs());

    p.applyOverrides({{"head", "custom_skull"}}, names);
    CHECK(p.find(BoneRole::Head) == 20);
    CHECK(SkeletonProfile::roleFromName(SkeletonProfile::roleName(BoneRole::FrontLeftPaw)) == BoneRole::FrontLeftPaw);
  }
  std::cout << "PASS: SkeletonProfile auto-detection (BIP01, UE/MPFB, Mixamo, VRM/Godot, Quadruped, overrides)\n";
  }

fs::path writeTestSkinnedGlb(const fs::path& path, const Quat4& spineRot, bool includeInvalidWeight = false) {
  // 4-bone hierarchy + 1 child socket:
  // 0: root (0,0,0)
  // 1: pelvis (0, 0.9, 0)
  // 2: spine_01 (0, 0.3, 0) with rotation spineRot in bind pose
  // 3: head (0, 0.4, 0)
  // 4: ZS_RIGHTHAND (child of spine_01, (-0.3, 0.1, 0.05))
  // Bind world positions (ignoring spineRot for IBM test on pelvis/root, using exact IBM for spine):
  // Let's keep bind rotations identity on all joints, and test arbitrary 3D rotation in the animation clip!
  const std::vector<float> pos = {
    // 2 triangles forming a quad on pelvis + spine_01
    -0.2f, 0.8f, 0.0f,
     0.2f, 0.8f, 0.0f,
     0.2f, 1.5f, 0.0f,
    -0.2f, 1.5f, 0.0f,
    // 2 more triangles on head (gives >=6 vertices for fitSkinRest)
    -0.1f, 1.5f, 0.1f,
     0.1f, 1.5f, 0.1f,
     0.1f, 1.7f, 0.1f,
    -0.1f, 1.7f, 0.1f,
    -0.1f, 1.5f,-0.1f,
     0.1f, 1.5f,-0.1f,
     0.1f, 1.7f,-0.1f,
    -0.1f, 1.7f,-0.1f,
    };
  const std::vector<float> nrm = {
    0,0,1, 0,0,1, 0,0,1, 0,0,1,
    0,0,1, 0,0,1, 0,0,1, 0,0,1,
    0,0,-1, 0,0,-1, 0,0,-1, 0,0,-1,
    };
  const std::vector<float> uv = {
    0,0, 1,0, 1,1, 0,1,
    0,0, 1,0, 1,1, 0,1,
    0,0, 1,0, 1,1, 0,1,
    };
  const std::vector<uint8_t> jnt = {
    1,2,0,0,  1,2,0,0,  2,1,0,0,  2,1,0,0,
    3,0,0,0,  3,0,0,0,  3,0,0,0,  3,0,0,0,
    3,0,0,0,  3,0,0,0,  3,0,0,0,  3,0,0,0,
    };
  std::vector<float> wgt = {
    // Intentionally unnormalized (0.6 + 0.6 = 1.2) to verify normalization!
    0.6f,0.6f,0,0,  0.6f,0.6f,0,0,  0.75f,0.25f,0,0,  0.75f,0.25f,0,0,
    1,0,0,0,  1,0,0,0,  1,0,0,0,  1,0,0,0,
    1,0,0,0,  1,0,0,0,  1,0,0,0,  1,0,0,0,
    };
  if(includeInvalidWeight) {
    wgt[0] = 0.f; wgt[1] = 0.f;
    }
  const std::vector<uint32_t> idx = {
    0,1,2, 0,2,3,
    4,5,6, 4,6,7,
    8,10,9, 8,11,10,
    };
  // Inverse bind matrices for 4 skin joints: root(0,0,0), pelvis(0,0.9,0), spine_01(0,1.2,0), head(0,1.6,0).
  const std::vector<float> ibms = {
    1,0,0,0, 0,1,0,0, 0,0,1,0,  0.0f,  0.0f, 0.0f, 1,
    1,0,0,0, 0,1,0,0, 0,0,1,0,  0.0f, -0.9f, 0.0f, 1,
    1,0,0,0, 0,1,0,0, 0,0,1,0,  0.0f, -1.2f, 0.0f, 1,
    1,0,0,0, 0,1,0,0, 0,0,1,0,  0.0f, -1.6f, 0.0f, 1,
    };

  // Animation 0: "S_RUN" (rotates spine_01 from identity to spineRot over 0.5s)
  const std::vector<float> tIdle = {0.0f, 0.5f};
  const std::vector<float> qIdle = {
    0.0f, 0.0f, 0.0f, 1.0f,
    spineRot.x, spineRot.y, spineRot.z, spineRot.w,
    };
  // Animation 1: "S_RUNL" (root motion along +Z by 2.0m over 0.5s)
  const std::vector<float> tRun = {0.0f, 0.5f};
  const std::vector<float> pRun = {
    0.0f, 0.0f, 0.0f,
    0.0f, 0.0f, 2.0f,
    };

  gothicglb::GlbBuilder glb;
  const size_t aPos  = glb.accessor(pos,   5126, "VEC3",   3, false, 34962, ",\"min\":[-0.2,0.8,-0.1],\"max\":[0.2,1.7,0.1]");
  const size_t aNrm  = glb.accessor(nrm,   5126, "VEC3",   3, false, 34962);
  const size_t aUv   = glb.accessor(uv,    5126, "VEC2",   2, false, 34962);
  const size_t aJnt  = glb.accessor(jnt,   5121, "VEC4",   4, false, 34962);
  const size_t aWgt  = glb.accessor(wgt,   5126, "VEC4",   4, false, 34962);
  const size_t aIdx  = glb.accessor(idx,   5125, "SCALAR", 1, false, 34963);
  const size_t aIbm  = glb.accessor(ibms,  5126, "MAT4",  16, false, 0);
  const size_t aT0   = glb.accessor(tIdle, 5126, "SCALAR", 1, false, 0, ",\"min\":[0],\"max\":[0.5]");
  const size_t aQ0   = glb.accessor(qIdle, 5126, "VEC4",   4, false, 0);
  const size_t aT1   = glb.accessor(tRun,  5126, "SCALAR", 1, false, 0, ",\"min\":[0],\"max\":[0.5]");
  const size_t aP1   = glb.accessor(pRun,  5126, "VEC3",   3, false, 0);

  const std::string json =
    "{\"asset\":{\"version\":\"2.0\",\"generator\":\"gltf_skin_test\"},"
    "\"scene\":0,\"scenes\":[{\"nodes\":[0,5]}],"
    "\"nodes\":["
      "{\"name\":\"root\",\"translation\":[0,0,0],\"children\":[1]},"
      "{\"name\":\"pelvis\",\"translation\":[0,0.9,0],\"children\":[2]},"
      "{\"name\":\"spine_01\",\"translation\":[0,0.3,0],\"children\":[3,4]},"
      "{\"name\":\"head\",\"translation\":[0,0.4,0]},"
      "{\"name\":\"ZS_RIGHTHAND\",\"translation\":[-0.3,0.1,0.05]},"
      "{\"name\":\"BodyMesh\",\"mesh\":0,\"skin\":0}"
    "],"
    "\"skins\":[{\"joints\":[0,1,2,3],\"inverseBindMatrices\":" + std::to_string(aIbm) + ",\"skeleton\":0}],"
    "\"meshes\":[{\"name\":\"BodyMesh\",\"primitives\":[{"
      "\"attributes\":{\"POSITION\":" + std::to_string(aPos) +
      ",\"NORMAL\":" + std::to_string(aNrm) +
      ",\"TEXCOORD_0\":" + std::to_string(aUv) +
      ",\"JOINTS_0\":" + std::to_string(aJnt) +
      ",\"WEIGHTS_0\":" + std::to_string(aWgt) + "},"
      "\"indices\":" + std::to_string(aIdx) + ",\"material\":0,\"mode\":4}]}],"
    "\"materials\":[{\"name\":\"TEST_CLOTH\",\"alphaMode\":\"OPAQUE\"}],"
    "\"animations\":["
      "{\"name\":\"S_RUN\",\"samplers\":[{\"input\":" + std::to_string(aT0) + ",\"output\":" + std::to_string(aQ0) + ",\"interpolation\":\"LINEAR\"}],"
      "\"channels\":[{\"sampler\":0,\"target\":{\"node\":2,\"path\":\"rotation\"}}]},"
      "{\"name\":\"S_RUNL\",\"samplers\":[{\"input\":" + std::to_string(aT1) + ",\"output\":" + std::to_string(aP1) + ",\"interpolation\":\"LINEAR\"}],"
      "\"channels\":[{\"sampler\":0,\"target\":{\"node\":0,\"path\":\"translation\"}}]}"
    "],"
    "\"accessors\":" + glb.accessorsJson() + ","
    "\"bufferViews\":" + glb.viewsJson() + ","
    "\"buffers\":[{\"byteLength\":" + std::to_string(glb.bin.size()) + "}]}";

  const auto bytes = glb.finish(json);
  gothicglb::writeFile(path, bytes.data(), bytes.size());
  return path;
  }

void testGltfSkinLoaderAndMath(const fs::path& tmpDir) {
  const Quat4 testRot = quatFromEuler(0.45f, -0.62f, 0.31f);
  const fs::path glbPath = writeTestSkinnedGlb(tmpDir / "skinned_hero.glb", testRot, false);

  CHECK(isGltfSkinnedModel(glbPath));
  auto loaded = loadGltfSkinnedModel(glbPath);

  // 4 skin joints + 1 child socket ZS_RIGHTHAND = 5 hierarchy nodes in topological order.
  CHECK(loaded.hierarchy.nodes.size() == 5);
  CHECK(loaded.hierarchy.nodes[0].name == "root" && loaded.hierarchy.nodes[0].parent_index == -1);
  CHECK(loaded.hierarchy.nodes[1].name == "pelvis" && loaded.hierarchy.nodes[1].parent_index == 0);
  CHECK(loaded.hierarchy.nodes[2].name == "spine_01" && loaded.hierarchy.nodes[2].parent_index == 1);
  CHECK(loaded.hierarchy.nodes[3].name == "head" && loaded.hierarchy.nodes[3].parent_index == 2);
  CHECK(loaded.hierarchy.nodes[4].name == "ZS_RIGHTHAND" && loaded.hierarchy.nodes[4].parent_index == 2);

  // Verify X-mirror + cm scaling on ZS_RIGHTHAND local translation (-0.3, 0.1, 0.05) -> (+30, +10, +5).
  const auto& sockTr = loaded.hierarchy.nodes[4].transform;
  CHECK(nearF(sockTr[3].x,  30.f, 1e-3f));
  CHECK(nearF(sockTr[3].y,  10.f, 1e-3f));
  CHECK(nearF(sockTr[3].z,   5.f, 1e-3f));

  // Verify SoftSkinMesh weights normalization (vertex 0 had 0.6 & 0.6 -> 0.5 & 0.5).
  CHECK(loaded.mesh.meshes.size() == 1);
  const auto& sm = loaded.mesh.meshes[0];
  CHECK(sm.mesh.positions.size() == 12);
  CHECK(sm.weights.size() == 12);
  CHECK(sm.weights[0].size() == 2);
  CHECK(nearF(sm.weights[0][0].weight, 0.5f, 1e-5f));
  CHECK(nearF(sm.weights[0][1].weight, 0.5f, 1e-5f));
  // Vertex 0 glTF (-0.2, 0.8, 0.0) -> Gothic bind pos (+20, +80, 0).
  CHECK(nearF(sm.mesh.positions[0].x, 20.f, 1e-3f));
  CHECK(nearF(sm.mesh.positions[0].y, 80.f, 1e-3f));
  CHECK(nearF(sm.mesh.positions[0].z,  0.f, 1e-3f));

  // Verify PackedMesh packs cleanly into VertexA with valid fitSkinRest normals.
  PackedMesh packed(sm);
  CHECK(!packed.verticesA.empty());
  CHECK(packed.subMeshes.size() == 1);

  // Build in-memory Animation + Skeleton + Pose!
  Animation anim(loaded.script, "SKINNED_HERO", loaded.animations);
  const auto* seqIdle = anim.sequence("S_RUN");
  const auto* seqRunL = anim.sequence("S_RUNL");
  const auto* seqFist = anim.sequence("S_FISTRUN"); // auto-aliased!
  CHECK(seqIdle != nullptr && seqIdle->animCls == Animation::Loop);
  CHECK(seqRunL != nullptr && seqRunL->animCls == Animation::Loop && seqRunL->isMove());
  CHECK(seqFist != nullptr && seqFist->data == seqIdle->data);
  CHECK(seqRunL->data->hasMoveTr);
  CHECK(nearF(seqRunL->data->moveTr.z, 200.f, 1e-2f)); // 2.0 m -> 200 cm forward!

  // CRITICAL MATH INVARIANT: verify mkMatrix(lastFrameSample) == D * L_gltf(t, testRot) * D^-1!
  const auto& lastSample = seqIdle->data->samples.back();
  const Tempest::Matrix4x4 actual = mkMatrix(lastSample);
  auto expectedGltf = gltfTrMatrix(0.0f, 0.3f, 0.0f, testRot);
  // Conjugate by D = diag(-100, 100, 100):
  expectedGltf[1]  = -expectedGltf[1];
  expectedGltf[2]  = -expectedGltf[2];
  expectedGltf[4]  = -expectedGltf[4];
  expectedGltf[8]  = -expectedGltf[8];
  expectedGltf[12] = -expectedGltf[12] * 100.f;
  expectedGltf[13] =  expectedGltf[13] * 100.f;
  expectedGltf[14] =  expectedGltf[14] * 100.f;
  for(int col = 0; col < 4; ++col) {
    for(int row = 0; row < 4; ++row) {
      CHECK(nearF(actual.at(col, row), expectedGltf[size_t(col) * 4 + size_t(row)], 1e-4f));
      }
    }

  // Verify Skeleton + BoneRole + Pose playback!
  Skeleton sk(loaded.hierarchy, &anim, "SKINNED_HERO.GLB");
  CHECK(sk.BIP01_HEAD == 3);
  CHECK(sk.findRole(BoneRole::Head) == 3);
  CHECK(sk.findRole(BoneRole::RightHandSocket) == 4);

  AnimationSolver solver;
  solver.setSkeleton(&sk);
  Pose pose;
  pose.setSkeleton(&sk);
  pose.setObjectMatrix(Tempest::Matrix4x4::mkIdentity(), true);
  CHECK(pose.startAnim(solver, seqIdle, 0, BS_STAND, Pose::Force, 0));
  pose.update(0, true);
  const auto headAt0 = pose.bone(3);
  pose.update(450, true);
  const auto headAt450 = pose.bone(3);
  const float moved = std::hypot(headAt450.at(3,0) - headAt0.at(3,0),
                                 headAt450.at(3,2) - headAt0.at(3,2));
  CHECK(moved > 5.f); // spine rotation visibly displaced the head bone!

  // Verify invalid zero-weight GLB is cleanly rejected.
  const fs::path badPath = writeTestSkinnedGlb(tmpDir / "bad_weights.glb", testRot, true);
  bool threw = false;
  try {
    (void)loadGltfSkinnedModel(badPath);
    }
  catch(const std::exception&) {
    threw = true;
    }
  CHECK(threw);

  std::cout << "PASS: Native glTF 2.0 skins + animations loader, reflection math, PackedMesh, Animation, Skeleton & Pose\n";
  }

void testIkSystemsOnModernSkeletons() {
  // Build a minimal UE/MPFB humanoid Skeleton and verify FootIk, Gaze, Lean, HitZones all accept it!
  asset::ModelHierarchy h{};
  auto add = [&](const char* name, int16_t parent, float x, float y, float z) {
    asset::ModelHierarchyNode n{};
    n.name = name;
    n.parent_index = parent;
    n.transform = {};
    n.transform[0][0] = 1; n.transform[1][1] = 1; n.transform[2][2] = 1; n.transform[3][3] = 1;
    n.transform[3][0] = x; n.transform[3][1] = y; n.transform[3][2] = z;
    h.nodes.push_back(std::move(n));
    };
  add("root",       -1,   0,   0, 0); // 0
  add("pelvis",      0,   0,  90, 0); // 1
  add("spine_01",    1,   0,  14, 0); // 2
  add("spine_02",    2,   0,  16, 0); // 3
  add("spine_03",    3,   0,  16, 0); // 4
  add("neck_01",     4,   0,   8, 0); // 5
  add("head",        5,   0,  12, 0); // 6
  add("thigh_l",     1, -14,  -4, 0); // 7  (Gothic left is -X)
  add("calf_l",      7,   0, -40, 0); // 8
  add("foot_l",      8,   0, -40, 0); // 9
  add("ball_l",      9,   0,  -6, 10);// 10
  add("thigh_r",     1,  14,  -4, 0); // 11 (Gothic right is +X)
  add("calf_r",     11,   0, -40, 0); // 12
  add("foot_r",     12,   0, -40, 0); // 13
  add("ball_r",     13,   0,  -6, 10);// 14

  Skeleton sk(h, nullptr, "UE_HUMANOID.GLB");
  CHECK(sk.BIP01_HEAD == 6);

  FootIk ik;
  ik.setSkeleton(&sk);
  CHECK(ik.isValid());
  CHECK(!ik.isQuadruped());

  Gaze gaze;
  gaze.setSkeleton(&sk);
  CHECK(gaze.isValid());

  Lean lean;
  lean.setSkeleton(&sk);
  CHECK(lean.isValid());

  HitZones hz;
  hz.setSkeleton(&sk);
  CHECK(hz.isValid());

  std::cout << "PASS: FootIk, Gaze, Lean, HitZones activate cleanly on UE/MPFB skeleton via BoneRole\n";
  }

} // namespace

int main() {
  const fs::path tmpDir = fs::temp_directory_path() / "gothic_gltf_skin_test";
  std::error_code ec;
  fs::remove_all(tmpDir, ec);
  fs::create_directories(tmpDir);

  try {
    testSkeletonProfiles();
    testGltfSkinLoaderAndMath(tmpDir);
    testIkSystemsOnModernSkeletons();
    }
  catch(const std::exception& ex) {
    std::fprintf(stderr, "UNHANDLED EXCEPTION: %s\n", ex.what());
    fs::remove_all(tmpDir, ec);
    return 1;
    }

  fs::remove_all(tmpDir, ec);
  if(failCount != 0) {
    std::fprintf(stderr, "gothic-gltf-skin-test: %d failure(s)\n", failCount);
    return 1;
    }
  std::cout << "ALL GLTF SKIN & BONE ROLE TESTS PASSED\n";
  return 0;
  }
