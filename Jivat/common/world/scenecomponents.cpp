#include "world/objects/fireplace.h"
#include "world/objects/interactive.h"
#include "world/objects/staticobj.h"
#include "world/triggers/movetrigger.h"
#include "world/triggers/movercontroler.h"
#include "world/triggers/codemaster.h"
#include "world/triggers/triggerlist.h"
#include "world/triggers/triggerscript.h"
#include "world/triggers/triggerworldstart.h"
#include "world/triggers/zonetrigger.h"
#include "world/triggers/messagefilter.h"
#include "world/triggers/trigger.h"
#include "scenecomponents.h"

#include "loadprobe.h"
#include "world.h"
#include "worlddata.h"
#include "staticobjects.h"
#include "entitysimulation.h"
#include "voblayer.h"
#include "game/serialize.h"
#include "graphics/objvisual.h"
#include "physics/dynamicworld.h"
#include "physics/physicmesh.h"
#include "resources.h"
#include "graphics/voblight.h"
#include "graphics/worldview.h"
#include "modkit/contentregistry.h"
#include "triggers/cscamera.h"
#include "triggers/earthquake.h"
#include "triggers/pfxcontroller.h"
#include "triggers/touchdamage.h"

#include <cmath>

using namespace Tempest;

namespace {
using namespace WorldEntities;

Matrix4x4 matrix(const asset::Vec3& p,const asset::Mat3& r) {
  return Matrix4x4(r[0].x,r[1].x,r[2].x,p.x,
                   r[0].y,r[1].y,r[2].y,p.y,
                   r[0].z,r[1].z,r[2].z,p.z,
                   0,0,0,1);
  }

Vec3 position(const Matrix4x4& m) { return {m[3][0],m[3][1],m[3][2]}; }

bool active(const Light& l) {
  if(!l.stationary) return l.enabled;
  return l.preset!="NW_STANDART_DARKBLUE" && l.preset!="DEFAULTLIGHT_DARKBLUE" &&
         l.preset!="INROOM_DARKBLUE" && !l.preset.starts_with("AMBIENCE_") &&
         l.preset!="SCHMUTZ" && l.range<=3000.f;
  }

asset::LightPreset preset(const Light& l) {
  asset::LightPreset p;
  p.preset=l.preset;
  p.light_type=asset::LightType(l.type);
  p.range=l.range;
  p.color=l.color;
  p.cone_angle=l.cone;
  p.is_static=l.stationary;
  p.quality=asset::LightQuality(l.quality);
  p.lensflare_fx=l.flare;
  p.on=l.enabled;
  p.range_animation_scale=l.rangeScale;
  p.range_animation_fps=l.rangeFps;
  p.range_animation_smooth=l.smoothRange;
  p.color_animation_list=l.colors;
  p.color_animation_fps=l.colorFps;
  p.color_animation_smooth=l.smoothColor;
  p.can_move=l.movable;
  p.cookie=l.cookie;
  return p;
  }

}

void SceneComponents::Effect::update(const Matrix4x4& m) {
  transform=m;
  if(auto* light=std::get_if<LightGroup::Light>(&handle)) {
    light->setPosition(position(m)+offset);
    light->setYaw(std::atan2(m[0][2],m[0][0]));
    }
  else if(auto* emitter=std::get_if<std::unique_ptr<PfxEmitter>>(&handle)) {
    auto pose=m;
    if(hidden) pose.set(3,1,pose.at(3,1)-1.e6f);
    (*emitter)->setObjMatrix(pose);
    }
  else if(auto* receiver=std::get_if<SignalReceiver*>(&handle))
    (*receiver)->move(m);
  }

struct SceneComponents::Object {
  ObjVisual visual;
  PhysicMesh fixed;
  DynamicWorld::Item body;
  };

SceneComponents::SceneComponents(World& owner):world(owner) {}

SceneComponents::~SceneComponents() {
  if(auto* view=world.view())
    for(auto& effect:effects) {
      if(auto* light=std::get_if<LightGroup::Light>(&effect.handle))
        view->houseLamps().drop(*light);
      else if(effect.visual.starts_with("FIRE"))
        view->houseLamps().dropFlame(&effect);
      }
  }

void SceneComponents::addPackagePlacements() {
  const auto installRegion=[this](const std::string& name,const Vec3& shift) {
    for(auto& [key,def]:WorldEntities::packagePlacements(world.contentRegistry(),name)) {
      const auto& row=*def;
      WorldEntities::Placement p;
      p.key=std::move(key);
      p.world.position={row.pos->x+shift.x,row.pos->y+shift.y,row.pos->z+shift.z};
      const auto angle=row.yaw*float(3.14159265358979323846/180.);
      auto& r=p.world.rotation;
      r[0][0]=r[2][2]=std::cos(angle);
      r[2][0]=std::sin(angle);
      r[0][2]=-r[2][0];
      if(!row.model.empty()) p.components.emplace_back(WorldEntities::Model{row.model});
      if(!row.collision.empty()) p.components.emplace_back(WorldEntities::Collision{row.collision,row.massKg});
      add(p);
      }
    };
  installRegion(world.components().activeWorld(),{});
  if(world.hasJoinedPass()) {
    // The placement key stays in its source world. Only the pose changes frame.
    const auto& home=*WorldRegions::find(world.name());
    const auto& other=WorldRegions::neighbour(home);
    installRegion(std::string(other.world),other.origin-home.origin);
    if(world.hasJoinedAddon()) {
      const auto& addon=world.regionLayout()->addonFrame();
      installRegion(std::string(addon.world),addon.origin-home.origin);
      }
    }
  }

void SceneComponents::add(const WorldEntities::Placement& p) {
  const auto pose=matrix(p.world.position,p.world.rotation);
  auto [it,inserted]=objects.try_emplace(p.key);
  if(!inserted) throw std::runtime_error(p.key.path+": duplicate scene placement");
  const auto& key=it->first;
  auto& obj=it->second;
  for(const auto& part:p.components) {
    if(const auto* model=std::get_if<WorldEntities::Model>(&part)) {
      if(!world.view()) continue;
      if(!obj) obj=std::make_unique<Object>();
      auto visual=*model;
      if(visual.asset.find('.')==std::string::npos) visual.asset+=".3DS";
      obj->visual.setComponent(*world.view(),key,visual,pose);
      }
    else if(const auto* shape=std::get_if<WorldEntities::Collision>(&part)) {
      if(!obj) obj=std::make_unique<Object>();
      auto asset=shape->asset;
      if(asset.find('.')==std::string::npos) asset+=".3DS";
      const auto* mesh=Resources::loadMesh(asset);
      if(!mesh) throw std::runtime_error(key.path+": missing collision "+shape->asset);
      if(shape->massKg>0) {
        obj->body=world.physic()->addMovableVob(*mesh,asset,pose,1.f,true,"entity",true,UINT32_MAX,key.path,shape->massKg);
        if(obj->body.isEmpty()) throw std::runtime_error(key.path+": invalid dynamic collision "+asset);
        if(world.view()) obj->body.setTransformCallback([o=obj.get()](const Matrix4x4& m){ o->visual.setRenderMatrix(m); });
        }
      else {
        obj->fixed=PhysicMesh(*mesh,*world.physic(),false,pose);
        if(obj->fixed.isEmpty()) throw std::runtime_error(key.path+": empty collision "+asset);
        }
      }
    else place(part,pose,p.bounds,key,nullptr,PlacedObject::Static,nullptr,nullptr);
    }
  }

void SceneComponents::install(std::span<const std::shared_ptr<SceneEntry>> rows,PlacedObject::Flags flags,
                              std::vector<std::unique_ptr<PlacedObject>>& out) {
  struct Binding {
    uint32_t owner=NoParent;
    PlacedObject* object=nullptr;
    PlacedObject::Flags flags {};
    bool fire=false;
    };
  std::vector<Binding> links(rows.size());
  std::vector<uint32_t> pending;
  auto install=[&](uint32_t i) {
    auto& link=links[i];
    const auto& row=*rows[i];
    auto* parent=link.owner==NoParent ? nullptr : rows[link.owner].get();
    auto* direct=row.parent==NoParent ? nullptr : rows[row.parent].get();
    const auto pose=matrix(row.position,row.rotation);
    const auto& key=row.placement;
    auto bind=[&](auto object) {
      link.object=object.get();
      out.push_back(std::move(object));
      };
    auto make=[&]<class T>() {
      bind(std::make_unique<T>(parent,world,row,link.flags));
      };
    if(row.interactive()) {
      if(row.role==Role::Hearth) make.template operator()<FirePlace>();
      else make.template operator()<Interactive>();
      return;
      }
    switch(row.role) {
      case Role::Anchor: return;
      case Role::Model: case Role::Scenery:
        if(!row.visual) throw std::runtime_error(key.path+": missing model descriptor");
        return make.template operator()<StaticObj>();
      case Role::Platform: return make.template operator()<MoveTrigger>();
      case Role::Sequence: return make.template operator()<CodeMaster>();
      case Role::Batch: return make.template operator()<TriggerList>();
      case Role::Script: return make.template operator()<TriggerScript>();
      case Role::StartEvent: return make.template operator()<TriggerWorldStart>();
      case Role::Level: return make.template operator()<ZoneTrigger>();
      case Role::Relay: return make.template operator()<Trigger>();
      case Role::Filter: return make.template operator()<MessageFilter>();
      case Role::Control: return make.template operator()<MoverControler>();
      case Role::Sound:
        if(!world.sound()->streamSources()) break;
        world.components().registerSound(key,{row.position,row.rotation});
        return;
      case Role::Pickup: {
        auto* parts=world.staticObjects();
        if(!parts) throw std::runtime_error(key.path+": missing pickup table");
        if(const auto* pickup=parts->pickup(key)) world.addItem(row,*pickup);
        if(parent) {
          auto& e=effects.emplace_back();
          e.id=row.handle;
          e.parent=direct->handle;
          e.transform=pose;
          e.local=matrix(parent->position,parent->rotation);
          e.local.inverse();
          e.local.mul(pose);
          bindings[parent->handle].push_back(&e);
          }
        return;
        }
      default: break;
      }
    std::optional<Component> component;
    if(row.role==Role::Quake) component=WorldEntities::Signal{};
    else if(row.lamp && dynamic_cast<const WorldEntities::LampExtra*>(&row)) {
      const auto& lamp=row.lamp;
      Light light;
      light.enabled=lamp->on;
      light.stationary=lamp->is_static;
      light.range=lamp->range;
      light.preset=lamp->preset;
      component=std::move(light);
      }
    else if(VobLayer::isAdded(row) && row.role==Role::Effect) {
      Particle fx;
      if(row.visual) fx.visual=row.visual->name;
      component=std::move(fx);
      }
    else if(auto* table=world.staticObjects()) component=table->takeScene(key,row.visual.get());
    if(!component) throw std::runtime_error(key.path+": missing scene component");
    if((link.flags&PlacedObject::Neighbour)!=PlacedObject::None) {
      if(auto* sound=std::get_if<WorldEntities::Sound>(&*component)) sound->name=row.name;
      if(auto* camera=std::get_if<WorldEntities::SceneCamera>(&*component)) {
        const auto& home=*WorldRegions::find(world.name());
        const auto& region=(link.flags&PlacedObject::Addon)!=PlacedObject::None ? world.regionLayout()->addonFrame() : WorldRegions::neighbour(home);
        const auto shift=region.origin-home.origin;
        for(auto* track:{&camera->positions,&camera->targets})
          for(auto& frame:*track) {
            frame.position.x+=shift.x;
            frame.position.y+=shift.y;
            frame.position.z+=shift.z;
            }
        }
      }
    place(*component,pose,row.bounds,key,parent,link.flags,&row,direct,link.fire);
    };

  // Points, sounds and pickups are registered on entry. Rendering and event
  // subscriptions are registered on exit, after any attached components.
  auto finish=[&] {
    auto i=pending.back();
    pending.pop_back();
    auto role=rows[i]->role;
    if(role!=Role::Point && role!=Role::Music && role!=Role::Sound && role!=Role::Pickup)
      install(i);
    };
  for(uint32_t i=0;i<rows.size();++i) {
    const auto& row=*rows[i];
    while(!pending.empty() && pending.back()!=row.parent) finish();
    auto& link=links[i];
    link.flags=flags;
    if(row.parent!=NoParent) {
      if(pending.empty()) throw std::runtime_error(row.placement.path+": invalid registration order");
      auto& p=links[row.parent];
      if(row.visual && row.visual->type==asset::VisualType::PARTICLE_EFFECT) p.fire=true;
      link.flags=p.flags;
      const auto role=rows[row.parent]->role;
      link.owner=role==Role::Model || role==Role::Scenery || role>=Role::Target ? row.parent : p.owner;
      }
    if(row.role==Role::Emitter || row.role==Role::Camera || row.role==Role::Damage ||
       row.role==Role::Quake || row.role>=Role::Control) link.flags=link.flags & ~PlacedObject::Static;
    pending.push_back(i);
    if(row.role==Role::Point || row.role==Role::Music || row.role==Role::Sound || row.role==Role::Pickup)
      install(i);
    }
  while(!pending.empty()) finish();
  // Only live transform dependents survive the installation pass.
  for(const auto& link:links) {
    if(!link.object || link.owner==NoParent) continue;
    link.object->parent=links[link.owner].object;
    // A movable parent publishes its initial pose synchronously in its
    // constructor, before these bindings exist. Catch up in parent-first order.
    if(link.object->parent->hasPhysicsTransform() && !link.object->hasDynamicBody()) {
      auto pose=link.object->parent->transform();
      pose.mul(link.object->local);
      link.object->setPhysicsTransform(pose);
      }
    for(auto at=link.owner;at!=NoParent;at=links[at].owner)
      followers[links[at].object].push_back(link.object);
    }
  }

void SceneComponents::place(const WorldEntities::Component& component,const Matrix4x4& transform,
                            const asset::Aabb& bounds,const WorldEntities::Key& key,const SceneEntry* parent,PlacedObject::Flags flags,
                            const WorldEntities::SceneEntry* source,const WorldEntities::SceneEntry* sourceParent,bool fire) {
  const auto pos=position(transform);
  if(const auto* point=std::get_if<WorldEntities::Start>(&component)) {
    const Vec3 direction(transform[2][0],transform[2][1],transform[2][2]);
    if(point->freePoint) world.addFreePoint(pos,direction,point->name);
    else world.addStartPoint(pos,direction,point->name);
    return;
    }
  if(const auto* music=std::get_if<WorldEntities::Music>(&component)) {
    world.sound()->addZone(*music,bounds);
    return;
    }
  if(const auto* sound=std::get_if<WorldEntities::Sound>(&component)) {
    world.sound()->addSound(*sound,pos);
    return;
    }

  auto& e=effects.emplace_back();
  e.key=key;
  if(source) e.id=source->handle;
  if(sourceParent) e.parent=sourceParent->handle;
  if(parent) {
    e.local=matrix(parent->position,parent->rotation);
    e.local.inverse();
    e.local.mul(transform);
    bindings[parent->handle].push_back(&e);
    }
  const bool fixed=(flags&PlacedObject::Static)!=PlacedObject::None;
  if(const auto* spec=std::get_if<WorldEntities::Light>(&component)) {
    const auto* extra=dynamic_cast<const WorldEntities::LampExtra*>(source);
    const auto p=extra && source->lamp ? *source->lamp : preset(*spec);
    auto& light=e.handle.emplace<LightGroup::Light>(world.addLight(p));
    static const WorldEntities::LampExtra defaults;
    const auto& lamp=extra ? *extra : defaults;
    e.offset={lamp.offsetCm[0],lamp.offsetCm[1],lamp.offsetCm[2]};
    light.configureLamp(p,lamp,fire);
    e.update(transform);
    if(sourceParent) {
      auto local=matrix(sourceParent->position,sourceParent->rotation);
      local.inverse();
      local.mul(transform);
      const float dy=-(local.at(3,1)+e.offset.y);
      if(dy>15 && dy<140) light.setVolOffsetY(dy);
      }
    if(!active(*spec)) light.setEnabled(false);
    if(fixed && light.isEnabled() && world.view())
      world.view()->houseLamps().adopt(light,pos+e.offset,e.id,fire);
    return;
    }
  const auto* part=std::get_if<WorldEntities::Particle>(&component);
  if(part && !part->controlled) {
    e.visual=part->visual;
    auto& fx=e.handle.emplace<std::unique_ptr<PfxEmitter>>();
    if(part->facing) {
      const auto& m=part->sprite;
      asset::VisualDecal d;
      d.name=m.asset;
      d.dimension={m.width,m.height};
      d.offset={m.offsetX,m.offsetY};
      d.texture_anim_fps=m.fps;
      d.alpha_func=asset::AlphaFunction(m.alpha);
      d.alpha_weight=m.weight;
      d.two_sided=m.twoSided;
      d.ignore_daylight=m.ignoreDaylight;
      fx=std::make_unique<PfxEmitter>(world,d,asset::SpriteAlignment(part->facing),part->bias);
      }
    else fx=std::make_unique<PfxEmitter>(world,e.visual,source ? VobLayer::flicker(*source) : nullptr);
    fx->setActive(true);
    fx->setLooped(true);
    e.update(transform);
    if(fixed && part->facing && world.view() && e.visual.starts_with("FIRE"))
      world.view()->houseLamps().adoptFlame(&e,pos,[&e](bool show) {
        e.hidden=!show;
        e.update(e.transform);
        });
    return;
    }

  if(!source) throw std::runtime_error(key.path+": unsupported standalone component");
  SignalReceiver::Placement placement{world,world.mechanism(*source),bounds,pos,source->name,
                                      (flags&PlacedObject::Neighbour)!=PlacedObject::None,
                                      (flags&PlacedObject::Addon)!=PlacedObject::None};
  std::unique_ptr<SignalReceiver> target;
  if(const auto* cam=std::get_if<WorldEntities::SceneCamera>(&component))
    target=std::make_unique<CsCamera>(placement,*cam);
  else if(const auto* damage=std::get_if<WorldEntities::Damage>(&component))
    target=std::make_unique<TouchDamage>(placement,*damage);
  else if(part) target=std::make_unique<PfxController>(placement,*part);
  else if(source->role==Role::Quake) target=std::make_unique<Earthquake>(placement);
  else throw std::runtime_error(key.path+": unsupported scene component");
  e.handle=target.get();
  e.update(transform);
  handlers.push_back({key,std::move(target)});
  }

void SceneComponents::move(const PlacedObject& parent,bool physics) {
  updateEffects(parent);
  const auto it=followers.find(&parent);
  if(it==followers.end()) return;
  for(auto* obj:it->second) {
    if(physics && (obj->hasDynamicBody() || !obj->parent->hasPhysicsTransform())) continue;
    auto pose=obj->parent->transform();
    pose.mul(obj->local);
    if(physics) {
      obj->setPhysicsTransformValue(pose);
      obj->physicsMoveEvent();
      }
    else {
      obj->clearPhysicsTransform();
      obj->pos=pose;
      obj->moveEvent();
      if(obj->role>=Role::Target && obj->role<=Role::Ladder) world.invalidateVobIndex();
      }
    updateEffects(*obj);
    }
  }

void SceneComponents::updateEffects(const PlacedObject& parent) {
  const auto it=bindings.find(parent.handle());
  if(it==bindings.end()) return;
  for(auto* e:it->second) {
    auto m=parent.transform();
    m.mul(e->local);
    e->update(m);
    }
  }

void SceneComponents::snapshot(const PlacedObject& parent,std::vector<PlacedObject::AttachmentSnapshot>& out) const {
  parent.fillAttachmentSnapshot(out.emplace_back());
  snapshotEffects(parent,out);
  const auto it=followers.find(&parent);
  if(it==followers.end()) return;
  for(auto* obj:it->second) {
    obj->fillAttachmentSnapshot(out.emplace_back());
    snapshotEffects(*obj,out);
    }
  }

void SceneComponents::snapshotEffects(const PlacedObject& parent,std::vector<PlacedObject::AttachmentSnapshot>& out) const {
  const auto it=bindings.find(parent.handle());
  if(it==bindings.end()) return;
  for(auto* e:it->second) {
    auto& s=out.emplace_back();
    s.zenId=e->id;
    s.parentZenId=e->parent;
    s.visual=e->visual;
    s.transform=e->transform;
    if(auto* light=std::get_if<LightGroup::Light>(&e->handle)) {
      s.isLight=true;
      s.hasRenderedPosition=light->renderPosition(s.renderedPosition);
      }
    if(auto* fx=std::get_if<std::unique_ptr<PfxEmitter>>(&e->handle))
      s.hasRenderedPosition=(*fx)->renderPosition(s.renderedPosition);
    }
  }

void SceneComponents::save(Serialize& fout) const {
  for(const auto& h:handlers) {
    fout.setEntry("worlds/",fout.worldName(),"/scene/",h.key.path);
    h.receiver->save(fout);
    }
  }

void SceneComponents::load(Serialize& fin) {
  for(const auto& h:handlers) {
    if(!fin.setEntry("worlds/",fin.worldName(),"/scene/",h.key.path))
      throw std::runtime_error(h.key.path+": missing scene state");
    h.receiver->load(fin);
    }
  }
