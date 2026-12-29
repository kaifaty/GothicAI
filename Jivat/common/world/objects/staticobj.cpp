#include "staticobj.h"

#include <Tempest/Log>

#include "graphics/worldview.h"
#include "physics/dynamicworld.h"
#include "world/world.h"
#include "world/movablevobs.h"
#include "world/staticobjects.h"
#include "world/voblayer.h"
#include "settings.h"
#include "utils/string_frm.h"

using namespace Tempest;

StaticObj::StaticObj(const WorldEntities::SceneEntry* parent, World& world, const WorldEntities::SceneEntry& vob, Flags flags)
  : PlacedObject(parent, world, vob, flags) {
  const auto* rule = MovableVobs::classify(vob);
  auto* parts=world.staticObjects();
  const auto* object=parts && rule==nullptr && (flags & Flags::Static) ? parts->resolve(vob) : nullptr;
  if(object) {
    auto* stream=world.view() ? world.streamComponents() : nullptr;
    staticBody=parts->place(*object,*world.physic(),transform(),stream);
    if(world.view())
      visual.setComponent(*world.view(),object->first,*object->second.model,transform(),stream);
    }
  else {
    visual.setVisual(vob,world,(flags & Flags::Static),rule==nullptr);
    visual.setObjMatrix(transform());
    }

  scheme = vob.visual->name;

  if(rule!=nullptr && visual.protoMesh()!=nullptr) {
    auto& physics = *world.physic();
    physics.setMovableVobsEnabled(Settings::physicsFlags().movableVobs);
    auto key=vob.placement.path;
    movable = physics.addMovableVob(*visual.protoMesh(),scheme,transform(),rule->massMultiplier,
                                   rule->blocksWalking,rule->className,vob.solid,vob.handle,std::move(key));
    if(!movable.isEmpty()) {
      movable.setTransformCallback([this](const Matrix4x4& matrix) { setPhysicsTransform(matrix); });
      visual.setupFracture(world,movable);
      } else {
      // An invalid hull must preserve the original collision and rendering.
      visual.setVisual(vob,world,(flags & Flags::Static));
      visual.setObjMatrix(transform());
      }
    }
  if(VobLayer::isAdded(vob))
    visual.setRootSlope(VobLayer::rootSlope(vob));
  // the picture of a flame inside a house goes out with the lamps at it (graphics/houselamps.h)
  if((flags & Flags::Static)!=Flags::None && world.view()!=nullptr && vob.visual->type==asset::VisualType::DECAL &&
     scheme.find("FIRE")==0) {
    world.view()->houseLamps().adoptFlame(this, position(), [this](bool show) {
      flameOut = !show;
      visual.setRenderMatrix(visualMatrix());
      });
    }
  // Compound aquatic flora vobs are replaced by world-space deconflicted single-species instances (graphics/aquaticfield.h).
  if((flags & Flags::Static)!=Flags::None && world.view()!=nullptr &&
     (vob.visual->type==asset::VisualType::MESH || vob.visual->type==asset::VisualType::MULTI_RESOLUTION_MESH)) {
    auto& af = world.view()->aquaticField();
    if(AquaticField::classifyHabitat(scheme)!=AquaticField::HabitatKind::None) {
      af.adoptHabitat(this, scheme, transform(), [this](bool show) {
        aquaticSuppressed = !show;
        visual.setRenderMatrix(visualMatrix());
        });
      } else if(AquaticField::isDuckweedVisual(scheme)) {
      af.adoptDuckweed(this, scheme, position(), [this](bool overrideY, float worldY) {
        duckweedSeatValid = overrideY;
        duckweedSeatY     = worldY;
        visual.setRenderMatrix(visualMatrix());
        });
      } else if(AquaticField::classifyObstacleRadius(scheme)>0.f) {
      af.addObstacle(this, scheme, position());
      }
    auto& ff = world.view()->forestField();
    if(!vob.fixed && ForestField::classifyHabitat(scheme)!=ForestField::HabitatKind::None) {
      ff.adoptHabitat(this, scheme, transform(), [this](bool show) {
        forestSuppressed = !show;
        visual.setRenderMatrix(visualMatrix());
        });
      } else if(ForestField::classifyObstacleRadius(scheme)>0.f) {
      ff.addObstacle(this, scheme, position());
      }
    }
  }

StaticObj::~StaticObj() {
  if(world.view()!=nullptr) {
    world.view()->houseLamps().dropFlame(this);
    world.view()->aquaticField().dropHabitat(this);
    world.view()->aquaticField().dropDuckweed(this);
    world.view()->aquaticField().dropObstacle(this);
    world.view()->forestField().dropHabitat(this);
    world.view()->forestField().dropObstacle(this);
    }
  }

// a flame that is out or a compound aquatic/forest vob replaced by AquaticField/ForestField is drawn nowhere: far under the world
Matrix4x4 StaticObj::visualMatrix() const {
  auto m = transform();
  if(flameOut || aquaticSuppressed || forestSuppressed)
    m.set(3,1, m.at(3,1)-1.e6f);
  else if(duckweedSeatValid)
    m.set(3,1, duckweedSeatY);
  return m;
  }

void StaticObj::moveEvent() {
  PlacedObject::moveEvent();
  staticBody.setObjMatrix(transform());
  visual.setCollisionMatrix(transform());
  visual.setRenderMatrix(visualMatrix());
  if(!movable.isEmpty())
    movable.setObjMatrix(transform());
  }

void StaticObj::physicsMoveEvent() {
  staticBody.setObjMatrix(transform());
  visual.setCollisionMatrix(transform());
  visual.setRenderMatrix(visualMatrix());
  // Clamped or disabled child props keep their source collision as they follow
  // a parent; an independent dynamic body is excluded by PlacedObject's propagation.
  movable.setAttachmentMatrix(transform());
  }

bool StaticObj::hasDynamicBody() const {
  return movable.mass()>0.f;
  }

void StaticObj::fillAttachmentSnapshot(AttachmentSnapshot& out) const {
  PlacedObject::fillAttachmentSnapshot(out);
  out.visual = scheme;
  out.hasRenderedPosition = visual.renderPosition(out.renderedPosition);
  }

void StaticObj::collectMobStateReceivers(std::vector<Interactive*>&,
                                         std::vector<StaticObj*>& animatedStatics) {
  if(visual.hasModel())
    animatedStatics.push_back(this);
  }

bool StaticObj::applyMobStateSelf(int32_t st) {
  string_frm name("S_S",st);
  return visual.startAnimAndGet(name,world.tickCount())!=nullptr;
  }

bool StaticObj::setMobState(std::string_view sc, int32_t st) {
  const bool ret = PlacedObject::setMobState(sc,st);

  if(scheme.find(sc)!=0)
    return ret;
  if(applyMobStateSelf(st)) {
    // state = st;
    return ret;
    }
  return false;
  }
