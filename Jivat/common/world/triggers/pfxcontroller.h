#pragma once

#include "abstracttrigger.h"
#include "world/objects/pfxemitter.h"

class World;

class PfxController : public SignalReceiver {
  public:
    PfxController(const Placement& placement, const WorldEntities::Particle& ctrl);

    void save(Serialize &fout) const override;
    void load(Serialize &fin) override;

  private:
    void onTrigger(const TriggerEvent& evt) override;
    void onUntrigger(const TriggerEvent& evt) override;
    void move(const Tempest::Matrix4x4& transform) override;
    void tick(uint64_t dt) override;

    PfxEmitter visual;
    PfxEmitter pfx;
    uint64_t   killed   = std::numeric_limits<uint64_t>::max();
    uint64_t   lifeTime = 0;
    bool       killWhenDone;
  };
