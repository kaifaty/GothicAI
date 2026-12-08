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

    static std::string_view        roleName(BoneRole role);
    static std::optional<BoneRole> roleFromName(std::string_view name);

  private:
    std::array<size_t, RoleCount> nodes;
  };
