#include "import/worldentities.h"

#include "worldsource.h"

#include <set>
#include <stdexcept>

namespace BaseImport {
namespace {
using namespace WorldEntities;
using Type = asset::VirtualObjectType;

template<class T>
const T& as(const asset::VirtualObject& v, const Key& key) {
  auto* p=dynamic_cast<const T*>(&v);
  if(!p) throw std::runtime_error(key.path+": invalid object class");
  return *p;
  }

struct Import {
  std::string_view world;
  EntityScope scope;
  std::set<uint32_t> seen;
  std::vector<Placement> out;

  void visit(const asset::VirtualObject& v, const Key& parent) {
    Placement p;
    p.key=Key::placed(world,"base_gothic",std::to_string(v.id));
    if(!seen.insert(v.id).second)
      throw std::runtime_error(p.key.path+": duplicate source ID or cycle");
    p.parent=parent;
    p.world={v.position,v.rotation};
    p.bounds=v.bbox;
    if(auto part=WorldData::sceneComponent(v)) {
      if(std::holds_alternative<Sound>(*part)) p.soundOrder=v.id;
      p.components.emplace_back(std::move(*part));
      }
    switch(v.type) {
      case Type::oCItem: {
        const auto& item=as<asset::VItem>(v,p.key);
        if(!item.instance.empty()) p.components.emplace_back(Pickup{item.instance});
        else if(scope==EntityScope::CompleteScene) throw std::runtime_error(p.key.path+": missing item prototype");
        break;
        }
      case Type::oCMOB:
      case Type::oCMobInter:
      case Type::oCMobFire:
      case Type::oCMobDoor:
      case Type::oCMobSwitch:
      case Type::oCMobWheel:
      case Type::oCMobContainer:
      case Type::oCMobBed:
      case Type::oCMobLadder: {
        Interaction use;
        use.name=v.vob_name;
        if(v.type!=Type::oCMOB) {
          const auto& item=as<asset::VInteractiveObject>(v,p.key);
          use.target=item.target;
          use.states=item.state_count;
          use.rewind=item.rewind;
          }
        auto lock=[&](const auto& data) {
          use.key=data.key;
          use.combination=data.pick_string;
          use.locked=data.locked;
          };
        if(v.type==Type::oCMobDoor) {
          use.type=Interaction::Door;
          lock(as<asset::VDoor>(v,p.key));
          }
        if(v.type==Type::oCMobContainer) {
          use.type=Interaction::Container;
          lock(as<asset::VContainer>(v,p.key));
          }
        if(v.type==Type::oCMobBed) use.type=Interaction::Bed;
        if(v.type==Type::oCMobLadder) use.type=Interaction::Ladder;
        if(v.type==Type::oCMobSwitch || v.type==Type::oCMobWheel) use.type=Interaction::Switch;
        p.components.emplace_back(std::move(use));
        break;
        }
      case Type::zCMover:
      case Type::zCMoverController:
      case Type::zCTrigger:
      case Type::zCTriggerList:
      case Type::oCTriggerScript:
      case Type::oCTriggerChangeLevel:
      case Type::oCCSTrigger:
      case Type::zCCodeMaster:
      case Type::zCMessageFilter:
      case Type::zCTriggerWorldStart:
      case Type::zCCSCamera:
      case Type::zCPFXController:
      case Type::oCTouchDamage:
      case Type::zCEarthquake: {
        Signal s;
        s.name=v.vob_name;
        s.order=v.id;
        s.type=Signal::Adapter;
        if(const auto* t=dynamic_cast<const asset::VTrigger*>(&v)) {
          s.target=t->target;
          s.enabled=t->start_enabled;
          s.activate=t->react_to_on_trigger;
          s.touch=t->react_to_on_touch;
          s.npc=t->respond_to_npc;
          s.player=t->respond_to_pc;
          s.object=t->respond_to_object;
          s.limit=uint32_t(t->max_activation_count);
          s.delay=std::max(0.f,t->fire_delay_sec);
          s.cooldown=std::max(0.f,t->retrigger_delay_sec);
          s.untrigger=t->send_untrigger;
          }
        if(v.type==Type::zCTrigger) s.type=Signal::Relay;
        if(v.type==Type::oCTriggerChangeLevel) {
          const auto& change=as<asset::VTriggerChangeLevel>(v,p.key);
          s.type=Signal::Level;
          s.destination=change.level_name;
          s.entrance=change.start_vob;
          }
        if(v.type==Type::zCMoverController) {
          const auto& ctrl=as<asset::VMoverController>(v,p.key);
          s.type=Signal::Controller;
          s.target=ctrl.target;
          s.message=uint8_t(ctrl.message);
          s.key=ctrl.key;
          }
        if(v.type==Type::zCMover) {
          const auto& mover=as<asset::VMover>(v,p.key);
          s.type=Signal::Mover;
          if(s.limit) s.limit=UINT32_MAX;
          s.delay=s.cooldown=0;
          s.untrigger=true;
          Motion path;
          // Legacy movers with non-positive speed are stationary. Objects
          // without keys have no interpolation fields in the source archive.
          path.speed=std::max(0.f,mover.speed);
          path.hold=std::max(0.f,mover.stay_open_time_sec);
          path.behavior=uint8_t(mover.behavior);
          if(!mover.keyframes.empty()) {
            // OLDWORLD 628 stores 120. The original sampler uses a spline
            // for every non-linear value and constant speed for unknown easing.
            if(uint32_t(mover.speed_mode)<=6) path.easing=uint8_t(mover.speed_mode);
            path.curve=uint8_t(mover.lerp_mode!=asset::MoverLerpType::LINEAR);
            }
          path.orient=mover.auto_rotate;
          for(const auto& frame:mover.keyframes)
            path.frames.push_back({frame.position,frame.rotation});
          p.components.emplace_back(std::move(path));
          }
        p.components.emplace_back(std::move(s));
        break;
        }
      case Type::zCVob:
      case Type::zCVobStair:
      case Type::zCVobAnimate: {
        if(p.components.empty() && v.visual && !v.visual->name.empty()) {
          Model model{v.visual->name};
          if(v.visual->type==asset::VisualType::MESH || v.visual->type==asset::VisualType::MULTI_RESOLUTION_MESH) {
            if(v.show_visual) {
              model.wind=uint8_t(v.anim_mode);
              model.strength=v.anim_strength;
              if(v.cd_dynamic && !(model.wind && model.strength>0))
                p.components.emplace_back(Collision{model.asset});
              p.components.emplace_back(std::move(model));
              }
            }
          else if(v.visual->type==asset::VisualType::DECAL && v.sprite_camera_facing_mode==asset::SpriteAlignment::NONE) {
            const auto* d=dynamic_cast<const asset::VisualDecal*>(v.visual.get());
            if(!d) throw std::runtime_error(p.key.path+": invalid decal");
            model.decal=true;
            model.width=d->dimension.x;
            model.height=d->dimension.y;
            model.offsetX=d->offset.x;
            model.offsetY=d->offset.y;
            model.fps=d->texture_anim_fps;
            model.alpha=uint8_t(d->alpha_func);
            model.weight=d->alpha_weight;
            model.twoSided=d->two_sided;
            model.ignoreDaylight=d->ignore_daylight;
            p.components.emplace_back(std::move(model));
            }
          }
        if(p.components.empty() && scope==EntityScope::CompleteScene)
          throw std::runtime_error(p.key.path+": unsupported static visual");
        break;
        }
      case Type::zCVobStartpoint:
      case Type::zCVobSpot:
      case Type::oCZoneMusic:
      case Type::oCZoneMusicDefault:
      case Type::zCVobLight:
      case Type::zCVobSound:
      case Type::zCVobSoundDaytime:
        break;
      case Type::UNKNOWN:
        throw std::runtime_error(p.key.path+": unknown placement type");
      default:
        if(scope==EntityScope::CompleteScene)
          throw std::runtime_error(p.key.path+": unsupported placement type "+std::to_string(int(v.type))+" "+v.vob_name);
      }
    const size_t before=out.size();
    for(const auto& child:v.children) {
      if(!child) throw std::runtime_error(p.key.path+": null child");
      visit(*child,p.key);
      }
    if(!p.components.empty() || out.size()!=before)
      out.push_back(std::move(p));
    }
  };
}

std::vector<WorldEntities::Placement> importEntities(const WorldData::Source& data, EntityScope scope) {
  Import builder{data.source.world,scope,{},{}};
  for(const auto& v:data.vobs) {
    if(!v) throw std::runtime_error(data.source.world+": null placement");
    builder.visit(*v,{});
    }
  return std::move(builder.out);
  }

} // namespace BaseImport

namespace WorldData {
using namespace WorldEntities;
namespace {
Role roleOf(asset::VirtualObjectType type) {
  using Type=asset::VirtualObjectType;
  switch(type) {
    case Type::zCVob: return Role::Model;
    case Type::zCVobLevelCompo: return Role::Anchor;
    case Type::oCItem: return Role::Pickup;
    case Type::oCNpc: return Role::Anchor;
    case Type::zCMoverController: return Role::Control;
    case Type::zCVobScreenFX: return Role::Anchor;
    case Type::zCVobStair: return Role::Scenery;
    case Type::zCPFXController: return Role::Emitter;
    case Type::zCVobAnimate: return Role::Scenery;
    case Type::zCVobLensFlare: return Role::Anchor;
    case Type::zCVobLight: return Role::Light;
    case Type::zCVobSpot: return Role::Point;
    case Type::zCVobStartpoint: return Role::Point;
    case Type::zCMessageFilter: return Role::Filter;
    case Type::zCCodeMaster: return Role::Sequence;
    case Type::zCTriggerWorldStart: return Role::StartEvent;
    case Type::zCCSCamera: return Role::Camera;
    case Type::zCCamTrj_KeyFrame: return Role::Anchor;
    case Type::oCTouchDamage: return Role::Damage;
    case Type::zCTriggerUntouch: return Role::Anchor;
    case Type::zCEarthquake: return Role::Quake;
    case Type::oCMOB: return Role::Target;
    case Type::oCMobInter: return Role::Use;
    case Type::oCMobBed: return Role::Bed;
    case Type::oCMobFire: return Role::Hearth;
    case Type::oCMobLadder: return Role::Ladder;
    case Type::oCMobSwitch: return Role::Switch;
    case Type::oCMobWheel: return Role::Switch;
    case Type::oCMobContainer: return Role::Container;
    case Type::oCMobDoor: return Role::Door;
    case Type::zCTrigger: return Role::Relay;
    case Type::zCTriggerList: return Role::Batch;
    case Type::oCTriggerScript: return Role::Script;
    case Type::oCTriggerChangeLevel: return Role::Level;
    case Type::oCCSTrigger: return Role::Anchor;
    case Type::zCMover: return Role::Platform;
    case Type::zCVobSound: return Role::Sound;
    case Type::zCVobSoundDaytime: return Role::Sound;
    case Type::oCZoneMusic: return Role::Music;
    case Type::oCZoneMusicDefault: return Role::Music;
    case Type::zCZoneZFog: return Role::Anchor;
    case Type::zCZoneZFogDefault: return Role::Anchor;
    case Type::zCZoneVobFarPlane: return Role::Anchor;
    case Type::zCZoneVobFarPlaneDefault: return Role::Anchor;
    default: throw std::runtime_error("Unmapped source object "+std::to_string(int(type)));
    }
  }
}

void compileScene(Source& data) {
  auto visit=[&](auto& self,const asset::VirtualObject& v,uint32_t parent) -> void {
    const auto index=uint32_t(data.scene.size());
    auto& p=*data.scene.emplace_back(std::make_shared<SceneEntry>());
    p.placement=Key::placed(data.source.world,"base_gothic",std::to_string(v.id));
    p.role=roleOf(v.type);
    p.parent=parent;
    p.handle=index;
    p.name=v.vob_name;
    p.position=v.position;
    p.rotation=v.rotation;
    p.bounds=v.bbox;
    p.visual=v.visual;
    p.visible=v.show_visual;
    p.solid=v.cd_dynamic;
    p.fixed=v.cd_static;
    p.wind=v.anim_mode;
    p.strength=v.anim_strength;
    p.facing=v.sprite_camera_facing_mode;
    p.bias=v.bias;
    if((p.role==Role::Model || p.role==Role::Scenery) && v.visual && !v.visual->name.empty() &&
       (v.visual->type==asset::VisualType::PARTICLE_EFFECT ||
        (v.visual->type==asset::VisualType::DECAL && p.facing!=asset::SpriteAlignment::NONE)))
      p.role=Role::Effect;
    if(p.role==Role::Light)
      p.lamp=std::make_shared<asset::LightPreset>(dynamic_cast<const asset::VLight&>(v));
    if(p.interactive()) {
      p.use=std::make_shared<UseDetails>();
      auto& use=*p.use;
      auto& focus=dynamic_cast<const asset::VMovableObject&>(v);
      use.focus=focus.name;
      use.overrideFocus=focus.focus_override;
      use.owner=focus.owner;
      use.guild=focus.owner_guild;
      if(auto* i=dynamic_cast<const asset::VInteractiveObject*>(&v)) {
        use.item=i->item;
        use.condition=i->condition_function;
        use.onState=i->on_state_change_function;
        use.states=i->state_count;
        }
      if(auto* i=dynamic_cast<const asset::VFire*>(&v)) {
        use.socket=i->slot;
        use.group=i->vob_tree;
        }
      if(auto* i=dynamic_cast<const asset::VContainer*>(&v)) use.contents=i->contents;
      }
    if(p.role>=Role::Control) {
      p.action=std::make_shared<Action>();
      auto& a=*p.action;
      if(auto* i=dynamic_cast<const asset::VCodeMaster*>(&v)) {
        a.inputs=i->slaves;
        a.target=i->target;
        a.failure=i->failure_target;
        a.ordered=i->ordered;
        a.failFirst=i->first_false_is_failure;
        a.cancel=i->untriggered_cancels;
        }
      if(auto* i=dynamic_cast<const asset::VMessageFilter*>(&v)) {
        a.target=i->target;
        a.activate=i->on_trigger;
        a.deactivate=i->on_untrigger;
        }
      if(auto* i=dynamic_cast<const asset::VTriggerList*>(&v)) {
        for(auto& t:i->targets) a.targets.push_back({t.name,t.delay});
        a.mode=i->mode;
        }
      if(auto* i=dynamic_cast<const asset::VTriggerScript*>(&v)) a.function=i->function;
      if(auto* i=dynamic_cast<const asset::VTriggerWorldStart*>(&v)) {
        a.once=i->fire_once;
        a.target=i->target;
        }
      if(auto* i=dynamic_cast<const asset::VMover*>(&v)) {
        a.openStart=i->sfx_open_start;
        a.openEnd=i->sfx_open_end;
        a.closeStart=i->sfx_close_start;
        a.closeEnd=i->sfx_close_end;
        a.moving=i->sfx_transitioning;
        }
      }
    for(const auto& child:v.children) self(self,*child,index);
    };
  for(const auto& root:data.vobs) visit(visit,*root,NoParent);
  }

std::optional<WorldEntities::Component> sceneComponent(const asset::VirtualObject& v) {
  using namespace WorldEntities;
  using Type=asset::VirtualObjectType;
  switch(v.type) {
    case Type::zCVobStartpoint:
    case Type::zCVobSpot:
      return Start{v.vob_name,v.type==Type::zCVobSpot};
    case Type::oCZoneMusic:
    case Type::oCZoneMusicDefault:
      return Music{v.vob_name,v.type==Type::oCZoneMusicDefault};
    case Type::zCVobLight: {
      const auto& l=dynamic_cast<const asset::VLight&>(v);
      Light light;
      light.name=v.vob_name;
      light.preset=l.preset;
      light.flare=l.lensflare_fx;
      light.cookie=l.cookie;
      light.color=l.color;
      light.range=l.range;
      light.cone=l.cone_angle;
      light.type=uint8_t(l.light_type);
      light.quality=uint8_t(l.quality);
      light.stationary=l.is_static;
      light.enabled=l.on;
      light.movable=l.can_move;
      light.rangeScale=l.range_animation_scale;
      light.colors=l.color_animation_list;
      light.rangeFps=l.range_animation_fps;
      light.colorFps=l.color_animation_fps;
      light.smoothRange=l.range_animation_smooth;
      light.smoothColor=l.color_animation_smooth;
      return light;
      }
    case Type::zCVobSound:
    case Type::zCVobSoundDaytime: {
      const auto& s=dynamic_cast<const asset::VSound&>(v);
      Sound sound;
      sound.name=v.vob_name;
      sound.clip=s.sound_name;
      sound.radius=s.radius;
      sound.volume=s.volume;
      sound.delay=s.random_delay;
      sound.variation=s.random_delay_var;
      sound.cone=s.cone_angle;
      sound.mode=uint8_t(s.mode);
      sound.volumeType=uint8_t(s.volume_type);
      sound.enabled=s.initially_playing;
      sound.ambient=s.ambient3d;
      sound.obstruction=s.obstruction;
      if(v.type==Type::zCVobSoundDaytime) {
        const auto& day=dynamic_cast<const asset::VSoundDaytime&>(v);
        sound.startHour=day.start_time;
        sound.endHour=day.end_time;
        sound.alternate=day.sound_name2;
        }
      return sound;
      }
    case Type::zCVob:
    case Type::zCVobStair:
    case Type::zCVobAnimate: {
      if(!v.visual || v.visual->name.empty()) return {};
      Particle part;
      part.visual=v.visual->name;
      if(v.visual->type==asset::VisualType::DECAL && v.sprite_camera_facing_mode!=asset::SpriteAlignment::NONE) {
        const auto* d=dynamic_cast<const asset::VisualDecal*>(v.visual.get());
        if(!d) throw std::runtime_error(v.vob_name+": invalid billboard");
        part.facing=uint8_t(v.sprite_camera_facing_mode);
        part.bias=v.bias;
        auto& model=part.sprite;
        model.asset=part.visual;
        model.decal=true;
        model.width=d->dimension.x;
        model.height=d->dimension.y;
        model.offsetX=d->offset.x;
        model.offsetY=d->offset.y;
        model.fps=d->texture_anim_fps;
        model.alpha=uint8_t(d->alpha_func);
        model.weight=d->alpha_weight;
        model.twoSided=d->two_sided;
        model.ignoreDaylight=d->ignore_daylight;
        }
      else if(v.visual->type!=asset::VisualType::PARTICLE_EFFECT) return {};
      return part;
      }
    case Type::zCPFXController: {
      const auto& ctrl=dynamic_cast<const asset::VParticleEffectController&>(v);
      Particle part;
      part.controlled=true;
      part.name=v.vob_name;
      if(ctrl.visual) part.visual=ctrl.visual->name;
      part.effect=ctrl.pfx_name;
      part.running=ctrl.initially_running;
      part.killWhenDone=ctrl.kill_when_done;
      return part;
      }
    case Type::oCTouchDamage: {
      const auto& d=dynamic_cast<const asset::VTouchDamage&>(v);
      return Damage{v.vob_name,d.damage,d.repeat_delay_sec,d.barrier,d.blunt,d.edge,d.fire,d.fly,d.magic,d.point,d.fall};
      }
    case Type::zCCSCamera: {
      const auto& cam=dynamic_cast<const asset::VCutsceneCamera&>(v);
      const auto& settings=cam.settings;
      if(settings.trajectory_for!=asset::CameraCoordinateReference::WORLD ||
         settings.target_trajectory_for!=asset::CameraCoordinateReference::WORLD)
        throw std::runtime_error(v.vob_name+": scene camera must use world coordinates");
      SceneCamera track;
      track.name=v.vob_name;
      track.duration=settings.total_duration;
      track.delay=settings.auto_untrigger_last_delay;
      track.movable=settings.auto_player_movable;
      track.untrigger=settings.auto_untrigger_last;
      auto copy=[&](auto& frames,const auto& keys) {
        for(const auto& frame:keys) {
          if(!frame) throw std::runtime_error(v.vob_name+": missing camera frame");
          const auto& key=frame->key;
          const auto& p=key.original_pose[3];
          frames.push_back({{p[0],p[1],p[2]},key.time,uint8_t(key.motion_type)});
          }
        };
      copy(track.positions,cam.trajectory_frames);
      copy(track.targets,cam.target_frames);
      return track;
      }
    default: return {};
    }
  }

} // namespace WorldData
