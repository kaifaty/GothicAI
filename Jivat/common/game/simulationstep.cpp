#include "simulationstep.h"

#include <chrono>
#include <thread>

#include "playercontrol.h"
#include "bodyobservations.h"
#include "bodycontroller.h"
#include "frameprofile.h"
#include "gameservices.h"
#include "game/gamehost.h"
#include "camera.h"
#include "world/benchhooks.h"
#include "world/simhooks.h"
#include "world/objects/npc.h"
#include "world/world.h"

bool SimulationStep::worldStep(uint64_t dt) {
  BodyController::pumpWatchdogs();
  const auto previous=BodyObservations::currentStep();
  BodyObservations::beginStep(previous+1);
  Bench::beforeWorldTick(dt);
  if(!GameHost::inst().tick(dt)) {
    BodyObservations::beginStep(previous);
    return false;
    }
  Bench::commitFrameDt();
  return true;
  }

bool SimulationStep::worldPlayerStep(uint64_t dt, PlayerControl& player,
                                      const std::function<void()>& afterFocus) {
  if(!worldStep(dt))
    return false;
  player.tickFocus();
  if(afterFocus)
    afterFocus();
  player.tickMove(dt);
  return true;
  }

bool SimulationStep::finishStep(uint64_t dt, PlayerControl& player,
                                 const std::function<void()>& updateCamera) {
  GameHost::inst().updateAnimation(dt);
  if(updateCamera)
    updateCamera();
  else
    observerCamera(dt);
  BodyController::postStep();
  SimHooks::trajectoryPostStep();
  { FrameProfile::Scope timing(FrameProfile::Zone::Observations); BodyObservations::sampleAll(); }
  const bool capture = Bench::tick(dt,player);
  if(dt>0)
    SimHooks::replayPostStep();
  // Animation LOD: the game and bench cameras have moved for this frame; NPCs they
  // now see get their pose before anything is drawn or captured.
  if(auto* world = GameServices::inst().world()) {
    world->catchUpAnimation();
    if(dt>0)
      Bench::sampleSocietyPose(*world);
    }
  return capture;
  }

bool SimulationStep::holdHeadlessFrame(PlayerControl& player, const std::function<void()>& finishLoad) {
  using State = GameHost::LoadState;
  const auto state = GameHost::inst().loadState();
  if(state==State::Loading || state==State::Saving) {
    // The loader still owns the session. Even a zero-time finish would access actors.
    std::this_thread::sleep_for(std::chrono::milliseconds(1));
    return true;
    }
  if(state!=State::Idle)
    finishLoad();
  else if(!Bench::simulationFrozen())
    return false;

  // Publish a new session or progress a streaming wait without spending a frame.
  finishStep(0,player);
  return true;
  }

void SimulationStep::FramePacing::togglePause() {
  mode = mode==Mode::Running ? Mode::Suspended : Mode::Running;
  }

void SimulationStep::FramePacing::requestSingleStep() {
  if(mode==Mode::Suspended)
    mode = Mode::Step;
  }

uint64_t SimulationStep::FramePacing::prepare(uint64_t rawDt) {
  if(mode==Mode::Step) {
    mode = Mode::Suspended;
    rawDt = 1000/60; // Manual step only supplies the fallback for an inactive bench.
    }
  return Bench::frameDt(rawDt);
  }

void SimulationStep::observerCamera(uint64_t dt) {
  auto camera = GameServices::inst().camera();
  auto player = GameServices::inst().player();
  if(camera==nullptr || (player && player->inTransit()))
    return;

  if(player!=nullptr && !camera->isCutscene() && !camera->isFree()) {
    camera->setAimAnchor(player->position());
    auto spin = camera->spin();
    if(player->interactive()==nullptr && !player->isDown() && !player->isLiveRagdollFall())
      spin.y = player->rotation();
    if(player->isDive() && !camera->isMarvin())
      spin.x = -player->rotationY();
    camera->setSpin(spin);
    camera->setTarget(player->cameraBone(camera->isFirstPerson()));
    }
  if(dt==0)
    return;

  if(camera->isToggleEnabled() && !camera->isCutscene()) {
    auto mode = Camera::Normal;
    if(!camera->isFree()) {
      if(camera->isFirstPerson())
        mode = Camera::FirstPerson;
      else if(player!=nullptr) {
        if(player->interactive()!=nullptr)
          mode = Camera::Mobsi;
        else if(player->isDead())
          mode = Camera::Death;
        else if(player->isLiveRagdollFall())
          mode = Camera::Normal;
        else if(player->isDive())
          mode = Camera::Dive;
        else if(player->isSwim())
          mode = Camera::Swim;
        else if(player->isFallingDeep())
          mode = Camera::Fall;
        else {
          switch(player->weaponState()) {
            case WeaponState::Fist:
            case WeaponState::W1H:
            case WeaponState::W2H: mode = Camera::Melee; break;
            case WeaponState::Bow:
            case WeaponState::CBow:
              mode = Camera::Ranged;
              break;
            case WeaponState::Mage: mode = Camera::Melee; break;
            case WeaponState::NoWeapon: break;
            }
          }
        }
      }
    camera->setMode(mode);
    }
  camera->tick(dt);
  }
