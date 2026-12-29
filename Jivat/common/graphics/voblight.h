#pragma once

#include <array>

#include "sceneinstance.h"
#include "graphics/pfx/pfxmotion.h"

namespace VobLayer {

// A layer light's flame size in cm ("source_cm"): the soft edge of its shadow (VSM, light.frag); 6, a torch, else
using WorldEntities::DefaultLightSourceCm;
using WorldEntities::LampExtra;

struct Added {
  virtual ~Added() = default;
  std::string key;
  };
struct Emitter final : WorldEntities::SceneEntry, Added {
  PfxMotion::Flicker flicker; // the flame's signal ("flicker"), off by default
  };
// What the layer knows of a lamp beyond the base's fields: of a lamp it adds and of a base lamp it edits in place
struct Light final : WorldEntities::SceneEntry, Added, LampExtra {};
// A base lamp edited in place ("light"): the same id, place and tree, so the saved state of the base still fits it
struct BaseLight final : WorldEntities::SceneEntry, LampExtra {
  explicit BaseLight(const WorldEntities::SceneEntry& base) : SceneEntry(base) {
    if(auto* extra=dynamic_cast<const LampExtra*>(&base)) static_cast<LampExtra&>(*this)=*extra;
    lamp=std::make_shared<asset::LightPreset>(*base.lamp);
    }
  };

float lightSourceCm(const WorldEntities::SceneEntry& vob);
// A lamp's own limit of the light near it ("near"), in units of its light at the range (light.frag); 0: the
// common limit (Renderer lampNearKnee). Of a lamp the layer adds or of a base lamp it edits in place ("light")
float lightNear(const WorldEntities::SceneEntry& vob);
// The flame's signal of a layer emitter ("flicker") or of the emitter a lamp names ("flicker_from": a layer lamp
// or a base lamp edited in place), with the light's trembling in cm ("jitter_cm"); nullptr for other vobs (pfxmotion.h)
const PfxMotion::Flicker* flicker(const WorldEntities::SceneEntry& vob, float* jitterCm = nullptr, float* swayHz = nullptr);
// Where a base lamp's light sits from the lamp itself ("offset_cm"), cm along the world's axes. The lamp keeps its
// place, which its saved state is bound to; its light follows the flame of a model the layer put there
std::array<float,3> lightOffset(const WorldEntities::SceneEntry& vob);

} // namespace VobLayer
