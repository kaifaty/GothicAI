#pragma once

#include <Tempest/Point>

#include <cstddef>
#include <cstdlib>
#include <string_view>
#include <vector>

namespace Tempest {
class Matrix4x4;
}

class ProtoMesh;
class Skeleton;
class RenderRig;

// Automatic detection of armor helmets, hoods, and hats covering BIP01 HEAD so custom strand hair
// (HairCrown, HairDynamic ponytail, HairShort) and head.glb's `hair` tie submesh hide cleanly under
// headgear while keeping facial hair (Beard, Stubble, Eyebrows) visible for open-face helmets & hats.
// Switch: OPENGOTHIC_HELMET_HIDE_HAIR=0 disables automatic hiding.
namespace HairHelmet {

// In Gothic's BIP01 HEAD local frame (+X = up):
// - Bare bodies & non-helmet armors (incl. MPFB HUM_BODY_HERO) have head-weighted neck rings <= 12 cm.
// - Open-nape hats sitting on top of hair (ARMOR_PIR_H_ADDON tricorn) reach 25.8 cm and look best with hair kept.
// - Full skull-covering helmets, hoods, and wigs (ARMOR_PAL_M/H/SKELETON, ARMOR_DJG_M/H, ARMOR_DEMENTOR,
//   ARMOR_JUDGE) reach >= 27.2 cm.
inline constexpr float HeadCrownThresholdCm = 26.5f;

inline bool enabled() {
  const char* env = std::getenv("OPENGOTHIC_HELMET_HIDE_HAIR");
  if(env == nullptr || env[0] == '\0')
    return true;
  const std::string_view v(env);
  return !(v == "0" || v == "off" || v == "false" || v == "no");
  }

inline bool pointsCoverHead(const Tempest::Vec3* headLocalPts, size_t count) {
  if(headLocalPts == nullptr)
    return false;
  for(size_t i = 0; i < count; ++i) {
    if(headLocalPts[i].x >= HeadCrownThresholdCm)
      return true;
    }
  return false;
  }

inline bool pointsCoverHead(const std::vector<Tempest::Vec3>& headLocalPts) {
  return pointsCoverHead(headLocalPts.data(), headLocalPts.size());
  }

bool bodyCoversHead(const ProtoMesh*          body,
                    const Skeleton*           sk,
                    const RenderRig*          rig,
                    const Tempest::Matrix4x4* rigBind,
                    size_t                    rigCount);

} // namespace HairHelmet
