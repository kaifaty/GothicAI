#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

enum class BoneRole : uint8_t {
  Root = 0,
  Pelvis,
  Spine,
  Spine1,
  Chest,
  UpperChest,
  Neck,
  Head,
  Jaw,
  LeftEye,
  RightEye,

  LeftClavicle,
  LeftUpperArm,
  LeftLowerArm,
  LeftHand,
  LeftFinger,

  RightClavicle,
  RightUpperArm,
  RightLowerArm,
  RightHand,
  RightFinger,

  LeftThigh,
  LeftCalf,
  LeftFoot,
  LeftToe,

  RightThigh,
  RightCalf,
  RightFoot,
  RightToe,

  FrontLeftUpper,
  FrontLeftLower,
  FrontLeftPaw,
  FrontLeftToe,

  FrontRightUpper,
  FrontRightLower,
  FrontRightPaw,
  FrontRightToe,

  Tail,

  RightHandSocket,
  LeftHandSocket,
  SwordSocket,
  LongswordSocket,
  BowSocket,
  CrossbowSocket,
  HelmetSocket,
  ShieldSocket,

  // UE/MPFB 65-bone optional detailed finger phalanges (30 bones: 5 fingers x 3 phalanges x 2 hands).
  LeftThumb01,  LeftThumb02,  LeftThumb03,
  LeftIndex01,  LeftIndex02,  LeftIndex03,
  LeftMiddle01, LeftMiddle02, LeftMiddle03,
  LeftRing01,   LeftRing02,   LeftRing03,
  LeftPinky01,  LeftPinky02,  LeftPinky03,

  RightThumb01,  RightThumb02,  RightThumb03,
  RightIndex01,  RightIndex02,  RightIndex03,
  RightMiddle01, RightMiddle02, RightMiddle03,
  RightRing01,   RightRing02,   RightRing03,
  RightPinky01,  RightPinky02,  RightPinky03,

  // UE/MPFB 12 analytical twist bones (character-tool/src/character_tool/body/rig_parts.py TWISTS).
  LeftUpperArmTwist01,  LeftUpperArmTwist02,
  LeftLowerArmTwist01,  LeftLowerArmTwist02,
  LeftThighTwist01,     LeftThighTwist02,

  RightUpperArmTwist01, RightUpperArmTwist02,
  RightLowerArmTwist01, RightLowerArmTwist02,
  RightThighTwist01,    RightThighTwist02,

  Count
  };

class SkeletonProfile final {
  public:
    static constexpr size_t Invalid = size_t(-1);
    static constexpr size_t RoleCount = size_t(BoneRole::Count);

    SkeletonProfile();

    static SkeletonProfile detect(const std::vector<std::string>& nodeNames,
                                  const std::vector<size_t>& parents = {});

    void applyOverrides(const std::unordered_map<std::string, std::string>& roleToBone,
                        const std::vector<std::string>& nodeNames);

    size_t find(BoneRole role, size_t def = Invalid) const;
    void   set(BoneRole role, size_t nodeIndex);

    bool   hasHumanoidLegs() const;
    bool   hasFrontLegs() const;
    bool   isHumanoid() const;
    bool   hasDetailedFingers() const;
    bool   hasTwistBones() const;
    bool   isUe65Rig() const;

    static std::string_view        roleName(BoneRole role);
    static std::optional<BoneRole> roleFromName(std::string_view name);

  private:
    std::array<size_t, RoleCount> nodes;
  };
