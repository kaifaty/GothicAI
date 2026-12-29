#include "testbench_internal.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <vector>

#include "graphics/clothgpu.h"
#include "graphics/clothgpu_armor.h"
#include "graphics/mesh/skeleton.h"
#include "graphics/worldview.h"
#include "world/objects/npc.h"
#include "world/world.h"

namespace testbench_detail {

namespace {

using Tempest::Matrix4x4;
using Tempest::Vec3;
using Tempest::Vec4;

struct AttachedCape final {
  Npc*           npc = nullptr;
  ClothGpu::Item item;
  };

struct ClothGpuBenchState final {
  const ClothGpu*            owner = nullptr;
  std::vector<AttachedCape>  capes;
  std::vector<ClothGpu::Item> statics;
  };

ClothGpuBenchState& benchState() {
  static ClothGpuBenchState st;
  return st;
  }

Matrix4x4 makeBasis(const Vec3& right, const Vec3& up, const Vec3& back, const Vec3& origin) {
  Matrix4x4 m = Matrix4x4::mkIdentity();
  m.set(0, 0, right.x);  m.set(0, 1, right.y);  m.set(0, 2, right.z);
  m.set(1, 0, up.x);     m.set(1, 1, up.y);     m.set(1, 2, up.z);
  m.set(2, 0, back.x);   m.set(2, 1, back.y);   m.set(2, 2, back.z);
  m.set(3, 0, origin.x); m.set(3, 1, origin.y); m.set(3, 2, origin.z);
  return m;
  }

bool boneWorldPos(const Npc& npc, const Skeleton* sk, BoneRole role, Vec3& out) {
  if(sk == nullptr)
    return false;
  const size_t idx = sk->findRole(role);
  if(idx == SkeletonProfile::Invalid)
    return false;
  Vec3 p(0.f, 0.f, 0.f);
  npc.renderedBone(idx).project(p);
  if(!std::isfinite(p.x) || !std::isfinite(p.y) || !std::isfinite(p.z))
    return false;
  if((p - npc.position()).length() > 300.f)
    return false;
  out = p;
  return true;
  }

ClothGpuCfg::CapsuleGpu makeCap(const Vec3& a, const Vec3& b, float radius, float friction = 0.25f) {
  ClothGpuCfg::CapsuleGpu c;
  c.aRadius = {a.x, a.y, a.z, radius};
  c.bPad    = {b.x, b.y, b.z, friction};
  return c;
  }

void updateNpcCape(const Npc& npc, ClothGpu::Item& item) {
  const Vec3  pos = npc.position();
  const float yaw = npc.rotationRad();
  Vec3 fwd, right;
  ClothGpuCfg::basisFromYaw(yaw, fwd, right);
  const Vec3  up(0.f, 1.f, 0.f);

  const Skeleton* sk = npc.visualSkeleton();
  Vec3 neck   = pos + up * 144.f;
  Vec3 chest  = pos + up * 124.f;
  Vec3 pelvis = pos + up * 92.f;
  Vec3 lThigh = pelvis - right * 11.f;
  Vec3 rThigh = pelvis + right * 11.f;
  Vec3 lCalf  = pos + up * 48.f - right * 11.f;
  Vec3 rCalf  = pos + up * 48.f + right * 11.f;
  Vec3 lFoot  = pos + up * 8.f  - right * 11.f;
  Vec3 rFoot  = pos + up * 8.f  + right * 11.f;
  Vec3 lArm   = neck - up * 6.f - right * 20.f;
  Vec3 rArm   = neck - up * 6.f + right * 20.f;
  Vec3 lElb   = lArm - up * 26.f;
  Vec3 rElb   = rArm - up * 26.f;

  Vec3 p{};
  bool hasNeck = false;
  if(boneWorldPos(npc, sk, BoneRole::Neck, p)) {
    neck    = p;
    hasNeck = true;
    }
  if(boneWorldPos(npc, sk, BoneRole::UpperChest, p) || boneWorldPos(npc, sk, BoneRole::Chest, p)) {
    chest = p;
    if(!hasNeck)
      neck = chest + up * 24.f;
    }
  if(boneWorldPos(npc, sk, BoneRole::Pelvis, p))
    pelvis = p;
  if(boneWorldPos(npc, sk, BoneRole::LeftThigh, p))
    lThigh = p;
  if(boneWorldPos(npc, sk, BoneRole::RightThigh, p))
    rThigh = p;
  if(boneWorldPos(npc, sk, BoneRole::LeftCalf, p))
    lCalf = p;
  if(boneWorldPos(npc, sk, BoneRole::RightCalf, p))
    rCalf = p;
  if(boneWorldPos(npc, sk, BoneRole::LeftFoot, p))
    lFoot = p;
  if(boneWorldPos(npc, sk, BoneRole::RightFoot, p))
    rFoot = p;
  if(boneWorldPos(npc, sk, BoneRole::LeftUpperArm, p))
    lArm = p;
  if(boneWorldPos(npc, sk, BoneRole::RightUpperArm, p))
    rArm = p;
  if(boneWorldPos(npc, sk, BoneRole::LeftLowerArm, p))
    lElb = p;
  if(boneWorldPos(npc, sk, BoneRole::RightLowerArm, p))
    rElb = p;

  // Clasp cape high across the collar / shoulder blades so it drapes naturally over the upper back
  const Vec3 anchorPos = neck - up * 4.f - fwd * 13.f;
  item.setAnchor(makeBasis(right, up, -fwd, anchorPos));
  item.setFloorY(pos.y, true);

  ClothGpuCfg::CapsuleGpu caps[8] = {
    makeCap(pelvis + up * 6.f, chest + up * 8.f,  17.f, 0.28f),
    makeCap(pelvis - right * 9.f, pelvis + right * 9.f, 17.f, 0.28f),
    makeCap(lThigh, lCalf, 12.f, 0.22f),
    makeCap(rThigh, rCalf, 12.f, 0.22f),
    makeCap(lCalf,  lFoot, 10.f, 0.18f),
    makeCap(rCalf,  rFoot, 10.f, 0.18f),
    makeCap(lArm,   lElb,  10.f, 0.22f),
    makeCap(rArm,   rElb,  10.f, 0.22f),
    };
  item.setCapsules(caps, 8u);
  }

void ensureOwner(ClothGpu* cg) {
  auto& st = benchState();
  if(st.owner != cg) {
    // WorldView changed or closed; release handles before binding new owner.
    st.capes.clear();
    st.statics.clear();
    st.owner = cg;
    }
  }

std::string clothGpuFields(const World& w, const ClothGpu* cg) {
  if(cg == nullptr)
    return "\"solver\":false";
  const auto s = cg->stats();
  const auto c = w.clothGpuCapes();
  const auto* pl = w.player();
  return "\"solver\":true,\"enabled\":" + std::string(s.enabled ? "true" : "false") +
         ",\"initialized\":" + std::string(s.initialized ? "true" : "false") +
         ",\"slots\":" + std::to_string(s.slotCount) +
         ",\"cape_wearers\":" + std::to_string(c.wearers) +
         ",\"live_capes\":" + std::to_string(c.live) +
         ",\"capes_given\":" + std::to_string(c.given) +
         ",\"hero_cape\":" + std::string(c.hero ? "true" : "false") +
         ",\"hero_swims\":" + std::string(pl != nullptr && (pl->isSwim() || pl->isDive()) ? "true" : "false") +
         ",\"active_cloths\":" + std::to_string(s.activeCloths) +
         ",\"active_verts\":" + std::to_string(s.activeVerts) +
         ",\"active_tris\":" + std::to_string(s.activeTris) +
         ",\"sim_us\":" + std::to_string(s.simUs) +
         ",\"vram_bytes\":" + std::to_string(s.vramBytes);
  }

} // namespace

void tickClothGpu(World& w) {
  auto* cg = w.view() != nullptr ? w.view()->clothGpuRenderer() : nullptr;
  auto& st = benchState();
  if(cg == nullptr || st.owner != cg || st.capes.empty())
    return;
  for(auto& c : st.capes) {
    if(c.npc != nullptr && !c.item.isEmpty())
      updateNpcCape(*c.npc, c.item);
    }
  }

// Test bench command for Stage 2 GPU XPBD cloth solver (docs/physics-fx-architecture.md):
//   clothgpu on|off|default|clear|stats
//   clothgpu hero [cape|silk|heavy]
//   clothgpu banner <banner|flag|awning|curtain> [fwdCm upCm rightCm [yawDeg]]
//   clothgpu crowd <count>
//   clothgpu frost <0..1>
bool clothGpuCommand(const std::vector<std::string>& a, World& w) {
  if(a.size() < 2 || a[0] != "clothgpu")
    return false;

  auto* cg = w.view() != nullptr ? w.view()->clothGpuRenderer() : nullptr;
  ensureOwner(cg);
  auto& st = benchState();

  if(a[1] == "on" || a[1] == "1") {
    ClothGpuCfg::setBenchSwitch(1);
    return true;
    }
  if(a[1] == "off" || a[1] == "0") {
    ClothGpuCfg::setBenchSwitch(0);
    return true;
    }
  if(a[1] == "default") {
    ClothGpuCfg::setBenchSwitch(-1);
    return true;
    }
  if(a[1] == "clear") {
    st.capes.clear();
    st.statics.clear();
    w.clearClothGpu();
    if(cg != nullptr)
      cg->clear();
    return true;
    }
  if(a[1] == "stats") {
    event("clothgpu_stats", clothGpuFields(w, cg));
    return true;
    }
  if(a[1] == "frost") {
    const float frost = a.size() > 2 ? std::strtof(a[2].c_str(), nullptr) : 0.f;
    for(auto& c : st.capes)
      c.item.setFrostBurn(frost, 0.f);
    for(auto& s : st.statics)
      s.setFrostBurn(frost, 0.f);
    return true;
    }
  if(a[1] == "hero") {
    auto* pl = w.player();
    if(cg == nullptr || pl == nullptr)
      return true;
    ClothGpuCfg::Preset preset = ClothGpuCfg::Preset::HeroCape;
    if(a.size() > 2 && !ClothGpuCfg::parsePreset(a[2], preset))
      arenaAbort("clothgpu hero unknown preset: " + a[2]);
    // Replace any existing hero cape
    st.capes.erase(std::remove_if(st.capes.begin(), st.capes.end(),
      [pl](const AttachedCape& c) { return c.npc == pl; }), st.capes.end());
    auto item = cg->add(ClothGpuCfg::presetDesc(preset), Matrix4x4::mkIdentity());
    if(!item.isEmpty()) {
      updateNpcCape(*pl, item);
      item.forceReset();
      st.capes.push_back({pl, std::move(item)});
      }
    return true;
    }
  if(a[1] == "banner") {
    auto* pl = w.player();
    if(cg == nullptr || pl == nullptr)
      return true;
    if(a.size() < 3)
      arenaAbort("clothgpu banner expects <banner|flag|awning|curtain> [fwdCm upCm rightCm [yawDeg]]");
    ClothGpuCfg::Preset preset = ClothGpuCfg::Preset::Banner;
    if(!ClothGpuCfg::parsePreset(a[2], preset))
      arenaAbort("clothgpu banner unknown preset: " + a[2]);
    const float fwdCm   = a.size() > 3 ? std::strtof(a[3].c_str(), nullptr) : 340.f;
    const float upCm    = a.size() > 4 ? std::strtof(a[4].c_str(), nullptr) : 280.f;
    const float rightCm = a.size() > 5 ? std::strtof(a[5].c_str(), nullptr) : 0.f;
    const float yawOff  = a.size() > 6 ? (std::strtof(a[6].c_str(), nullptr) * 0.0174532925f) : 0.f;

    const Vec3  pos = pl->position();
    const float yaw = pl->rotationRad();
    const Vec3  fwd(std::sin(yaw), 0.f, std::cos(yaw));
    const Vec3  right(-std::cos(yaw), 0.f, std::sin(yaw));
    const Vec3  origin(pos.x + fwd.x * fwdCm + right.x * rightCm,
                       pos.y + upCm,
                       pos.z + fwd.z * fwdCm + right.z * rightCm);

    const float cy = yaw + yawOff;
    const Vec3  cfwd(std::sin(cy), 0.f, std::cos(cy));
    const Vec3  cright(-std::cos(cy), 0.f, std::sin(cy));
    const Vec3  up(0.f, 1.f, 0.f);

    const auto desc = ClothGpuCfg::presetDesc(preset);
    auto       item = cg->add(desc, makeBasis(cright, up, -cfwd, origin));
    if(!item.isEmpty()) {
      item.setFloorY(pos.y, desc.hasFloor);
      if(preset == ClothGpuCfg::Preset::Flag) {
        // Vertical pole capsule along col == 0
        ClothGpuCfg::CapsuleGpu pole = makeCap(origin - up * 160.f, origin + up * 60.f, 5.f, 0.2f);
        item.setCapsules(&pole, 1u);
        }
      st.statics.push_back(std::move(item));
      }
    return true;
    }
  if(a[1] == "crowd") {
    auto* pl = w.player();
    if(cg == nullptr || pl == nullptr)
      return true;
    const uint32_t targetCount = a.size() > 2
      ? std::min<uint32_t>(uint32_t(std::max(1, std::atoi(a[2].c_str()))), ClothGpuCfg::MaxCloths)
      : 160u;

    st.capes.clear();
    st.statics.clear();
    cg->clear();

    const Vec4 paletteMain[6] = {
      {0.44f, 0.11f, 0.10f, 0.80f}, // Khorinis crimson
      {0.13f, 0.22f, 0.39f, 0.76f}, // Guard navy
      {0.16f, 0.29f, 0.17f, 0.84f}, // Hunter green
      {0.50f, 0.38f, 0.20f, 0.84f}, // Ochre linen
      {0.21f, 0.18f, 0.15f, 0.90f}, // Charcoal cloak
      {0.34f, 0.14f, 0.24f, 0.78f}, // Merchant burgundy
      };
    const Vec4 paletteTrim[6] = {
      {0.74f, 0.56f, 0.24f, 0.0f},
      {0.72f, 0.74f, 0.78f, 0.0f},
      {0.46f, 0.34f, 0.20f, 0.0f},
      {0.34f, 0.22f, 0.14f, 0.0f},
      {0.38f, 0.27f, 0.17f, 0.0f},
      {0.76f, 0.60f, 0.28f, 0.0f},
      };

    uint32_t created = 0u;
    // 1. Attach live capes to nearby NPCs (including hero first)
    auto attachNpc = [&](Npc* npc) {
      if(npc == nullptr || created >= targetCount)
        return;
      auto desc = ClothGpuCfg::presetDesc(ClothGpuCfg::Preset::HeroCape);
      desc.colorMain = paletteMain[created % 6u];
      desc.colorTrim = paletteTrim[created % 6u];
      auto item = cg->add(desc, Matrix4x4::mkIdentity());
      if(!item.isEmpty()) {
        updateNpcCape(*npc, item);
        item.forceReset();
        st.capes.push_back({npc, std::move(item)});
        ++created;
        }
      };

    attachNpc(pl);
    w.detectNpc(pl->position(), 4500.f, [&](Npc& n) {
      if(&n != pl && !n.isDown() && created < targetCount)
        attachNpc(&n);
      });

    // 2. Fill remaining slots up to targetCount with banners/flags in an open plaza grid around hero
    const Vec3  pos = pl->position();
    const float yaw = pl->rotationRad();
    const Vec3  fwd(std::sin(yaw), 0.f, std::cos(yaw));
    const Vec3  right(-std::cos(yaw), 0.f, std::sin(yaw));
    const Vec3  up(0.f, 1.f, 0.f);

    uint32_t gridIdx = 0u;
    while(created < targetCount) {
      const uint32_t col = gridIdx % 14u;
      const uint32_t row = gridIdx / 14u;
      ++gridIdx;
      const float rOff = (float(col) - 6.5f) * 145.f;
      const float fOff = 260.f + float(row) * 165.f;
      const float hOff = 250.f + float((row + col) & 1u) * 45.f;
      const Vec3  org(pos.x + fwd.x * fOff + right.x * rOff,
                      pos.y + hOff,
                      pos.z + fwd.z * fOff + right.z * rOff);
      const auto preset = ((gridIdx % 3u) == 0u) ? ClothGpuCfg::Preset::Flag : ClothGpuCfg::Preset::Banner;
      auto desc = ClothGpuCfg::presetDesc(preset);
      desc.colorMain = paletteMain[created % 6u];
      desc.colorTrim = paletteTrim[created % 6u];
      auto item = cg->add(desc, makeBasis(right, up, -fwd, org));
      if(item.isEmpty())
        break;
      item.setFloorY(pos.y, true);
      st.statics.push_back(std::move(item));
      ++created;
      }
    return true;
    }

  arenaAbort("clothgpu expects on|off|default|clear|stats|hero|banner|crowd|frost");
  return true;
  }

} // namespace testbench_detail
