// Data layouts adapted from ZenKit (Copyright 2021-2024 GothicKit Contributors).
// SPDX-License-Identifier: MIT
#pragma once
#include "../worlddata.h"

namespace asset {
struct CutsceneContext;
struct VNpc;

enum class ShadowType : std::uint8_t {
  NONE = 0,
  BLOB = 1,
};

struct RigidBody {
  Vec3 vel;
  std::uint8_t mode;
  bool gravity_enabled;
  float gravity_scale;
  Vec3 slide_direction;
};

struct EventManager final : Object {
  ObjectType get_object_type() const override { return ObjectType::zCEventManager; }
  bool cleared = false;
  bool active = false;
  std::weak_ptr<CutsceneContext> cutscene;
};

struct MoverKeyframe { Vec3 position; Quat rotation; };

struct VirtualObject;

struct Ai : Object {};

struct AiHuman final : Ai {
  ObjectType get_object_type() const override { return ObjectType::oCAIHuman; }
  int water_level;
  float floor_y;
  float water_y;
  float ceil_y;
  float feet_y;
  float head_y;
  float fall_dist_y;
  float fall_start_y;
  std::weak_ptr<VNpc> npc;
  int walk_mode;
  int weapon_mode;
  int wmode_ast;
  int wmode_select;
  bool change_weapon;
  int action_mode;
};

struct AiMove final : Ai {
  ObjectType get_object_type() const override { return ObjectType(int(ObjectType::oCAIHuman)+1); }
  std::weak_ptr<VirtualObject> vob;
  std::weak_ptr<VNpc> owner;
};

enum class VirtualObjectType {
  UNKNOWN = -1,
  zCVob = 0,
  zCVobLevelCompo = 1,
  oCItem = 2,
  oCNpc = 3,
  zCMoverController = 4,
  zCVobScreenFX = 5,
  zCVobStair = 6,
  zCPFXController = 7,
  zCVobAnimate = 8,
  zCVobLensFlare = 9,
  zCVobLight = 10,
  zCVobSpot = 11,
  zCVobStartpoint = 12,
  zCMessageFilter = 13,
  zCCodeMaster = 14,
  zCTriggerWorldStart = 15,
  zCCSCamera = 16,
  zCCamTrj_KeyFrame = 17,
  oCTouchDamage = 18,
  zCTriggerUntouch = 19,
  zCEarthquake = 20,
  oCMOB = 21,
  oCMobInter = 22,
  oCMobBed = 23,
  oCMobFire = 24,
  oCMobLadder = 25,
  oCMobSwitch = 26,
  oCMobWheel = 27,
  oCMobContainer = 28,
  oCMobDoor = 29,
  zCTrigger = 30,
  zCTriggerList = 31,
  oCTriggerScript = 32,
  oCTriggerChangeLevel = 33,
  oCCSTrigger = 34,
  zCMover = 35,
  zCVobSound = 36,
  zCVobSoundDaytime = 37,
  oCZoneMusic = 38,
  oCZoneMusicDefault = 39,
  zCZoneZFog = 40,
  zCZoneZFogDefault = 41,
  zCZoneVobFarPlane = 42,
  zCZoneVobFarPlaneDefault = 43,
};

struct VirtualObject : Object {
  ObjectType get_object_type() const override { return ObjectType(VirtualObjectType::zCVob); }
  VirtualObject() = default;
  VirtualObject(VirtualObject const&) = default;
  VirtualObject(VirtualObject&&) = default;
  ~VirtualObject() override = default;
  VirtualObjectType type = VirtualObjectType::UNKNOWN;
  uint32_t id = 0;
  Aabb bbox = Aabb::zero();
  Vec3 position = Vec3 {0};
  Mat3 rotation = Mat3::identity();
  bool show_visual = false;
  SpriteAlignment sprite_camera_facing_mode = SpriteAlignment::NONE;
  bool cd_static = true;
  bool cd_dynamic = true;
  bool vob_static = false;
  ShadowType dynamic_shadows = ShadowType::NONE;
  bool physics_enabled = true;
  AnimationType anim_mode = AnimationType::NONE;
  std::int32_t bias = 0;
  bool ambient = false;
  float anim_strength = 0;
  float far_clip_scale = 2.0;
  std::string preset_name;
  std::string vob_name;
  std::string visual_name {};
  VisualType associated_visual_type {};
  std::optional<VisualDecal> visual_decal {};
  std::shared_ptr<Visual> visual = nullptr;
  std::shared_ptr<Ai> ai = nullptr;
  std::shared_ptr<EventManager> event_manager = nullptr;
  std::uint8_t sleep_mode = 0;
  float next_on_timer = 0;
  std::optional<RigidBody> rigid_body {};
  std::vector<std::shared_ptr<VirtualObject>> children {};
};

struct VSpot final : VirtualObject {
  ObjectType get_object_type() const override { return ObjectType(VirtualObjectType::zCVobSpot); }
};

struct VStair final : VirtualObject {
  ObjectType get_object_type() const override { return ObjectType(VirtualObjectType::zCVobStair); }
};

struct VStartPoint final : VirtualObject {
  ObjectType get_object_type() const override { return ObjectType(VirtualObjectType::zCVobStartpoint); }
};

struct VLevel final : VirtualObject {
  ObjectType get_object_type() const override { return ObjectType(VirtualObjectType::zCVobLevelCompo); }
};

struct VCameraTrajectoryFrame : VirtualObject {
  ObjectType get_object_type() const override { return ObjectType(VirtualObjectType::zCCamTrj_KeyFrame); }
  CameraKey key {};
  };

struct VCutsceneCamera : VirtualObject {
  ObjectType get_object_type() const override { return ObjectType(VirtualObjectType::zCCSCamera); }
  CameraSettings settings {};
  std::int32_t position_count;
  std::int32_t target_count;
  std::vector<std::shared_ptr<VCameraTrajectoryFrame>> trajectory_frames;
  std::vector<std::shared_ptr<VCameraTrajectoryFrame>> target_frames;
  bool paused {false};
  bool started {false};
  bool goto_time_mode {false};
  float cs_time {0};
};

struct VLight : VirtualObject, LightPreset {
  ObjectType get_object_type() const override { return ObjectType(VirtualObjectType::zCVobLight); }
};

enum class TouchCollisionType : std::uint32_t {
  NONE = 0,
  BOX = 1,
  POINT = 2,
};

struct VAnimate : VirtualObject {
  ObjectType get_object_type() const override { return ObjectType(VirtualObjectType::zCVobAnimate); }
  bool start_on {false};
  bool s_is_running {false};
};

struct VItem : VirtualObject {
  ObjectType get_object_type() const override { return ObjectType(VirtualObjectType::oCItem); }
  std::string instance;
  int s_amount;
  int s_flags;
};

struct VLensFlare : VirtualObject {
  ObjectType get_object_type() const override { return ObjectType(VirtualObjectType::zCVobLensFlare); }
  std::string fx;
};

struct VParticleEffectController : VirtualObject {
  ObjectType get_object_type() const override { return ObjectType(VirtualObjectType::zCPFXController); }
  std::string pfx_name;
  bool kill_when_done;
  bool initially_running;
  };

struct VMessageFilter : VirtualObject {
  ObjectType get_object_type() const override { return ObjectType(VirtualObjectType::zCMessageFilter); }
  std::string target;
  MessageFilterAction on_trigger;
  MessageFilterAction on_untrigger;
};

struct VCodeMaster : VirtualObject {
  ObjectType get_object_type() const override { return ObjectType(VirtualObjectType::zCCodeMaster); }
  std::string target;
  bool ordered;
  bool first_false_is_failure;
  std::string failure_target;
  bool untriggered_cancels;
  std::vector<std::string> slaves;
  uint8_t s_num_triggered_slaves;
};

struct VMoverController : VirtualObject {
  ObjectType get_object_type() const override { return ObjectType(VirtualObjectType::zCMoverController); }
  std::string target;
  MoverMessageType message;
  std::int32_t key;
};

struct VTouchDamage : VirtualObject {
  ObjectType get_object_type() const override { return ObjectType(VirtualObjectType::oCTouchDamage); }
  float damage;
  bool barrier;
  bool blunt;
  bool edge;
  bool fire;
  bool fly;
  bool magic;
  bool point;
  bool fall;
  float repeat_delay_sec;
  float volume_scale;
  TouchCollisionType collision;
};

struct VEarthquake : VirtualObject {
  ObjectType get_object_type() const override { return ObjectType(VirtualObjectType::zCEarthquake); }
  float radius;
  float duration;
  Vec3 amplitude;
};

struct VNpc : VirtualObject {
  ObjectType get_object_type() const override { return ObjectType(VirtualObjectType::oCNpc); }
  static constexpr std::uint32_t attribute_count = 8;
  static constexpr std::uint32_t hcs_count = 4;
  static constexpr std::uint32_t missions_count = 5;
  static constexpr std::uint32_t aivar_count = 100;
  static constexpr std::uint32_t packed_count = 9;
  static constexpr std::uint32_t protection_count = 8;
  struct Talent : Object {
    static constexpr ObjectType TYPE = ObjectType::oCNpcTalent;
    int talent;
    int value;
    int skill;
    [[nodiscard]] ObjectType get_object_type() const override {
      return TYPE;
    }
  };
  struct Slot {
    bool used;
    std::string name;
    std::shared_ptr<VItem> item {};
    bool in_inventory;
  };
  enum class NewsId {
    MURDER = 200,
    ATTACK = 195,
    THEFT = 190,
    DEFEAT = 185,
    NERVE = 180,
    INTERFERE = 175,
    HAS_DEFEATED = 170,
  };
  enum class NewsSpread {
    DONT_SPREAD = 0,
    FRIENDLY_TOWARDS_VICTIM = 1,
    FRIENDLY_TOWARDS_WITNESS = 2,
    FRIENDLY_TOWARDS_OFFENDER = 3,
    SAME_GUILD_VICTIM = 4,
  };
  struct News {
    bool told;
    float spread_time;
    NewsSpread spread_type;
    NewsId news_id;
    bool gossip;
    bool guild_victim;
    std::string witness_name;
    std::string offender_name;
    std::string victim_name;
  };
  std::string npc_instance;
  Vec3 model_scale;
  float model_fatness;
  std::vector<std::string> overlays;
  int flags;
  int guild;
  int guild_true;
  int level;
  int xp;
  int xp_next_level;
  int lp;
  std::vector<std::shared_ptr<Talent>> talents;
  int fight_tactic;
  int fight_mode;
  bool wounded;
  bool mad;
  int mad_time;
  bool player;
  int attributes[attribute_count];
  int hit_chance[hcs_count];
  int missions[missions_count];
  std::string start_ai_state;
  int aivar[aivar_count];
  std::string script_waypoint;
  int attitude;
  int attitude_temp;
  int name_nr;
  bool move_lock;
  std::string packed[packed_count];
  std::vector<std::unique_ptr<News>> news;
  std::vector<std::shared_ptr<VItem>> items;
  std::vector<std::unique_ptr<Slot>> slots;
  bool current_state_valid;
  std::string current_state_name;
  int current_state_index;
  bool current_state_is_routine;
  bool next_state_valid;
  std::string next_state_name;
  int next_state_index;
  bool next_state_is_routine;
  int last_ai_state;
  bool has_routine;
  bool routine_changed;
  bool routine_overlay;
  int routine_overlay_count;
  int walkmode_routine;
  bool weaponmode_routine;
  bool start_new_routine;
  int ai_state_driven;
  Vec3 ai_state_pos;
  std::string current_routine;
  bool respawn;
  int respawn_time;
  int protection[protection_count];
  int bs_interruptable_override {0};
  int npc_type {0};
  int spell_mana {0};
  std::shared_ptr<VirtualObject> carry_vob;
  std::shared_ptr<VirtualObject> enemy;
};

struct VScreenEffect : VirtualObject {
  ObjectType get_object_type() const override { return ObjectType(VirtualObjectType::zCVobScreenFX); }
};

struct VMovableObject : VirtualObject {
  ObjectType get_object_type() const override { return ObjectType(VirtualObjectType::oCMOB); }
  std::string name;
  std::int32_t hp;
  std::int32_t damage;
  bool movable;
  bool takable;
  bool focus_override;
  SoundMaterialType material;
  std::string visual_destroyed;
  std::string owner;
  std::string owner_guild;
  bool destroyed;
};

struct VInteractiveObject : VMovableObject {
  ObjectType get_object_type() const override { return ObjectType(VirtualObjectType::oCMobInter); }
  std::int32_t state_count;
  std::string target;
  std::string item;
  std::string condition_function;
  std::string on_state_change_function;
  bool rewind;
};

struct VFire : VInteractiveObject {
  ObjectType get_object_type() const override { return ObjectType(VirtualObjectType::oCMobFire); }
  std::string slot;
  std::string vob_tree;
};

struct VContainer : VInteractiveObject {
  ObjectType get_object_type() const override { return ObjectType(VirtualObjectType::oCMobContainer); }
  bool locked;
  std::string key;
  std::string pick_string;
  std::string contents;
  std::vector<std::shared_ptr<VItem>> s_items;
};

struct VDoor : VInteractiveObject {
  ObjectType get_object_type() const override { return ObjectType(VirtualObjectType::oCMobDoor); }
  bool locked;
  std::string key;
  std::string pick_string;
};

struct VLadder : VInteractiveObject {
  ObjectType get_object_type() const override { return ObjectType(VirtualObjectType::oCMobLadder); }
};

struct VSwitch : VInteractiveObject {
  ObjectType get_object_type() const override { return ObjectType(VirtualObjectType::oCMobSwitch); }
};

struct VWheel : VInteractiveObject {
  ObjectType get_object_type() const override { return ObjectType(VirtualObjectType::oCMobWheel); }
};

struct VBed : VInteractiveObject {
  ObjectType get_object_type() const override { return ObjectType(VirtualObjectType::oCMobBed); }
};

struct VSound : VirtualObject {
  ObjectType get_object_type() const override { return ObjectType(VirtualObjectType::zCVobSound); }
  float volume {0};
  SoundMode mode {SoundMode::ONCE};
  float random_delay {0};
  float random_delay_var {0};
  bool initially_playing {false};
  bool ambient3d {false};
  bool obstruction {true};
  float cone_angle {0};
  SoundTriggerVolumeType volume_type {SoundTriggerVolumeType::SPHERICAL};
  float radius {0};
  std::string sound_name {};
  bool s_is_running;
  bool s_is_allowed_to_run;
};

struct VSoundDaytime : VSound {
  ObjectType get_object_type() const override { return ObjectType(VirtualObjectType::zCVobSoundDaytime); }
  float start_time {0};
  float end_time {0};
  std::string sound_name2 {};
};

struct VTrigger : VirtualObject {
  ObjectType get_object_type() const override { return ObjectType(VirtualObjectType::zCTrigger); }
  std::string target;
  std::uint8_t flags;
  bool start_enabled;
  bool send_untrigger;
  std::uint8_t filter_flags;
  bool react_to_on_trigger;
  bool react_to_on_touch;
  bool react_to_on_damage;
  bool respond_to_object;
  bool respond_to_pc;
  bool respond_to_npc;
  std::string vob_target;
  std::int32_t max_activation_count;
  float retrigger_delay_sec;
  float damage_threshold;
  float fire_delay_sec;
  float s_next_time_triggerable {0};
  int s_count_can_be_activated {0};
  std::shared_ptr<VirtualObject> s_other_vob {nullptr};
  bool s_is_enabled {true};
};

struct VCutsceneTrigger : VTrigger {
  ObjectType get_object_type() const override { return ObjectType(VirtualObjectType::oCCSTrigger); }
};

struct VMover : VTrigger {
  ObjectType get_object_type() const override { return ObjectType(VirtualObjectType::zCMover); }
  MoverBehavior behavior {MoverBehavior::TOGGLE};
  float touch_blocker_damage {0};
  float stay_open_time_sec {0};
  bool locked {true};
  bool auto_link {false};
  bool auto_rotate {false};
  float speed {0};
  MoverLerpType lerp_mode {MoverLerpType::CURVE};
  MoverSpeedType speed_mode {MoverSpeedType::CONSTANT};
  std::vector<MoverKeyframe> keyframes {};
  std::string sfx_open_start {};
  std::string sfx_open_end {};
  std::string sfx_transitioning {};
  std::string sfx_close_start {};
  std::string sfx_close_end {};
  std::string sfx_lock {};
  std::string sfx_unlock {};
  std::string sfx_use_locked {};
  Vec3 s_act_key_pos_delta;
  float s_act_keyframe_f;
  int s_act_keyframe;
  int s_next_keyframe;
  float s_move_speed_unit;
  float s_advance_dir;
  uint32_t s_mover_state;
  int s_trigger_event_count;
  float s_stay_open_time_dest;
};

struct VTriggerList : VTrigger {
  ObjectType get_object_type() const override { return ObjectType(VirtualObjectType::zCTriggerList); }
  struct Target {
    std::string name {};
    float delay {};
    [[nodiscard]] bool operator==(Target const& tgt) const noexcept {
      return this->name == tgt.name && this->delay == tgt.delay;
    }
  };
  TriggerBatchMode mode {};
  std::vector<Target> targets {};
  uint8_t s_act_target {0};
  bool s_send_on_trigger {false};
};

struct VTriggerScript : VTrigger {
  ObjectType get_object_type() const override { return ObjectType(VirtualObjectType::oCTriggerScript); }
  std::string function {};
};

struct VTriggerChangeLevel : VTrigger {
  ObjectType get_object_type() const override { return ObjectType(VirtualObjectType::oCTriggerChangeLevel); }
  std::string level_name {};
  std::string start_vob {};
  };

struct VTriggerWorldStart : VirtualObject {
  ObjectType get_object_type() const override { return ObjectType(VirtualObjectType::zCTriggerWorldStart); }
  std::string target;
  bool fire_once;
  bool s_has_fired {false};
};

struct VTriggerUntouch : VirtualObject {
  ObjectType get_object_type() const override { return ObjectType(VirtualObjectType::zCTriggerUntouch); }
  std::string target;
};

struct VZoneMusic : VirtualObject {
  ObjectType get_object_type() const override { return ObjectType(VirtualObjectType::oCZoneMusic); }
  bool enabled {false};
  std::int32_t priority {0};
  bool ellipsoid {false};
  float reverb {0};
  float volume {0};
  bool loop {false};
  bool s_local_enabled {true};
  bool s_day_entrance_done {false};
  bool s_night_entrance_done {false};
};

struct VZoneMusicDefault : VZoneMusic {
  ObjectType get_object_type() const override { return ObjectType(VirtualObjectType::oCZoneMusicDefault); }
};

struct VZoneFarPlane : VirtualObject {
  ObjectType get_object_type() const override { return ObjectType(VirtualObjectType::zCZoneVobFarPlane); }
  float vob_far_plane_z;
  float inner_range_percentage;
};

struct VZoneFarPlaneDefault : VZoneFarPlane {
  ObjectType get_object_type() const override { return ObjectType(VirtualObjectType::zCZoneVobFarPlaneDefault); }
};

struct VZoneFog : VirtualObject {
  ObjectType get_object_type() const override { return ObjectType(VirtualObjectType::zCZoneZFog); }
  float range_center {0};
  float inner_range_percentage {0};
  Color color {};
  bool fade_out_sky {false};
  bool override_color {false};
};

struct VZoneFogDefault : VZoneFog {
  ObjectType get_object_type() const override { return ObjectType(VirtualObjectType::zCZoneZFogDefault); }
};

struct CutsceneContext final : Cutscene {
  ObjectType get_object_type() const override { return ObjectType::zCCSCutsceneContext; }
  std::shared_ptr<CutsceneProps> props;
  int role_count;
  int role_vob_count;
  std::weak_ptr<VNpc> npc;
  std::weak_ptr<VNpc> main_role;
  bool is_cutscene;
  int reference;
  int actual_block;
  std::shared_ptr<Object> alt_stage;
  std::shared_ptr<Object> stage;
  bool was_triggered;
};


}
namespace WorldData {
struct Source : Data {
  std::vector<std::shared_ptr<asset::VirtualObject>> vobs;
  };
std::optional<WorldEntities::Component> sceneComponent(const asset::VirtualObject& source);
void compileScene(Source& data);
}
