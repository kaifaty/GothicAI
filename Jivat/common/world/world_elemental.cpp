#include "world.h"
#include "game/gamerules.h"
#include "worldobjects.h"

#include "graphics/worldview.h"
#include "physics/dynamicworld.h"
#include "physics/elementalfield.h"
#include "world/objects/npc.h"
#include "world/statuseffects.h"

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
  wobj().emitPhysicsNoise(noise);
  }

void World::registerElementalStatusDefs(StatusEffectSystem& sys) {
  if(sys.findDef("elemental.burn") == nullptr) {
    StatusDef burn;
    burn.id                     = "elemental.burn";
    burn.tags                   = StatusTag::Debuff | StatusTag::Fire | StatusTag::DoT;
    burn.dispelsTags            = StatusTag::Frost | StatusTag::Wet;
    burn.stackPolicy            = StatusStackPolicy::Refresh;
    burn.maxStacks              = 1;
    burn.durationMs             = 3000u;
    burn.tickIntervalMs         = 1000u;
    burn.modifiers.hpTickDelta  = -6;
    sys.registerDef(std::move(burn));
    }
  if(sys.findDef("elemental.chill") == nullptr) {
    StatusDef chill;
    chill.id                          = "elemental.chill";
    chill.tags                        = StatusTag::Debuff | StatusTag::Frost | StatusTag::Slow;
    chill.dispelsTags                 = StatusTag::Fire;
    chill.stackPolicy                 = StatusStackPolicy::Refresh;
    chill.maxStacks                   = 1;
    chill.durationMs                  = 3500u;
    chill.modifiers.moveSpeedScale    = 0.68f;
    chill.modifiers.staminaRegenScale = 0.70f;
    sys.registerDef(std::move(chill));
    }
  if(sys.findDef("elemental.wet") == nullptr) {
    StatusDef wet;
    wet.id                       = "elemental.wet";
    wet.tags                     = StatusTag::Wet;
    wet.dispelsTags              = StatusTag::Fire;
    wet.stackPolicy              = StatusStackPolicy::Refresh;
    wet.maxStacks                = 1;
    wet.durationMs               = 4000u;
    wet.modifiers.moveSpeedScale = 0.94f;
    sys.registerDef(std::move(wet));
    }
  }

void World::elementalActorStatusCounts(uint32_t& outBurning, uint32_t& outChilled) const {
  outBurning = 0u;
  outChilled = 0u;
  const auto& st = wobj().statuses();
  if(st.activeActorCount() == 0u)
    return;
  auto countOne = [&](const Npc* npc) {
    if(npc == nullptr || npc->isDead())
      return;
    if(st.hasStatus(npc, "elemental.burn"))
      ++outBurning;
    if(st.hasStatus(npc, "elemental.chill"))
      ++outChilled;
    };
  const Npc* pl = player();
  countOne(pl);
  for(const Npc* npc : wobj().npcNearList()) {
    if(npc != pl)
      countOne(npc);
    }
  }

void World::tickElemental(uint64_t dt) {
  if(wview == nullptr || wdynamic == nullptr)
    return;
  auto& field = wview->elementalField();
  Npc*  pl    = player();
  const Tempest::Vec3 observer = pl != nullptr ? pl->position() : Tempest::Vec3();
  wdynamic->tickElemental(field, float(dt) * 0.001f, observer, pl != nullptr);

  // Zero cost when idle: skip NPC status sampling completely if no active elemental cells exist.
  if(!ElementalCfg::enabled() || field.empty())
    return;

  auto& st = wobj().statuses();
  registerElementalStatusDefs(st);
  const uint64_t nowMs   = tickCount();
  constexpr float maxR2  = 4800.f * 4800.f;

  auto sampleNpc = [&](Npc* npc) {
    if(npc == nullptr || npc->isDead())
      return;
    const Tempest::Vec3 pos = npc->position();
    if(pl != nullptr && npc != pl) {
      const float dx = pos.x - observer.x;
      const float dz = pos.z - observer.z;
      if(dx * dx + dz * dz > maxR2)
        return;
      }
    const auto s = field.sample(pos);
    if(s.temp >= 0.45f)
      st.apply(npc, "elemental.burn", nowMs, nullptr);
    else if(s.frost >= 0.45f)
      st.apply(npc, "elemental.chill", nowMs, nullptr);
    else if(s.wet >= 0.55f)
      st.apply(npc, "elemental.wet", nowMs, nullptr);
    };

  sampleNpc(pl);
  for(Npc* npc : wobj().npcNearList()) {
    if(npc != pl)
      sampleNpc(npc);
    }
  }

void World::saveElementalField(SaveArchive& fout) const {
  if(wview == nullptr)
    return;
  wview->elementalField().save(fout);
  }

void World::loadElementalField(SaveArchive& fin) {
  registerElementalStatusDefs(wobj().statuses());
  if(wdynamic != nullptr)
    wdynamic->clearElemental();
  if(wview == nullptr)
    return;
  wview->elementalField().load(fin);
  }
