#include "skeletonprofile.h"

#include <algorithm>
#include <cctype>

namespace {

std::string normalizeBoneName(std::string_view raw) {
  std::string s;
  s.reserve(raw.size());
  for(char c : raw)
    s.push_back(char(std::tolower(static_cast<unsigned char>(c))));

  // Strip common DCC / retargeting namespace prefixes (Mixamo, Blender, Source).
  static constexpr std::string_view Prefixes[] = {
    "mixamorig:", "mixamorig_", "armature|", "armature/", "valvebiped.",
    "bip01_", "def-", "def_", "org-", "mch-", "j_bip_", "cc_base_",
    };
  // Keep "bip01 " intact until exact Gothic matching runs; strip namespaces on a normalized copy.
  for(auto prefix : Prefixes) {
    if(prefix=="bip01_")
      continue;
    if(s.size()>prefix.size() && s.compare(0,prefix.size(),prefix)==0) {
      s.erase(0,prefix.size());
      break;
      }
    }

  std::string out;
  out.reserve(s.size());
  bool prevSep = false;
  for(char c : s) {
    if(c==' ' || c=='-' || c=='.' || c=='/' || c==':') {
      if(!prevSep && !out.empty())
        out.push_back('_');
      prevSep = true;
      } else {
      out.push_back(c);
      prevSep = (c=='_');
      }
    }
  while(!out.empty() && out.back()=='_')
    out.pop_back();
  return out;
  }

struct RoleNameEntry {
  BoneRole         role;
  std::string_view name;
  };

static constexpr RoleNameEntry RoleNames[] = {
  {BoneRole::Root,            "root"},
  {BoneRole::Pelvis,          "pelvis"},
  {BoneRole::Spine,           "spine"},
  {BoneRole::Spine1,          "spine1"},
  {BoneRole::Chest,           "chest"},
  {BoneRole::UpperChest,      "upper_chest"},
  {BoneRole::Neck,            "neck"},
  {BoneRole::Head,            "head"},
  {BoneRole::Jaw,             "jaw"},
  {BoneRole::LeftEye,         "left_eye"},
  {BoneRole::RightEye,        "right_eye"},
  {BoneRole::LeftClavicle,    "left_clavicle"},
  {BoneRole::LeftUpperArm,    "left_upper_arm"},
  {BoneRole::LeftLowerArm,    "left_lower_arm"},
  {BoneRole::LeftHand,        "left_hand"},
  {BoneRole::LeftFinger,      "left_finger"},
  {BoneRole::RightClavicle,   "right_clavicle"},
  {BoneRole::RightUpperArm,   "right_upper_arm"},
  {BoneRole::RightLowerArm,   "right_lower_arm"},
  {BoneRole::RightHand,       "right_hand"},
  {BoneRole::RightFinger,     "right_finger"},
  {BoneRole::LeftThigh,       "left_thigh"},
  {BoneRole::LeftCalf,        "left_calf"},
  {BoneRole::LeftFoot,        "left_foot"},
  {BoneRole::LeftToe,         "left_toe"},
  {BoneRole::RightThigh,      "right_thigh"},
  {BoneRole::RightCalf,       "right_calf"},
  {BoneRole::RightFoot,       "right_foot"},
  {BoneRole::RightToe,        "right_toe"},
  {BoneRole::FrontLeftUpper,  "front_left_upper"},
  {BoneRole::FrontLeftLower,  "front_left_lower"},
  {BoneRole::FrontLeftPaw,    "front_left_paw"},
  {BoneRole::FrontLeftToe,    "front_left_toe"},
  {BoneRole::FrontRightUpper, "front_right_upper"},
  {BoneRole::FrontRightLower, "front_right_lower"},
  {BoneRole::FrontRightPaw,   "front_right_paw"},
  {BoneRole::FrontRightToe,   "front_right_toe"},
  {BoneRole::Tail,            "tail"},
  {BoneRole::RightHandSocket, "right_hand_socket"},
  {BoneRole::LeftHandSocket,  "left_hand_socket"},
  {BoneRole::SwordSocket,     "sword_socket"},
  {BoneRole::LongswordSocket, "longsword_socket"},
  {BoneRole::BowSocket,       "bow_socket"},
  {BoneRole::CrossbowSocket,  "crossbow_socket"},
  {BoneRole::HelmetSocket,    "helmet_socket"},
  {BoneRole::ShieldSocket,    "shield_socket"},
  {BoneRole::LeftThumb01,     "left_thumb_01"},
  {BoneRole::LeftThumb02,     "left_thumb_02"},
  {BoneRole::LeftThumb03,     "left_thumb_03"},
  {BoneRole::LeftIndex01,     "left_index_01"},
  {BoneRole::LeftIndex02,     "left_index_02"},
  {BoneRole::LeftIndex03,     "left_index_03"},
  {BoneRole::LeftMiddle01,    "left_middle_01"},
  {BoneRole::LeftMiddle02,    "left_middle_02"},
  {BoneRole::LeftMiddle03,    "left_middle_03"},
  {BoneRole::LeftRing01,      "left_ring_01"},
  {BoneRole::LeftRing02,      "left_ring_02"},
  {BoneRole::LeftRing03,      "left_ring_03"},
  {BoneRole::LeftPinky01,     "left_pinky_01"},
  {BoneRole::LeftPinky02,     "left_pinky_02"},
  {BoneRole::LeftPinky03,     "left_pinky_03"},
  {BoneRole::RightThumb01,    "right_thumb_01"},
  {BoneRole::RightThumb02,    "right_thumb_02"},
  {BoneRole::RightThumb03,    "right_thumb_03"},
  {BoneRole::RightIndex01,    "right_index_01"},
  {BoneRole::RightIndex02,    "right_index_02"},
  {BoneRole::RightIndex03,    "right_index_03"},
  {BoneRole::RightMiddle01,   "right_middle_01"},
  {BoneRole::RightMiddle02,   "right_middle_02"},
  {BoneRole::RightMiddle03,   "right_middle_03"},
  {BoneRole::RightRing01,     "right_ring_01"},
  {BoneRole::RightRing02,     "right_ring_02"},
  {BoneRole::RightRing03,     "right_ring_03"},
  {BoneRole::RightPinky01,    "right_pinky_01"},
  {BoneRole::RightPinky02,    "right_pinky_02"},
  {BoneRole::RightPinky03,    "right_pinky_03"},
  {BoneRole::LeftUpperArmTwist01,  "left_upperarm_twist_01"},
  {BoneRole::LeftUpperArmTwist02,  "left_upperarm_twist_02"},
  {BoneRole::LeftLowerArmTwist01,  "left_lowerarm_twist_01"},
  {BoneRole::LeftLowerArmTwist02,  "left_lowerarm_twist_02"},
  {BoneRole::LeftThighTwist01,     "left_thigh_twist_01"},
  {BoneRole::LeftThighTwist02,     "left_thigh_twist_02"},
  {BoneRole::RightUpperArmTwist01, "right_upperarm_twist_01"},
  {BoneRole::RightUpperArmTwist02, "right_upperarm_twist_02"},
  {BoneRole::RightLowerArmTwist01, "right_lowerarm_twist_01"},
  {BoneRole::RightLowerArmTwist02, "right_lowerarm_twist_02"},
  {BoneRole::RightThighTwist01,    "right_thigh_twist_01"},
  {BoneRole::RightThighTwist02,    "right_thigh_twist_02"},
  };

size_t findFirstNormalized(const std::vector<std::string>& normalized,
                           std::initializer_list<std::string_view> candidates) {
  for(std::string_view cand : candidates) {
    for(size_t i = 0; i < normalized.size(); ++i)
      if(normalized[i] == cand)
        return i;
    }
  return SkeletonProfile::Invalid;
  }

} // namespace

SkeletonProfile::SkeletonProfile() {
  nodes.fill(Invalid);
  }

size_t SkeletonProfile::find(BoneRole role, size_t def) const {
  const size_t idx = size_t(role);
  if(idx >= RoleCount || nodes[idx] == Invalid)
    return def;
  return nodes[idx];
  }

void SkeletonProfile::set(BoneRole role, size_t nodeIndex) {
  const size_t idx = size_t(role);
  if(idx < RoleCount)
    nodes[idx] = nodeIndex;
  }

bool SkeletonProfile::hasHumanoidLegs() const {
  return find(BoneRole::LeftThigh) != Invalid &&
         find(BoneRole::LeftCalf)  != Invalid &&
         find(BoneRole::LeftFoot)  != Invalid &&
         find(BoneRole::RightThigh)!= Invalid &&
         find(BoneRole::RightCalf) != Invalid &&
         find(BoneRole::RightFoot) != Invalid;
  }

bool SkeletonProfile::hasFrontLegs() const {
  return find(BoneRole::FrontLeftUpper)  != Invalid &&
         find(BoneRole::FrontLeftLower)  != Invalid &&
         find(BoneRole::FrontLeftPaw)    != Invalid &&
         find(BoneRole::FrontRightUpper) != Invalid &&
         find(BoneRole::FrontRightLower) != Invalid &&
         find(BoneRole::FrontRightPaw)   != Invalid;
  }

bool SkeletonProfile::isHumanoid() const {
  return find(BoneRole::Pelvis)        != Invalid &&
         find(BoneRole::Head)          != Invalid &&
         hasHumanoidLegs() &&
         find(BoneRole::LeftUpperArm)  != Invalid &&
         find(BoneRole::LeftLowerArm)  != Invalid &&
         find(BoneRole::RightUpperArm) != Invalid &&
         find(BoneRole::RightLowerArm) != Invalid;
  }

bool SkeletonProfile::hasDetailedFingers() const {
  for(size_t r = size_t(BoneRole::LeftThumb01); r <= size_t(BoneRole::RightPinky03); ++r) {
    if(nodes[r] != Invalid)
      return true;
    }
  return false;
  }

bool SkeletonProfile::hasTwistBones() const {
  for(size_t r = size_t(BoneRole::LeftUpperArmTwist01); r <= size_t(BoneRole::RightThighTwist02); ++r) {
    if(nodes[r] != Invalid)
      return true;
    }
  return false;
  }

bool SkeletonProfile::isUe65Rig() const {
  return isHumanoid() && (hasTwistBones() || hasDetailedFingers());
  }

std::string_view SkeletonProfile::roleName(BoneRole role) {
  for(const auto& entry : RoleNames)
    if(entry.role == role)
      return entry.name;
  return "";
  }

std::optional<BoneRole> SkeletonProfile::roleFromName(std::string_view name) {
  const std::string norm = normalizeBoneName(name);
  for(const auto& entry : RoleNames)
    if(entry.name == norm)
      return entry.role;
  return std::nullopt;
  }

SkeletonProfile SkeletonProfile::detect(const std::vector<std::string>& nodeNames,
                                        const std::vector<size_t>& parents) {
  SkeletonProfile profile;
  if(nodeNames.empty())
    return profile;

  std::vector<std::string> norm(nodeNames.size());
  for(size_t i = 0; i < nodeNames.size(); ++i)
    norm[i] = normalizeBoneName(nodeNames[i]);

  auto pick = [&](BoneRole role, std::initializer_list<std::string_view> candidates) {
    const size_t id = findFirstNormalized(norm, candidates);
    if(id != Invalid)
      profile.set(role, id);
    };

  // Priority order in every list: X-SOMA (canonical) -> UE/MPFB game_engine -> Mixamo -> VRM/Generic -> legacy BIP01 (deprecated).
  const bool hasSomaLegs =
    findFirstNormalized(norm, {"leftshin", "left_shin", "rightshin", "right_shin"}) != Invalid;

  pick(BoneRole::Root, {
    "root", "armature", "skeleton_root", "character_root", "bip01",
    });
  if(profile.find(BoneRole::Root) == Invalid && parents.size() == nodeNames.size()) {
    for(size_t i = 0; i < parents.size(); ++i)
      if(parents[i] == Invalid) {
        profile.set(BoneRole::Root, i);
        break;
        }
    }

  pick(BoneRole::Pelvis, {
    "hips", "pelvis", "bip01_pelvis", "c_hips", "hip", "root_pelvis",
    });
  // X-SOMA uses Spine1 -> Spine2 -> Chest (without an unnumbered "Spine").
  const bool hasSomaSpine =
    findFirstNormalized(norm, {"spine1"}) != Invalid &&
    findFirstNormalized(norm, {"spine2"}) != Invalid &&
    findFirstNormalized(norm, {"chest"}) != Invalid &&
    findFirstNormalized(norm, {"spine"}) == Invalid;
  if(hasSomaSpine) {
    pick(BoneRole::Spine,  {"spine1"});
    pick(BoneRole::Spine1, {"spine2"});
    pick(BoneRole::Chest,  {"chest"});
    } else {
    pick(BoneRole::Spine, {
      "bip01_spine", "spine_01", "spine", "spine1", "c_spine", "lower_spine",
      });
    pick(BoneRole::Spine1, {
      "bip01_spine1", "spine_02", "spine1", "spine2", "c_spine1",
      });
    pick(BoneRole::Chest, {
      "bip01_spine2", "spine_03", "chest", "spine2", "upper_chest", "upperchest", "c_chest",
      });
    }
  pick(BoneRole::UpperChest, {
    "spine_04", "upper_chest", "upperchest", "spine_03", "chest", "bip01_spine2",
    });
  // When a 2-spine rig uses spine_01 + spine_02 without spine_03, promote spine_02 to Chest.
  if(profile.find(BoneRole::Chest) == Invalid) {
    if(profile.find(BoneRole::Spine1) != Invalid)
      profile.set(BoneRole::Chest, profile.find(BoneRole::Spine1));
    else if(profile.find(BoneRole::Spine) != Invalid)
      profile.set(BoneRole::Chest, profile.find(BoneRole::Spine));
    }
  if(profile.find(BoneRole::Spine1) == Invalid && profile.find(BoneRole::Spine) != Invalid)
    profile.set(BoneRole::Spine1, profile.find(BoneRole::Spine));
  if(profile.find(BoneRole::Spine) == Invalid && profile.find(BoneRole::Spine1) != Invalid)
    profile.set(BoneRole::Spine, profile.find(BoneRole::Spine1));

  pick(BoneRole::Neck, {
    "neck1", "neck_01", "neck", "bip01_neck", "c_neck",
    });
  pick(BoneRole::Head, {
    "head", "bip01_head", "c_head", "head_01", "skull",
    });
  pick(BoneRole::Jaw, {
    "jaw", "bip01_kiefer", "c_jaw", "kiefer", "lower_jaw",
    });
  pick(BoneRole::LeftEye, {
    "lefteye", "left_eye", "eye_l", "l_eye",
    });
  pick(BoneRole::RightEye, {
    "righteye", "right_eye", "eye_r", "r_eye",
    });

  // Left arm
  pick(BoneRole::LeftClavicle, {
    "leftshoulder", "left_shoulder", "clavicle_l", "bip01_l_clavicle", "l_clavicle", "shoulder_l",
    });
  pick(BoneRole::LeftUpperArm, {
    "leftarm", "leftupperarm", "left_upper_arm", "upperarm_l", "bip01_l_upperarm", "upper_arm_l", "l_upperarm", "arm_l",
    });
  pick(BoneRole::LeftLowerArm, {
    "leftforearm", "leftlowerarm", "left_lower_arm", "lowerarm_l", "bip01_l_forearm", "forearm_l", "lower_arm_l", "l_forearm",
    });
  pick(BoneRole::LeftHand, {
    "lefthand", "left_hand", "hand_l", "bip01_l_hand", "l_hand",
    });
  pick(BoneRole::LeftFinger, {
    "lefthandindex1", "lefthandmiddle1", "lefthandmiddleend", "index_01_l", "middle_01_l",
    "left_index_proximal", "finger_l", "bip01_l_finger0", "bip01_l_finger",
    });

  // Right arm
  pick(BoneRole::RightClavicle, {
    "rightshoulder", "right_shoulder", "clavicle_r", "bip01_r_clavicle", "r_clavicle", "shoulder_r",
    });
  pick(BoneRole::RightUpperArm, {
    "rightarm", "rightupperarm", "right_upper_arm", "upperarm_r", "bip01_r_upperarm", "upper_arm_r", "r_upperarm", "arm_r",
    });
  pick(BoneRole::RightLowerArm, {
    "rightforearm", "rightlowerarm", "right_lower_arm", "lowerarm_r", "bip01_r_forearm", "forearm_r", "lower_arm_r", "r_forearm",
    });
  pick(BoneRole::RightHand, {
    "righthand", "right_hand", "hand_r", "bip01_r_hand", "r_hand",
    });
  pick(BoneRole::RightFinger, {
    "righthandindex1", "righthandmiddle1", "righthandmiddleend", "index_01_r", "middle_01_r",
    "right_index_proximal", "finger_r", "bip01_r_finger0", "bip01_r_finger",
    });

  // Legs (humanoid legs OR quadruped hind legs).
  // In X-SOMA, LeftLeg/RightLeg are thighs and LeftShin/RightShin are calves;
  // in Mixamo, LeftUpLeg/RightUpLeg are thighs and LeftLeg/RightLeg are calves.
  if(hasSomaLegs) {
    pick(BoneRole::LeftThigh,  {"leftleg", "left_leg", "leftthigh", "left_thigh"});
    pick(BoneRole::LeftCalf,   {"leftshin", "left_shin", "leftcalf", "left_calf"});
    pick(BoneRole::RightThigh, {"rightleg", "right_leg", "rightthigh", "right_thigh"});
    pick(BoneRole::RightCalf,  {"rightshin", "right_shin", "rightcalf", "right_calf"});
    } else {
    pick(BoneRole::LeftThigh, {
      "thigh_l", "leftupleg", "leftupperleg", "left_upper_leg", "bip01_l_thigh", "l_thigh", "upper_leg_l",
      "leg_bl_upper", "hind_leg_l_upper", "back_leg_l_upper", "rear_leg_l_upper",
      });
    pick(BoneRole::LeftCalf, {
      "calf_l", "leftleg", "leftlowerleg", "left_lower_leg", "bip01_l_calf", "l_calf", "lower_leg_l", "shin_l",
      "leg_bl_lower", "hind_leg_l_lower", "back_leg_l_lower", "rear_leg_l_lower",
      });
    pick(BoneRole::RightThigh, {
      "thigh_r", "rightupleg", "rightupperleg", "right_upper_leg", "bip01_r_thigh", "r_thigh", "upper_leg_r",
      "leg_br_upper", "hind_leg_r_upper", "back_leg_r_upper", "rear_leg_r_upper",
      });
    pick(BoneRole::RightCalf, {
      "calf_r", "rightleg", "rightlowerleg", "right_lower_leg", "bip01_r_calf", "r_calf", "lower_leg_r", "shin_r",
      "leg_br_lower", "hind_leg_r_lower", "back_leg_r_lower", "rear_leg_r_lower",
      });
    }
  pick(BoneRole::LeftFoot, {
    "leftfoot", "left_foot", "foot_l", "bip01_l_foot", "l_foot",
    "leg_bl_paw", "paw_bl", "hind_paw_l", "back_foot_l",
    });
  pick(BoneRole::LeftToe, {
    "lefttoebase", "lefttoes", "left_toes", "ball_l", "bip01_l_toe0", "bip01_l_toe", "toe_l", "l_toe", "toe_bl",
    });
  pick(BoneRole::RightFoot, {
    "rightfoot", "right_foot", "foot_r", "bip01_r_foot", "r_foot",
    "leg_br_paw", "paw_br", "hind_paw_r", "back_foot_r",
    });
  pick(BoneRole::RightToe, {
    "righttoebase", "righttoes", "right_toes", "ball_r", "bip01_r_toe0", "bip01_r_toe", "toe_r", "r_toe", "toe_br",
    });

  // Quadruped front legs: explicit front-leg names take precedence; fall back to upper/lower arms for BIP01 creatures.
  pick(BoneRole::FrontLeftUpper, {
    "leg_fl_upper", "front_leg_l_upper", "foreleg_l_upper", "front_left_upper",
    });
  pick(BoneRole::FrontLeftLower, {
    "leg_fl_lower", "front_leg_l_lower", "foreleg_l_lower", "front_left_lower",
    });
  pick(BoneRole::FrontLeftPaw, {
    "leg_fl_paw", "paw_fl", "front_paw_l", "front_foot_l",
    });
  pick(BoneRole::FrontLeftToe, {
    "toe_fl", "front_toe_l",
    });

  pick(BoneRole::FrontRightUpper, {
    "leg_fr_upper", "front_leg_r_upper", "foreleg_r_upper", "front_right_upper",
    });
  pick(BoneRole::FrontRightLower, {
    "leg_fr_lower", "front_leg_r_lower", "foreleg_r_lower", "front_right_lower",
    });
  pick(BoneRole::FrontRightPaw, {
    "leg_fr_paw", "paw_fr", "front_paw_r", "front_foot_r",
    });
  pick(BoneRole::FrontRightToe, {
    "toe_fr", "front_toe_r",
    });

  if(profile.find(BoneRole::FrontLeftUpper) == Invalid) {
    profile.set(BoneRole::FrontLeftUpper, profile.find(BoneRole::LeftUpperArm));
    profile.set(BoneRole::FrontLeftLower, profile.find(BoneRole::LeftLowerArm));
    profile.set(BoneRole::FrontLeftPaw,   profile.find(BoneRole::LeftHand));
    profile.set(BoneRole::FrontLeftToe,   profile.find(BoneRole::LeftFinger));
    }
  if(profile.find(BoneRole::FrontRightUpper) == Invalid) {
    profile.set(BoneRole::FrontRightUpper, profile.find(BoneRole::RightUpperArm));
    profile.set(BoneRole::FrontRightLower, profile.find(BoneRole::RightLowerArm));
    profile.set(BoneRole::FrontRightPaw,   profile.find(BoneRole::RightHand));
    profile.set(BoneRole::FrontRightToe,   profile.find(BoneRole::RightFinger));
    }

  pick(BoneRole::Tail, {
    "bip01_tail", "bip01_tail0", "bip01_tail1", "tail_01", "tail", "tail1",
    });

  // Equipment/attachment sockets (strictly explicit sockets, never auto-fallback to hand bones)
  pick(BoneRole::RightHandSocket, {"zs_righthand", "socket_right_hand", "weapon_r", "hand_r_socket"});
  pick(BoneRole::LeftHandSocket,  {"zs_lefthand",  "socket_left_hand",  "weapon_l", "hand_l_socket"});
  pick(BoneRole::SwordSocket,     {"zs_sword",     "socket_sword",      "holster_sword"});
  pick(BoneRole::LongswordSocket, {"zs_longsword", "socket_longsword",  "holster_back"});
  pick(BoneRole::BowSocket,       {"zs_bow",       "socket_bow"});
  pick(BoneRole::CrossbowSocket,  {"zs_crossbow",  "socket_crossbow"});
  pick(BoneRole::HelmetSocket,    {"zs_helmet",    "socket_helmet"});
  pick(BoneRole::ShieldSocket,    {"zs_shield",    "socket_shield"});

  // Optional 30 UE/MPFB finger phalanges (plus Mixamo / VRM equivalents).
  pick(BoneRole::LeftThumb01,  {"thumb_01_l",  "lefthandthumb1",  "left_thumb_proximal",     "thumb1_l"});
  pick(BoneRole::LeftThumb02,  {"thumb_02_l",  "lefthandthumb2",  "left_thumb_intermediate", "thumb2_l"});
  pick(BoneRole::LeftThumb03,  {"thumb_03_l",  "lefthandthumb3",  "left_thumb_distal",       "thumb3_l"});
  pick(BoneRole::LeftIndex01,  {"index_01_l",  "lefthandindex1",  "left_index_proximal",     "index1_l"});
  pick(BoneRole::LeftIndex02,  {"index_02_l",  "lefthandindex2",  "left_index_intermediate", "index2_l"});
  pick(BoneRole::LeftIndex03,  {"index_03_l",  "lefthandindex3",  "left_index_distal",       "index3_l"});
  pick(BoneRole::LeftMiddle01, {"middle_01_l", "lefthandmiddle1", "left_middle_proximal",    "middle1_l"});
  pick(BoneRole::LeftMiddle02, {"middle_02_l", "lefthandmiddle2", "left_middle_intermediate","middle2_l"});
  pick(BoneRole::LeftMiddle03, {"middle_03_l", "lefthandmiddle3", "left_middle_distal",      "middle3_l"});
  pick(BoneRole::LeftRing01,   {"ring_01_l",   "lefthandring1",   "left_ring_proximal",      "ring1_l"});
  pick(BoneRole::LeftRing02,   {"ring_02_l",   "lefthandring2",   "left_ring_intermediate",  "ring2_l"});
  pick(BoneRole::LeftRing03,   {"ring_03_l",   "lefthandring3",   "left_ring_distal",        "ring3_l"});
  pick(BoneRole::LeftPinky01,  {"pinky_01_l",  "lefthandpinky1",  "left_little_proximal",    "pinky1_l"});
  pick(BoneRole::LeftPinky02,  {"pinky_02_l",  "lefthandpinky2",  "left_little_intermediate","pinky2_l"});
  pick(BoneRole::LeftPinky03,  {"pinky_03_l",  "lefthandpinky3",  "left_little_distal",      "pinky3_l"});

  pick(BoneRole::RightThumb01,  {"thumb_01_r",  "righthandthumb1",  "right_thumb_proximal",     "thumb1_r"});
  pick(BoneRole::RightThumb02,  {"thumb_02_r",  "righthandthumb2",  "right_thumb_intermediate", "thumb2_r"});
  pick(BoneRole::RightThumb03,  {"thumb_03_r",  "righthandthumb3",  "right_thumb_distal",       "thumb3_r"});
  pick(BoneRole::RightIndex01,  {"index_01_r",  "righthandindex1",  "right_index_proximal",     "index1_r"});
  pick(BoneRole::RightIndex02,  {"index_02_r",  "righthandindex2",  "right_index_intermediate", "index2_r"});
  pick(BoneRole::RightIndex03,  {"index_03_r",  "righthandindex3",  "right_index_distal",       "index3_r"});
  pick(BoneRole::RightMiddle01, {"middle_01_r", "righthandmiddle1", "right_middle_proximal",    "middle1_r"});
  pick(BoneRole::RightMiddle02, {"middle_02_r", "righthandmiddle2", "right_middle_intermediate","middle2_r"});
  pick(BoneRole::RightMiddle03, {"middle_03_r", "righthandmiddle3", "right_middle_distal",      "middle3_r"});
  pick(BoneRole::RightRing01,   {"ring_01_r",   "righthandring1",   "right_ring_proximal",      "ring1_r"});
  pick(BoneRole::RightRing02,   {"ring_02_r",   "righthandring2",   "right_ring_intermediate",  "ring2_r"});
  pick(BoneRole::RightRing03,   {"ring_03_r",   "righthandring3",   "right_ring_distal",        "ring3_r"});
  pick(BoneRole::RightPinky01,  {"pinky_01_r",  "righthandpinky1",  "right_little_proximal",    "pinky1_r"});
  pick(BoneRole::RightPinky02,  {"pinky_02_r",  "righthandpinky2",  "right_little_intermediate","pinky2_r"});
  pick(BoneRole::RightPinky03,  {"pinky_03_r",  "righthandpinky3",  "right_little_distal",      "pinky3_r"});

  // Optional 12 UE/MPFB twist bones (rig_parts.py TWISTS).
  pick(BoneRole::LeftUpperArmTwist01,  {"upperarm_twist_01_l", "upper_arm_twist_01_l", "left_upperarm_twist_01"});
  pick(BoneRole::LeftUpperArmTwist02,  {"upperarm_twist_02_l", "upper_arm_twist_02_l", "left_upperarm_twist_02"});
  pick(BoneRole::LeftLowerArmTwist01,  {"lowerarm_twist_01_l", "lower_arm_twist_01_l", "forearm_twist_01_l", "left_lowerarm_twist_01"});
  pick(BoneRole::LeftLowerArmTwist02,  {"lowerarm_twist_02_l", "lower_arm_twist_02_l", "forearm_twist_02_l", "left_lowerarm_twist_02"});
  pick(BoneRole::LeftThighTwist01,     {"thigh_twist_01_l",    "left_thigh_twist_01"});
  pick(BoneRole::LeftThighTwist02,     {"thigh_twist_02_l",    "left_thigh_twist_02"});

  pick(BoneRole::RightUpperArmTwist01, {"upperarm_twist_01_r", "upper_arm_twist_01_r", "right_upperarm_twist_01"});
  pick(BoneRole::RightUpperArmTwist02, {"upperarm_twist_02_r", "upper_arm_twist_02_r", "right_upperarm_twist_02"});
  pick(BoneRole::RightLowerArmTwist01, {"lowerarm_twist_01_r", "lower_arm_twist_01_r", "forearm_twist_01_r", "right_lowerarm_twist_01"});
  pick(BoneRole::RightLowerArmTwist02, {"lowerarm_twist_02_r", "lower_arm_twist_02_r", "forearm_twist_02_r", "right_lowerarm_twist_02"});
  pick(BoneRole::RightThighTwist01,    {"thigh_twist_01_r",    "right_thigh_twist_01"});
  pick(BoneRole::RightThighTwist02,    {"thigh_twist_02_r",    "right_thigh_twist_02"});

  return profile;
  }

void SkeletonProfile::applyOverrides(const std::unordered_map<std::string, std::string>& roleToBone,
                                     const std::vector<std::string>& nodeNames) {
  for(const auto& [roleKey, boneName] : roleToBone) {
    const auto role = roleFromName(roleKey);
    if(!role)
      continue;
    size_t match = Invalid;
    for(size_t i = 0; i < nodeNames.size(); ++i) {
      if(nodeNames[i] == boneName) {
        match = i;
        break;
        }
      }
    if(match == Invalid) {
      const std::string want = normalizeBoneName(boneName);
      for(size_t i = 0; i < nodeNames.size(); ++i) {
        if(normalizeBoneName(nodeNames[i]) == want) {
          match = i;
          break;
          }
        }
      }
    if(match != Invalid)
      set(*role, match);
    }
  }
