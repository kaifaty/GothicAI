// Data layouts adapted from ZenKit (Copyright 2021-2024 GothicKit Contributors).
// SPDX-License-Identifier: MIT
#pragma once

#include "material.h"
#include "math.h"
#include <array>
#include <memory>
#include <optional>
#include <variant>
#include <vector>

namespace asset {

// Own world records. Numeric tags and defaults retain the imported base contract;
// these types have no archive loading/saving API or ZenKit object inheritance.

enum class ObjectType {
  ignored = 44,
  unknown = 45,
  oCNpcTalent,
  zCEventManager,
  zCDecal,
  zCMesh,
  zCProgMeshProto,
  zCParticleFX,
  zCAICamera,
  zCModel,
  zCMorphMesh,
  oCAIHuman,
  oCCSPlayer = 57,
  zCSkyControler_Outdoor,
  oCWorld,
  zCWayNet,
  zCWaypoint,
  zCMaterial,
  oCSavegameInfo,
  oCCSManager,
  zCCSPoolItem,
  zCCSBlock,
  zCCutscene,
  zCCSCutsceneContext,
  oCMsgConversation,
  zCCSAtomicBlock,
  zCCSLib,
  zCCSProps,
};

struct Object {
  virtual ~Object() = default;
  virtual ObjectType get_object_type() const { return ObjectType::unknown; }
};

enum class VisualType : std::uint8_t {
  DECAL = 0,
  MESH = 1,
  MULTI_RESOLUTION_MESH = 2,
  PARTICLE_EFFECT = 3,
  AI_CAMERA = 4,
  MODEL = 5,
  MORPH_MESH = 6,
  UNKNOWN = 7,
};

enum class SpriteAlignment : std::uint8_t {
  NONE = 0,
  YAW = 1,
  FULL = 2,
};

enum class AnimationType : std::uint8_t {
  NONE = 0,
  WIND = 1,
  WIND_ALT = 2,
};

struct Visual : Object {
  VisualType type = VisualType::UNKNOWN;
  std::string name;
};

struct VisualMesh final : Visual {
  ObjectType get_object_type() const override { return ObjectType::zCMesh; }
};

struct VisualMultiResolutionMesh final : Visual {
  ObjectType get_object_type() const override { return ObjectType::zCProgMeshProto; }
};

struct VisualParticleEffect final : Visual {
  ObjectType get_object_type() const override { return ObjectType::zCParticleFX; }
};

struct VisualCamera final : Visual {
  ObjectType get_object_type() const override { return ObjectType::zCAICamera; }
};

struct VisualModel final : Visual {
  ObjectType get_object_type() const override { return ObjectType::zCModel; }
};

struct VisualMorphMesh final : Visual {
  ObjectType get_object_type() const override { return ObjectType::zCMorphMesh; }
};

struct VisualDecal final : Visual {
  ObjectType get_object_type() const override { return ObjectType::zCDecal; }
  Vec2 dimension {};
  Vec2 offset {};
  bool two_sided {};
  AlphaFunction alpha_func {};
  float texture_anim_fps {};
  std::uint8_t alpha_weight {};
  bool ignore_daylight {};
};

enum class CameraMotion : std::uint32_t {
  UNDEFINED = 0,
  SMOOTH = 1,
  LINEAR = 2,
  STEP = 3,
  SLOW = 4,
  FAST = 5,
  CUSTOM = 6,
};

enum class CameraCoordinateReference : std::uint32_t {
  WORLD = 0,
  OBJECT = 1,
};

enum class CameraLerpType : std::uint32_t {
  UNDEFINED = 0,
  PATH = 1,
  PATH_IGNORE_ROLL = 2,
  PATH_ROTATION_SAMPLES = 3,
};

enum class CameraLoop : std::uint32_t {
  NONE = 0,
  RESTART = 1,
  PINGPONG = 2,
};

struct CameraKey {
  float time;
  float roll_angle;
  float fov_scale;
  CameraMotion motion_type;
  CameraMotion motion_type_fov;
  CameraMotion motion_type_roll;
  CameraMotion motion_type_time_scale;
  float tension;
  float cam_bias;
  float continuity;
  float time_scale;
  bool time_fixed;
  Mat4 original_pose;
  };

struct CameraSettings {
  CameraCoordinateReference trajectory_for;
  CameraCoordinateReference target_trajectory_for;
  CameraLoop loop_mode;
  CameraLerpType lerp_mode;
  bool ignore_rotation;
  bool ignore_target_rotation;
  bool adapt;
  bool ease_first;
  bool ease_last;
  float total_duration;
  std::string focus;
  bool auto_player_movable;
  bool auto_untrigger_last;
  float auto_untrigger_last_delay;
  };

enum class LightType : std::uint32_t {
  POINT = 0,
  SPOT = 1,
  RESERVED0 = 2,
  RESERVED1 = 3,
};

enum class LightQuality : std::uint32_t {
  HIGH = 0,
  MEDIUM = 1,
  LOW = 2,
};

struct LightPreset {
  std::string preset {};
  LightType light_type {LightType::SPOT};
  float range {};
  Color color {};
  float cone_angle {0};
  bool is_static {false};
  LightQuality quality {LightQuality::MEDIUM};
  std::string lensflare_fx {};
  bool on {false};
  std::vector<float> range_animation_scale {};
  float range_animation_fps {0};
  bool range_animation_smooth {true};
  std::vector<Color> color_animation_list {};
  float color_animation_fps {0};
  bool color_animation_smooth {true};
  bool can_move {true};
  // Own content only (vob layer, own vob trees), never read from or written to the base: a light mask
  // (materials.json texture key) that shapes the light, as a lantern's cage does (LightGroup, light.frag).
  std::string cookie {};
};

enum class MessageFilterAction : uint32_t {
  NONE = 0,
  TRIGGER = 1,
  UNTRIGGER = 2,
  ENABLE = 3,
  DISABLE = 4,
  TOGGLE = 5,
};

enum class MoverMessageType : uint32_t {
  FIXED_DIRECT = 0,
  FIXED_ORDER = 1,
  NEXT = 2,
  PREVIOUS = 3,
};

enum class SoundMaterialType : std::uint32_t {
  WOOD = 0,
  STONE = 1,
  METAL = 2,
  LEATHER = 3,
  CLAY = 4,
  GLASS = 5,
};

enum class SoundMode : uint32_t {
  LOOP = 0,
  ONCE = 1,
  RANDOM = 2,
};

enum class SoundTriggerVolumeType : uint32_t {
  SPHERICAL = 0,
  ELLIPSOIDAL = 1,
};

enum class MoverBehavior : uint32_t {
  TOGGLE = 0,
  TRIGGER_CONTROL = 1,
  OPEN_TIME = 2,
  LOOP = 3,
  SINGLE_KEYS = 4,
};

enum class MoverLerpType : uint32_t {
  LINEAR = 0,
  CURVE = 1,
};

enum class MoverSpeedType : uint32_t {
  CONSTANT = 0,
  SLOW_START_END = 1,
  SLOW_START = 2,
  SLOW_END = 3,
  SEGMENT_SLOW_START_END = 4,
  SEGMENT_SLOW_START = 5,
  SEGMENT_SLOW_END = 6,
};

enum class TriggerBatchMode {
  ALL = 0,
  NEXT = 1,
  RANDOM = 2,
};

struct WayPoint : Object {
  ObjectType get_object_type() const override { return ObjectType::zCWaypoint; }
  std::string name;
  std::int32_t water_depth;
  bool under_water;
  Vec3 position;
  Vec3 direction;
  bool free_point {false};
};

struct WayNet : Object {
  ObjectType get_object_type() const override { return ObjectType::zCWayNet; }
  std::vector<std::shared_ptr<WayPoint>> points;
  std::vector<std::pair<std::shared_ptr<WayPoint>, std::shared_ptr<WayPoint>>> edges;
};

struct ConversationMessageEvent final : Object {
  ObjectType get_object_type() const override { return ObjectType::oCMsgConversation; }
  uint32_t type = 0;
  std::string text;
  std::string name;
  bool high_priority = false;
  bool used = false;
  bool deleted = false;
};

struct CutsceneAtomicBlock final : Object {
  ObjectType get_object_type() const override { return ObjectType::zCCSAtomicBlock; }
  std::shared_ptr<ConversationMessageEvent> message = std::make_shared<ConversationMessageEvent>();
  bool synchronized = false;
};

struct CutsceneBlock : Object {
  ObjectType get_object_type() const override { return ObjectType::zCCSBlock; }
  std::string name;
  std::variant<std::shared_ptr<CutsceneAtomicBlock>, std::shared_ptr<CutsceneBlock>> block =
      std::make_shared<CutsceneAtomicBlock>();
};

struct CutsceneProps final : Object {
  ObjectType get_object_type() const override { return ObjectType::zCCSProps; }
  std::string name;
  bool global;
  bool loop;
  bool has_to_be_triggered;
  float distance;
  float range;
  int locked_block_count;
  uint32_t run_behaviour;
  int run_behaviour_value;
  std::string stage_name;
  std::string script_function_on_stop;
};

struct Cutscene : CutsceneBlock {
  ObjectType get_object_type() const override { return ObjectType::zCCutscene; }
  Cutscene() { block = std::make_shared<CutsceneBlock>(); }
};

enum class BspTreeType : uint32_t { INDOOR=0, OUTDOOR=1 };

struct BspNode {
Vec4 plane;
Aabb bbox;
int32_t front_index = -1;
int32_t back_index = -1;
int32_t parent_index = -1;
uint8_t lod = 0;
bool is_leaf() const { return front_index == -1 && back_index == -1; }
};

struct BspSector {
std::string name;
std::vector<uint32_t> node_indices;
std::vector<uint32_t> portal_polygon_indices;
};

// The base retains node topology and room sectors, not archive mesh polygons.

struct BspTree {
BspTreeType mode {};
std::vector<BspNode> nodes;
std::vector<BspSector> sectors;
std::vector<uint64_t> leaf_node_indices;
};
}
