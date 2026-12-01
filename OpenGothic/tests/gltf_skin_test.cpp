#include "gothicglb.h"
#include "graphics/mesh/animation.h"
#include "graphics/mesh/animationsolver.h"
#include "graphics/mesh/animmath.h"
#include "graphics/mesh/animretarget.h"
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
    CHECK(p.isHumanoid());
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
    CHECK(!p.isHumanoid());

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

fs::path writeAnimOnlyGlb(const fs::path& path, const Quat4& armRot) {
  // Animation-only glTF 2.0 (.glb) with ZERO meshes and ZERO skins:
  // Minimal UE-named bone hierarchy + 1 animation clip "Parry".
  const std::vector<float> times = {0.0f, 0.4f};
  const std::vector<float> rots  = {
    0.0f, 0.0f, 0.0f, 1.0f,
    armRot.x, armRot.y, armRot.z, armRot.w,
    };

  gothicglb::GlbBuilder glb;
  const size_t aT = glb.accessor(times, 5126, "SCALAR", 1, false, 0, ",\"min\":[0],\"max\":[0.4]");
  const size_t aQ = glb.accessor(rots,  5126, "VEC4",   4, false, 0);

  const std::string json =
    "{\"asset\":{\"version\":\"2.0\",\"generator\":\"gltf_skin_test_anim_only\"},"
    "\"scene\":0,\"scenes\":[{\"nodes\":[0]}],"
    "\"nodes\":["
      "{\"name\":\"root\",\"translation\":[0,0,0],\"children\":[1]},"
      "{\"name\":\"pelvis\",\"translation\":[0,0.88,0],\"children\":[2]},"
      "{\"name\":\"spine_01\",\"translation\":[0,0.46,0],\"children\":[3,4]},"
      "{\"name\":\"head\",\"translation\":[0,0.20,0]},"
      "{\"name\":\"upperarm_r\",\"translation\":[-0.28,-0.04,0],\"children\":[5]},"
      "{\"name\":\"lowerarm_r\",\"translation\":[-0.04,-0.26,0],\"children\":[6]},"
      "{\"name\":\"hand_r\",\"translation\":[-0.01,-0.24,0.02]}"
    "],"
    "\"animations\":[{"
      "\"name\":\"Parry\","
      "\"samplers\":[{\"input\":" + std::to_string(aT) + ",\"output\":" + std::to_string(aQ) + ",\"interpolation\":\"LINEAR\"}],"
      "\"channels\":[{\"sampler\":0,\"target\":{\"node\":4,\"path\":\"rotation\"}}]"
    "}],"
    "\"accessors\":" + glb.accessorsJson() + ","
    "\"bufferViews\":" + glb.viewsJson() + ","
    "\"buffers\":[{\"byteLength\":" + std::to_string(glb.bin.size()) + "}]}";

  const auto bytes = glb.finish(json);
  gothicglb::writeFile(path, bytes.data(), bytes.size());
  return path;
  }

Tempest::Matrix4x4 worldBoneAtFrame(const asset::ModelHierarchy& h,
                                    const asset::ModelAnimation& clip,
                                    uint32_t frame,
                                    size_t targetNode) {
  std::vector<Tempest::Matrix4x4> local(h.nodes.size());
  for(size_t i = 0; i < h.nodes.size(); ++i)
    local[i] = Tempest::Matrix4x4(reinterpret_cast<const float*>(&h.nodes[i].transform));

  const size_t nNodes = clip.node_indices.size();
  const size_t base   = size_t(frame) * nNodes;
  for(size_t k = 0; k < nNodes; ++k) {
    const uint32_t idx = clip.node_indices[k];
    if(idx < local.size() && base + k < clip.samples.size())
      local[idx] = mkMatrix(clip.samples[base + k]);
    }

  std::vector<Tempest::Matrix4x4> world(h.nodes.size());
  std::vector<bool> done(h.nodes.size(), false);
  auto compute = [&](auto&& self, size_t idx) -> const Tempest::Matrix4x4& {
    if(done[idx])
      return world[idx];
    const int16_t p = h.nodes[idx].parent_index;
    if(p >= 0 && size_t(p) < h.nodes.size()) {
      world[idx] = self(self, size_t(p));
      world[idx].mul(local[idx]);
      } else {
      world[idx] = local[idx];
      }
    done[idx] = true;
    return world[idx];
    };
  return compute(compute, targetNode);
  }

void testAnimRetargetEngine(const fs::path& tmpDir) {
  const fs::path repoRoot{MODKIT_REPO_ROOT};
  const fs::path baseLibPath = repoRoot / "assets" / "engine-core" / "animations" / "humanoid_base.json";
  CHECK(fs::is_regular_file(baseLibPath));

  // 1. Load real engine-core humanoid_base.json library and verify contents & combat events.
  const auto lib = AnimRetarget::loadLibrary(baseLibPath);
  CHECK(lib.hierarchy.nodes.size() == 24);
  CHECK(lib.profile.isHumanoid());
  CHECK(lib.clips.size() >= 19);
  CHECK(lib.headers.size() == lib.clips.size());

  auto findClipIndex = [&](std::string_view name) -> size_t {
    for(size_t i = 0; i < lib.clips.size(); ++i)
      if(lib.clips[i].name == name)
        return i;
    return size_t(-1);
    };
  const size_t idxIdle    = findClipIndex("S_RUN");
  const size_t idxRunL    = findClipIndex("S_RUNL");
  const size_t idxAtk     = findClipIndex("S_1HATTACK");
  const size_t idxParade  = findClipIndex("T_1HPARADE_0");
  const size_t idxDead    = findClipIndex("T_DEAD");
  const size_t idxGest01  = findClipIndex("T_DIALOGGESTURE_01");
  CHECK(idxIdle   != size_t(-1));
  CHECK(idxRunL   != size_t(-1));
  CHECK(idxAtk    != size_t(-1));
  CHECK(idxParade != size_t(-1));
  CHECK(idxDead   != size_t(-1));
  CHECK(idxGest01 != size_t(-1));
  CHECK(lib.headers[idxGest01].layer == 2u);
  CHECK(!lib.headers[idxAtk].events.empty());
  CHECK(!lib.headers[idxParade].events.empty());

  // 2. Identity preservation: retargeting onto the identical hierarchy reproduces exact matrices (< 1e-4).
  {
    const auto retAtk = AnimRetarget::retargetClip(lib, idxAtk, lib.hierarchy, lib.profile);
    CHECK(retAtk.has_value());
    if(retAtk.has_value()) {
      CHECK(retAtk->frame_count == lib.clips[idxAtk].frame_count);
      CHECK(retAtk->node_indices == lib.clips[idxAtk].node_indices);
      const uint32_t midFrame = retAtk->frame_count / 2;
      for(size_t k = 0; k < retAtk->node_indices.size(); ++k) {
        const auto mSrc = mkMatrix(lib.clips[idxAtk].samples[size_t(midFrame) * retAtk->node_indices.size() + k]);
        const auto mDst = mkMatrix(retAtk->samples[size_t(midFrame) * retAtk->node_indices.size() + k]);
        for(int col = 0; col < 4; ++col)
          for(int row = 0; row < 4; ++row)
            CHECK(nearF(mSrc.at(col, row), mDst.at(col, row), 1e-4f));
        }
      }
  }

  // 3. Cross-skeleton retargeting: Mixamo 0.80x shorter rootless rig with 2 spines & 90° rolled local arm axes!
  {
    asset::ModelHierarchy mixamo{};
    auto makeNode = [&](const char* name, int16_t parent, float tx, float ty, float tz,
                        float rx = 0.f, float ry = 0.f, float rz = 0.f) {
      asset::ModelHierarchyNode n{};
      n.name = name;
      n.parent_index = parent;
      const auto q = quatFromEuler(rx, ry, rz);
      const auto m = gltfTrMatrix(tx, ty, tz, q);
      for(unsigned c = 0; c < 4; ++c)
        n.transform.columns[c] = asset::Vec4(m[c * 4 + 0], m[c * 4 + 1], m[c * 4 + 2], m[c * 4 + 3]);
      mixamo.nodes.push_back(std::move(n));
      };
    const float sc = 0.80f;
    // OpenGothic cm space: Left = -X, Right = +X, Up = +Y, Forward = +Z.
    makeNode("mixamorig:Hips",          -1,   0.f,      88.f * sc, 0.f); // 0
    makeNode("mixamorig:Spine",          0,   0.f,      14.f * sc, 0.f); // 1
    makeNode("mixamorig:Spine1",         1,   0.f,      32.f * sc, 0.f); // 2 (maps to Chest; spine_02 skipped!)
    makeNode("mixamorig:Neck",           2,   0.f,       8.f * sc, 0.f); // 3
    makeNode("mixamorig:Head",           3,   0.f,      12.f * sc, 0.f); // 4
    // Roll LeftArm & RightArm by +90° / -90° around local Y to prove local axis independence!
    makeNode("mixamorig:LeftArm",        2, -28.f * sc, -4.f * sc, 0.f, 0.f,  1.5707963f, 0.f); // 5
    makeNode("mixamorig:LeftForeArm",    5,   0.f,     -26.f * sc, 0.f);                         // 6
    makeNode("mixamorig:LeftHand",       6,   0.f,     -24.f * sc, 0.f);                         // 7
    makeNode("mixamorig:RightArm",       2,  28.f * sc, -4.f * sc, 0.f, 0.f, -1.5707963f, 0.f); // 8
    makeNode("mixamorig:RightForeArm",   8,   0.f,     -26.f * sc, 0.f);                         // 9
    makeNode("mixamorig:RightHand",      9,   0.f,     -24.f * sc, 0.f);                         // 10
    makeNode("mixamorig:LeftUpLeg",      0, -14.f * sc, -4.f * sc, 0.f);                         // 11
    makeNode("mixamorig:LeftLeg",       11,   0.f,     -40.f * sc, 0.f);                         // 12
    makeNode("mixamorig:LeftFoot",      12,   0.f,     -38.f * sc, 0.f);                         // 13
    makeNode("mixamorig:RightUpLeg",     0,  14.f * sc, -4.f * sc, 0.f);                         // 14
    makeNode("mixamorig:RightLeg",      14,   0.f,     -40.f * sc, 0.f);                         // 15
    makeNode("mixamorig:RightFoot",     15,   0.f,     -38.f * sc, 0.f);                         // 16

    std::vector<std::string> names;
    std::vector<size_t> parents;
    for(const auto& n : mixamo.nodes) {
      names.push_back(n.name);
      parents.push_back(n.parent_index < 0 ? SkeletonProfile::Invalid : size_t(n.parent_index));
      }
    const auto mixProfile = SkeletonProfile::detect(names, parents);
    CHECK(mixProfile.isHumanoid());

    // 3a. Run loop: root/pelvis Z travel scales cleanly by 0.80x (248 * 0.80 = 198.4 cm) and limb lengths stay exact.
    const auto retRun = AnimRetarget::retargetClip(lib, idxRunL, mixamo, mixProfile);
    CHECK(retRun.has_value());
    if(retRun.has_value()) {
      const uint32_t lastF = retRun->frame_count - 1;
      const auto hips0 = worldBoneAtFrame(mixamo, *retRun, 0, 0);
      const auto hipsN = worldBoneAtFrame(mixamo, *retRun, lastF, 0);
      const float travelZ = hipsN.at(3, 2) - hips0.at(3, 2);
      CHECK(nearF(travelZ, 248.f * sc, 1.5f));
      // Verify thigh->calf length is preserved to < 0.01 cm (zero limb stretching!).
      const auto thighW = worldBoneAtFrame(mixamo, *retRun, lastF / 2, 11);
      const auto calfW  = worldBoneAtFrame(mixamo, *retRun, lastF / 2, 12);
      const float limbLen = std::sqrt(
          (calfW.at(3,0) - thighW.at(3,0)) * (calfW.at(3,0) - thighW.at(3,0)) +
          (calfW.at(3,1) - thighW.at(3,1)) * (calfW.at(3,1) - thighW.at(3,1)) +
          (calfW.at(3,2) - thighW.at(3,2)) * (calfW.at(3,2) - thighW.at(3,2)));
      CHECK(nearF(limbLen, 40.f * sc, 1e-2f));
      }

    // 3b. Death drop: pelvis drops proportionally (16 cm * 0.80 = 12.8 cm) without sinking underground.
    const auto retDead = AnimRetarget::retargetClip(lib, idxDead, mixamo, mixProfile);
    CHECK(retDead.has_value());
    if(retDead.has_value()) {
      const auto hipsEnd = worldBoneAtFrame(mixamo, *retDead, retDead->frame_count - 1, 0);
      CHECK(nearF(hipsEnd.at(3, 1), 16.f * sc, 0.5f));
      }

    // 3c. Attack strike: verify world-space RightArm bone direction matches source despite 90° local roll + skipped spine_02!
    const auto retAtk = AnimRetarget::retargetClip(lib, idxAtk, mixamo, mixProfile);
    CHECK(retAtk.has_value());
    if(retAtk.has_value()) {
      const uint32_t strikeF = 10;
      const auto srcArm = worldBoneAtFrame(lib.hierarchy, lib.clips[idxAtk], strikeF, 12); // upperarm_r
      const auto srcEll = worldBoneAtFrame(lib.hierarchy, lib.clips[idxAtk], strikeF, 13); // lowerarm_r
      const auto dstArm = worldBoneAtFrame(mixamo, *retAtk, strikeF, 8);                   // RightArm
      const auto dstEll = worldBoneAtFrame(mixamo, *retAtk, strikeF, 9);                   // RightForeArm
      auto unitDir = [](const Tempest::Matrix4x4& a, const Tempest::Matrix4x4& b) {
        const float dx = b.at(3,0) - a.at(3,0);
        const float dy = b.at(3,1) - a.at(3,1);
        const float dz = b.at(3,2) - a.at(3,2);
        const float l = std::sqrt(dx*dx + dy*dy + dz*dz);
        return std::array<float, 3>{dx/l, dy/l, dz/l};
        };
      const auto sDir = unitDir(srcArm, srcEll);
      const auto dDir = unitDir(dstArm, dstEll);
      const float cosAng = sDir[0]*dDir[0] + sDir[1]*dDir[1] + sDir[2]*dDir[2];
      CHECK(cosAng > 0.999f); // world arm direction matches to < 2.5°!
      }

    // 3d. Layer 2 dialog gesture must NOT include Hips (0) or legs (11..16).
    const auto retGest = AnimRetarget::retargetClip(lib, idxGest01, mixamo, mixProfile);
    CHECK(retGest.has_value());
    if(retGest.has_value()) {
      CHECK(retGest->layer == 2u);
      for(uint32_t idx : retGest->node_indices) {
        CHECK(idx != 0u);
        CHECK(idx < 11u);
        }
      }
  }

  // 4. T-pose target <- vertical-arm source rest-pose alignment: arms rotate down instead of sticking out horizontally.
  {
    asset::ModelHierarchy tpose{};
    auto addN = [&](const char* name, int16_t parent, float x, float y, float z) {
      asset::ModelHierarchyNode n{};
      n.name = name;
      n.parent_index = parent;
      n.transform[0][0] = 1; n.transform[1][1] = 1; n.transform[2][2] = 1; n.transform[3][3] = 1;
      n.transform[3][0] = x; n.transform[3][1] = y; n.transform[3][2] = z;
      tpose.nodes.push_back(std::move(n));
      };
    addN("root",        -1,   0,   0, 0); // 0
    addN("pelvis",       0,   0,  88, 0); // 1
    addN("spine_01",     1,   0,  46, 0); // 2
    addN("head",         2,   0,  20, 0); // 3
    // T-pose arms extend horizontally along -X (left) and +X (right)!
    addN("upperarm_l",   2, -18,   0, 0); // 4
    addN("lowerarm_l",   4, -28,   0, 0); // 5
    addN("hand_l",       5, -24,   0, 0); // 6
    addN("upperarm_r",   2,  18,   0, 0); // 7
    addN("lowerarm_r",   7,  28,   0, 0); // 8
    addN("hand_r",       8,  24,   0, 0); // 9
    addN("thigh_l",      1, -14,  -4, 0); // 10
    addN("calf_l",      10,   0, -40, 0); // 11
    addN("foot_l",      11,   0, -38, 0); // 12
    addN("thigh_r",      1,  14,  -4, 0); // 13
    addN("calf_r",      13,   0, -40, 0); // 14
    addN("foot_r",      14,   0, -38, 0); // 15

    std::vector<std::string> names;
    std::vector<size_t> parents;
    for(const auto& n : tpose.nodes) {
      names.push_back(n.name);
      parents.push_back(n.parent_index < 0 ? SkeletonProfile::Invalid : size_t(n.parent_index));
      }
    const auto tpProfile = SkeletonProfile::detect(names, parents);
    CHECK(tpProfile.isHumanoid());

    const auto retIdle = AnimRetarget::retargetClip(lib, idxIdle, tpose, tpProfile);
    CHECK(retIdle.has_value());
    if(retIdle.has_value()) {
      const auto shL = worldBoneAtFrame(tpose, *retIdle, 0, 4);
      const auto elL = worldBoneAtFrame(tpose, *retIdle, 0, 5);
      // In T-pose bind, elbow was at same Y as shoulder; after rest-pose alignment, elbow hangs down (elL.y < shL.y - 20 cm)!
      CHECK(elL.at(3, 1) < shL.at(3, 1) - 20.f);
      }
  }

  // 5. Animation-only GLB library + mergeLibrary + synthesizedIdleOnly replacement + OPENGOTHIC_ANIM_RETARGET=0 switch.
  {
    const fs::path animGlb = writeAnimOnlyGlb(tmpDir / "parry_only.glb", quatFromEuler(-1.1f, 0.3f, 0.0f));
    const auto glbLib = AnimRetarget::loadLibrary(animGlb);
    CHECK(glbLib.clips.size() == 1);
    CHECK(glbLib.clips[0].name == "PARRY");

    GltfSkinnedModel target;
    target.hierarchy = lib.hierarchy;
    target.synthesizedIdleOnly = true;
    asset::MdsAnimation dummyHdr{};
    dummyHdr.name = "S_RUN";
    dummyHdr.next = "S_RUN";
    asset::ModelAnimation dummyAnim{};
    dummyAnim.name = "S_RUN";
    dummyAnim.frame_count = 1;
    dummyAnim.node_count  = 1;
    dummyAnim.node_indices = {0u};
    dummyAnim.samples.resize(1);
    target.script.animations.push_back(dummyHdr);
    target.animations.push_back(dummyAnim);

    // Switch off -> mergeLibrary is a no-op.
    AnimRetarget::setEnabled(false);
    CHECK(AnimRetarget::mergeLibrary(target, glbLib) == 0);
    AnimRetarget::setEnabled(true);

    // Merge animation-only GLB first, then full engine-core humanoid_base.json.
    CHECK(AnimRetarget::mergeLibrary(target, glbLib) == 1);
    CHECK(target.synthesizedIdleOnly); // PARRY didn't replace dummy S_RUN yet
    CHECK(AnimRetarget::mergeLibrary(target, lib) == lib.clips.size());
    CHECK(!target.synthesizedIdleOnly); // real S_RUN replaced dummy without wiping PARRY!

    Animation anim(target.script, "RETARGETED_HERO", target.animations);
    CHECK(anim.sequence("PARRY") != nullptr);
    CHECK(anim.sequence("S_RUN") != nullptr && anim.sequence("S_RUN")->data->numFrames > 1);
    CHECK(anim.sequence("S_1HATTACK") != nullptr && anim.sequence("S_1HATTACK")->isAttackAnim());
    CHECK(anim.sequence("T_1HPARADE_0") != nullptr && !anim.sequence("T_1HPARADE_0")->data->defWindow.empty());
    CHECK(anim.sequence("T_1HDASHL") != nullptr);
    CHECK(anim.sequence("T_DEAD") != nullptr && anim.sequence("S_DEAD") != nullptr);
    CHECK(anim.sequence("T_DIALOGGESTURE_01") != nullptr && anim.sequence("T_DIALOGGESTURE_01")->layer == 2u);
  }

  // 6. Strict error rejection on malformed animation library JSON.
  {
    const fs::path badJson = tmpDir / "bad_anims.json";
    const char* badText = "{\"format\":99,\"skeleton\":[],\"clips\":[]}";
    gothicglb::writeFile(badJson, badText, std::strlen(badText));
    bool threw = false;
    try {
      (void)AnimRetarget::loadLibrary(badJson);
      }
    catch(const std::exception&) {
      threw = true;
      }
    CHECK(threw);
  }

  std::cout << "PASS: BoneRole animation retargeting (identity, Mixamo 0.8x rolled axes, T->A alignment, anim-only GLB, engine-core)\n";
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
    testAnimRetargetEngine(tmpDir);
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
