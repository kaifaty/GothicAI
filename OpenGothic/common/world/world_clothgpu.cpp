#include "world.h"
#include "definitionjson.h"

#include "graphics/clothgpu.h"
#include "graphics/clothgpu_armor.h"
#include "graphics/mesh/skeleton.h"
#include "graphics/worldview.h"
#include "physics/elementalfield.h"
#include "world/objects/item.h"
#include "world/objects/npc.h"

#include <algorithm>
#include <cmath>
#include <string>
#include <unordered_map>
#include <vector>

namespace {

constexpr uint32_t kMaxLiveCapes = 128u;
constexpr float    kMaxRangeCm   = ClothGpuCfg::FadeEndM * 100.f; // 7500 cm

using Tempest::Matrix4x4;
using Tempest::Vec3;

Matrix4x4 makeCapeBasis(const Vec3& right, const Vec3& up, const Vec3& back, const Vec3& origin) {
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

ClothGpuCfg::CapsuleGpu makeCapeCapsule(const Vec3& a, const Vec3& b, float radius, float friction = 0.25f) {
  ClothGpuCfg::CapsuleGpu c;
  c.aRadius = {a.x, a.y, a.z, radius};
  c.bPad    = {b.x, b.y, b.z, friction};
  return c;
  }

void updateLiveNpcCape(const Npc& npc, ClothGpu::Item& item, const ElementalField* elemField, float backOffsetCm) {
  const Vec3  pos = npc.position();
  const float yaw = npc.rotationRad();
  Vec3 fwd, right;
  ClothGpuCfg::basisFromYaw(yaw, fwd, right);
  const Vec3 up(0.f, 1.f, 0.f);

  const Skeleton* sk = npc.visualSkeleton();
  Vec3 neck   = pos + up * 146.f;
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
  bool hasNeck = false, hasLArm = false, hasRArm = false;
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
  if(boneWorldPos(npc, sk, BoneRole::LeftUpperArm, p)) {
    lArm    = p;
    hasLArm = true;
    }
  if(boneWorldPos(npc, sk, BoneRole::RightUpperArm, p)) {
    rArm    = p;
    hasRArm = true;
    }
  if(boneWorldPos(npc, sk, BoneRole::LeftLowerArm, p))
    lElb = p;
  if(boneWorldPos(npc, sk, BoneRole::RightLowerArm, p))
    rElb = p;

  // Align clasp with actual shoulder line when valid so upper-body twist drives the cape naturally.
  if(hasLArm && hasRArm) {
    Vec3 span = rArm - lArm;
    span.y    = 0.f;
    const float spanLen = span.length();
    if(spanLen > 12.f && spanLen < 80.f) {
      Vec3        sRight = span / spanLen;
      const float d      = Vec3::dotProduct(sRight, right);
      if(std::fabs(d) > 0.25f) {
        if(d < 0.f)
          sRight = -sRight;
        right = sRight;
        fwd   = Vec3(-right.z, 0.f, right.x);
        }
      }
    }

  // Clasp high at collar/shoulder-blade line, clearing bulky plate pauldrons and hooded robes.
  const Vec3 anchorPos = neck + up * 2.f - fwd * backOffsetCm;
  item.setAnchor(makeCapeBasis(right, up, -fwd, anchorPos));
  item.setFloorY(pos.y, true);

  const float torsoRad = backOffsetCm >= 20.f ? 21.f : 18.f;
  ClothGpuCfg::CapsuleGpu caps[8] = {
    makeCapeCapsule(pelvis + up * 6.f,    chest + up * 10.f,    torsoRad, 0.28f),
    makeCapeCapsule(pelvis - right * 9.f, pelvis + right * 9.f, torsoRad, 0.28f),
    makeCapeCapsule(lThigh, lCalf, 13.f, 0.22f),
    makeCapeCapsule(rThigh, rCalf, 13.f, 0.22f),
    makeCapeCapsule(lCalf,  lFoot, 11.f, 0.18f),
    makeCapeCapsule(rCalf,  rFoot, 11.f, 0.18f),
    makeCapeCapsule(lArm,   lElb,  11.f, 0.22f),
    makeCapeCapsule(rArm,   rElb,  11.f, 0.22f),
    };
  item.setCapsules(caps, 8u);

  if(elemField != nullptr && !elemField->empty()) {
    const auto s = elemField->sample(pos);
    item.setFrostBurn(s.frost, s.burn);
    } else {
    item.setFrostBurn(0.f, 0.f);
    }
  }

using Capes = std::unordered_map<size_t, ClothGpuCfg::ClothDesc>;

Capes loadCapes() {
  Capes result;
  if(Resources::isStandaloneMode() || Resources::baseDir().empty())
    return result;
  const auto file = Resources::baseDir() / "definitions" / "armor-capes.json";
  if(!std::filesystem::exists(file))
    return result;
  using namespace DefinitionJson;
  const auto doc = read(file);
  require(doc.IsArray(), "expected armor profiles");
  auto number = [](const Json& value) {
    require(value.IsNumber() && std::isfinite(value.GetFloat()), "invalid cape parameter");
    return value.GetFloat();
    };
  auto color = [&](const Json& v) {
    require(v.IsArray() && v.Size()==4, "expected cape color");
    return Tempest::Vec4(number(v[0]), number(v[1]), number(v[2]), number(v[3]));
    };
  for(const auto& row : doc.GetArray()) {
    const auto preset = integer(at(row,"preset"));
    require(preset>=0 && preset<=int(ClothGpuCfg::Preset::HeavyCape), "invalid cape preset");
    auto desc = ClothGpuCfg::presetDesc(ClothGpuCfg::Preset(preset));
    desc.widthTop  = number(at(row,"top"));
    desc.widthBot  = number(at(row,"bottom"));
    desc.height    = number(at(row,"height"));
    desc.colorMain = color(at(row,"main"));
    desc.colorTrim = color(at(row,"trim"));
    const auto& id = at(row,"item");
    require(id.IsUint() && desc.widthTop>0 && desc.widthBot>0 && desc.height>0 &&
            result.emplace(id.GetUint(),desc).second, "invalid or duplicate armor cape");
    }
  return result;
  }

bool resolveNpcCapeDesc(const Capes& capes, Npc& npc, size_t& outArmorClsId, ClothGpuCfg::ClothDesc& outDesc) {
  outArmorClsId = 0u;
  if(!npc.isHuman() || npc.isDead() || npc.isDown() || npc.isSwim() || npc.isDive())
    return false;
  Item* ar = npc.currentArmor();
  if(ar == nullptr)
    return false;
  outArmorClsId = ar->clsId();
  const auto it = capes.find(outArmorClsId);
  if(it==capes.end())
    return false;
  outDesc = it->second;
  return true;
  }

} // namespace

struct World::ClothGpuLive final {
  struct Entry final {
    size_t         armorClsId = 0u;
    uint64_t       seenStamp  = 0u;
    ClothGpu::Item item;
    };
  const Capes                     capes = loadCapes();
  const ClothGpu*                 owner = nullptr;
  uint64_t                        stamp = 0u;
  std::unordered_map<Npc*, Entry> entries;
  };

void World::ClothGpuLiveDeleter::operator()(ClothGpuLive* ptr) const {
  delete ptr;
  }

void World::clearClothGpu() {
  if(clothGpuLive != nullptr)
    clothGpuLive->entries.clear();
  }

uint32_t World::liveClothGpuCount() const {
  return clothGpuLive != nullptr ? uint32_t(clothGpuLive->entries.size()) : 0u;
  }

void World::tickClothGpu(uint64_t /*dt*/) {
  auto* cg = (wview != nullptr) ? wview->clothGpuRenderer() : nullptr;
  if(cg == nullptr || !ClothGpuCfg::enabled()) {
    if(clothGpuLive != nullptr && !clothGpuLive->entries.empty())
      clothGpuLive->entries.clear();
    return;
    }

  if(clothGpuLive == nullptr)
    clothGpuLive.reset(new ClothGpuLive());
  if(clothGpuLive->owner != cg) {
    clothGpuLive->entries.clear();
    clothGpuLive->owner = cg;
    }

  const uint64_t stamp = ++clothGpuLive->stamp;
  const Npc*     pl    = player();
  const Vec3     obs   = pl != nullptr ? pl->position() : Vec3();
  const float    maxR2 = kMaxRangeCm * kMaxRangeCm;
  const auto*    elem  = &wview->elementalField();

  auto processNpc = [&](Npc* npc) {
    if(npc == nullptr)
      return;
    if(pl != nullptr && npc != pl) {
      const Vec3 d = npc->position() - obs;
      if(d.x * d.x + d.z * d.z > maxR2)
        return;
      }

    size_t                 armorClsId = 0u;
    ClothGpuCfg::ClothDesc desc;
    if(!resolveNpcCapeDesc(clothGpuLive->capes, *npc, armorClsId, desc))
      return;

    const float backOff = (desc.preset == ClothGpuCfg::Preset::SilkCape) ? 21.f : 18.f;
    auto it = clothGpuLive->entries.find(npc);
    if(it != clothGpuLive->entries.end()) {
      if(it->second.armorClsId != armorClsId || it->second.item.isEmpty()) {
        it->second.item       = cg->add(desc, Matrix4x4::mkIdentity());
        it->second.armorClsId = armorClsId;
        }
      it->second.seenStamp = stamp;
      if(!it->second.item.isEmpty())
        updateLiveNpcCape(*npc, it->second.item, elem, backOff);
      return;
      }

    if(clothGpuLive->entries.size() >= kMaxLiveCapes)
      return;

    ClothGpuLive::Entry e;
    e.armorClsId = armorClsId;
    e.seenStamp  = stamp;
    e.item       = cg->add(desc, Matrix4x4::mkIdentity());
    if(!e.item.isEmpty()) {
      updateLiveNpcCape(*npc, e.item, elem, backOff);
      clothGpuLive->entries.emplace(npc, std::move(e));
      }
    };

  if(Npc* hero = player(); hero != nullptr)
    processNpc(hero);
  for(Npc* npc : wobj.npcNearList()) {
    if(npc != pl)
      processNpc(npc);
    }

  // Release capes for NPCs that left range, died, swam, unequipped armor, or were destroyed.
  for(auto it = clothGpuLive->entries.begin(); it != clothGpuLive->entries.end();) {
    if(it->second.seenStamp != stamp)
      it = clothGpuLive->entries.erase(it);
    else
      ++it;
    }
  }
