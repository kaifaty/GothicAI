#pragma once

#include "physics/dynamicworldtypes.h"

class Npc;

DynamicWorldTypes::NavigationRayResult navigationRay(const DynamicWorld& physics, const Tempest::Vec3& from,
                                                const Tempest::Vec3& to, const Npc* except);
