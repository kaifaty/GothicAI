#include "interactive.h"
#include "utils/hotpath.h"
#include "utils/ascii.h"
#include "loadprobe.h"

#include <Tempest/Painter>
#include <Tempest/Log>

#include <cmath>
#include <cstdlib>

#include "asset/worldtypes.h"

#include "game/gamerules.h"
#include "game/gamehost.h"
#include "game/serialize.h"
#include "modkit/contentregistry.h"
#include "utils/string_frm.h"
#include "world/triggers/abstracttrigger.h"
#include "physics/dynamicworld.h"
#include "world/objects/npc.h"
#include "world/world.h"
#include "worldbase.h"
#include "utils/dbgpainter.h"
#include "settings.h"

namespace {

bool placementFieldPatched(const modkit::ContentRegistry& reg, std::string_view targetId, std::string_view field) {
  return reg.isFieldPatched("placements", targetId, field);
  }

const modkit::PlacementDef* findInteractivePlacement(const World& world,
                                                     const WorldEntities::SceneEntry& vob,
                                                     std::string_view vobName, bool neighbour, bool addon,
                                                     Tempest::Vec3& shift) {
  std::string_view worldName = world.name();
  if(neighbour) {
    const auto& active=*WorldRegions::find(worldName);
    const auto& other=addon ? world.regionLayout()->addonFrame() : WorldRegions::neighbour(active);
    worldName=other.world;
    shift=other.origin-active.origin;
    }
  const auto pos=Tempest::Vec3(vob.position.x,vob.position.y,vob.position.z)-shift;
  return world.contentRegistry().findMobPlacement(worldName,vob.placement.path,vobName,pos.x,pos.y,pos.z);
  }

} // namespace

static Npc::Anim toNpcAnim(Interactive::Anim dir) {
  switch(dir) {
    case Interactive::Anim::In:        return Npc::Anim::InteractIn;
    case Interactive::Anim::Active:    return Npc::Anim::InteractIn;
    case Interactive::Anim::Out:       return Npc::Anim::InteractOut;
    case Interactive::Anim::ToStand:   return Npc::Anim::InteractToStand;
    case Interactive::Anim::FromStand: return Npc::Anim::InteractFromStand;
    }
  return Npc::Anim::InteractIn;
  }

Interactive::Interactive(const WorldEntities::SceneEntry* parent, World &world, const WorldEntities::SceneEntry& vob, Flags flags)
  : PlacedObject(parent,world,vob,flags),
    logic(world.mechanism(vob)),
    use(logic ? logic->use : localUse) {
  if(!logic || !logic->interaction || !vob.use)
    throw std::runtime_error("Missing interaction: "+vob.placement.path);
  const auto& spec=*logic->interaction;
  const auto& details=*vob.use;
  vobName=spec.name;
  focName=details.focus;
  bbox[0]       = {vob.bounds.min.x, vob.bounds.min.y, vob.bounds.min.z};
  bbox[1]       = {vob.bounds.max.x, vob.bounds.max.y, vob.bounds.max.z};
  owner         = details.owner;
  ownerGuild    = details.guild;
  focOver       = details.overrideFocus;
  showVisual    = vob.visible;

  auto p = position();
  displayOffset = Tempest::Vec3(0,bbox[1].y-p.y,0);

  Tempest::Vec3 shift={};
  const auto* placement=findInteractivePlacement(world,vob,vobName,fromNeighbour(),fromAddon(),shift);
  if(placement != nullptr && !placement->disabled) {
    const auto& reg = world.contentRegistry();
    const bool hasYaw = (placement->yaw != 0.f) || placementFieldPatched(reg, placement->id, "yaw");
    if(placement->pos.has_value() || hasYaw) {
      Tempest::Matrix4x4 mat = transform();
      const Tempest::Vec3 targetPos = placement->pos.has_value()
                                        ? Tempest::Vec3{placement->pos->x, placement->pos->y, placement->pos->z}+shift
                                        : p;
      if(hasYaw) {
        mat.identity();
        mat.translate(targetPos.x, targetPos.y, targetPos.z);
        mat.rotateOY(placement->yaw);
        } else {
        mat.set(3, 0, targetPos.x);
        mat.set(3, 1, targetPos.y);
        mat.set(3, 2, targetPos.z);
        }
      if(placement->pos.has_value()) {
        const Tempest::Vec3 delta = targetPos - p;
        bbox[0] += delta;
        bbox[1] += delta;
        }
      setGlobalTransform(mat);
      p = position();
      displayOffset = Tempest::Vec3(0, bbox[1].y - p.y, 0);
      }
    }

  stateNum=spec.states;
  triggerTarget=spec.target;
  useWithItem=details.item;
  conditionFunc=details.condition;
  onStateFunc=details.onState;
  rewind=spec.rewind;
  for(auto& i:owner)
    i = GothicText::asciiUpper(i);

  if(isDoor() || isContainer()) {
    use.locked=spec.locked;
    if(!spec.key.empty() || !spec.combination.empty()) {
      auto& lock = ensureContainerLock();
      lock.keyInstance = spec.key;
      lock.pickLockStr = spec.combination;
      }
    use.isLockCracked = !use.locked;
    }

  if(isContainer()) {
    if(placement != nullptr && placement->disabled) {
      if(containerLock)
        containerLock->startContents.clear();
      } else if((flags&Flags::Startup)==Flags::Startup) {
      LoadProbe::Vobs::Scope probe("script_contents");
      const auto& reg = world.contentRegistry();
      const bool usePatchedLoot = (placement != nullptr) &&
                                  (!placement->loot.empty() || placementFieldPatched(reg, placement->id, "loot"));
      if(usePatchedLoot) {
        std::string rebuiltContents;
        for(const auto& l : placement->loot) {
          if(l.itemId.empty() || l.count == 0)
            continue;
          if(const auto* itemArch = reg.findItem(l.itemId); itemArch != nullptr && itemArch->disabled)
            continue;
          ensureContainerLock().invent.addItem(l.itemId, l.count, world);
          if(!rebuiltContents.empty())
            rebuiltContents.push_back(',');
          rebuiltContents += l.itemId;
          if(l.count > 1)
            rebuiltContents += ":" + std::to_string(l.count);
          }
        if(!rebuiltContents.empty())
          ensureContainerLock().startContents = std::move(rebuiltContents);
        else if(containerLock)
          containerLock->startContents.clear();
        } else if(!details.contents.empty()) {
        ensureContainerLock().startContents = details.contents;
        auto items = details.contents;
        char* it = &items[0];
        for(auto i=it;;++i) {
          if(*i==','){
            *i='\0';
            implAddItem(it);
            it=i+1;
            }
          else if(*i=='\0'){
            implAddItem(it);
            it=i+1;
            break;
            }
          }
        }
      } else if(!details.contents.empty()) {
      ensureContainerLock().startContents = details.contents;
      }
    }

  if(placement != nullptr && (isDoor() || isContainer())) {
    if(placement->disabled) {
      use.locked        = false;
      if(containerLock) {
        containerLock->keyInstance.clear();
        containerLock->pickLockStr.clear();
        }
      use.isLockCracked = true;
      } else {
      const auto& reg = world.contentRegistry();
      if(placement->locked || placement->ownerMod == "base_gothic" || placementFieldPatched(reg, placement->id, "locked")) {
        use.locked        = placement->locked;
        use.isLockCracked = !use.locked;
        }
      if(!placement->keyItem.empty())
        ensureContainerLock().keyInstance = placement->keyItem;
      else if(placementFieldPatched(reg, placement->id, "key_item") && containerLock)
        containerLock->keyInstance.clear();
      if(!placement->pickLockCombo.empty())
        ensureContainerLock().pickLockStr = placement->pickLockCombo;
      else if(placementFieldPatched(reg, placement->id, "pick_lock_combo") && containerLock)
        containerLock->pickLockStr.clear();
      }
    }

  setVisual(vob);
  mdlVisual = vob.visual ? vob.visual->name : std::string();

  if(attPos.empty() && !vobName.empty() && world.contentRegistry().findMob(vobName) != nullptr) {
    Pos defPos;
    defPos.name   = "ZS_POS0";
    defPos.nodeId = size_t(-1);
    attPos.push_back(std::move(defPos));
    }

  if(isLadder() && !mdlVisual.empty()) {
    // NOTE: there must be else way to determinate steps count, but for now - we parse filename
    size_t at = mdlVisual.size()-1;
    while(at>0 && (mdlVisual[at]<'0' || mdlVisual[at]>'9'))
      --at;
    while(at>0 && (mdlVisual[at-1]>='0' && mdlVisual[at-1]<='9'))
      --at;
    stepsCount = std::atoi(mdlVisual.c_str()+at);
    stateNum   = stepsCount;

    transform().project(displayOffset);
    displayOffset -= position();
    }

  if(isContainer() && vobName.empty()) {
    const auto at=position();
    ensureContainerLock().chestPlacement="MOB_"+std::to_string(std::lround(at.x))+"_"+std::to_string(std::lround(at.y))+"_"+
                                         std::to_string(std::lround(at.z));
    }
  world.addInteractive(this);
  }

Interactive::~Interactive() = default;

Interactive::ContainerLockState& Interactive::ensureContainerLock() {
  if(!containerLock)
    containerLock = std::make_unique<ContainerLockState>();
  return *containerLock;
  }

void Interactive::load(Serialize &fin) {
  PlacedObject::load(fin);

  fin.read(bbox[0],bbox[1],owner);
  if(isContainer())
    world.invalidateContainerIndex();
  uint32_t sz=0;
  fin.read(sz);
  for(size_t i=0; i<sz; ++i) {
    std::string name;
    Npc*        user       = nullptr;
    bool        attachMode = false;
    Phase       started    = NotStarted;

    fin.read(name,user,attachMode,reinterpret_cast<uint8_t&>(started));

    for(auto& a:attPos)
      if(a.name==name) {
        a.user       = user;
        a.attachMode = attachMode;
        a.started    = started;
        }
    }

  if(fin.setEntry("worlds/",fin.worldName(),"/placements/",placement.path,"/inventory"))
    ensureContainerLock().invent.load(fin,*this,world);
  else if(containerLock)
    containerLock->invent.clear(world.rules(),*this,true);

  if(fin.setEntry("worlds/", fin.worldName(), "/placements/", placement.path, "/visual"))
    visual.load(fin,*this);
  else if(logic) {
    // A view can be absent at save time. Seek the logical pose without
    // running the interaction, script or trigger a second time.
    const int to=std::max(0,use.state);
    const int from=use.untrigger ? to+1 : to-1;
    const auto now=world.tickCount();
    if(use.pending && use.waitAnim>now && from>=0)
      visual.startAnimAndGet(string_frm("T_S",from,"_2_S",to),use.started,true);
    else visual.startAnimAndGet(string_frm("S_S",to),now,true);
    visual.updateAnimation(nullptr,nullptr,world,0,true);
    }
  visual.setObjMatrix(transform());
  visual.syncPhysics();
  refreshSchemeCache();
  world.invalidateMobStateIndex();
  wake();
  }

void Interactive::save(Serialize &fout) const {
  PlacedObject::save(fout);

  fout.write(bbox[0],bbox[1],owner);
  fout.write(uint32_t(attPos.size()));
  for(auto& i:attPos) {
    fout.write(i.name,i.user,i.attachMode,uint8_t(i.started));
    }

  if(containerLock && !containerLock->invent.isEmpty()) {
    fout.setEntry("worlds/",fout.worldName(),"/placements/",placement.path,"/inventory");
    containerLock->invent.save(fout);
    }

  fout.setEntry("worlds/",fout.worldName(),"/placements/",placement.path,"/visual");
  visual.save(fout,*this);
  }

void Interactive::postValidate() {
  wake();
  for(auto& i:attPos)
    if(i.user!=nullptr && i.user->interactive()!=this)
      i.user = nullptr;
  if(visual.updateAnimation(nullptr,this,world,0,true))
    animChanged = true;
  }

void Interactive::drawVobBox(DbgPainter& p) const {
  p.setPen(Tempest::Color(1,0,0));
  //p.drawAabb(bbox[0], bbox[1]);
  if(auto mesh = visual.protoMesh()) {
    p.drawObb(transform(), mesh->bbox());
    }

  for(auto& i:attPos) {
    p.setBrush(Tempest::Color(0,1,0));
    p.drawPoint(nodePosition(nullptr, i));
    }
  }

void Interactive::drawVobRay(DbgPainter& p, const Npc& npc) const {
  auto head = npc.mapHeadBone();

  if(auto mesh = visual.protoMesh()) {
    auto  bbox   = mesh->bbox();
    auto  boxMin = bbox[0];
    auto  boxMax = bbox[1];
    auto  at     = (boxMin+boxMax)*0.5f;
    transform().project(at);

    auto  tMax   = (at - head).length();
    auto  dir    = Tempest::Vec3::normalize(at - head);
    float tHit   = DynamicWorld::rayBox(head, dir, tMax, transform(), boxMin, boxMax, 0.1f);

    bool accessable = true;
    if(!npc.canRayHitPoint(head+dir*tHit))
      accessable = false;
    p.setPen(accessable ? Tempest::Color(0,1,0) : Tempest::Color(1,0,0));
    p.drawLine(head, head+dir*tHit);

    p.setPen(Tempest::Color(1,1,0));
    p.drawLine(head+dir*tHit, at);
    }
  }

void Interactive::resetPositionToTA(int32_t requested) {
  wake();
  for(auto& i:attPos)
    if(i.user!=nullptr && i.user->isPlayer())
      return;

  use.loopState = false;
  string_frm buf("S_S0");
  if(requested>0)
    buf = string_frm("S_S",int(requested));
  visual.startAnimAndGet(buf,world.tickCount(),true);
  if(requested<=0)
    visual.stopLoopedEffects(); // at rest without an animation out, also in the middle of a transition
  setState(requested);
  }

void Interactive::setVisual(const WorldEntities::SceneEntry& vob) {
  wake();
  const auto key=logic && world.staticObjects() ? std::string_view(placementKey().path) : std::string_view{};
  visual.setVisual(vob,world,true,true,key);
  visual.setObjMatrix(transform());
  visual.setInteractive(this);
  animChanged = true;
  if(auto mesh = visual.protoMesh()) {
    attPos.resize(mesh->pos.size());
    for(size_t i=0;i<attPos.size();++i){
      attPos[i].name   = mesh->pos[i].name;
      attPos[i].support.reset();
      attPos[i].nodeId = mesh->pos[i].node;
      }
    }
  setAnim(Interactive::Active); // setup default anim
  refreshSchemeCache();
  }

void Interactive::wake() {
  parked.store(false,std::memory_order_relaxed);
  animStatic.store(false,std::memory_order_relaxed);
  world.noteInteractiveWake(*this);
  }

void Interactive::updateAnimation(uint64_t dt) {
  if(animStatic.load(std::memory_order_relaxed))
    return;
  if(visual.updateAnimation(nullptr,this,world,dt,false)) {
    animChanged = true;
    world.noteInteractiveTickActive(*this);
    return;
    }
  if(parked.load(std::memory_order_relaxed) && visual.isStaticIdle())
    animStatic.store(true,std::memory_order_relaxed);
  }

void Interactive::tick(uint64_t dt) {
  // Idle parking (cpu-batch1): an object fully at rest skips the state-machine walk until a mutator wakes it.
  // The visual pass (updateAnimationTail) keeps drawing it. JIVAT_INTERACTIVE_LOD=0 ticks every object.
  static const bool lod = []{
    const char* e = std::getenv("JIVAT_INTERACTIVE_LOD");
    return e==nullptr || e[0]!='0';
    }();
  if(parked.load(std::memory_order_relaxed)) {
    // The visual pass keeps running; a moved idle pose still syncs its physics.
    if(animChanged) {
      visual.syncPhysics();
      animChanged = false;
      }
    return;
    }
  if(use.crossed(world.tickCount()))
    emitTriggerEvent(use.untrigger ? TriggerEvent::T_Untrigger : TriggerEvent::T_Trigger);
  visual.processLayers(world);

  if(animChanged) {
    visual.syncPhysics();
    animChanged = false;
    }

  // at rest, its animation out over (the user killed or taken off), the looped effects of its animations' events go
  // out; resetPositionToTA and setMobState put them out at once
  if(use.state<=0 && world.tickCount()>=use.waitAnim)
    visual.stopLoopedEffects();

  if(world.tickCount()<use.waitAnim)
    return;

  Pos* p = nullptr;
  for(auto& i:attPos) {
    if(i.user!=nullptr) {
      p = &i;
      }
    }

  if(p==nullptr) {
    // Note: oCMobInter::rewind, oCMobInter with killed user has to go back to state=-1
    // All other cases, oCMobFire, oCMobDoor in particular - preserve old state
    const int destSt = -1;
    bool pendingRewind = false;
    for(auto& i:attPos) {
      if(destSt!=use.state && (i.started==Quit || rewind)) {
        pendingRewind = true;
        if(!setAnim(nullptr,Anim::Out))
          return;
        setState(use.state-1);
        i.started = NotStarted;
        }
      }
    if(destSt!=use.state && rewind && !attPos.empty())
      pendingRewind = true;
    // At rest with nothing pending: no user is attached, no rewind step remains, the looped effects were
    // stopped when state<=0, and the visual holds no pending transitions. Park until a mutator wakes it.
    if(lod && !pendingRewind && !use.loopState && world.tickCount()>=use.waitAnim && visual.isAnimIdle()) {
      parked.store(true,std::memory_order_relaxed);
      if(visual.isStaticIdle())
        animStatic.store(true,std::memory_order_relaxed);
      }
    return;
    }

  if(p->user==nullptr && (use.state==-1 && !p->attachMode))
    return;
  if(p->user==nullptr && (use.state==stateNum && p->attachMode))
    return;

  if(isLadder() && p->started==Started && p->user!=nullptr && p->user->isAiQueueEmpty())
    return;
  implTick(*p);
  }

void Interactive::onKeyInput(KeyCodec::Action act) {
  wake();
  if(world.tickCount()<use.waitAnim)
    return;

  Pos* p = nullptr;
  for(auto& i:attPos) {
    if(i.user!=nullptr) {
      p = &i;
      }
    }
  if(p==nullptr)
    return;

  auto& npc = *p->user;
  assert(npc.isPlayer());

  if(act==KeyCodec::ActionGeneric) {
    npc.setInteraction(nullptr);
    npc.stopAnim("");
    p->user = nullptr;
    return;
    }

  if(act!=KeyCodec::Forward && act!=KeyCodec::Back)
    return;

  use.reverseState = (act==KeyCodec::Back);
  implTick(*p);
  }

void Interactive::implTick(Pos& p) {
  if(p.user==nullptr)
    return;

  static bool dbg = false;
  static int  kId = -1;
  if(dbg && !p.user->isPlayer() && p.user->handle().id!=kId)
    return;

  Npc&       npc    = *p.user;
  const bool attach = (p.attachMode^use.reverseState);

  if(p.started==NotStarted) {
    const bool omit = (!isLadder() && use.reverseState && use.state>0);
    if(omit) {
      use.loopState = false;
      p.started = Started;
      return;
      }

    // STAND -> S0
    if(!setAnim(&npc, Anim::FromStand)) {
      // some  mobsi have no animations in G2 - ignore them
      p.started    = Quit;
      p.attachMode = false;
      return;
      }

    if(attach)
      setState(std::min(stateNum,use.state+1)); else
      setState(std::max(0,use.state-1));

    use.loopState = false;
    p.started = Started;
    }

  if(p.started==Quit) {
    npc.quitInteraction();
    use.loopState = false;
    p.user    = nullptr;
    p.started = NotStarted;
    return;
    }

  if(!use.loopState) {
    if(stateNum==use.state && attach) {
      invokeStateFunc(npc);
      use.loopState = true;
      }
    if(0==use.state && !p.attachMode) {
      invokeStateFunc(npc);
      use.loopState = true;
      }
    }

  if((use.state<=0 && !attach) || (isLadder() && (attach && use.state>=stepsCount-1))) {
    implQuitInteract(p);
    return;
    }

  if(needToLockpick(npc)) {
    if(p.attachMode) {
      npc.world().sendPassivePerc(npc,npc,PERC_ASSESSUSEMOB);
      return; // chest is locked - need to crack lock first
      }
    }

  Anim dir = (attach ? Anim::In : Anim::Out);
  if(use.state==stateNum && attach)
    dir = Anim::Active;

  if(!use.loopState) {
    if(!setAnim(&npc, dir))
      return;
    }

  if(use.state==0 && p.attachMode) {
    npc.world().sendPassivePerc(npc,npc,PERC_ASSESSUSEMOB);
    if(!logic) emitTriggerEvent(TriggerEvent::T_Trigger);
    else if(!use.loopState) use.transition(use.started,use.waitAnim-use.started,false);
    }

  if(use.state==stateNum && p.attachMode && use.reverseState) {
    npc.world().sendPassivePerc(npc,npc,PERC_ASSESSUSEMOB);
    if(!logic) emitTriggerEvent(TriggerEvent::T_Untrigger);
    else if(!use.loopState) use.transition(use.started,use.waitAnim-use.started,true);
    }

  if(npc.isPlayer() && !use.loopState && attach) {
    invokeStateFunc(npc);
    }

  const int prev = use.state;
  if(attach)
    setState(std::min(stateNum,use.state+1)); else
    setState(std::max(0,use.state-1));
  use.loopState = (prev==use.state);
  }

void Interactive::implQuitInteract(Interactive::Pos &p) {
  if(p.user==nullptr)
    return;
  // S[i] -> STAND
  if(!setAnim(p.user, Anim::ToStand))
    return;
  // quit will be triggered with delay depend on animation
  p.started = Quit;
  }

std::string_view Interactive::tag() const {
  return vobName;
  }

std::string_view Interactive::focusName() const {
  return focName;
  }

bool Interactive::checkMobName(std::string_view dest) const {
  std::string_view scheme = schemeName();
  if(scheme==dest)
    return true;
  return false;
  }

std::string_view Interactive::ownerName() const {
  return owner;
  }

bool Interactive::overrideFocus() const {
  return focOver;
  }

Tempest::Vec3 Interactive::displayPosition() const {
  auto p = position();
  return p+displayOffset;
  }

std::string_view Interactive::displayName() const {
  if(!vobName.empty()) {
    if(const auto* mdef = world.contentRegistry().findMob(vobName); mdef != nullptr && !mdef->name.empty())
      return mdef->name;
    }
  if(focName.empty())
    return "";

  string_frm strId(focName);
  if(world.rules().findSymbolIndex(strId)==size_t(-1))
    strId = string_frm("MOBNAME_",strId);

  if(world.rules().findSymbolIndex(strId)==size_t(-1))
    return "";

  auto s=world.rules().stringSymbol(strId);
  if(s.empty())
    return "";

  return s;
  }

const Tempest::Vec3* Interactive::bBox() const {
  return bbox;
  }

void Interactive::collectMobStateReceivers(std::vector<Interactive*>& interactives,
                                           std::vector<StaticObj*>&) {
  interactives.push_back(this);
  }

bool Interactive::setMobState(std::string_view scheme, int32_t st) {
  if(use.state==st || schemeName()!=scheme)
    return true;
  return applyMobStateSelf(st);
  }

bool Interactive::applyMobStateSelf(int32_t st) {
  if(use.state==st)
    return true;
  wake();
  if(logic && isDoor() && use.state>0 && st<=0) {
    auto occupies=[&](const Npc* n) {
      if(!n || n->inTransit()) return false;
      const auto p=n->position();
      const auto capsule=n->navigationCapsule();
      return p.x+capsule.x>=bbox[0].x && p.x-capsule.x<=bbox[1].x &&
             p.y+capsule.y>=bbox[0].y && p.y<=bbox[1].y &&
             p.z+capsule.x>=bbox[0].z && p.z-capsule.x<=bbox[1].z;
      };
    if(occupies(world.player()) || std::ranges::any_of(world.npcNearList(),occupies)) return false;
    }

  string_frm name("S_S",st);
  if(visual.startAnimAndGet(name,world.tickCount())!=nullptr || !visual.hasAnim(name)) {
    if(st<=0)
      visual.stopLoopedEffects(); // at rest without an animation out
    if(logic && (use.state>0)!=(st>0)) {
      use.transition(world.tickCount(),0,st<=0);
      if(use.crossed(world.tickCount()))
        emitTriggerEvent(st<=0 ? TriggerEvent::T_Untrigger : TriggerEvent::T_Trigger);
      }
    setState(st);
    return true;
    }
  return false;
  }

void Interactive::invokeStateFunc(Npc& npc) {
  if(use.state<0 || use.loopState)
    return;

  if(npc.isPlayer() && use.state==1) {
    const auto scheme = schemeName();
    if(!scheme.empty() && !npc.world().contentRegistry().recipesForStation(scheme).empty()) {
      GameHost::inst().openCraftingMenu(npc, *this);
      return;
      }
    }

  if(onStateFunc.empty())
    return;

  // TODO: hero only?
  string_frm func(onStateFunc,"_S",use.state);
  auto& sc = npc.world().rules();
  sc.useInteractive(npc.handlePtr(), func);
  }

void Interactive::emitTriggerEvent(TriggerEvent::Type type) const {
  if(triggerTarget.empty())
    return;
  // Code masters compare the emitter against their list of regional switches.
  const TriggerEvent evt(triggerTarget,world.regionalTarget(vobName,fromNeighbour(),fromAddon()),use.waitAnim,type);
  world.triggerEvent(evt);
  }

void Interactive::emitSoundEffect(std::string_view sound, float range, bool freeSlot) {
  wake();
  auto sfx = ::Sound(world,::Sound::T_Regular,sound,position(),range,freeSlot);
  sfx.play();
  }

void Interactive::refreshSchemeCache() {
  cachedStateMask.store(uint32_t(-1),std::memory_order_relaxed);
  cachedScheme.clear();
  if(!vobName.empty()) {
    if(const auto* mdef = world.contentRegistry().findMob(vobName); mdef != nullptr && !mdef->scheme.empty()) {
      cachedScheme    = mdef->scheme;
      cachedSchemeRev = world.contentRegistry().mobRevision();
      return;
      }
    }
  if(auto mesh = visual.protoMesh(); mesh != nullptr && !mesh->scheme.empty())
    cachedScheme = mesh->scheme;
  cachedSchemeRev = world.contentRegistry().mobRevision();
  }

std::string_view Interactive::cachedSchemeNameQuiet() const {
  if(cachedSchemeRev != 0 && (vobName.empty() || cachedSchemeRev == world.contentRegistry().mobRevision()))
    return cachedScheme;
  if(!vobName.empty()) {
    if(const auto* mdef = world.contentRegistry().findMob(vobName); mdef != nullptr && !mdef->scheme.empty())
      return mdef->scheme;
    }
  if(auto mesh = visual.protoMesh(); mesh != nullptr && !mesh->scheme.empty())
    return mesh->scheme;
  return "";
  }

std::string_view Interactive::schemeName() const {
  const std::string_view resolved = cachedSchemeNameQuiet();
  if(!resolved.empty())
    return resolved;
  Tempest::Log::i("unable to recognize mobsi{",focName,", ",mdlVisual,"}");
  return "";
  }

std::string_view Interactive::modMobId() const {
  if(!vobName.empty()) {
    if(const auto* mdef = world.contentRegistry().findMob(vobName))
      return mdef->id;
    }
  return {};
  }

std::string_view Interactive::posSchemeName() const {
  for(auto& i:attPos)
    if(i.user!=nullptr) {
      return i.posTag();
      }
  return "";
  }

std::string Interactive::chestAddress() const {
  if(!vobName.empty()) return vobName;
  if(!containerLock) return {};
  if(!containerLock->sharedPlacement) return containerLock->chestPlacement;
  // A coincident placement needs its own name. Compute it after slot ID
  // rebinding, without exposing this alias to the script trigger namespace.
  return "CHEST_ENTITY_"+std::to_string(entityId().raw);
  }

bool Interactive::isContainer() const {
  return logic ? logic->interaction->type==WorldEntities::Interaction::Container : role==WorldEntities::Role::Container;
  }

bool Interactive::isDoor() const {
  return logic ? logic->interaction->type==WorldEntities::Interaction::Door : role==WorldEntities::Role::Door;
  }

bool Interactive::isTrueDoor(const Npc& npc) const {
  if(!isDoor())
    return false;
  for(int i=1; i<=stateNum; ++i)
    if(canQuitAtState(npc,i))
      return true;
  return false;
  }

bool Interactive::isLadder() const {
  return logic ? logic->interaction->type==WorldEntities::Interaction::Ladder : role==WorldEntities::Role::Ladder;
  }

bool Interactive::needToLockpick(const Npc& pl) const {
  if(!containerLock)
    return false;
  const size_t keyInst = containerLock->keyInstance.empty() ? size_t(-1) : world.rules().findSymbolIndex(containerLock->keyInstance);
  if(keyInst!=size_t(-1) && pl.inventory().itemCount(keyInst)>0)
    return false;
  return !(containerLock->pickLockStr.empty() || use.isLockCracked);
  }

Inventory& Interactive::inventory() {
  return ensureContainerLock().invent;
  }

const Inventory& Interactive::inventory() const {
  if(containerLock)
    return containerLock->invent;
  static const Inventory empty;
  static const bool sortedInit = [] {
    (void)empty.iterator(Inventory::T_Inventory);
    return true;
    }();
  (void)sortedInit;
  return empty;
  }

void Interactive::setSlotItem(ItemView&& itm, std::string_view slot) {
  wake();
  visual.setSlotItem(std::move(itm),slot);
  }

uint32_t Interactive::stateMask() const {
  if(cachedSchemeRev!=world.contentRegistry().mobRevision())
    return world.rules().schemeToBodystate(schemeName());
  const uint32_t cached = cachedStateMask.load(std::memory_order_relaxed);
  if(cached!=uint32_t(-1))
    return cached;
  const uint32_t mask = world.rules().schemeToBodystate(schemeName());
  cachedStateMask.store(mask,std::memory_order_relaxed);
  return mask;
  }

bool Interactive::canSeeNpc(const Npc& npc, bool freeLos) const {
  const auto* w    = world.physic();
  const auto  head = npc.mapHeadBone();
  if(auto mesh = visual.protoMesh()) {
    auto  bbox = mesh->bbox();
    auto  at   = (bbox[0]+bbox[1])*0.5f;
    transform().project(at);

    auto  tMax = (at - head).length();
    auto  dir  = (at - head)/tMax;
    float tHit = DynamicWorld::rayBox(head, dir, tMax, transform(), bbox[0], bbox[1]);

    const auto hit = head+dir*tHit;
    if(!w->terrainReady(head,hit))
      return false;
    const auto ray = w->ray(head,hit);
    if(ray.hasCol && ray.vob!=this && !isLadder()) // maybe need to trace to closes point of bbox instead?
      return false;
    }

  for(auto& i:attPos){
    auto pos = nodePosition(&npc,i);
    if(npc.canRayHitPoint(pos,freeLos))
      return true;
    }

  // graves
  if(attPos.size()==0) {
    // ray-box test should be engough
    return true;
    }
  return false;
  }

Tempest::Vec3 Interactive::nearestPoint(const Npc& to) const {
  if(auto p = findNearest(to))
    return nodePosition(&to, *p);
  return displayPosition();
  }

template<class P, class Inter>
P* Interactive::findNearest(Inter& in, const Npc& to) {
  float dist = 0;
  P*    p    = nullptr;
  for(auto& i:in.attPos) {
    if(i.user || !i.isAttachPoint())
      continue;
    float d = in.qDistTo(to,i);
    if(d<dist || p==nullptr) {
      p    = &i;
      dist = d;
      }
    }
  return p;
  }

const Interactive::Pos* Interactive::findNearest(const Npc& to) const {
  return findNearest<const Interactive::Pos, const Interactive>(*this,to);
  }

Interactive::Pos* Interactive::findNearest(const Npc& to) {
  return findNearest<Interactive::Pos, Interactive>(*this,to);
  }

float Interactive::qDistTo(const Npc &npc, const Interactive::Pos &to) const {
  auto p = nodePosition(&npc, to);
  return npc.qDistTo(p);
  }

void Interactive::implAddItem(std::string_view name) {
  size_t sep = name.find(':');
  if(sep!=std::string::npos) {
    auto itm = name.substr(0,sep);
    long count = std::strtol(name.data()+sep+1,nullptr,10);
    if(count>0)
      ensureContainerLock().invent.addItem(itm,size_t(count),world);
    } else {
    ensureContainerLock().invent.addItem(name,1,world);
    }
  }

void Interactive::autoDetachNpc() {
  for(auto& i:attPos)
    if(i.user!=nullptr) {
      if(!i.user->world().isInDialog())
        i.user->setInteraction(nullptr);
      }
  }

bool Interactive::checkUseConditions(Npc& npc) {
  HotPath::Event event;
  const bool isPlayer = npc.isPlayer();

  auto& sc = world.rules();

  if(isPlayer) {
    const size_t           ItKE_lockpick  = sc.lockPickId();
    const size_t           lockPickCnt    = npc.inventory().itemCount(ItKE_lockpick);
    const bool             canLockPick    = (npc.talentSkill(TALENT_PICKLOCK)!=0 && lockPickCnt>0);

    const std::string_view keyInstName    = keyName();
    const size_t           keyInst        = keyInstName.empty() ? size_t(-1) : sc.findSymbolIndex(keyInstName);
    const bool             needToPicklock = !pickLockCode().empty();

    if(keyInst!=size_t(-1) && (use.isLockCracked || npc.itemCount(keyInst)>0)) {
      use.isLockCracked = true;
      return true;
      }
    if(needToPicklock && (use.isLockCracked || canLockPick)) {
      return true;
      }

    if(keyInst!=size_t(-1) && needToPicklock) { // key+lockpick
      sc.printMobMissingKeyOrLockpick(npc);
      return false;
      }
    else if(keyInst!=size_t(-1)) { // key-only
      sc.printMobMissingKey(npc);
      return false;
      }
    else if(needToPicklock) { // lockpick only
      sc.printMobMissingLockpick(npc);
      return false;
      }

    if(!conditionFunc.empty()) {
      const int check = sc.invokeCond(npc,conditionFunc);
      if(check==0)
        return false;
      }

    if(!useWithItem.empty()) {
      const bool hasModRecipes = !world.contentRegistry().recipesForStation(schemeName()).empty();
      if(!hasModRecipes) {
        size_t it = sc.findSymbolIndex(useWithItem);
        if(it!=size_t(-1) && npc.itemCount(it)==0) {
          sc.printMobMissingItem(npc);
          return false;
          }
        }
      }
    }
  return true;
  }

const Interactive::Pos *Interactive::findFreePos() const {
  for(auto& i:attPos)
    if(i.user==nullptr && i.isAttachPoint()) {
      return &i;
      }
  return nullptr;
  }

Interactive::Pos *Interactive::findFreePos() {
  for(auto& i:attPos)
    if(i.user==nullptr && i.isAttachPoint()) {
      return &i;
      }
  return nullptr;
  }

bool Interactive::isAvailable() const {
  bool hasAttachPoint = false;
  for(const auto& i:attPos) {
    if(i.user!=nullptr)
      return false;
    if(!hasAttachPoint && i.isAttachPoint())
      hasAttachPoint = true;
    }
  return hasAttachPoint;
  }

bool Interactive::isStaticState() const {
  for(auto& i:attPos)
    if(i.user!=nullptr) {
      if(i.attachMode && i.started==Started)
        return use.loopState;
      return false;
      }
  return use.loopState;
  }

bool Interactive::hasSettledUser(const Npc& npc) const {
  if(!use.loopState || use.reverseState || use.state!=stateNum || world.tickCount()<use.waitAnim)
    return false;

  bool found = false;
  for(const auto& p:attPos) {
    if(p.user==nullptr)
      continue;
    if(found || p.user!=&npc || !p.attachMode || p.started!=Started)
      return false;
    found = true;
    }
  return found;
  }

bool Interactive::isDetachState(const Npc& npc) const {
  for(auto& i:attPos)
    if(i.user==&npc)
      return !(i.attachMode ^ use.reverseState);
  return !use.reverseState;
  }

bool Interactive::canQuitAtState(const Npc& npc, int32_t requested) const {
  if(requested<0)
    return true;

  auto scheme = schemeName();
  auto pos    = posSchemeName();

  string_frm anim;
  if(pos.empty())
    anim = string_frm("T_",scheme,"_S",requested,"_2_STAND"); else
    anim = string_frm("T_",scheme,"_",pos,"_S",requested,"_2_STAND");

  // should match with this->animNpc(npc,Interactive::ToStand);
  if(npc.hasAnim(anim))
    return true;
  return requested==stateNum && use.reverseState;
  }

void Interactive::prepareInteractionFloor() {
  // The attachment bone can be a seat above the floor. Keep the floor
  // under the fixed anchor while the initial collision scene is available.
  if(isLadder())
    return;
  for(auto& slot:attPos) {
    if(!slot.isAttachPoint() || slot.isDistPos())
      continue;
    const auto at=nodePosition(nullptr,slot);
    const auto hit=world.physic()->ray(at+Tempest::Vec3(0,100,0),at-Tempest::Vec3(0,1000,0));
    if(hit.hasCol)
      slot.support=Pos::Support{at,hit.v.y};
    }
  }

bool Interactive::attach(Npc& npc, Interactive::Pos& to) {
  HotPath::Event event;
  if(npc.isPlayer())
    useDeed.reset();
  assert(to.user==nullptr);

  auto mat = nodeTranform(&npc,to);

  Tempest::Vec3 mv = {};
  mat.project(mv);

  if((npc.centerPosition()-mv).quadLength()>MAX_AI_USE_DISTANCE*MAX_AI_USE_DISTANCE) {
    if(npc.isPlayer()) {
      auto& sc = npc.world().rules();
      sc.printMobTooFar(npc);
      }
    if(npc.isPlayer())
      return false; // TODO: same for npc
    }

  if(!checkUseConditions(npc))
    return false;

  if(!useWithItem.empty()) {
    size_t it = world.rules().findSymbolIndex(useWithItem);
    npc.setCurrentItem(it);
    }

  if(npc.logicalPhysics() && !world.physic()->terrainReady(mv,mv,800.f)) {
    if(to.support && to.support->anchor==mv)
      mv.y=to.support->floorY;
    // A radial anchor turns towards the user. Keep the approach floor at
    // arm's reach instead of treating the rotating bone as foot support.
    else if(to.isDistPos() && !isLadder() && std::abs(npc.position().y-mv.y)<=npc.navigationClearance() &&
            (npc.centerPosition()-mv).quadLength()<=MAX_AI_USE_DISTANCE*MAX_AI_USE_DISTANCE)
      mv.y=npc.position().y;
    }
  if(!setPos(npc,mv))
    return false;

  setDir(npc,mat);

  if(role==WorldEntities::Role::Ladder) {
    if(&to!=&attPos[0])
      use.state = -1; else
      use.state = stepsCount;
    use.loopState = false;
    }

  if(use.state>0) {
    use.reverseState = (use.state>0);
    } else {
    use.reverseState = false;
    use.state        = -1;
    }

  to.user       = &npc;
  to.started    = NotStarted;
  to.attachMode = true;
  return true;
  }

bool Interactive::attach(Npc &npc) {
  wake();
  for(auto& i:attPos)
    if(i.user==&npc)
      return true;

  if(!isAvailable()) {
    if(npc.isPlayer() && !attPos.empty())
      world.rules().printMobAnotherIsUsing(npc);
    return false;
    }

  auto p = findNearest(npc);
  if(p!=nullptr)
    return attach(npc,*p);

  if(npc.isPlayer() && !attPos.empty())
    world.rules().printMobAnotherIsUsing(npc);
  return false;
  }

bool Interactive::detach(Npc &npc, bool quick) {
  wake();
  for(auto& i:attPos) {
    if(i.user==&npc && (i.attachMode || (quick && Settings::physicsFlags().meleePosture))) {
      npc.wakeSociety();
      if(quick || canQuitAtState(*i.user,use.state)) {
        if(!quick) {
          auto sq = npc.setAnimAngGet(Npc::Anim::InteractToStand);
          if(sq==nullptr)
            return false;
          }
        i.user       = nullptr;
        i.started    = (canQuitAtState(npc,use.state) || !quick) ? NotStarted : Quit;
        i.attachMode = false;
        use.loopState    = false;
        npc.quitInteraction();
        return true;
        }
      else {
        i.attachMode = false;
        use.loopState    = false;
        return false;
        }
      return false;
      }
    }

  return npc.interactive()==nullptr;
  }

bool Interactive::isAttached(const Npc& to) {
  for(auto& i:attPos)
    if(i.user==&to)
      return true;
  return false;
  }

size_t Interactive::userCount() const {
  size_t count = 0;
  for(auto& i:attPos)
    if(i.user!=nullptr)
      ++count;
  return count;
  }

bool Interactive::setPos(Npc &npc,const Tempest::Vec3& pos) {
  auto prev = npc.position();
  npc.setPosition(pos);
  world.rules().fixNpcPosition(npc,0,0);
  if(npc.hasCollision()) {
    npc.setPosition(prev);
    return false;
    }
  return true;
  }

void Interactive::setDir(Npc &npc, const Tempest::Matrix4x4 &mat) {
  float x0=0,y0=0,z0=0;
  float x1=0,y1=0,z1=1;

  mat.project(x0,y0,z0);
  mat.project(x1,y1,z1);

  npc.setDirection(Tempest::Vec3(x1-x0, y1-y0, z1-z0));
  }

Tempest::Vec3 Interactive::nodePosition(const Npc* npc, const Interactive::Pos &to) const {
  auto  p = nodeTranform(npc, to);
  float x = p.at(3,0);
  float y = p.at(3,1);
  float z = p.at(3,2);
  return Tempest::Vec3(x,y,z);
  //NOTE: no need in 'ground rays' - distance to point check allows extra distance on Y
#if 0
  if(!groundPos)
    return Tempest::Vec3(x,y,z);

  auto pos = Tempest::Vec3(x,y,z);
  auto ray = world.physic()->ray(pos, pos+Tempest::Vec3(0,MOBSI_SEARCH_DISTANCE,0));
  if(ray.hasCol) {
    // project position on landscape
    pos = ray.v;
    }
  return pos;
#endif
  }

Tempest::Matrix4x4 Interactive::nodeTranform(const Npc* npc, const Pos& to) const {
  auto mesh = visual.protoMesh();
  if(mesh==nullptr)
    return transform();

  const auto nodeId = to.nodeId; //mesh->findNode(p.name);
  if(nodeId==size_t(-1))
    return transform();

  if(to.isDistPos() && npc!=nullptr) {
    auto  pos   = position();
    auto  npos  = visual.bone(nodeId);

    float nodeX = npos.at(3,0) - pos.x;
    float nodeY = npos.at(3,1) - pos.y;
    float nodeZ = npos.at(3,2) - pos.z;
    float dist  = std::sqrt(nodeX*nodeX + nodeZ*nodeZ);

    float npcX  = npc->position().x - pos.x;
    float npcZ  = npc->position().z - pos.z;
    float npcA  = 180.f*std::atan2(npcZ,npcX)/float(M_PI);

    npos.identity();
    npos.rotateOY(-npcA);
    npos.translate(dist,nodeY,0);
    npos.rotateOY(-90);

    float x = pos.x+npos.at(3,0);
    float y = pos.y+npos.at(3,1);
    float z = pos.z+npos.at(3,2);
    npos.set(3,0,x);
    npos.set(3,1,y);
    npos.set(3,2,z);
    return npos;
    }

  return visual.bone(nodeId);
  }

Tempest::Matrix4x4 Interactive::mapBone(std::string_view nodeName) const {
  auto mesh = visual.protoMesh();
  if(mesh==nullptr)
    return transform();

  const auto nodeId = mesh->findNode(nodeName);
  if(nodeId==size_t(-1))
    return transform();
  return visual.bone(nodeId);
  }

const Animation::Sequence* Interactive::setAnim(Interactive::Anim t) {
  wake();
  int  dir       = (t==Anim::Out || t==Anim::ToStand) ? -1 : 1;
  int  st[]      = {use.state,use.state+dir};
  char ss[2][12] = {};

  st[1] = std::max(0,std::min(st[1],stateNum));

  char buf[256]={};
  for(int i=0;i<2;++i) {
    if(st[i]<0)
      std::snprintf(ss[i],sizeof(ss[i]),"S0"); else
      std::snprintf(ss[i],sizeof(ss[i]),"S%d",st[i]);
    }

  if(st[0]<0 || st[1]<0)
    std::snprintf(buf,sizeof(buf),"S_S0"); else
  if(st[0]==st[1])
    std::snprintf(buf,sizeof(buf),"S_%s",ss[0]); else
    std::snprintf(buf,sizeof(buf),"T_%s_2_%s",ss[0],ss[1]);

  return visual.startAnimAndGet(buf,world.tickCount());
  }

bool Interactive::setAnim(Npc* npc, Anim dir) {
  wake();
  const Npc::Anim            dest  = toNpcAnim(dir);
  const Animation::Sequence* sqNpc = nullptr;
  const Animation::Sequence* sqMob = nullptr;

  if(npc!=nullptr) {
    sqNpc = npc->setAnimAngGet(dest);
    // NOTE: Book-stand has no 'out' animation
    if(sqNpc==nullptr && !(role==WorldEntities::Role::Use && dir==Anim::Out))
      return false;
    }
  sqMob = setAnim(dir);
  if(sqMob==nullptr && sqNpc==nullptr && dir!=Anim::Out)
    return false;

  uint64_t aniT = (sqNpc==nullptr || npc==nullptr) ? 0 : uint64_t(npc->animTime(sqNpc));
  if(aniT==0) {
    /* Note: testing shows that in vanilla only npc animation matters.
     * testcase: chest animation
     * modsi timings only here for completeness
     */
    aniT = sqMob==nullptr ? 0 : uint64_t(sqMob->totalTime());
    }

  if(dir!=Anim::Active) {
    use.started=world.tickCount();
    use.waitAnim=use.started+aniT;
    use.offset=0;
    }
  return true;
  }

void Interactive::setState(int st) {
  if(st==use.state)
    return;
  wake();
  for(const auto& p:attPos)
    if(p.user!=nullptr)
      p.user->wakeSociety();
  use.state = st;
  onStateChanged();
  }

const Animation::Sequence* Interactive::animNpc(const AnimationSolver &solver, Anim t) const {
  std::string_view tag      = schemeName();
  int              st[]     = {use.state,use.state+t};
  string_frm<12>   ss[2]    = {};
  string_frm       pointBuf = {};
  string_frm       point    = {};

  if(t==Anim::FromStand) {
    st[0] = -1;
    st[1] = use.state<1 ? 0 : stateNum - 1;
    }
  else if(t==Anim::ToStand) {
    st[0] = use.state<1 ? 0 : use.state;
    st[1] = -1;
    }

  for(auto& i:attPos)
    if(i.user!=nullptr) {
      point = string_frm("_",i.posTag());
      }

  st[1] = std::max(-1,std::min(st[1],stateNum));

  for(int i=0;i<2;++i) {
    if(st[i]<0)
      ss[i] = "STAND"; else
      ss[i] = string_frm("S",st[i]);
    }

  string_frm buf = {};
  for(auto pt:{std::string_view(point),std::string_view()}) {
    if(st[0]==st[1])
      buf = string_frm("S_",tag,pt,ss[0]); else
      buf = string_frm("T_",tag,pt,"_",ss[0],"_2_",ss[1]);
    if(auto ret = solver.solveFrm(buf))
      return ret;
    }
  return nullptr;
  }

void Interactive::marchInteractives(DbgPainter &p) const {
  p.setBrush(Tempest::Color(1.0,0,0,1));

  for(auto& m:attPos) {
    auto pos = nodePosition(nullptr, m);

    float x = pos.x;
    float y = pos.y;
    float z = pos.z;
    p.mvp.project(x,y,z);

    x = (0.5f*x+0.5f)*float(p.w);
    y = (0.5f*y+0.5f)*float(p.h);

    p.painter.drawRect(int(x),int(y),1,1);
    p.drawText(int(x), int(y), schemeName().data());
    }

  if(attPos.size()==0) {
    auto pos = displayPosition();

    float x = pos.x;
    float y = pos.y;
    float z = pos.z;
    p.mvp.project(x,y,z);

    x = (0.5f*x+0.5f)*float(p.w);
    y = (0.5f*y+0.5f)*float(p.h);

    p.painter.drawRect(int(x),int(y),1,1);
    p.drawText(int(x), int(y), schemeName().data());
    }
  }

void Interactive::moveEvent() {
  wake();
  for(const auto& p:attPos)
    if(p.user!=nullptr)
      p.user->wakeSociety();
  PlacedObject::moveEvent();
  if(isContainer())
    world.invalidateContainerIndex();
  visual.setObjMatrix(transform());
  }

float Interactive::extendedSearchRadius() const {
  float x = bbox[1].x-bbox[0].x;
  float y = bbox[1].y-bbox[0].y;
  float z = bbox[1].z-bbox[0].z;

  return std::max(x,std::max(y,z));
  }

std::string_view Interactive::Pos::posTag() const {
  if(name.rfind("_FRONT")==name.size()-6)
    return "FRONT";
  if(name.rfind("_BACK")==name.size()-5)
    return "BACK";
  return "";
  }

bool Interactive::Pos::isAttachPoint() const {
  /*
    ZS_POS0, ZS_POS0_FRONT, ZS_POS0_BACK, ZS_POS0_DIST
    ZS_POS1, ZS_POS1_FRONT, ZS_POS1_BACK,
    ZS_POS2, ZS_POS3, ...
  */
  return name.find("ZS_POS")==0;
  }

bool Interactive::Pos::isDistPos() const {
  return name.rfind("_DIST")==name.size()-5;
  }
