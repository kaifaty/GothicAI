#pragma once

#include "abstracttrigger.h"

class World;

class Earthquake : public SignalReceiver {
  public:
    Earthquake(const Placement& placement);

    void onTrigger(const TriggerEvent& evt) override;

  private:

  };
