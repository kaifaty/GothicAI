#include "world.h"

#include "graphics/worldview.h"
#include "physics/dynamicworld.h"
#include "physics/elementalfield.h"
#include "world/objects/npc.h"

#include <algorithm>
#include <cctype>
#include <string>

// Stage 4 of docs/physics-fx-architecture.md:
// RPG-layer wiring for ElementalField: spell classification & impact deposition,
// DynamicWorld elemental tick (ice bridges + prop burning/embrittlement),
// save/load integration, and AI noise perception.
namespace {

std::string upperTag(std::string_view raw) {
  std::string out(raw);
  for(auto& ch : out)
    ch = char(std::toupper(static_cast<unsigned char>(ch)));
  return out;
  }

void spellElementParams(const std::string& tag, World::SpellElement elem,
                        float& outRadiusCm, float& outIntensity) {
  if(elem == World::SpellElement::Fire) {
    if(tag == "FIRERAIN" || tag == "FIRESTORM") {
      outRadiusCm  = 520.f;
      outIntensity = 1.0f;
      } else if(tag == "INSTANTFIREBALL" || tag == "CHARGEFIREBALL" || tag == "FIREBALL" || tag == "PYROKINESIS") {
      outRadiusCm  = 340.f;
      outIntensity = 1.0f;
      } else {
      outRadiusCm  = 240.f;
      outIntensity = 0.85f;
      }
    return;
    }
  if(elem == World::SpellElement::Ice) {
    if(tag == "ICEWAVE" || tag == "ICESTORM") {
      outRadiusCm  = 540.f;
      outIntensity = 1.0f;
      } else if(tag == "ICECUBE" || tag == "ICEBLOCK") {
      outRadiusCm  = 340.f;
      outIntensity = 1.0f;
      } else {
      outRadiusCm  = 260.f;
      outIntensity = 0.90f;
      }
    return;
    }
  // Water
  outRadiusCm  = (tag == "GEYSER") ? 420.f : 340.f;
  outIntensity = 1.0f;
  }

} // namespace

World::SpellElement World::classifySpellElement(std::string_view spellTag) {
  if(spellTag.empty())
    return SpellElement::None;
  const std::string tag = upperTag(spellTag);

  if(tag == "FIREBOLT" || tag == "INSTANTFIREBALL" || tag == "CHARGEFIREBALL" ||
     tag == "FIREBALL" || tag == "FIRESTORM" || tag == "FIRERAIN" ||
     tag == "PYROKINESIS" || tag == "SMALLFIRESTORM" ||
     tag.find("FIRE") != std::string::npos || tag.find("PYRO") != std::string::npos)
    return SpellElement::Fire;

  if(tag == "ICEBOLT" || tag == "ICECUBE" || tag == "ICEBLOCK" ||
     tag == "ICELANCE" || tag == "ICEWAVE" || tag == "ICESTORM" ||
     tag.find("ICE") != std::string::npos || tag.find("FROST") != std::string::npos)
    return SpellElement::Ice;

  if(tag == "WATERFIST" || tag == "GEYSER" || tag.find("WATER") != std::string::npos)
    return SpellElement::Water;

  return SpellElement::None;
  }

void World::applySpellElemental(int32_t spellId, const Tempest::Vec3& point, Npc* caster) {
  if(spellId < 0)
    return;
  applySpellElementalTag(rules().spellTag(spellId), point, caster);
  }

void World::applySpellElementalTag(std::string_view spellTag, const Tempest::Vec3& point, Npc* /*caster*/) {
  if(!ElementalCfg::enabled() || wview == nullptr)
    return;
  const auto elem = classifySpellElement(spellTag);
  if(elem == SpellElement::None)
    return;

  const std::string tag = upperTag(spellTag);
  float radiusCm  = 300.f;
  float intensity = 0.95f;
  spellElementParams(tag, elem, radiusCm, intensity);

  auto& field = wview->elementalField();
  PhysicsNoise noise;
  noise.position = point;
  noise.radius   = 1400.f;
  noise.volume   = 0.7f;
  noise.impulse  = 60.f;

  switch(elem) {
    case SpellElement::Fire:
      field.addFire(point, radiusCm, intensity, 1.f);
      noise.what     = "fire spell";
      noise.material = MAT_WOOD;
      noise.surface  = asset::MaterialGroup::WOOD;
      break;
    case SpellElement::Ice:
      field.addFrost(point, radiusCm, intensity);
      noise.what     = "ice spell";
      noise.material = MAT_GLAS;
      noise.surface  = asset::MaterialGroup::WATER;
      break;
    case SpellElement::Water:
      field.addWater(point, radiusCm, intensity);
      noise.what     = "water spell";
      noise.material = MAT_CLAY;
      noise.surface  = asset::MaterialGroup::WATER;
      break;
    case SpellElement::None:
      return;
    }

  // Forward elemental outburst directly to AI NPC perception (existing v36 npc_event noise).
  wobj.emitPhysicsNoise(noise);
  }

void World::tickElemental(uint64_t dt) {
  if(wview == nullptr || wdynamic == nullptr)
    return;
  const auto* pl = player();
  const Tempest::Vec3 observer = pl != nullptr ? pl->position() : Tempest::Vec3();
  wdynamic->tickElemental(wview->elementalField(), float(dt) * 0.001f, observer, pl != nullptr);
  }

void World::saveElementalField(SaveArchive& fout) const {
  if(wview == nullptr)
    return;
  wview->elementalField().save(fout);
  }

void World::loadElementalField(SaveArchive& fin) {
  if(wdynamic != nullptr)
    wdynamic->clearElemental();
  if(wview == nullptr)
    return;
  wview->elementalField().load(fin);
  }
