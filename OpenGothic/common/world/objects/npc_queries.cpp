#include "npc.h"
#include "npc_ranged_internal.h"

#include "graphics/mesh/skeleton.h"
#include "settings.h"
#include "utils/dbgpainter.h"
#include "world/objects/interactive.h"
#include "world/objects/item.h"
#include "world/waypoint.h"
#include "world/world.h"

#include <Tempest/Color>
#include <Tempest/Matrix4x4>
#include <cmath>
#include <string_view>

using namespace Tempest;

World& Npc::world() {
  return owner;
  }

const World& Npc::world() const {
  return owner;
  }

Matrix4x4 Npc::transform() const {
  auto matrix = visual.transform();
  // Gameplay users of this matrix retain the exact origin. The presentation
  // correction belongs to the model, its attachments and the foot IK frame only.
  const float visualOffset=characterVisualOffset()+lieVisualYOffset;
  if(visualOffset!=0)
    matrix.set(3,1,matrix.at(3,1)-visualOffset);
  return matrix;
  }

Vec3 Npc::characterVisualPosition() const {
  const auto& matrix = visual.transform();
  return {matrix.at(3,0),matrix.at(3,1),matrix.at(3,2)};
  }

Vec3 Npc::cameraBone(bool isFirstPerson) const {
  if(visual.visualSkeleton()==nullptr)
    return Vec3(x, y + (isFirstPerson ? 165.f : 140.f), z);
  syncDeferredAnimation();
  const size_t head = visual.pose().findNode("BIP01 HEAD");

  Vec3 r = {};
  if(isFirstPerson && head!=size_t(-1)) {
    r = visual.mapBone(head);
    } else {
    auto mt = visual.pose().rootBone();
    mt.project(r);
    }

  return r;
  }

Matrix4x4 Npc::cameraMatrix(bool isFirstPerson) const {
  const size_t head = visual.pose().findNode("BIP01 HEAD");
  if(isFirstPerson && head!=size_t(-1)) {
    return visual.pose().bone(head);
    }
  return visual.pose().rootBone();
  }

float Npc::rotation() const {
  return walkInterval ? walkInterval->read().degrees : angle;
  }

float Npc::rotationRad() const {
  return rotation()*float(M_PI)/180.f;
  }

float Npc::rotationY() const {
  return angleY;
  }

float Npc::rotationYRad() const {
  return angleY*float(M_PI)/180.f;
  }

auto Npc::bBoxCol() const -> const Vec3* {
  if(visual.visualSkeleton()==nullptr)
    return nullptr;
  return visual.visualSkeleton()->bboxCol;
  }

auto Npc::bBox() const -> const Vec3* {
  if(visual.visualSkeleton()==nullptr)
    return nullptr;
  return visual.visualSkeleton()->bbox;
  }

Vec3 Npc::centerPosition() const {
  auto p = position();
  // p.y += 15; // seem to be off by ~15 centimeters, according to comparations vanilla testing
  p.y += visual.pose().translateY();
  return p;
  }

Vec3 Npc::collosionCenter() const {
  auto p = position();
  if(physic.hasBody() || physic.isLogical())
    p += physic.centerAsym();
  else
    p.y += visual.pose().translateY();
  return p;
  }

Npc* Npc::lookAtTarget() const {
  return currentLookAtNpc;
  }

std::string_view Npc::portalName() {
  return mvAlgo.portalName();
  }

std::string_view Npc::formerPortalName() {
  return mvAlgo.formerPortalName();
  }

float Npc::qDistTo(const Vec3 pos) const {
  auto dp = pos - centerPosition();
  return dp.quadLength();
  }

float Npc::qDistTo(const WayPoint *f) const {
  if(f==nullptr)
    return 0.f;
  return qDistTo(f->position());
  }

float Npc::qDistTo(const Npc &p) const {
  return qDistTo(p.centerPosition());
  }

float Npc::qDistTo(const Interactive &p) const {
  auto pos = p.nearestPoint(*this);
  return qDistTo(pos);
  }

float Npc::qDistTo(const Item& p) const {
  auto pos = p.midPosition();
  return qDistTo(pos);
  }

Tempest::Vec3 Npc::fightDistanceTo(const Npc& tg) const {
  //NOTE: game script decribe comabt distance as distance between BIP01
  // however, in practice, it's easier and more relieble to use rootTr
  Vec3 cen, tgCen;
  if(auto sk = visual.visualSkeleton()) {
    cen = sk->rootTr;
    transform().project(cen);
    }
  cen += position();

  if(auto sk = tg.visual.visualSkeleton()) {
    tgCen = sk->rootTr;
    transform().project(tgCen);
    }
  tgCen += tg.position();
  return (cen-tgCen);
  }

uint8_t Npc::calcAniComb() const {
  if(ranged && ranged->manualAim)
    return Pose::calcAniComb(ranged->manualPoint-position(),angle);
  if(currentTarget==nullptr)
    return 0;
  auto dpos = currentTarget->position() - position();
  return Pose::calcAniComb(dpos,angle);
  }

std::string_view Npc::displayName() const {
  return hnpc->name[0];
  }

Tempest::Vec3 Npc::displayPosition() const {
  auto p = visual.displayPosition();
  return p+position();
  }

BodyState Npc::bodyState() const {
  if(isDead())
    return BS_DEAD;
  if(isUnconscious())
    return BS_UNCONSCIOUS;
  if(isFalling())
    return BS_FALL;

  uint32_t s = visual.pose().bodyState();
  if(visual.visualSkeleton()==nullptr) {
    switch(kinematicAnim) {
      case Anim::Move:
      case Anim::MoveBack:
      case Anim::MoveL:
      case Anim::MoveR:
        s = bool(walkMode() & WalkBit::WM_Walk) ? uint32_t(BS_WALK) : uint32_t(BS_RUN);
        break;
      default:
        s = uint32_t(BS_STAND);
        break;
      }
    }
  if(const auto simple = simplifiedBodyState())
    s = uint32_t(*simple);
  if(auto i = interactive())
    s = i->stateMask();
  return BodyState(s);
  }

BodyState Npc::bodyStateMasked() const {
  BodyState bs = bodyState();
  return BodyState(bs & (BS_MAX | BS_FLAG_MASK));
  }

bool Npc::hasState(BodyState s) const {
  if(const auto simple = simplifiedBodyState()) {
    if(s==BS_STAND || s==BS_WALK || s==BS_RUN || s==BS_SNEAK)
      return s==*simple;
    }
  if(visual.pose().hasState(s))
    return true;
  if(auto i = interactive())
    return s==i->stateMask();
  return false;
  }

bool Npc::hasStateFlag(BodyState flg) const {
  if(const auto simple = simplifiedBodyState()) {
    if((*simple&(BS_FLAG_MASK|BS_MOD_MASK))==flg)
      return true;
    for(size_t i=0;i<visual.pose().logicalLayerCount();++i) {
      const auto layer = visual.pose().logicalLayer(i);
      const auto state = BodyState(layer.state&(BS_MAX|BS_FLAG_MASK));
      if(state==BS_STAND || state==BS_WALK || state==BS_RUN || state==BS_SNEAK)
        continue;
      if((layer.state&(BS_FLAG_MASK|BS_MOD_MASK))==flg)
        return true;
      }
    } else if(visual.pose().hasStateFlag(flg)) {
      return true;
      }
  if(auto i = interactive())
    return flg==(i->stateMask() & (BS_FLAG_MASK|BS_MOD_MASK));
  return false;
  }

bool Npc::spellWhirling() const {
  return aiState.traits.has(AiStateTraits::Whirling) && Settings::physicsFlags().spellPhysics && aiState.funcIni.isValid() && !isDown();
  }

bool Npc::spellFrozen() const {
  return aiState.traits.has(AiStateTraits::Frozen) && Settings::physicsFlags().spellPhysics && aiState.funcIni.isValid() && !isDown();
  }

Vec3 Npc::mapWeaponBone() const {
  syncDeferredAnimation();
  return visual.mapWeaponBone();
  }

Vec3 Npc::mapHeadBone() const {
  syncDeferredAnimation();
  return visual.mapHeadBone();
  }

Vec3 Npc::mapEyes() const {
  syncDeferredAnimation();
  return visual.mapEyes();
  }

void Npc::setBloodHit(int64_t gameMs, const Vec3& wound) {
  syncDeferredAnimation();
  auto& bb = ensureBodyBlood();
  bb.bloodHit  = gameMs;
  bb.bloodBone = size_t(-1);
  auto sk = visual.visualSkeleton();
  if(sk==nullptr)
    return;
  float best = 0;
  for(size_t i=0; i<sk->nodes.size(); ++i) {
    const float d = (visual.mapBone(i)-wound).quadLength();
    if(bb.bloodBone==size_t(-1) || d<best) {
      best         = d;
      bb.bloodBone = i;
      }
    }
  }

Vec3 Npc::bloodWound() const {
  syncDeferredAnimation();
  auto sk = visual.visualSkeleton();
  if(!bodyBlood || sk==nullptr || bodyBlood->bloodBone>=sk->nodes.size())
    return centerPosition();
  return visual.mapBone(bodyBlood->bloodBone);
  }

Vec3 Npc::mapBone(std::string_view bone) const {
  syncDeferredAnimation();
  if(auto sk = visual.visualSkeleton()) {
    size_t id = sk->findNode(bone);
    if(id!=size_t(-1))
      return visual.mapBone(id);
    }

  Vec3 ret = {};
  ret.y = physic.centerY()-y;
  return ret+position();
  }

bool Npc::isLie() const {
  return bodyStateMasked()==BS_LIE;
  }

void Npc::drawVobBox(DbgPainter& p) const {
  physic.debugDraw(p);

  p.setBrush(Tempest::Color(0,1,0));
  p.drawPoint(position());

  const auto cen = centerPosition();
  p.setBrush(Tempest::Color(0,0,1));
  p.drawPoint(cen);

  p.setPen(Tempest::Color(1,1,1));
  p.drawLine(cen, cen+Tempest::Vec3(0,25,0));
  p.setPen(Tempest::Color(1,1,0));
  p.drawLine(cen, cen+Tempest::Vec3(25,0,0));
  p.setPen(Tempest::Color(1,0.5f,0));
  p.drawLine(cen, cen+Tempest::Vec3(0,0,25));

  if(auto sk = visual.visualSkeleton()) {
    auto bbox = sk->bboxCol;

    auto tr = transform();
    tr.translate(0,visual.pose().translateY(),0);

    p.setPen(Color(1,0,0));
    p.drawObb(tr, bbox);
    }
  }

void Npc::drawVobRay(DbgPainter& p, const Npc& oth) const {
  const bool freeLos = true;
  const auto mid     = oth.physic.center();
  p.setPen(Color(0,1,0));

  if(canRayHitPoint(mid,freeLos)) {
    // mid of dead npc may endedup inside a wall; extra check for physical center
    p.drawLine(mapHeadBone(), mid);
    return;
    }
  if(oth.visual.visualSkeleton()==nullptr)
    return;
  if(oth.visual.visualSkeleton()->BIP01_HEAD==size_t(-1))
    return;
  auto head = oth.visual.mapHeadBone();
  if(canRayHitPoint(head,freeLos)) {
    p.drawLine(mapHeadBone(), head);
    return;
    }
  p.setPen(Color(1,0,0));
  p.drawLine(mapHeadBone(), head);
  }
