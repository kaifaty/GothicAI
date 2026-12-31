#include "worlddata.h"
#include "definitionjson.h"
#include "gothicglb.h"

#include <rapidjson/error/en.h>

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstddef>
#include <functional>
#include <limits>
#include <map>
#include <set>
#include <sstream>
#include <string_view>
#include <type_traits>
#include <typeinfo>
#include <unordered_map>
#include <unordered_set>

namespace WorldData {
namespace {
using namespace asset;
using Json = rapidjson::Value;
using gothicglb::jsonString;
namespace fs = std::filesystem;

[[noreturn]] void fail(std::string_view reason) {
  throw std::runtime_error(std::string("world data: ").append(reason));
  }
void require(bool ok, const char* reason) { if(!ok) fail(reason); }
void require(bool ok, const std::string& reason) { if(!ok) fail(reason); }
const Json& member(const Json& obj, const char* name) {
  if(!obj.IsObject())
    fail(std::string("missing field ")+name);
  const auto it = obj.FindMember(name);
  if(it==obj.MemberEnd())
    fail(std::string("missing field ")+name);
  return it->value;
  }
void array(const Json& v) { require(v.IsArray(),"expected array"); }
void array(const Json& v, size_t count) {
  array(v);
  if(v.Size()!=count)
    fail("expected array of "+std::to_string(count)+" elements");
  }
bool isAscii(std::string_view sv) {
  for(const char ch : sv)
    if(static_cast<unsigned char>(ch)>=0x80u)
      return false;
  return true;
  }
std::string floatJson(float v) {
  require(std::isfinite(v),"non-finite float");
  // JSON integer -0 would lose its sign in RapidJSON.
  return v==0 && std::signbit(v) ? "-0.0" : gothicglb::jsonFloat(v);
  }

template<class E> const std::vector<std::pair<E,const char*>>& enumNames();

template<> const std::vector<std::pair<VisualType,const char*>>& enumNames<VisualType>() {
  static const std::vector<std::pair<VisualType,const char*>> names = {
    {VisualType::DECAL,"DECAL"},
    {VisualType::MESH,"MESH"},
    {VisualType::MULTI_RESOLUTION_MESH,"MULTI_RESOLUTION_MESH"},
    {VisualType::PARTICLE_EFFECT,"PARTICLE_EFFECT"},
    {VisualType::AI_CAMERA,"AI_CAMERA"},
    {VisualType::MODEL,"MODEL"},
    {VisualType::MORPH_MESH,"MORPH_MESH"},
    {VisualType::UNKNOWN,"UNKNOWN"},
    };
  return names;
  }

template<> const std::vector<std::pair<SpriteAlignment,const char*>>& enumNames<SpriteAlignment>() {
  static const std::vector<std::pair<SpriteAlignment,const char*>> names = {
    {SpriteAlignment::NONE,"NONE"},
    {SpriteAlignment::YAW,"YAW"},
    {SpriteAlignment::FULL,"FULL"},
    };
  return names;
  }

template<> const std::vector<std::pair<AnimationType,const char*>>& enumNames<AnimationType>() {
  static const std::vector<std::pair<AnimationType,const char*>> names = {
    {AnimationType::NONE,"NONE"},
    {AnimationType::WIND,"WIND"},
    {AnimationType::WIND_ALT,"WIND_ALT"},
    };
  return names;
  }

template<> const std::vector<std::pair<CameraMotion,const char*>>& enumNames<CameraMotion>() {
  static const std::vector<std::pair<CameraMotion,const char*>> names = {
    {CameraMotion::UNDEFINED,"UNDEFINED"},
    {CameraMotion::SMOOTH,"SMOOTH"},
    {CameraMotion::LINEAR,"LINEAR"},
    {CameraMotion::STEP,"STEP"},
    {CameraMotion::SLOW,"SLOW"},
    {CameraMotion::FAST,"FAST"},
    {CameraMotion::CUSTOM,"CUSTOM"},
    };
  return names;
  }

template<> const std::vector<std::pair<CameraCoordinateReference,const char*>>& enumNames<CameraCoordinateReference>() {
  static const std::vector<std::pair<CameraCoordinateReference,const char*>> names = {
    {CameraCoordinateReference::WORLD,"WORLD"},
    {CameraCoordinateReference::OBJECT,"OBJECT"},
    };
  return names;
  }

template<> const std::vector<std::pair<CameraLerpType,const char*>>& enumNames<CameraLerpType>() {
  static const std::vector<std::pair<CameraLerpType,const char*>> names = {
    {CameraLerpType::UNDEFINED,"UNDEFINED"},
    {CameraLerpType::PATH,"PATH"},
    {CameraLerpType::PATH_IGNORE_ROLL,"PATH_IGNORE_ROLL"},
    {CameraLerpType::PATH_ROTATION_SAMPLES,"PATH_ROTATION_SAMPLES"},
    };
  return names;
  }

template<> const std::vector<std::pair<CameraLoop,const char*>>& enumNames<CameraLoop>() {
  static const std::vector<std::pair<CameraLoop,const char*>> names = {
    {CameraLoop::NONE,"NONE"},
    {CameraLoop::RESTART,"RESTART"},
    {CameraLoop::PINGPONG,"PINGPONG"},
    };
  return names;
  }

template<> const std::vector<std::pair<LightType,const char*>>& enumNames<LightType>() {
  static const std::vector<std::pair<LightType,const char*>> names = {
    {LightType::POINT,"POINT"},
    {LightType::SPOT,"SPOT"},
    {LightType::RESERVED0,"RESERVED0"},
    {LightType::RESERVED1,"RESERVED1"},
    };
  return names;
  }

template<> const std::vector<std::pair<LightQuality,const char*>>& enumNames<LightQuality>() {
  static const std::vector<std::pair<LightQuality,const char*>> names = {
    {LightQuality::HIGH,"HIGH"},
    {LightQuality::MEDIUM,"MEDIUM"},
    {LightQuality::LOW,"LOW"},
    };
  return names;
  }

template<> const std::vector<std::pair<MessageFilterAction,const char*>>& enumNames<MessageFilterAction>() {
  static const std::vector<std::pair<MessageFilterAction,const char*>> names = {
    {MessageFilterAction::NONE,"NONE"},
    {MessageFilterAction::TRIGGER,"TRIGGER"},
    {MessageFilterAction::UNTRIGGER,"UNTRIGGER"},
    {MessageFilterAction::ENABLE,"ENABLE"},
    {MessageFilterAction::DISABLE,"DISABLE"},
    {MessageFilterAction::TOGGLE,"TOGGLE"},
    };
  return names;
  }

template<> const std::vector<std::pair<MoverMessageType,const char*>>& enumNames<MoverMessageType>() {
  static const std::vector<std::pair<MoverMessageType,const char*>> names = {
    {MoverMessageType::FIXED_DIRECT,"FIXED_DIRECT"},
    {MoverMessageType::FIXED_ORDER,"FIXED_ORDER"},
    {MoverMessageType::NEXT,"NEXT"},
    {MoverMessageType::PREVIOUS,"PREVIOUS"},
    };
  return names;
  }

template<> const std::vector<std::pair<SoundMaterialType,const char*>>& enumNames<SoundMaterialType>() {
  static const std::vector<std::pair<SoundMaterialType,const char*>> names = {
    {SoundMaterialType::WOOD,"WOOD"},
    {SoundMaterialType::STONE,"STONE"},
    {SoundMaterialType::METAL,"METAL"},
    {SoundMaterialType::LEATHER,"LEATHER"},
    {SoundMaterialType::CLAY,"CLAY"},
    {SoundMaterialType::GLASS,"GLASS"},
    };
  return names;
  }

template<> const std::vector<std::pair<SoundMode,const char*>>& enumNames<SoundMode>() {
  static const std::vector<std::pair<SoundMode,const char*>> names = {
    {SoundMode::LOOP,"LOOP"},
    {SoundMode::ONCE,"ONCE"},
    {SoundMode::RANDOM,"RANDOM"},
    };
  return names;
  }

template<> const std::vector<std::pair<SoundTriggerVolumeType,const char*>>& enumNames<SoundTriggerVolumeType>() {
  static const std::vector<std::pair<SoundTriggerVolumeType,const char*>> names = {
    {SoundTriggerVolumeType::SPHERICAL,"SPHERICAL"},
    {SoundTriggerVolumeType::ELLIPSOIDAL,"ELLIPSOIDAL"},
    };
  return names;
  }

template<> const std::vector<std::pair<MoverBehavior,const char*>>& enumNames<MoverBehavior>() {
  static const std::vector<std::pair<MoverBehavior,const char*>> names = {
    {MoverBehavior::TOGGLE,"TOGGLE"},
    {MoverBehavior::TRIGGER_CONTROL,"TRIGGER_CONTROL"},
    {MoverBehavior::OPEN_TIME,"OPEN_TIME"},
    {MoverBehavior::LOOP,"LOOP"},
    {MoverBehavior::SINGLE_KEYS,"SINGLE_KEYS"},
    };
  return names;
  }

template<> const std::vector<std::pair<MoverLerpType,const char*>>& enumNames<MoverLerpType>() {
  static const std::vector<std::pair<MoverLerpType,const char*>> names = {
    {MoverLerpType::LINEAR,"LINEAR"},
    {MoverLerpType::CURVE,"CURVE"},
    };
  return names;
  }

template<> const std::vector<std::pair<MoverSpeedType,const char*>>& enumNames<MoverSpeedType>() {
  static const std::vector<std::pair<MoverSpeedType,const char*>> names = {
    {MoverSpeedType::CONSTANT,"CONSTANT"},
    {MoverSpeedType::SLOW_START_END,"SLOW_START_END"},
    {MoverSpeedType::SLOW_START,"SLOW_START"},
    {MoverSpeedType::SLOW_END,"SLOW_END"},
    {MoverSpeedType::SEGMENT_SLOW_START_END,"SEGMENT_SLOW_START_END"},
    {MoverSpeedType::SEGMENT_SLOW_START,"SEGMENT_SLOW_START"},
    {MoverSpeedType::SEGMENT_SLOW_END,"SEGMENT_SLOW_END"},
    };
  return names;
  }

template<> const std::vector<std::pair<TriggerBatchMode,const char*>>& enumNames<TriggerBatchMode>() {
  static const std::vector<std::pair<TriggerBatchMode,const char*>> names = {
    {TriggerBatchMode::ALL,"ALL"},
    {TriggerBatchMode::NEXT,"NEXT"},
    {TriggerBatchMode::RANDOM,"RANDOM"},
    };
  return names;
  }

template<> const std::vector<std::pair<AlphaFunction,const char*>>& enumNames<AlphaFunction>() {
  static const std::vector<std::pair<AlphaFunction,const char*>> names = {
    {AlphaFunction::DEFAULT,"DEFAULT"},
    {AlphaFunction::NONE,"NONE"},
    {AlphaFunction::BLEND,"BLEND"},
    {AlphaFunction::ADD,"ADD"},
    {AlphaFunction::SUBTRACT,"SUBTRACT"},
    {AlphaFunction::MULTIPLY,"MULTIPLY"},
    {AlphaFunction::MULTIPLY_ALT,"MULTIPLY_ALT"},
    };
  return names;
  }

template<> const std::vector<std::pair<ObjectType,const char*>>& enumNames<ObjectType>() {
  static const std::vector<std::pair<ObjectType,const char*>> names = {
    {ObjectType::ignored,"ignored"},
    {ObjectType::unknown,"unknown"},
    {ObjectType::oCNpcTalent,"oCNpcTalent"},
    {ObjectType::zCEventManager,"zCEventManager"},
    {ObjectType::zCDecal,"zCDecal"},
    {ObjectType::zCMesh,"zCMesh"},
    {ObjectType::zCProgMeshProto,"zCProgMeshProto"},
    {ObjectType::zCParticleFX,"zCParticleFX"},
    {ObjectType::zCAICamera,"zCAICamera"},
    {ObjectType::zCModel,"zCModel"},
    {ObjectType::zCMorphMesh,"zCMorphMesh"},
    {ObjectType::oCAIHuman,"oCAIHuman"},
    {ObjectType::oCCSPlayer,"oCCSPlayer"},
    {ObjectType::zCSkyControler_Outdoor,"zCSkyControler_Outdoor"},
    {ObjectType::oCWorld,"oCWorld"},
    {ObjectType::zCWayNet,"zCWayNet"},
    {ObjectType::zCWaypoint,"zCWaypoint"},
    {ObjectType::zCMaterial,"zCMaterial"},
    {ObjectType::oCSavegameInfo,"oCSavegameInfo"},
    {ObjectType::oCCSManager,"oCCSManager"},
    {ObjectType::zCCSPoolItem,"zCCSPoolItem"},
    {ObjectType::zCCSBlock,"zCCSBlock"},
    {ObjectType::zCCutscene,"zCCutscene"},
    {ObjectType::oCMsgConversation,"oCMsgConversation"},
    {ObjectType::zCCSAtomicBlock,"zCCSAtomicBlock"},
    {ObjectType::zCCSLib,"zCCSLib"},
    {ObjectType::zCCSProps,"zCCSProps"},
    };
  return names;
  }

template<> const std::vector<std::pair<BspTreeType,const char*>>& enumNames<BspTreeType>() {
  static const std::vector<std::pair<BspTreeType,const char*>> names = {
    {BspTreeType::INDOOR,"INDOOR"},
    {BspTreeType::OUTDOOR,"OUTDOOR"},
    };
  return names;
  }

// Explicit C++ member names: the JSON schema does not depend on ZenKit archive keys.
template<class IO> void fields(IO& io, Aabb& v) {
  io("min",v.min);
  io("max",v.max);
  }

template<class IO> void fields(IO& io, Visual& v) {
  io("type",v.type);
  io("name",v.name);
  }

template<class IO> void fields(IO& io, VisualDecal& v) {
  fields(io,static_cast<Visual&>(v));
  io("dimension",v.dimension);
  io("offset",v.offset);
  io("two_sided",v.two_sided);
  io("alpha_func",v.alpha_func);
  io("texture_anim_fps",v.texture_anim_fps);
  io("alpha_weight",v.alpha_weight);
  io("ignore_daylight",v.ignore_daylight);
  }

template<class IO> void fields(IO& io, CameraKey& v) {
  io("time",v.time);
  io("roll_angle",v.roll_angle);
  io("fov_scale",v.fov_scale);
  io("motion_type",v.motion_type);
  io("motion_type_fov",v.motion_type_fov);
  io("motion_type_roll",v.motion_type_roll);
  io("motion_type_time_scale",v.motion_type_time_scale);
  io("tension",v.tension);
  io("cam_bias",v.cam_bias);
  io("continuity",v.continuity);
  io("time_scale",v.time_scale);
  io("time_fixed",v.time_fixed);
  io("original_pose",v.original_pose);
  }

template<class IO> void cameraSettings(IO& io, CameraSettings& v, bool dialog) {
  io("trajectory_for",v.trajectory_for);
  io("target_trajectory_for",v.target_trajectory_for);
  io("loop_mode",v.loop_mode);
  io("lerp_mode",v.lerp_mode);
  io(dialog ? "ignore_rotation" : "ignore_for_vob_rotation",v.ignore_rotation);
  io(dialog ? "ignore_target_rotation" : "ignore_for_vob_rotation_target",v.ignore_target_rotation);
  io("adapt",v.adapt);
  io("ease_first",v.ease_first);
  io("ease_last",v.ease_last);
  io("total_duration",v.total_duration);
  io(dialog ? "focus" : "auto_focus_vob",v.focus);
  io("auto_player_movable",v.auto_player_movable);
  io("auto_untrigger_last",v.auto_untrigger_last);
  io("auto_untrigger_last_delay",v.auto_untrigger_last_delay);
  }

template<class IO> void fields(IO& io, DialogCamera& v) {
  io("name",v.name);
  io("position",v.position);
  io("rotation",v.rotation);
  cameraSettings(io,v.settings,true);
  io("positions",v.positions);
  io("targets",v.targets);
  }

template<class IO> void fields(IO& io, LightPreset& v) {
  io("preset",v.preset);
  io("light_type",v.light_type);
  io("range",v.range);
  io("color",v.color);
  io("cone_angle",v.cone_angle);
  io("is_static",v.is_static);
  io("quality",v.quality);
  io("lensflare_fx",v.lensflare_fx);
  io("on",v.on);
  io("range_animation_scale",v.range_animation_scale);
  io("range_animation_fps",v.range_animation_fps);
  io("range_animation_smooth",v.range_animation_smooth);
  io("color_animation_list",v.color_animation_list);
  io("color_animation_fps",v.color_animation_fps);
  io("color_animation_smooth",v.color_animation_smooth);
  io("can_move",v.can_move);
  }

template<class IO> void fields(IO& io, WorldEntities::Sound& v) {
  io("name",v.name);
  io("clip",v.clip);
  io("radius",v.radius);
  io("volume",v.volume);
  io("enabled",v.enabled);
  io("ambient",v.ambient);
  io("obstruction",v.obstruction);
  io("mode",v.mode);
  io("delay",v.delay);
  io("variation",v.variation);
  io("cone",v.cone);
  io("volume_type",v.volumeType);
  }

template<class IO> void fields(IO& io, Attachment& v) {
  io("key",v.key);
  io("parent",v.parent);
  io("position",v.pose.position);
  io("rotation",v.pose.rotation);
  io("mesh",v.mesh);
  io("collision",v.collision);
  io("particle",v.particle);
  io("sprite",v.sprite);
  io("facing",v.facing);
  io("bias",v.bias);
  io("light",v.light);
  io("sound",v.sound);
  }

template<> const std::vector<std::pair<WorldEntities::Role,const char*>>& enumNames<WorldEntities::Role>() {
  using Role=WorldEntities::Role;
  static const std::vector<std::pair<Role,const char*>> names = {
    {Role::Model,"Model"},
    {Role::Anchor,"Anchor"},
    {Role::Pickup,"Pickup"},
    {Role::Control,"Control"},
    {Role::Scenery,"Scenery"},
    {Role::Emitter,"Emitter"},
    {Role::Light,"Light"},
    {Role::Point,"Point"},
    {Role::Filter,"Filter"},
    {Role::Sequence,"Sequence"},
    {Role::StartEvent,"StartEvent"},
    {Role::Camera,"Camera"},
    {Role::Damage,"Damage"},
    {Role::Quake,"Quake"},
    {Role::Target,"Target"},
    {Role::Use,"Use"},
    {Role::Bed,"Bed"},
    {Role::Hearth,"Hearth"},
    {Role::Ladder,"Ladder"},
    {Role::Switch,"Switch"},
    {Role::Container,"Container"},
    {Role::Door,"Door"},
    {Role::Relay,"Relay"},
    {Role::Batch,"Batch"},
    {Role::Script,"Script"},
    {Role::Level,"Level"},
    {Role::Platform,"Platform"},
    {Role::Sound,"Sound"},
    {Role::Music,"Music"},
    {Role::Effect,"Effect"},
    };
  return names;
  }

template<class IO> void fields(IO& io, WorldEntities::SignalTarget& v) {
  io("name",v.name);
  io("delay",v.delay);
  }

template<class IO> void fields(IO& io, WorldEntities::SceneEntry& v) {
  using Role=WorldEntities::Role;
  io("key",v.placement.path);
  io("parent",v.parent);
  io("role",v.role);
  require(v.role<=Role::Platform,"unknown scene role");
  io("name",v.name);
  io("position",v.position);
  io("rotation",v.rotation);
  io("bounds",v.bounds);
  io("visible",v.visible);
  io("collision",v.solid);
  io("fixed",v.fixed);
  io("wind",v.wind);
  io("strength",v.strength);
  io("facing",v.facing);
  io("bias",v.bias);
  io("model",v.visual);
  if(v.role==Role::Light) {
    if constexpr(IO::reading) v.lamp=std::make_shared<LightPreset>();
    io("light",*v.lamp);
    }
  if(v.interactive()) {
    if constexpr(IO::reading) v.use=std::make_shared<WorldEntities::UseDetails>();
    auto& use=*v.use;
    io("focus",use.focus);
    io("overrideFocus",use.overrideFocus);
    io("owner",use.owner);
    io("guild",use.guild);
    io("item",use.item);
    io("condition",use.condition);
    io("onState",use.onState);
    io("contents",use.contents);
    io("socket",use.socket);
    io("group",use.group);
    io("states",use.states);
    }
  if(v.role>=Role::Control) {
    if constexpr(IO::reading) v.action=std::make_shared<WorldEntities::Action>();
    auto& action=*v.action;
    io("target",action.target);
    io("failure",action.failure);
    io("function",action.function);
    io("inputs",action.inputs);
    io("targets",action.targets);
    io("mode",action.mode);
    io("activate",action.activate);
    io("deactivate",action.deactivate);
    io("ordered",action.ordered);
    io("failFirst",action.failFirst);
    io("cancel",action.cancel);
    io("once",action.once);
    io("openStart",action.openStart);
    io("openEnd",action.openEnd);
    io("closeStart",action.closeStart);
    io("closeEnd",action.closeEnd);
    io("moving",action.moving);
    }
  }

template<class IO> void fields(IO& io, ConversationMessageEvent& v) {
  io("type",v.type);
  io.subtitle(v.text);
  io("name",v.name);
  io("high_priority",v.high_priority);
  io("used",v.used);
  io("deleted",v.deleted);
  }

template<class IO> void fields(IO& io, CutsceneAtomicBlock& v) {
  io("message",v.message);
  io("synchronized",v.synchronized);
  }

template<class IO> void fields(IO& io, CutsceneBlock& v) {
  io("name",v.name);
  io("block",v.block);
  }

template<class IO> void fields(IO& io, Cutscene& v) {
  fields(io,static_cast<CutsceneBlock&>(v));
  }

template<class IO> void fields(IO& io, CutsceneProps& v) {
  io("name",v.name);
  io("global",v.global);
  io("loop",v.loop);
  io("has_to_be_triggered",v.has_to_be_triggered);
  io("distance",v.distance);
  io("range",v.range);
  io("locked_block_count",v.locked_block_count);
  io("run_behaviour",v.run_behaviour);
  io("run_behaviour_value",v.run_behaviour_value);
  io("stage_name",v.stage_name);
  io("script_function_on_stop",v.script_function_on_stop);
  }

template<class IO> void fields(IO& io, WayPoint& v) {
  io("name",v.name);
  io("water_depth",v.water_depth);
  io("under_water",v.under_water);
  io("position",v.position);
  io("direction",v.direction);
  io("free_point",v.free_point);
  }

template<class IO> void fields(IO& io, WorldChunkSource& v) {
  io("world",v.world);
  io("size",v.size);
  io("crc32",v.crc32);
  }

template<class IO> void fields(IO& io, BspSector& v) {
  io("name",v.name);
  io("node_indices",v.node_indices);
  io("portal_polygon_indices",v.portal_polygon_indices);
  }

template<class IO> void fields(IO& io, WayNet& v) {
  io("points",v.points);
  if constexpr(IO::reading) {
    bool oob = false;
    try {
      const auto& edgesJson = member(io.in,"edges");
      array(edgesJson);
      v.edges.reserve(v.edges.size()+size_t(edgesJson.Size()));
      for(const auto& elem : edgesJson.GetArray()) {
        array(elem,2);
        uint32_t a = 0, b = 0;
        io.value(elem[0u],a);
        io.value(elem[1u],b);
        if(a<v.points.size() && b<v.points.size() && !oob)
          v.edges.emplace_back(v.points[a],v.points[b]);
        else
          oob = true;
        }
      }
    catch(const std::exception& e) {
      fail(std::string("edges: ")+e.what());
      }
    require(!oob,"waypoint edge outside points");
    } else {
    std::unordered_map<const WayPoint*,uint32_t> indices;
    indices.reserve(v.points.size());
    for(size_t i=0;i<v.points.size();++i) {
      require(v.points[i]!=nullptr,"null waypoint");
      indices.emplace(v.points[i].get(),uint32_t(i));
      }
    std::vector<std::array<uint32_t,2>> edges;
    edges.reserve(v.edges.size());
    for(const auto& e:v.edges) {
      const auto a = indices.find(e.first.get());
      const auto b = indices.find(e.second.get());
      require(a!=indices.end() && b!=indices.end(),"waypoint edge outside points");
      edges.push_back({a->second,b->second});
      }
    io("edges",edges);
    }
  }

#define WORLD_DATA_OBJECTS(X) \
  X(zCDecal,VisualDecal) \
  X(zCMesh,VisualMesh) \
  X(zCProgMeshProto,VisualMultiResolutionMesh) \
  X(zCParticleFX,VisualParticleEffect) \
  X(zCAICamera,VisualCamera) \
  X(zCModel,VisualModel) \
  X(zCMorphMesh,VisualMorphMesh) \
  X(zCCutscene,Cutscene) \
  X(zCCSBlock,CutsceneBlock) \
  X(zCCSAtomicBlock,CutsceneAtomicBlock) \
  X(oCMsgConversation,ConversationMessageEvent) \
  X(zCCSProps,CutsceneProps) \
  X(zCWayNet,WayNet) \
  X(zCWaypoint,WayPoint)

template<class IO> void objectFields(IO& io, Object& v) {
  switch(v.get_object_type()) {
#define VISIT(tag,cpp) case ObjectType::tag: { \
    auto* typed=dynamic_cast<cpp*>(&v); \
    if(typed==nullptr) fail(std::string("class/type mismatch: ")+#tag); \
    fields(io,*typed); return; }
    WORLD_DATA_OBJECTS(VISIT)
#undef VISIT
    default:
      if(typeid(v)==typeid(Visual)) { fields(io,static_cast<Visual&>(v)); return; }
      fail(std::string("unsupported archive class ")+typeid(v).name()+" (type "+
           std::to_string(int(v.get_object_type()))+")");
    }
  }
std::string className(Object& v) {
  if(typeid(v)==typeid(Visual)) return "Visual";
  for(const auto& [value,name]:enumNames<ObjectType>())
    if(value==v.get_object_type()) return name;
  fail(std::string("unknown archive class ")+typeid(v).name());
  }
std::shared_ptr<Object> makeObject(std::string_view name) {
#define MAKE(tag,cpp) if(name==#tag) return std::make_shared<cpp>();
  WORLD_DATA_OBJECTS(MAKE)
#undef MAKE
  if(name=="Visual") return std::make_shared<Visual>();
  fail("unknown archive class "+std::string(name));
  }

struct WriteContext { std::unordered_map<const Object*,uint64_t> objects; };
struct ReadContext {
  static constexpr uint64_t kMaxDenseObjectId = uint64_t(1) << 20;
  static constexpr uint64_t kMinDenseWindow   = 1024;
  std::vector<std::shared_ptr<Object>> denseObjects;
  std::unordered_map<uint64_t,std::shared_ptr<Object>> sparseObjects;
  bool legacySubtitles = false;

  std::shared_ptr<Object> findObject(uint64_t id) const {
    if(id<denseObjects.size()) {
      if(const auto& slot = denseObjects[static_cast<size_t>(id)]; slot!=nullptr)
        return slot;
      }
    if(!sparseObjects.empty()) {
      if(const auto it = sparseObjects.find(id); it!=sparseObjects.end())
        return it->second;
      }
    fail("unresolved object reference "+std::to_string(id));
    }

  void insertObject(uint64_t id, const std::shared_ptr<Object>& p) {
    if(id<denseObjects.size() && denseObjects[static_cast<size_t>(id)]!=nullptr)
      fail("duplicate object_id "+std::to_string(id));
    if(!sparseObjects.empty() && sparseObjects.find(id)!=sparseObjects.end())
      fail("duplicate object_id "+std::to_string(id));

    const uint64_t denseLimit = std::max<uint64_t>(uint64_t(denseObjects.size())*2u,kMinDenseWindow);
    if(id<kMaxDenseObjectId && id<=denseLimit) {
      if(id==denseObjects.size()) {
        denseObjects.push_back(p);
        } else {
        if(id>=denseObjects.size())
          denseObjects.resize(static_cast<size_t>(id)+1u);
        denseObjects[static_cast<size_t>(id)] = p;
        }
      } else {
      sparseObjects.emplace(id,p);
      }
    }
  };

struct JsonWriter {
  static constexpr bool reading = false;
  WriteContext& context;
  std::string out;

  template<class T> void operator()(const char* name, T& v) {
    if(!out.empty()) out+=",";
    out+=jsonString(name)+":";
    try { out+=value(v); }
    catch(const std::exception& e) { fail(std::string(name)+": "+e.what()); }
    }
  void subtitle(const std::string& text) {
    out += ",\"text\":" + gothicglb::jsonUtf8String(text);
    }
  template<class T> std::string record(T& v) {
    JsonWriter writer{context,{}};
    fields(writer,v);
    return "{"+writer.out+"}";
    }
  template<class T> std::string value(T& v) {
    if constexpr(std::is_same_v<T,bool>) return v ? "true" : "false";
    else if constexpr(std::is_integral_v<T>) return std::to_string(v);
    else if constexpr(std::is_enum_v<T>) {
      for(const auto& [e,name]:enumNames<T>()) if(e==v) return jsonString(name);
      return std::to_string(static_cast<std::underlying_type_t<T>>(v));
      }
    else return record(v);
    }
  std::string value(float v) { return floatJson(v); }
  std::string value(std::string& v) { return jsonString(v); }
  template<class T> std::string sequence(T& v) {
    std::string result="[";
    for(auto& x:v) { if(result.size()>1) result+=","; result+=value(x); }
    return result+"]";
    }
  template<class T> std::string value(std::vector<T>& v) { return sequence(v); }
  template<class T, size_t N> std::string value(T (&v)[N]) { return sequence(v); }
  template<class T, size_t N> std::string value(std::array<T,N>& v) { return sequence(v); }
  template<class T> std::string value(std::optional<T>& v) { return v ? value(*v) : "null"; }
  template<class T> std::string value(std::unique_ptr<T>& v) { return v ? value(*v) : "null"; }
  template<class T> std::string value(std::weak_ptr<T>& v) { auto p=v.lock(); return value(p); }
  std::string value(std::shared_ptr<WorldEntities::SceneEntry>& v) { return record(*v); }
  template<class T> std::string value(std::shared_ptr<T>& v) {
    if(!v) return "null";
    const auto [it,inserted]=context.objects.emplace(v.get(),context.objects.size());
    if(!inserted) return "{\"ref\":"+std::to_string(it->second)+"}";
    JsonWriter writer{context,{}};
    auto id=it->second;
    auto name=className(*v);
    writer("object_id",id);
    writer("class",name);
    objectFields(writer,*v);
    return "{"+writer.out+"}";
    }
  std::string value(Vec2& v) { float a[]={v.x,v.y}; return sequence(a); }
  std::string value(Vec3& v) { float a[]={v.x,v.y,v.z}; return sequence(a); }
  std::string value(Quat& v) { float a[]={v.x,v.y,v.z,v.w}; return sequence(a); }
  std::string value(Color& v) { uint8_t a[]={v.r,v.g,v.b,v.a}; return sequence(a); }
  std::string value(Mat3& v) {
    float rows[3][3];
    for(unsigned r=0;r<3;++r) for(unsigned c=0;c<3;++c) rows[r][c]=v[c][r];
    return sequence(rows);
    }
  std::string value(Mat4& v) {
    float rows[4][4];
    for(unsigned r=0;r<4;++r) for(unsigned c=0;c<4;++c) rows[r][c]=v[c][r];
    return sequence(rows);
    }
  std::string value(std::variant<std::shared_ptr<CutsceneAtomicBlock>,std::shared_ptr<CutsceneBlock>>& v) {
    return std::visit([&](auto& p){ return value(p); },v);
    }
  };

struct JsonReader {
  static constexpr bool reading = true;
  ReadContext& context;
  const Json& in;

  void subtitle(std::string& text) {
    const auto& value = member(in,"text");
    text = context.legacySubtitles ? GothicText::fromWindows1251(DefinitionJson::bytes(value),true) : DefinitionJson::string(value);
    }

  template<class T> void operator()(const char* name, T& v) {
    try { value(member(in,name),v); }
    catch(const std::exception& e) { fail(std::string(name)+": "+e.what()); }
    }
  template<class T> void value(const Json& j, T& v) {
    if constexpr(std::is_same_v<T,bool>) {
      require(j.IsBool(),"expected boolean"); v=j.GetBool();
      }
    else if constexpr(std::is_integral_v<T>) {
      if constexpr(std::is_unsigned_v<T>) {
        require(j.IsUint64() && j.GetUint64()<=std::numeric_limits<T>::max(),"unsigned integer out of range");
        v=static_cast<T>(j.GetUint64());
        } else {
        require(j.IsInt64() && j.GetInt64()>=std::numeric_limits<T>::min() &&
                j.GetInt64()<=std::numeric_limits<T>::max(),"integer out of range");
        v=static_cast<T>(j.GetInt64());
        }
      }
    else if constexpr(std::is_enum_v<T>) {
      if(j.IsString()) {
        for(const auto& [e,name]:enumNames<T>()) if(j==name) { v=e; return; }
        fail("unknown enum name "+std::string(j.GetString()));
        }
      std::underlying_type_t<T> raw;
      value(j,raw);
      v=static_cast<T>(raw);
      }
    else {
      require(j.IsObject(),"expected object");
      JsonReader reader{context,j}; fields(reader,v);
      }
    }
  void value(const Json& j, float& v) {
    require(j.IsNumber(),"expected float");
    v=float(j.GetDouble());
    require(std::isfinite(v),"float out of range");
    }
  void value(const Json& j, std::string& v) {
    require(j.IsString(),"expected string");
    const std::string_view sv(j.GetString(),j.GetStringLength());
    if(isAscii(sv)) {
      v.assign(sv);
      return;
      }
    v=gothicglb::jsonToString(j,"string");
    }
  template<class T> void value(const Json& j, std::vector<T>& v) {
    array(j); v.resize(j.Size());
    for(rapidjson::SizeType i=0;i<j.Size();++i) value(j[i],v[i]);
    }
  template<class T, size_t N> void value(const Json& j, T (&v)[N]) {
    array(j,N); for(unsigned i=0;i<N;++i) value(j[i],v[i]);
    }
  template<class T, size_t N> void value(const Json& j, std::array<T,N>& v) {
    array(j,N); for(unsigned i=0;i<N;++i) value(j[i],v[i]);
    }
  template<class T> void value(const Json& j, std::optional<T>& v) {
    if(j.IsNull()) v.reset(); else value(j,v.emplace());
    }
  template<class T> void value(const Json& j, std::unique_ptr<T>& v) {
    if(j.IsNull()) v.reset(); else { v=std::make_unique<T>(); value(j,*v); }
    }
  template<class T> void value(const Json& j, std::weak_ptr<T>& v) {
    std::shared_ptr<T> p; value(j,p); v=p;
    }
  void value(const Json& j, std::shared_ptr<WorldEntities::SceneEntry>& v) {
    require(j.IsObject() && !j.HasMember("children") && !j.HasMember("vob_function") && !j.HasMember("id"),
            "invalid scene placement");
    v=std::make_shared<WorldEntities::SceneEntry>();
    value(j,*v);
    }
  template<class T> void value(const Json& j, std::shared_ptr<T>& v) {
    if(j.IsNull()) { v.reset(); return; }
    require(j.IsObject(),"expected archive object");
    std::shared_ptr<Object> p;
    uint64_t id;
    if(const auto refIt = j.FindMember("ref"); refIt!=j.MemberEnd()) {
      value(refIt->value,id);
      p=context.findObject(id);
      } else {
      value(member(j,"object_id"),id);
      const auto& classVal = member(j,"class");
      require(classVal.IsString(),"expected string");
      const std::string_view rawClass(classVal.GetString(),classVal.GetStringLength());
      if(isAscii(rawClass))
        p=makeObject(rawClass);
      else
        p=makeObject(gothicglb::jsonToString(classVal,"string"));
      context.insertObject(id,p);
      JsonReader reader{context,j}; objectFields(reader,*p);
      }
    v=std::dynamic_pointer_cast<T>(p);
    require(v!=nullptr,"object reference has the wrong class");
    }
  void value(const Json& j, Vec2& v) { array(j,2); value(j[0],v.x); value(j[1],v.y); }
  void value(const Json& j, Vec3& v) { array(j,3); value(j[0],v.x); value(j[1],v.y); value(j[2],v.z); }
  void value(const Json& j, Quat& v) { array(j,4); value(j[0],v.x); value(j[1],v.y); value(j[2],v.z); value(j[3],v.w); }
  void value(const Json& j, Color& v) { array(j,4); value(j[0],v.r); value(j[1],v.g); value(j[2],v.b); value(j[3],v.a); }
  void value(const Json& j, Mat3& v) {
    float rows[3][3]; value(j,rows);
    for(unsigned r=0;r<3;++r) for(unsigned c=0;c<3;++c) v[c][r]=rows[r][c];
    }
  void value(const Json& j, Mat4& v) {
    float rows[4][4]; value(j,rows);
    for(unsigned r=0;r<4;++r) for(unsigned c=0;c<4;++c) v[c][r]=rows[r][c];
    }
  void value(const Json& j, std::variant<std::shared_ptr<CutsceneAtomicBlock>,std::shared_ptr<CutsceneBlock>>& v) {
    std::shared_ptr<Object> p; value(j,p);
    if(auto a=std::dynamic_pointer_cast<CutsceneAtomicBlock>(p)) v=a;
    else {
      auto b=std::dynamic_pointer_cast<CutsceneBlock>(p);
      require(b!=nullptr,"invalid cutscene block"); v=b;
      }
    }
  };

rapidjson::Document document(const std::vector<uint8_t>& bytes, const std::string& what) {
  rapidjson::Document d;
  d.Parse<rapidjson::kParseFullPrecisionFlag|rapidjson::kParseValidateEncodingFlag>(
      reinterpret_cast<const char*>(bytes.data()),bytes.size());
  if(d.HasParseError())
    fail(what+": JSON error at "+std::to_string(d.GetErrorOffset())+": "+rapidjson::GetParseError_En(d.GetParseError()));
  if(!d.IsObject())
    fail(what+": expected object");
  const auto& version=member(d,"format");
  const bool supportedVersion = version.IsInt() &&
    (version.GetInt()==1 || [&]() {
      if(version.GetInt()!=2) return false;
      const auto kindIt = d.FindMember("kind");
      return kindIt!=d.MemberEnd() && kindIt->value=="cutscene_library";
      }());
  if(!supportedVersion)
    fail(what+": unsupported format");
  return d;
  }
rapidjson::Document document(const fs::path& path) {
  return document(gothicglb::readFile(path),path.string());
  }
void writeJson(const fs::path& path, const std::string& text) {
  gothicglb::writeFile(path,text.data(),text.size());
  }
JsonWriter header(WriteContext& ctx, WorldChunkSource& source,int format=1) {
  JsonWriter w{ctx,{}};
  w("format",format); w("source",source);
  return w;
  }
void sameSource(const WorldChunkSource& a, const WorldChunkSource& b) {
  require(a.world==b.world && a.size==b.size && a.crc32==b.crc32,"source name, size or CRC32 differs");
  }

struct DVec3 {
  double x, y, z;
  constexpr DVec3() : x(0.), y(0.), z(0.) {}
  explicit DVec3(const Vec3& v) : x(v.x), y(v.y), z(v.z) {}
  constexpr DVec3(double x, double y, double z) : x(x), y(y), z(z) {}
  constexpr DVec3 operator-(const DVec3& b) const { return {x - b.x, y - b.y, z - b.z}; }
  constexpr double dot(const DVec3& b) const { return x * b.x + y * b.y + z * b.z; }
  constexpr DVec3 cross(const DVec3& b) const {
    return {y * b.z - z * b.y, z * b.x - x * b.z, x * b.y - y * b.x};
    }
  };

// Three oblique rays avoid an edge or coincident portal changing the answer.
// Widened from the exact float literals used by the legacy implementation for bit-identical math.
constexpr std::array<DVec3, 3> kIndoorDirections = {{
  {double(.371f), double(.529f), double(.763f)},
  {double(-.683f), double(.413f), double(.601f)},
  {double(.227f), double(.851f), double(-.473f)},
}};
constexpr std::array<DVec3, 3> kIndoorInvDirections = {{
  {1. / double(.371f), 1. / double(.529f), 1. / double(.763f)},
  {1. / double(-.683f), 1. / double(.413f), 1. / double(.601f)},
  {1. / double(.227f), 1. / double(.851f), 1. / double(-.473f)},
}};

struct HitBuffer {
  static constexpr size_t kInlineCap = 64;
  std::array<double, kInlineCap> inlineHits;
  std::vector<double> overflow;
  size_t count = 0;

  void clear() {
    count = 0;
    overflow.clear();
    }

  void push(double d) {
    if(overflow.empty()) {
      if(count < kInlineCap) {
        inlineHits[count++] = d;
        return;
        }
      overflow.reserve(kInlineCap * 2);
      overflow.assign(inlineHits.begin(), inlineHits.end());
      }
    overflow.push_back(d);
    ++count;
    }

  size_t countUniqueCrossings() {
    if(count == 0)
      return 0;
    if(count == 1)
      return 1;
    double* begin = overflow.empty() ? inlineHits.data() : overflow.data();
    double* end = begin + count;
    std::sort(begin, end);
    size_t crossings = 0;
    double previous = -1.;
    for(const double* it = begin; it != end; ++it) {
      const double distance = *it;
      if(previous < 0. || distance - previous > .01)
        ++crossings;
      previous = distance;
      }
    return crossings;
    }
  };

double intersectPoints(const DVec3& start, const DVec3& ray,
                       const Vec3& p0, const Vec3& p1, const Vec3& p2) {
  const DVec3 a(p0), b(p1), c(p2);
  const auto edge1 = b - a, edge2 = c - a, p = ray.cross(edge2);
  const double determinant = edge1.dot(p);
  if(!(std::abs(determinant) >= 1.e-9))
    return -1.;
  const auto offset = start - a;
  const double u = offset.dot(p) / determinant;
  if(u < -.0000001 || u > 1.0000001)
    return -1.;
  const auto q = offset.cross(edge1);
  const double v = ray.dot(q) / determinant;
  if(v < -.0000001 || u + v > 1.0000001)
    return -1.;
  const double distance = edge2.dot(q) / determinant;
  return distance >= 0. ? distance : -1.;
  }

struct BuildBox {
  double minX, minY, minZ;
  double maxX, maxY, maxZ;
  double cx, cy, cz;
  uint32_t origIdx;
  };

template<class NodeT>
void buildBvhSubtree(std::vector<NodeT>& nodes,
                     uint32_t nodeIdx,
                     std::vector<BuildBox>& items,
                     size_t begin,
                     size_t end,
                     size_t leafLimit,
                     uint32_t basePrimOffset) {
  double minX = items[begin].minX, minY = items[begin].minY, minZ = items[begin].minZ;
  double maxX = items[begin].maxX, maxY = items[begin].maxY, maxZ = items[begin].maxZ;
  double cMinX = items[begin].cx, cMinY = items[begin].cy, cMinZ = items[begin].cz;
  double cMaxX = cMinX, cMaxY = cMinY, cMaxZ = cMinZ;
  for(size_t i = begin + 1; i < end; ++i) {
    const auto& it = items[i];
    if(it.minX < minX) minX = it.minX;
    if(it.minY < minY) minY = it.minY;
    if(it.minZ < minZ) minZ = it.minZ;
    if(it.maxX > maxX) maxX = it.maxX;
    if(it.maxY > maxY) maxY = it.maxY;
    if(it.maxZ > maxZ) maxZ = it.maxZ;
    if(it.cx < cMinX) cMinX = it.cx;
    if(it.cy < cMinY) cMinY = it.cy;
    if(it.cz < cMinZ) cMinZ = it.cz;
    if(it.cx > cMaxX) cMaxX = it.cx;
    if(it.cy > cMaxY) cMaxY = it.cy;
    if(it.cz > cMaxZ) cMaxZ = it.cz;
    }

  const size_t count = end - begin;
  if(count <= leafLimit) {
    auto& n = nodes[nodeIdx];
    n.minX = minX; n.minY = minY; n.minZ = minZ;
    n.maxX = maxX; n.maxY = maxY; n.maxZ = maxZ;
    n.first = basePrimOffset + static_cast<uint32_t>(begin);
    n.count = static_cast<uint32_t>(count);
    return;
    }

  const double extX = cMaxX - cMinX;
  const double extY = cMaxY - cMinY;
  const double extZ = cMaxZ - cMinZ;
  const size_t mid = begin + count / 2;
  if(extX >= extY && extX >= extZ) {
    std::nth_element(items.begin() + std::ptrdiff_t(begin), items.begin() + std::ptrdiff_t(mid),
                     items.begin() + std::ptrdiff_t(end),
                     [](const BuildBox& a, const BuildBox& b) { return a.cx < b.cx; });
    } else if(extY >= extZ) {
    std::nth_element(items.begin() + std::ptrdiff_t(begin), items.begin() + std::ptrdiff_t(mid),
                     items.begin() + std::ptrdiff_t(end),
                     [](const BuildBox& a, const BuildBox& b) { return a.cy < b.cy; });
    } else {
    std::nth_element(items.begin() + std::ptrdiff_t(begin), items.begin() + std::ptrdiff_t(mid),
                     items.begin() + std::ptrdiff_t(end),
                     [](const BuildBox& a, const BuildBox& b) { return a.cz < b.cz; });
    }

  const uint32_t leftIdx = static_cast<uint32_t>(nodes.size());
  nodes.emplace_back();
  nodes.emplace_back();
  {
    auto& n = nodes[nodeIdx];
    n.minX = minX; n.minY = minY; n.minZ = minZ;
    n.maxX = maxX; n.maxY = maxY; n.maxZ = maxZ;
    n.first = leftIdx;
    n.count = 0;
  }
  buildBvhSubtree(nodes, leftIdx,     items, begin, mid, leafLimit, basePrimOffset);
  buildBvhSubtree(nodes, leftIdx + 1, items, mid,   end, leafLimit, basePrimOffset);
  }

template<class NodeT>
inline bool rayIntersectsNode(const DVec3& start, const DVec3& invDir, const NodeT& n) {
  const double tx0 = (n.minX - start.x) * invDir.x;
  const double tx1 = (n.maxX - start.x) * invDir.x;
  const double ty0 = (n.minY - start.y) * invDir.y;
  const double ty1 = (n.maxY - start.y) * invDir.y;
  const double tz0 = (n.minZ - start.z) * invDir.z;
  const double tz1 = (n.maxZ - start.z) * invDir.z;
  const double tMin = std::max(std::max(std::min(tx0, tx1), std::min(ty0, ty1)), std::min(tz0, tz1));
  const double tMax = std::min(std::min(std::max(tx0, tx1), std::max(ty0, ty1)), std::max(tz0, tz1));
  const double tTol = 1.e-5 + 1.e-9 * std::max(std::abs(tMin), std::abs(tMax));
  return tMax >= -tTol && tMin <= tMax + tTol;
  }

inline bool isFiniteVec(const Vec3& v) {
  return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z);
  }

} // namespace

RoomVolumes::RoomVolumes(asset::BspTreeType mode, const std::vector<Room>& volumes) {
  reset(mode, volumes);
  }

size_t RoomVolumes::memoryBytes() const noexcept {
  size_t bytes = sizeof(*this);
  bytes += rooms.capacity() * sizeof(IndexedRoom);
  bytes += unboundedRooms.capacity() * sizeof(IndexedRoom);
  bytes += roomBvh.capacity() * sizeof(BvhNode);
  bytes += triGeom.capacity() * sizeof(TriGeom);
  for(const auto& tr : triRay)
    bytes += tr.capacity() * sizeof(TriRay);
  bytes += triBvh.capacity() * sizeof(BvhNode);
  return bytes;
  }

void RoomVolumes::reset(asset::BspTreeType mode, const std::vector<Room>& volumes) {
  indoorWorld = mode == BspTreeType::INDOOR;
  hasRooms = false;
  worldMin = {};
  worldMax = {};
  rooms.clear();
  unboundedRooms.clear();
  roomBvh.clear();
  triGeom.clear();
  for(auto& tr : triRay) tr.clear();
  triBvh.clear();
  if(indoorWorld || volumes.empty())
    return;

  constexpr size_t kRoomLeafLimit = 4;
  constexpr size_t kTriLinearThreshold = 16;
  constexpr size_t kTriLeafLimit = 8;

  size_t candidateRooms = 0;
  size_t totalTris = 0;
  size_t totalBvhTris = 0;
  size_t maxRoomTris = 0;
  for(const auto& room : volumes) {
    if(room.triangles.empty())
      continue;
    // Note: '>' is false for NaN, so NaN bounds follow legacy semantics (kept via unboundedRooms).
    if(room.min.x > room.max.x || room.min.y > room.max.y || room.min.z > room.max.z)
      continue;
    ++candidateRooms;
    const size_t n = room.triangles.size();
    totalTris += n;
    if(n > kTriLinearThreshold)
      totalBvhTris += n;
    if(n > maxRoomTris)
      maxRoomTris = n;
    }
  if(candidateRooms == 0)
    return;

  triGeom.reserve(totalTris);
  for(auto& tr : triRay) tr.reserve(totalTris);
  if(totalBvhTris > 0)
    triBvh.reserve(totalBvhTris);

  std::vector<TriGeom> tmpGeom;
  std::array<std::vector<TriRay>, 2> tmpRay;
  std::vector<BuildBox> triBoxes;
  tmpGeom.reserve(maxRoomTris);
  for(auto& tr : tmpRay) tr.reserve(maxRoomTris);
  triBoxes.reserve(maxRoomTris);
  std::vector<IndexedRoom> rawRooms;
  rawRooms.reserve(candidateRooms);

  for(const auto& room : volumes) {
    if(room.triangles.empty())
      continue;
    if(room.min.x > room.max.x || room.min.y > room.max.y || room.min.z > room.max.z)
      continue;

    tmpGeom.clear();
    for(auto& tr : tmpRay) tr.clear();
    triBoxes.clear();

    for(const auto& triangle : room.triangles) {
      if(!isFiniteVec(triangle.point[0]) || !isFiniteVec(triangle.point[1]) || !isFiniteVec(triangle.point[2]))
        continue;
      const DVec3 a(triangle.point[0]), b(triangle.point[1]), c(triangle.point[2]);
      const DVec3 edge1 = b - a, edge2 = c - a;
      std::array<TriRay, 2> prepared {};
      bool anyValidRay = false;
      for(size_t r = 0; r < 3; ++r) {
        const DVec3 p = kIndoorDirections[r].cross(edge2);
        const double det = edge1.dot(p);
        if(std::abs(det) >= 1.e-9 && std::isfinite(det)) {
          if(r < 2)
            prepared[r] = {p.x, p.y, p.z, det};
          anyValidRay = true;
          }
        }
      if(!anyValidRay)
        continue;

      const uint32_t localIdx = static_cast<uint32_t>(tmpGeom.size());
      tmpGeom.push_back({triangle.point[0], triangle.point[1], triangle.point[2]});
      for(size_t r = 0; r < 2; ++r)
        tmpRay[r].push_back(prepared[r]);

      const double tMinX = std::min(std::min(a.x, b.x), c.x);
      const double tMinY = std::min(std::min(a.y, b.y), c.y);
      const double tMinZ = std::min(std::min(a.z, b.z), c.z);
      const double tMaxX = std::max(std::max(a.x, b.x), c.x);
      const double tMaxY = std::max(std::max(a.y, b.y), c.y);
      const double tMaxZ = std::max(std::max(a.z, b.z), c.z);
      // Conservative pad covers Möller–Trumbore's 1e-7 barycentric tolerance and large-coordinate rounding.
      const double padX = 1.e-3 + 1.e-5 * (tMaxX - tMinX) + 1.e-7 * std::max(std::abs(tMinX), std::abs(tMaxX));
      const double padY = 1.e-3 + 1.e-5 * (tMaxY - tMinY) + 1.e-7 * std::max(std::abs(tMinY), std::abs(tMaxY));
      const double padZ = 1.e-3 + 1.e-5 * (tMaxZ - tMinZ) + 1.e-7 * std::max(std::abs(tMinZ), std::abs(tMaxZ));
      triBoxes.push_back({
        tMinX - padX, tMinY - padY, tMinZ - padZ,
        tMaxX + padX, tMaxY + padY, tMaxZ + padZ,
        0.5 * (tMinX + tMaxX), 0.5 * (tMinY + tMaxY), 0.5 * (tMinZ + tMaxZ),
        localIdx
      });
      }

    if(tmpGeom.empty())
      continue;

    const uint32_t triBegin = static_cast<uint32_t>(triGeom.size());
    const uint32_t triCount = static_cast<uint32_t>(tmpGeom.size());
    uint32_t bvhRoot = UINT32_MAX;
    if(tmpGeom.size() > kTriLinearThreshold) {
      bvhRoot = static_cast<uint32_t>(triBvh.size());
      triBvh.emplace_back();
      buildBvhSubtree(triBvh, bvhRoot, triBoxes, 0, triBoxes.size(), kTriLeafLimit, triBegin);
      for(const auto& box : triBoxes) {
        triGeom.push_back(tmpGeom[box.origIdx]);
        for(size_t r = 0; r < 2; ++r)
          triRay[r].push_back(tmpRay[r][box.origIdx]);
        }
      } else {
      for(size_t i = 0; i < tmpGeom.size(); ++i) {
        triGeom.push_back(tmpGeom[i]);
        for(size_t r = 0; r < 2; ++r)
          triRay[r].push_back(tmpRay[r][i]);
        }
      }

    const IndexedRoom indexed{room.min, room.max, triBegin, triCount, bvhRoot};
    if(!isFiniteVec(room.min) || !isFiniteVec(room.max)) {
      unboundedRooms.push_back(indexed);
      continue;
      }

    if(!hasRooms) {
      worldMin = room.min;
      worldMax = room.max;
      hasRooms = true;
      } else {
      if(room.min.x < worldMin.x) worldMin.x = room.min.x;
      if(room.min.y < worldMin.y) worldMin.y = room.min.y;
      if(room.min.z < worldMin.z) worldMin.z = room.min.z;
      if(room.max.x > worldMax.x) worldMax.x = room.max.x;
      if(room.max.y > worldMax.y) worldMax.y = room.max.y;
      if(room.max.z > worldMax.z) worldMax.z = room.max.z;
      }

    rawRooms.push_back(indexed);
    }

  if(rawRooms.empty())
    return;

  if(rawRooms.size() <= kRoomLeafLimit) {
    rooms = std::move(rawRooms);
    return;
    }

  std::vector<BuildBox> roomBoxes;
  roomBoxes.reserve(rawRooms.size());
  for(size_t i = 0; i < rawRooms.size(); ++i) {
    const auto& rm = rawRooms[i];
    const double minX = rm.min.x, minY = rm.min.y, minZ = rm.min.z;
    const double maxX = rm.max.x, maxY = rm.max.y, maxZ = rm.max.z;
    roomBoxes.push_back({
      minX, minY, minZ, maxX, maxY, maxZ,
      0.5 * (minX + maxX), 0.5 * (minY + maxY), 0.5 * (minZ + maxZ),
      static_cast<uint32_t>(i)
    });
    }
  roomBvh.reserve(2 * rawRooms.size());
  roomBvh.emplace_back();
  buildBvhSubtree(roomBvh, 0, roomBoxes, 0, roomBoxes.size(), kRoomLeafLimit, 0);
  rooms.reserve(roomBoxes.size());
  for(const auto& box : roomBoxes)
    rooms.push_back(rawRooms[box.origIdx]);
  }

bool RoomVolumes::testRoom(const IndexedRoom& room, const asset::Vec3& point) const {
  // Exact legacy `<`/`>` check preserves NaN/Inf room-bound semantics on finite points.
  if(point.x < room.min.x || point.x > room.max.x ||
     point.y < room.min.y || point.y > room.max.y ||
     point.z < room.min.z || point.z > room.max.z)
    return false;

  const DVec3 start(point);
  HitBuffer hits;
  unsigned inside = 0;
  for(size_t r = 0; r < 3; ++r) {
    if(r == 2 && inside != 1)
      break;
    hits.clear();
    const DVec3 ray = kIndoorDirections[r];

    auto testRange = [&](uint32_t first, uint32_t count) {
      const uint32_t end = first + count;
      if(r < 2) {
        const auto& rays = triRay[r];
        for(uint32_t i = first; i < end; ++i) {
          const auto& tr = rays[i];
          if(tr.determinant == 0.)
            continue;
          const auto& tg = triGeom[i];
          const DVec3 a(tg.a);
          const DVec3 offset = start - a;
          const double u = (offset.x * tr.px + offset.y * tr.py + offset.z * tr.pz) / tr.determinant;
          if(u < -.0000001 || u > 1.0000001)
            continue;
          const DVec3 edge1 = DVec3(tg.b) - a;
          const DVec3 q = offset.cross(edge1);
          const double v = ray.dot(q) / tr.determinant;
          if(v < -.0000001 || u + v > 1.0000001)
            continue;
          const DVec3 edge2 = DVec3(tg.c) - a;
          const double distance = edge2.dot(q) / tr.determinant;
          if(distance >= 0.)
            hits.push(distance);
          }
        } else {
        for(uint32_t i = first; i < end; ++i) {
          const auto& tg = triGeom[i];
          const double distance = intersectPoints(start, ray, tg.a, tg.b, tg.c);
          if(distance >= 0.)
            hits.push(distance);
          }
        }
      };

    if(room.bvhRoot == UINT32_MAX) {
      testRange(room.triBegin, room.triCount);
      } else {
      const DVec3 invDir = kIndoorInvDirections[r];
      uint32_t stack[64];
      uint32_t sp = 0;
      stack[sp++] = room.bvhRoot;
      while(sp > 0) {
        const auto& node = triBvh[stack[--sp]];
        if(!rayIntersectsNode(start, invDir, node))
          continue;
        if(node.count != 0) {
          testRange(node.first, node.count);
          } else {
          stack[sp++] = node.first;
          stack[sp++] = node.first + 1;
          }
        }
      }

    inside += static_cast<unsigned>(hits.countUniqueCrossings() & size_t(1));
    if(inside >= 2)
      return true;
    }
  return false;
  }

bool RoomVolumes::isIndoor(const asset::Vec3& point) const {
  if(indoorWorld)
    return true;
  if(!isFiniteVec(point))
    return false;

  if(hasRooms &&
     point.x >= worldMin.x && point.x <= worldMax.x &&
     point.y >= worldMin.y && point.y <= worldMax.y &&
     point.z >= worldMin.z && point.z <= worldMax.z) {
    if(roomBvh.empty()) {
      for(const auto& room : rooms) {
        if(testRoom(room, point))
          return true;
        }
      } else {
      const double px = point.x, py = point.y, pz = point.z;
      uint32_t stack[64];
      uint32_t sp = 0;
      stack[sp++] = 0;
      while(sp > 0) {
        const auto& node = roomBvh[stack[--sp]];
        if(px < node.minX || px > node.maxX ||
           py < node.minY || py > node.maxY ||
           pz < node.minZ || pz > node.maxZ)
          continue;
        if(node.count != 0) {
          const uint32_t end = node.first + node.count;
          for(uint32_t i = node.first; i < end; ++i) {
            if(testRoom(rooms[i], point))
              return true;
            }
          } else {
          stack[sp++] = node.first;
          stack[sp++] = node.first + 1;
          }
        }
      }
    }

  for(const auto& room : unboundedRooms) {
    if(testRoom(room, point))
      return true;
    }
  return false;
  }

bool isIndoor(asset::BspTreeType mode, const std::vector<Room>& rooms, const asset::Vec3& point) {
  if(mode == BspTreeType::INDOOR)
    return true;
  if(!isFiniteVec(point))
    return false;
  const DVec3 start(point);
  HitBuffer hits;
  for(const auto& room : rooms) {
    if(room.triangles.empty())
      continue;
    if(point.x < room.min.x || point.x > room.max.x ||
       point.y < room.min.y || point.y > room.max.y ||
       point.z < room.min.z || point.z > room.max.z)
      continue;
    unsigned inside = 0;
    for(size_t r = 0; r < 3; ++r) {
      if(r == 2 && inside != 1)
        break;
      hits.clear();
      const DVec3 ray = kIndoorDirections[r];
      for(const auto& triangle : room.triangles) {
        const double distance = intersectPoints(start, ray, triangle.point[0], triangle.point[1], triangle.point[2]);
        if(distance >= 0.)
          hits.push(distance);
        }
      inside += static_cast<unsigned>(hits.countUniqueCrossings() & size_t(1));
      if(inside >= 2)
        return true;
      }
    }
  return false;
  }

namespace {
void writeRooms(const std::vector<Room>& rooms, const fs::path& file) {
  std::vector<uint8_t> bytes{'G','W','R','M'};
  auto u32=[&](uint64_t v) {
    require(v<=UINT32_MAX,"rooms.bin: count exceeds u32");
    for(unsigned i=0;i<4;++i) bytes.push_back(uint8_t(v>>(8*i)));
    };
  auto vec=[&](const Vec3& v) {
    for(unsigned i=0;i<3;++i) u32(std::bit_cast<uint32_t>(v[i]));
    };
  u32(1); u32(rooms.size());
  for(const auto& room:rooms) {
    vec(room.min); vec(room.max); u32(room.triangles.size());
    for(const auto& triangle:room.triangles)
      for(const auto& point:triangle.point) vec(point);
    }
  gothicglb::writeFile(file,bytes.data(),bytes.size());
  }
std::vector<Room> readRooms(const fs::path& file, size_t sectorCount) {
  const auto bytes=gothicglb::readFile(file);
  require(bytes.size()>=12 && std::equal(bytes.begin(),bytes.begin()+4,"GWRM"),"rooms.bin: invalid GWRM header");
  size_t at=4;
  auto u32=[&]() {
    require(at+4<=bytes.size(),"rooms.bin: truncated u32");
    uint32_t v=0;
    for(unsigned i=0;i<4;++i) v|=uint32_t(bytes[at++])<<(8*i);
    return v;
    };
  auto vec=[&](Vec3& v) {
    for(unsigned i=0;i<3;++i) {
      v[i]=std::bit_cast<float>(u32());
      require(std::isfinite(v[i]),"rooms.bin: non-finite coordinate");
      }
    };
  require(u32()==1,"rooms.bin: unsupported version");
  const auto count=u32();
  require(count==sectorCount,"rooms.bin: room/sector count differs");
  require(count<=(bytes.size()-at)/28,"rooms.bin: truncated rooms");
  std::vector<Room> rooms(count);
  for(auto& room:rooms) {
    vec(room.min); vec(room.max);
    const auto triangles=u32();
    require(triangles<=(bytes.size()-at)/36,"rooms.bin: truncated triangles");
    room.triangles.resize(triangles);
    for(auto& triangle:room.triangles)
      for(auto& point:triangle.point) vec(point);
    }
  require(at==bytes.size(),"rooms.bin: trailing bytes");
  return rooms;
  }
void writeBsp(const BspTree& bsp, const fs::path& file) {
  std::vector<uint8_t> bytes{'G','W','B','S'};
  auto u32=[&](uint64_t v) {
    require(v<=UINT32_MAX,"BSP index/count exceeds u32");
    for(unsigned i=0;i<4;++i) bytes.push_back(uint8_t(v>>(8*i)));
    };
  auto f32=[&](float v){ u32(std::bit_cast<uint32_t>(v)); };
  u32(1); u32(bsp.nodes.size());
  for(const auto& n:bsp.nodes) {
    for(unsigned i=0;i<3;++i) f32(n.bbox.min[i]);
    for(unsigned i=0;i<3;++i) f32(n.bbox.max[i]);
    for(unsigned i=0;i<4;++i) f32(n.plane[i]);
    u32(uint32_t(n.front_index)); u32(uint32_t(n.back_index)); u32(uint32_t(n.parent_index));
    bytes.push_back(n.lod);
    }
  u32(bsp.leaf_node_indices.size());
  for(const auto i:bsp.leaf_node_indices) u32(i);
  gothicglb::writeFile(file,bytes.data(),bytes.size());
  }
void readBsp(BspTree& bsp, const fs::path& file) {
  const auto bytes=gothicglb::readFile(file);
  require(bytes.size()>=16 && std::equal(bytes.begin(),bytes.begin()+4,"GWBS"),"bsp.bin: invalid GWBS header");
  size_t at=4;
  auto u32=[&]() {
    require(at+4<=bytes.size(),"bsp.bin: truncated u32");
    uint32_t v=0;
    for(unsigned i=0;i<4;++i) v|=uint32_t(bytes[at++])<<(8*i);
    return v;
    };
  auto f32=[&](){ return std::bit_cast<float>(u32()); };
  require(u32()==1,"bsp.bin: unsupported version");
  const auto count=u32();
  require(count<=(bytes.size()-16)/53,"bsp.bin: truncated nodes");
  bsp.nodes.resize(count);
  for(auto& n:bsp.nodes) {
    for(unsigned i=0;i<3;++i) n.bbox.min[i]=f32();
    for(unsigned i=0;i<3;++i) n.bbox.max[i]=f32();
    for(unsigned i=0;i<4;++i) n.plane[i]=f32();
    n.front_index=std::bit_cast<int32_t>(u32());
    n.back_index=std::bit_cast<int32_t>(u32());
    n.parent_index=std::bit_cast<int32_t>(u32());
    n.lod=bytes.at(at++);
    for(const auto i:{n.front_index,n.back_index,n.parent_index})
      require(i==-1 || (i>=0 && uint32_t(i)<count),"bsp.bin: node reference out of range");
    }
  const auto leaves=u32();
  require(leaves==(bytes.size()-at)/4 && at+uint64_t(leaves)*4==bytes.size(),"bsp.bin: invalid leaf count or trailing bytes");
  bsp.leaf_node_indices.reserve(bsp.leaf_node_indices.size()+size_t(leaves));
  for(uint32_t i=0;i<leaves;++i) {
    const auto n=u32();
    require(n<count && bsp.nodes[n].is_leaf(),"bsp.bin: leaf reference is not a leaf node");
    bsp.leaf_node_indices.push_back(n);
    }
  }
} // namespace

void write(const Data& data, const fs::path& dir) {
  fs::create_directories(dir);
  // The field visitor never mutates on write; it shares the explicit schema with the reader.
  auto& d=const_cast<Data&>(data);
  require(d.rooms.size()==d.bsp.sectors.size(),"room/sector count differs");
  {
  WriteContext ctx; auto w=header(ctx,d.source);
  w("placements",d.scene);
  writeJson(dir/"scene.json","{"+w.out+"}\n");
  }
  {
  WriteContext ctx; auto w=header(ctx,d.source);
  w("waynet",d.waynet);
  writeJson(dir/"waynet.json","{"+w.out+"}\n");
  }
  {
  WriteContext ctx; auto w=header(ctx,d.source);
  w("name",d.name); w("bbox",d.bbox); w("mode",d.bsp.mode);
  std::string sectors="[";
  for(size_t i=0;i<d.rooms.size();++i) {
    JsonWriter sector{ctx,{}}; fields(sector,d.bsp.sectors[i]);
    sector("room",i);
    if(i) sectors+=",";
    sectors+="\n{"+sector.out+"}";
    }
  w.out+=",\"sectors\":"+sectors+"]";
  writeJson(dir/"sectors.json","{"+w.out+"}\n");
  }
  writeBsp(d.bsp,dir/"bsp.bin");
  writeRooms(d.rooms,dir/"rooms.bin");
  }

Data read(const fs::path& dir, const fs::path& overrideDir) {
  Data d;
  const auto editable=[&](const char* name) {
    return !overrideDir.empty() && fs::exists(overrideDir/name) ? overrideDir/name : dir/name;
    };
  {
  require(!fs::exists(editable("vobs.json")),"unexpected source object file");
  auto doc=document(editable("scene.json")); ReadContext ctx; JsonReader r{ctx,doc};
  r("source",d.source); require(!doc.HasMember("vobs"),"source objects in a compiled scene");
  r("placements",d.scene);
  std::set<std::string_view> keys;
  for(uint32_t i=0;i<d.scene.size();++i) {
    auto& row=*d.scene[i];
    row.handle=i;
    require(row.parent==WorldEntities::NoParent || row.parent<i,"invalid transform parent");
    require(row.placement.path.starts_with(d.source.world+"/") && keys.insert(row.placement.path).second,
            "invalid or duplicate placement key "+row.placement.path);
    }
  }
  {
  auto doc=document(editable("waynet.json")); ReadContext ctx; JsonReader r{ctx,doc};
  WorldChunkSource source; r("source",source); sameSource(d.source,source);
  r("waynet",d.waynet);
  }
  {
  auto doc=document(dir/"sectors.json"); ReadContext ctx; JsonReader r{ctx,doc};
  WorldChunkSource source; r("source",source); sameSource(d.source,source);
  r("name",d.name); r("bbox",d.bbox); r("mode",d.bsp.mode);
  const auto& sectors=member(doc,"sectors"); array(sectors);
  d.bsp.sectors.reserve(d.bsp.sectors.size()+size_t(sectors.Size()));
  for(const auto& j:sectors.GetArray()) {
    JsonReader sector{ctx,j};
    fields(sector,d.bsp.sectors.emplace_back());
    size_t room; sector("room",room);
    require(room==d.bsp.sectors.size()-1,"sector room index differs from sector order");
    }
  }
  readBsp(d.bsp,dir/"bsp.bin");
  d.rooms=readRooms(dir/"rooms.bin",d.bsp.sectors.size());
  for(const auto& sector:d.bsp.sectors)
    for(const auto leaf:sector.node_indices)
      if(!(leaf<d.bsp.leaf_node_indices.size()))
        fail("sector "+sector.name+": leaf index out of range");
  return d;
  }

namespace {
template<class T> std::string recordDifference(const T& a, const T& b, const std::string& where) {
  WriteContext ac,bc; JsonWriter aw{ac,{}},bw{bc,{}};
  const auto x=aw.value(const_cast<T&>(a)),y=bw.value(const_cast<T&>(b));
  if(x==y) return {};
  size_t at=0;
  while(at<std::min(x.size(),y.size()) && x[at]==y[at]) ++at;
  return where+": JSON byte "+std::to_string(at)+", expected '"+x.substr(at,80)+"', actual '"+y.substr(at,80)+"'";
  }
void equalFloat(float a, float b, const std::string& where) {
  require(std::bit_cast<uint32_t>(a)==std::bit_cast<uint32_t>(b),where+": expected "+
          std::to_string(a)+" (bits "+std::to_string(std::bit_cast<uint32_t>(a))+"), actual "+
          std::to_string(b)+" (bits "+std::to_string(std::bit_cast<uint32_t>(b))+")");
  }
void equalVec(const Vec3& a, const Vec3& b, const std::string& where) {
  for(unsigned i=0;i<3;++i) equalFloat(a[i],b[i],where+"["+std::to_string(i)+"]");
  }
template<class T> void equalInt(T a, T b, const std::string& where) {
  require(a==b,where+": expected "+std::to_string(a)+", actual "+std::to_string(b));
  }
} // namespace

std::string compare(const Data& a, const Data& b) {
  try {
    sameSource(a.source,b.source);
    require(a.name==b.name,"world name differs");
    equalVec(a.bbox.min,b.bbox.min,"world bbox.min"); equalVec(a.bbox.max,b.bbox.max,"world bbox.max");
    if(auto diff=recordDifference(a.scene,b.scene,"placements");!diff.empty()) return diff;
    const auto ways=recordDifference(a.waynet,b.waynet,"waynet"); if(!ways.empty()) return ways;
    equalInt(uint32_t(a.bsp.mode),uint32_t(b.bsp.mode),"BSP mode");
    equalInt(a.bsp.nodes.size(),b.bsp.nodes.size(),"BSP node count");
    for(size_t i=0;i<a.bsp.nodes.size();++i) {
      const auto& x=a.bsp.nodes[i]; const auto& y=b.bsp.nodes[i];
      const auto where="BSP node "+std::to_string(i)+" ";
      equalVec(x.bbox.min,y.bbox.min,where+"bbox.min"); equalVec(x.bbox.max,y.bbox.max,where+"bbox.max");
      for(unsigned k=0;k<4;++k) equalFloat(x.plane[k],y.plane[k],where+"plane["+std::to_string(k)+"]");
      equalInt(x.front_index,y.front_index,where+"front_index");
      equalInt(x.back_index,y.back_index,where+"back_index");
      equalInt(x.parent_index,y.parent_index,where+"parent_index"); equalInt(x.lod,y.lod,where+"lod");
      }
    equalInt(a.bsp.leaf_node_indices.size(),b.bsp.leaf_node_indices.size(),"BSP leaf count");
    for(size_t i=0;i<a.bsp.leaf_node_indices.size();++i)
      equalInt(a.bsp.leaf_node_indices[i],b.bsp.leaf_node_indices[i],"BSP leaf_node_indices["+std::to_string(i)+"]");
    equalInt(a.bsp.sectors.size(),b.bsp.sectors.size(),"sector count");
    equalInt(a.rooms.size(),b.rooms.size(),"room count");
    for(size_t i=0;i<a.bsp.sectors.size();++i) {
      const auto& x=a.bsp.sectors[i]; const auto& y=b.bsp.sectors[i];
      const auto where="sector "+std::to_string(i)+" '"+x.name+"' ";
      require(x.name==y.name,where+"name: actual '"+y.name+"'");
      require(x.node_indices==y.node_indices,where+"node_indices differ");
      require(x.portal_polygon_indices==y.portal_polygon_indices,where+"portal_polygon_indices differ");
      const auto& r=a.rooms.at(i); const auto& s=b.rooms.at(i);
      equalVec(r.min,s.min,where+"min"); equalVec(r.max,s.max,where+"max");
      equalInt(r.triangles.size(),s.triangles.size(),where+"triangle count");
      for(size_t t=0;t<r.triangles.size();++t)
        for(unsigned p=0;p<3;++p)
          equalVec(r.triangles[t].point[p],s.triangles[t].point[p],where+"triangle "+std::to_string(t)+" point "+std::to_string(p));
      }
    // Compiled world meshes can carry a zero bbox; the BSP root bounds the world.
    const auto& bounds=a.bsp.nodes.empty() ? a.bbox : a.bsp.nodes.front().bbox;
    const auto nx=uint64_t(std::ceil(double(bounds.max.x-bounds.min.x)/400.));
    const auto nz=uint64_t(std::ceil(double(bounds.max.z-bounds.min.z)/400.));
    const RoomVolumes volumesA(a.bsp.mode,a.rooms),volumesB(b.bsp.mode,b.rooms);
    for(uint64_t x=0;x<=nx;++x) for(uint64_t z=0;z<=nz;++z) for(unsigned h=0;h<3;++h) {
      const Vec3 p{bounds.min.x+(bounds.max.x-bounds.min.x)*float(double(x)/double(std::max(uint64_t(1),nx))),
                   bounds.min.y+(bounds.max.y-bounds.min.y)*float(h+1)/4.f,
                   bounds.min.z+(bounds.max.z-bounds.min.z)*float(double(z)/double(std::max(uint64_t(1),nz)))};
      const auto expected=volumesA.isIndoor(p),actual=volumesB.isIndoor(p);
      require(expected==actual,"isIndoor at "+floatJson(p.x)+","+floatJson(p.y)+","+floatJson(p.z)+
              ": expected "+std::to_string(expected)+", actual "+std::to_string(actual));
      }
    return {};
    }
  catch(const std::exception& e) { return a.source.world+": "+e.what(); }
  }

void writeZen(const ZenFile& data, const fs::path& file) {
  auto& d=const_cast<ZenFile&>(data);
  WriteContext ctx; auto w=header(ctx,d.source,d.kind=="cutscene_library" ? 2 : 1);
  w("kind",d.kind);
  if(d.kind=="attachments") {
    w("nodes",d.group.nodes);
    } else if(d.kind=="cameras") {
    w("cameras",d.cameras); w("keys",d.cameraKeys);
    } else if(d.kind=="cutscene_library") {
    w("blocks",d.blocks);
    } else {
    if(d.kind!="light_presets") fail("unknown ZEN kind "+d.kind);
    w("light_presets",d.light_presets);
    }
  fs::create_directories(file.parent_path());
  writeJson(file,"{"+w.out+"}\n");
  }
ZenFile readZen(const fs::path& file) {
  return parseZen(gothicglb::readFile(file),file.string());
  }
ZenFile parseZen(const std::vector<uint8_t>& bytes, const std::string& what) {
  auto doc=document(bytes,what); ReadContext ctx; JsonReader r{ctx,doc};
  ctx.legacySubtitles = doc["format"]==1;
  ZenFile d; r("source",d.source); r("kind",d.kind);
  if(d.kind=="attachments") {
    require(!doc.HasMember("vobs") && !doc.HasMember("waynet"),"unexpected world data in attachments");
    r("nodes",d.group.nodes);
    std::set<std::string> keys;
    for(size_t i=0;i<d.group.nodes.size();++i) {
      const auto& node=d.group.nodes[i];
      require(!node.key.empty() && keys.insert(node.key).second,"invalid attachment key");
      require(node.parent==UINT32_MAX || node.parent<i,"invalid attachment parent: "+node.key);
      require(!node.collision || !node.mesh.empty(),"attachment collision without mesh: "+node.key);
      require(!node.sound || (node.sound->mode==uint8_t(asset::SoundMode::LOOP) &&
              !node.sound->clip.empty() && node.sound->radius>0),"invalid attachment sound: "+node.key);
      }
    } else if(d.kind=="cameras") {
    require(!doc.HasMember("vobs") && !doc.HasMember("waynet"),"unexpected world data in dialog cameras");
    r("cameras",d.cameras); r("keys",d.cameraKeys);
    for(const auto& camera:d.cameras)
      for(const auto* track:{&camera.positions,&camera.targets})
        for(auto index:*track)
          require(index<d.cameraKeys.size(),"invalid dialog camera key in "+camera.name);
    } else if(d.kind=="cutscene_library") {
    r("blocks",d.blocks);
    for(const auto& block:d.blocks) require(block!=nullptr,"null cutscene library root");
    } else {
    if(d.kind!="light_presets") fail("unknown ZEN kind "+d.kind);
    r("light_presets",d.light_presets);
    }
  return d;
  }
std::string compareZen(const ZenFile& a, const ZenFile& b) {
  try {
    sameSource(a.source,b.source);
    require(a.kind==b.kind,"ZEN kind differs");
    if(a.kind=="cameras") {
      const auto diff=recordDifference(a.cameras,b.cameras,"cameras"); if(!diff.empty()) return diff;
      return recordDifference(a.cameraKeys,b.cameraKeys,"camera keys");
      }
    if(a.kind=="attachments")
      return recordDifference(a.group.nodes,b.group.nodes,"attachment nodes");
    if(a.kind=="cutscene_library") {
      const auto diff=recordDifference(a.blocks,b.blocks,"blocks"); if(!diff.empty()) return a.source.world+": "+diff;
      }
    return recordDifference(a.light_presets,b.light_presets,"light presets");
    }
  catch(const std::exception& e) { return a.source.world+": "+e.what(); }
  }

} // namespace WorldData
