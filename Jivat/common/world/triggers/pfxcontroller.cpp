#include "pfxcontroller.h"

#include "world/world.h"
#include "graphics/pfx/particlefx.h"
#include "game/serialize.h"
#include "gameservices.h"

PfxController::PfxController(const Placement& placement, const WorldEntities::Particle& ctrl)
  :SignalReceiver(placement) {
  killWhenDone = ctrl.killWhenDone;

  if(const ParticleFx* view = GameServices::inst().loadParticleFx(ctrl.visual)) {
    visual = PfxEmitter(owner,view);
    visual.setActive(true);
    visual.setLooped(true);
    }

  if(const ParticleFx* view = GameServices::inst().loadParticleFx(ctrl.effect)) {
    lifeTime = view->maxLifetime();
    pfx = PfxEmitter(owner,view);
    pfx.setActive(ctrl.running);
    pfx.setLooped(true);
    }
  }

void PfxController::save(Serialize& fout) const {
  SignalReceiver::save(fout);
  fout.write(killed,lifeTime,pfx.isActive());
  }

void PfxController::load(Serialize& fin) {
  SignalReceiver::load(fin);
  bool active = false;
  fin.read(killed,lifeTime,active);
  pfx.setActive(active);

  if(killed!=std::numeric_limits<uint64_t>::max())
    enableTicks();
  }

void PfxController::onTrigger(const TriggerEvent&) {
  if(killed<owner.tickCount())
    return;
  pfx.setActive(true);
  if(killWhenDone) {
    killed = owner.tickCount() + lifeTime;
    enableTicks();
    }
  }

void PfxController::onUntrigger(const TriggerEvent&) {
  pfx.setActive(false);
  }

void PfxController::move(const Tempest::Matrix4x4& transform) {
  SignalReceiver::move(transform);
  visual.setObjMatrix(transform);
  pfx.setObjMatrix(transform);
  }

void PfxController::tick(uint64_t /*dt*/) {
  if(killed<owner.tickCount()) {
    disableTicks();
    pfx.setActive(false);
    }
  }
