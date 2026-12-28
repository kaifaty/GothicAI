#include "earthquake.h"

#include <Tempest/Log>

using namespace Tempest;

Earthquake::Earthquake(const Placement& placement)
  :SignalReceiver(placement) {
  }

void Earthquake::onTrigger(const TriggerEvent& evt) {
  Log::d("TODO: earthquake, \"", name() , "\"");
  }
