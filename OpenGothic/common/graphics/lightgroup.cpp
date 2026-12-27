#include "lightgroup.h"
#include "resources.h"
#include "voblight.h"
#include "loadprobe.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <string_view>

#include <Tempest/Dir>
#include <Tempest/Log>

#include "graphics/shaders.h"
#include "graphics/globalsopt.h"
#include "graphics/sceneglobals.h"
#include "graphics/volumetriclights.h"
#include "utils/string_frm.h"
#include "utils/dbgpainter.h"

using namespace Tempest;

static float clampRange(float r) {
  return std::min(r, 2000.f);
  //return r;
  }

LightGroup::Light::Light(LightGroup::Light&& oth):owner(oth.owner), id(oth.id) {
  oth.owner = nullptr;
  }

LightGroup::Light& LightGroup::Light::operator =(LightGroup::Light&& other) {
  std::swap(owner,other.owner);
  std::swap(id,other.id);
  return *this;
  }

LightGroup::Light::~Light() {
  if(owner!=nullptr)
    owner->free(id);
  }

void LightGroup::Light::setPosition(float x, float y, float z) {
  setPosition(Vec3(x,y,z));
  }

void LightGroup::Light::setPosition(const Vec3& p) {
  if(owner==nullptr)
    return;
  std::lock_guard<std::mutex> guard(owner->sync);
  auto& data = owner->lightSourceDesc[id];
  data.setPosition(p);

  auto& ssbo = owner->lightSourceData[id];
  if(ssbo.pos == p)
    return;
  ssbo.pos = p;
  owner->noteSpatialChangeLocked(id);
  owner->markAsDurtyNoSync(id);
  }

bool LightGroup::Light::renderPosition(Vec3& out) const {
  if(owner==nullptr)
    return false;
  out = owner->lightSourceData[id].pos;
  return true;
  }

void LightGroup::Light::setEnabled(bool e) {
  if(owner==nullptr)
    return;
  std::lock_guard<std::mutex> guard(owner->sync);
  auto& data = owner->lightSourceDesc[id];
  data.setEnabled(e);

  // a lamp switched back on takes its range again (the lamps of a house, houselamps.h)
  auto& ssbo = owner->lightSourceData[id];
  const float r  = e ? clampRange(data.currentRange()) : 0;
  const float sr = e ? clampRange(std::max(data.range(), data.currentRange())) : 0;
  if(ssbo.range == r && ssbo.shadowRange == sr)
    return;
  const bool shadowChanged = (ssbo.shadowRange != sr);
  ssbo.range       = r;
  ssbo.shadowRange = sr;
  owner->noteSpatialChangeLocked(id, shadowChanged);
  owner->markAsDurtyNoSync(id);
  }

bool LightGroup::Light::isEnabled() const {
  return owner!=nullptr && owner->lightSourceDesc[id].isEnabled();
  }

void LightGroup::Light::setRange(float r) {
  if(owner==nullptr)
    return;
  std::lock_guard<std::mutex> guard(owner->sync);
  auto& data = owner->lightSourceDesc[id];
  data.setRange(r);

  auto& ssbo = owner->lightSourceData[id];
  const float nr = data.isEnabled() ? clampRange(r) : 0;
  if(ssbo.range == nr && ssbo.shadowRange == nr)
    return;
  ssbo.range       = nr;
  ssbo.shadowRange = nr;
  owner->noteSpatialChangeLocked(id, true);
  owner->markAsDurtyNoSync(id);
  }

void LightGroup::Light::setColor(const Vec3& c) {
  if(owner==nullptr)
    return;
  auto& data = owner->lightSourceDesc[id];
  data.setColor(c);

  auto& ssbo = owner->lightSourceData[id];
  ssbo.color = c;
  owner->markAsDurty(id);
  }

void LightGroup::Light::setColor(const std::vector<Vec3>& c, float fps, bool smooth) {
  if(owner==nullptr)
    return;
  auto& data = owner->lightSourceDesc[id];
  data.setColor(c,fps,smooth);

  auto& ssbo = owner->lightSourceData[id];
  ssbo.color = data.currentColor();
  owner->markAsDurty(id);
  }

void LightGroup::Light::setTimeOffset(uint64_t t) {
  if(owner==nullptr)
    return;
  auto& data = owner->lightSourceDesc[id];
  data.setTimeOffset(t);
  }

void LightGroup::Light::setKeysOnce(bool once) {
  if(owner==nullptr)
    return;
  owner->lightSourceDesc[id].setKeysOnce(once);
  }

void LightGroup::Light::setYaw(float yaw) {
  if(owner==nullptr)
    return;
  auto& ssbo = owner->lightSourceData[id];
  if(ssbo.cookie<=0)
    return;
  float turns = yaw/6.2831853f;
  turns -= std::floor(turns);
  ssbo.cookie = std::floor(ssbo.cookie) + std::min(turns, 0.999f);
  owner->markAsDurty(id);
  }

void LightGroup::Light::setVolScale(float scale) {
  if(owner==nullptr)
    return;
  auto& ssbo = owner->lightSourceData[id];
  if(ssbo.volScale==scale)
    return;
  ssbo.volScale = scale;
  owner->markAsDurty(id);
  }

void LightGroup::Light::setVolOffsetY(float offsetCm) {
  if(owner==nullptr)
    return;
  auto& ssbo = owner->lightSourceData[id];
  if(ssbo.volOffsetY==offsetCm)
    return;
  ssbo.volOffsetY = offsetCm;
  owner->markAsDurty(id);
  }

uint64_t LightGroup::Light::effectPrefferedTime() const {
  if(owner==nullptr)
    return 0;
  auto& data = owner->lightSourceDesc[id];
  return data.effectPrefferedTime();
  }

LightGroup::LightGroup(const SceneGlobals& scene) : presets(Resources::loadLightPresets()) {
  }

LightGroup::Light LightGroup::add(const asset::LightPreset& vob) {
  LoadProbe::Vobs::Scope probe("light");
  LightSource l;
  l.setPosition(Vec3(0, 0, 0));
  l.setDebugName(vob.preset);

  if(!vob.range_animation_scale.empty()) {
    l.setRange(vob.range_animation_scale,vob.range,vob.range_animation_fps,vob.range_animation_smooth);
    } else {
    l.setRange(vob.range);
    }

  if(!vob.color_animation_list.empty()) {
    l.setColor(vob.color_animation_list,vob.color_animation_fps,vob.color_animation_smooth);
    } else {
    l.setColor(Vec3(vob.color.r / 255.f, vob.color.g / 255.f, vob.color.b / 255.f));
    }

  std::lock_guard<std::mutex> guard(sync);
  size_t id = alloc(l.isDynamic());
  auto   lx = Light(*this, id);

  auto& ssbo = lightSourceData[lx.id];
  ssbo.pos         = l.position();
  ssbo.range       = l.isEnabled() ? clampRange(l.range()) : 0;
  ssbo.shadowRange = ssbo.range;
  ssbo.color       = l.color();
  ssbo.volScale    = 1.f;
  ssbo.volOffsetY  = 0.f;

  auto& data = lightSourceDesc[lx.id];
  data = std::move(l);

  markAsDurtyNoSync(lx.id);
  return lx;
  }

void LightGroup::Light::configureLamp(const asset::LightPreset& preset, const WorldEntities::LampExtra& lamp,
                                     bool hasFire) {
  if(!owner) return;
  std::lock_guard<std::mutex> guard(owner->sync);
  auto& desc=owner->lightSourceDesc[id];
  auto& data=owner->lightSourceData[id];
  if(lamp.sourceCm!=WorldEntities::DefaultLightSourceCm) {
    desc.setBaseSourceSize(lamp.sourceCm);
    data.sourceSize=lamp.sourceCm;
    }
  if(lamp.nearLimit>0)
    data.nearLimit=lamp.nearLimit;
  if(lamp.flicker.active()) {
    desc.setFlicker(lamp.flicker,lamp.jitterCm,lamp.swayHz);
    owner->animatedLights.insert(id);
    owner->animatedDirty=true;
    owner->spatialGrid.invalidate();
    }
  if(!preset.cookie.empty())
    data.cookie=float(owner->cookieSlot(preset.cookie));
  const bool animated=!preset.color_animation_list.empty() || !preset.range_animation_scale.empty();
  data.volScale=VolumetricLights::vobLightVolScale(
      preset.is_static,animated,!preset.cookie.empty(),lamp.flicker.active(),hasFire,
      preset.color.r/255.f,preset.color.g/255.f,preset.color.b/255.f);
  owner->markAsDurtyNoSync(id);
  }

uint32_t LightGroup::cookieSlot(std::string_view name) {
  for(size_t i=0; i<cookieNames.size(); ++i)
    if(cookieNames[i]==name)
      return uint32_t(i+1);
  if(cookieNames.size()>=MaxCookies) {
    Log::e("light: more than ", MaxCookies, " light masks, \"", name, "\" ignored");
    return 0;
    }
  auto* tex = Resources::loadMaterialAlbedo(name); // an own texture: materials.json, as particle sprites
  if(tex==nullptr) {
    Log::e("light: unable to load light mask \"", name, "\"");
    return 0;
    }
  cookieTex[cookieNames.size()] = tex;
  cookieNames.emplace_back(name);
  return uint32_t(cookieNames.size());
  }

const Tempest::Texture2d& LightGroup::publishedCookie(size_t slot) const {
  if(slot<MaxCookies && !pubCookie[slot].isEmpty())
    return pubCookie[slot];
  if(!pubCookieWhite.isEmpty())
    return pubCookieWhite;
  return Resources::fallbackTexture();
  }

LightGroup::Light LightGroup::add(std::string_view preset) {
  return add(findPreset(preset));
  }

void LightGroup::dbgLights(DbgPainter& p) const {
  static bool ddraw=false;
  if(!ddraw)
    return;

  //p.setPen(Color(1,0,0,0.01f));
  p.setPen(Color(1,0,0,1.f));

  for(auto& i:lightSourceDesc) {
    auto pt = i.position();
    p.drawText(pt, i.debugName());

    float l = 10;
    p.drawLine(pt-Vec3(l,0,0),pt+Vec3(l,0,0));
    p.drawLine(pt-Vec3(0,l,0),pt+Vec3(0,l,0));
    p.drawLine(pt-Vec3(0,0,l),pt+Vec3(0,0,l));
    /*
    float r  = i.range();
    auto  pt = i.position();
    Vec3 px[9] = {};
    px[0] = pt+Vec3(-r,-r,-r);
    px[1] = pt+Vec3( r,-r,-r);
    px[2] = pt+Vec3( r, r,-r);
    px[3] = pt+Vec3(-r, r,-r);
    px[4] = pt+Vec3(-r,-r, r);
    px[5] = pt+Vec3( r,-r, r);
    px[6] = pt+Vec3( r, r, r);
    px[7] = pt+Vec3(-r, r, r);
    px[8] = pt;

    for(auto& i:px) {
      p.mvp.project(i.x,i.y,i.z);
      i.x = (i.x+1.f)*0.5f;
      i.y = (i.y+1.f)*0.5f;
      }

    int x = int(px[8].x*float(p.w));
    int y = int(px[8].y*float(p.h));

    int x0 = x, x1 = x;
    int y0 = y, y1 = y;
    float z0=px[8].z, z1=px[8].z;

    for(auto& i:px) {
      int x = int(i.x*float(p.w));
      int y = int(i.y*float(p.h));
      x0 = std::min(x0, x);
      y0 = std::min(y0, y);
      x1 = std::max(x1, x);
      y1 = std::max(y1, y);
      z0 = std::min(z0, i.z);
      z1 = std::max(z1, i.z);
      }

    if(z1<0.f || z0>1.f)
      continue;
    if(x1<0 || x0>int(p.w))
      continue;
    if(y1<0 || y0>int(p.h))
      continue;

    cnt++;
    p.painter.drawRect(x0,y0,x1-x0,y1-y0);
    p.painter.drawRect(x0,y0,3,3);
    */
    }

  string_frm name("light count = ", lightSourceDesc.size());
  p.drawText(10,50,name);
  }

size_t LightGroup::alloc(bool dynamic) {
  if(freeList.size()>0) {
    auto ret = freeList.back();
    freeList.pop_back();
    if(dynamic) {
      animatedLights.insert(ret);
      animatedDirty = true;
      }
    lightMoves.reset(ret);
    bumpSpatialEpochLocked(ret, false);
    markAsDurtyNoSync(ret);
    spatialGrid.invalidate();
    return ret;
    }
  lightSourceData.emplace_back();
  lightSourceDesc.emplace_back();
  lightSpatialEpoch.push_back(1u);
  lightMoves.push();
  ++spatialEpochRev;
  duryBit.resize((lightSourceData.size()+32u-1u)/32u);

  auto ret = lightSourceData.size()-1;
  if(dynamic) {
    animatedLights.insert(ret);
    animatedDirty = true;
    }
  markAsDurtyNoSync(ret);
  spatialGrid.invalidate();
  return ret;
  }

void LightGroup::free(size_t id) {
  std::lock_guard<std::mutex> guard(sync);
  markAsDurtyNoSync(id);
  spatialGrid.invalidate();
  if(animatedLights.erase(id) > 0)
    animatedDirty = true;
  if(id+1==lightSourceData.size()) {
    lightSourceData.pop_back();
    lightSourceDesc.pop_back();
    lightSpatialEpoch.pop_back();
    lightMoves.pop();
    ++spatialEpochRev;
    duryBit.resize((lightSourceData.size()+32u-1u)/32u);
    } else {
    lightSourceDesc[id].setRange(0);
    lightSourceData[id]  = LightSsbo();
    lightMoves.reset(id);
    bumpSpatialEpochLocked(id, false);
    freeList.push_back(id);
    }
  }

void LightGroup::markAsDurty(size_t id) {
  std::lock_guard<std::mutex> guard(sync);
  markAsDurtyNoSync(id);
  }

void LightGroup::markAsDurtyNoSync(size_t id) {
  duryBit[id/32] |= (1u << (id%32));
  anyDirty = true;
  }

void LightGroup::resetDurty() {
  if(anyDirty) {
    std::memset(duryBit.data(), 0, duryBit.size()*sizeof(duryBit[0]));
    anyDirty = false;
    }
  }

const asset::LightPreset& LightGroup::findPreset(std::string_view preset) const {
  for(auto& i:presets) {
    if(i.preset!=preset)
      continue;
    return i;
    }
  Log::e("unknown light preset: \"",preset,"\"");
  static asset::LightPreset zero {};
  return zero;
  }

void LightGroup::bumpSpatialEpochLocked(size_t id, bool countAsMove) {
  if(id >= lightSpatialEpoch.size())
    return;
  uint32_t next = lightSpatialEpoch[id] + 1u;
  if(next == 0u)
    next = 1u;
  lightSpatialEpoch[id] = next;
  if(countAsMove)
    lightMoves.moved(id);
  ++spatialEpochRev;
  }

void LightGroup::noteSpatialChangeLocked(size_t id, bool affectsShadow) {
  if(affectsShadow)
    bumpSpatialEpochLocked(id, true);
  spatialGrid.moved(id, lightSourceData[id].pos, lightSourceData[id].range);
  }

void LightGroup::rebuildSpatialGridLocked() const {
  constexpr float JitterPadCm = 32.f;
  const size_t n = lightSourceData.size();
  spatialGrid.begin(n);
  for(size_t i = 0; i < n; ++i) {
    const auto& l    = lightSourceData[i];
    const auto& desc = lightSourceDesc[i];
    const float maxR = clampRange(std::max(l.range, desc.isEnabled() ? desc.maxRange() : 0.f));
    if(maxR > 0.f)
      spatialGrid.place(i, l.pos, maxR + desc.flickerJitter() + JitterPadCm);
    }
  spatialGrid.finish();
  }

void LightGroup::nearLights(const Vec3& at, float reach, std::vector<Near>& out) const {
  std::lock_guard<std::mutex> guard(sync);
  if(spatialGrid.isDirty())
    rebuildSpatialGridLocked();
  nearLightsReadOnly(at, reach, out);
  }

void LightGroup::ensureSpatialGrid() const {
  std::lock_guard<std::mutex> guard(sync);
  if(spatialGrid.isDirty())
    rebuildSpatialGridLocked();
  }

void LightGroup::nearLightsReadOnly(const Vec3& at, float reach, std::vector<Near>& out) const {
  out.clear();
  spatialGrid.visit(at, reach, [&](uint32_t id) {
    const auto& l = lightSourceData[id];
    if(l.range <= 0.f)
      return;
    const float r = l.range + reach;
    if((l.pos - at).quadLength() < r*r)
      out.push_back({l.pos, l.range, l.color});
    });
  }

void LightGroup::tick(uint64_t time) {
  // OPENGOTHIC_LIGHT_FREEZE=1: the lights' range and colour animation stands at its first frame, for a measurement
  // of the flicker of shadows (reports/render-features/2026-11-04-lamp-pcss/step-2d.md)
  static const bool freeze = [] {
    const char* e = std::getenv("OPENGOTHIC_LIGHT_FREEZE");
    return e!=nullptr && std::string_view(e)=="1";
    }();
  if(freeze)
    time = 0;
  std::lock_guard<std::mutex> guard(sync);
  const bool timeAdvanced = (time != lastTickTime);
  if(timeAdvanced)
    lastTickTime = time;
  if(animatedDirty) {
    animatedLightIds.clear();
    animatedLightIds.reserve(animatedLights.size());
    for(size_t id : animatedLights)
      animatedLightIds.push_back(uint32_t(id));
    std::sort(animatedLightIds.begin(), animatedLightIds.end());
    animatedDirty = false;
    }
  for(const uint32_t i : animatedLightIds) {
    auto& light = lightSourceDesc[i];
    auto& dst   = lightSourceData[i];
    if(!light.isEnabled() && dst.range==0.f)
      continue;
    light.update(time);

    const Vec3  pos         = light.currentPosition();
    const Vec3  color       = light.currentColor();
    const float range       = light.isEnabled() ? clampRange(light.currentRange()) : 0.f;
    const float shadowRange = light.isEnabled() ? clampRange(std::max(light.range(), light.currentRange())) : 0.f;
    const float sourceSize  = light.currentSourceSize();

    if(dst.pos==pos && dst.color==color && dst.range==range && dst.shadowRange==shadowRange && dst.sourceSize==sourceSize)
      continue;
    const bool gridChanged   = (dst.pos!=pos || dst.range!=range);
    const bool shadowChanged = (dst.pos!=pos || dst.shadowRange!=shadowRange);
    dst.pos         = pos;
    dst.color       = color;
    dst.range       = range;
    dst.shadowRange = shadowRange;
    dst.sourceSize  = sourceSize;
    if(gridChanged || shadowChanged)
      noteSpatialChangeLocked(i, shadowChanged);
    markAsDurtyNoSync(i);
    }
  // Update per-light continuous-motion streaks once per game tick advance so moving lights
  // (torches carried by walking NPCs, flying fireballs, jittering flames, periodic 10fps range_ani)
  // bypass static omni caching cleanly (published epoch = 0) and resume caching once still for ~0.25 s.
  if(timeAdvanced)
    spatialEpochRev += lightMoves.advance();
  }

bool LightGroup::updateLights() {
  auto& device = Resources::device();

  if(lightSourceSsbo.byteSize()<lightSourceData.size()*sizeof(LightSsbo)) {
    Resources::recycle(std::move(lightSourceSsbo));
    lightSourceSsbo = device.ssbo(lightSourceData);
    resetDurty();
    return true;
    }
  return false;
  }

void LightGroup::prepareGlobals(Tempest::Encoder<Tempest::CommandBuffer>& cmd, uint8_t fId) {
  pubCount = lightSourceData.size();

  // Publish per-light spatial epochs for VSM static omni-lamp caching (0 = volatile/moving light).
  {
    std::lock_guard<std::mutex> guard(sync);
    pubSpatialSlot = fId;
    auto& dstBuf   = lightSpatialEpochSsbo[fId];
    const size_t n = std::max<size_t>(1u, lightSpatialEpoch.size());
    if(spatialEpochUploaded[fId] != spatialEpochRev || dstBuf.byteSize() < n * sizeof(uint32_t)) {
      pubSpatialEpochs.resize(n);
      std::fill(pubSpatialEpochs.begin(), pubSpatialEpochs.end(), 0u);
      for(size_t i = 0; i < lightSpatialEpoch.size(); ++i)
        pubSpatialEpochs[i] = lightMoves.isVolatile(i) ? 0u : lightSpatialEpoch[i];
      auto& device = Resources::device();
      if(dstBuf.byteSize() < n * sizeof(uint32_t)) {
        Resources::recycle(std::move(dstBuf));
        dstBuf = device.ssbo(Tempest::BufferHeap::Upload, pubSpatialEpochs.data(), n * sizeof(uint32_t));
        } else {
        dstBuf.update(pubSpatialEpochs.data(), 0, n * sizeof(uint32_t));
        }
      spatialEpochUploaded[fId] = spatialEpochRev;
      }
  }

  // publish the cookie handles by value and load the white fallback here, at prep: recording (Renderer::drawLights)
  // only reads publishedCookie, never cookieTex which tick/streaming mutate, nor a lazy loadTexture at record time
  for(size_t i=0; i<cookieNames.size(); ++i) {
    if(cookieTex[i]!=nullptr) {
      if(!pubCookie[i].sharesImpl(*cookieTex[i]))
        pubCookie[i] = cookieTex[i]->shared();
      } else if(!pubCookie[i].isEmpty()) {
      pubCookie[i] = Tempest::Texture2d();
      }
    }
  if(pubCookieWhite.isEmpty()) {
    if(const auto* white = Resources::loadTexture(Tempest::Color(1,1,1,1)))
      pubCookieWhite = white->shared();
    }

  if(!anyDirty)
    return;

  auto& patchBlock = scratchPatchBlock;
  auto& patchData  = scratchPatchData;
  patchBlock.clear();
  patchData.clear();

  const size_t nLights = lightSourceDesc.size();
  for(size_t w=0; w<duryBit.size(); ++w) {
    uint32_t mask = duryBit[w];
    if(mask==0)
      continue;
    duryBit[w] = 0;
    const size_t base = w * 32;
    while(mask != 0) {
      const uint32_t bit = uint32_t(std::countr_zero(mask));
      mask &= mask - 1;
      const size_t i = base + bit;
      if(i >= nLights)
        break;
      patchData.push_back(lightSourceData[i]);

      Path p;
      p.dst  = uint32_t(i);
      p.src  = uint32_t(patchData.size()-1);
      p.size = 1;
      if(!patchBlock.empty()) {
        auto& b = patchBlock.back();
        constexpr uint32_t maxBlockSize = 16;
        if(b.dst+b.size==p.dst && b.size<maxBlockSize) {
          b.size++;
          continue;
          }
        }
      patchBlock.push_back(p);
      }
    }
  anyDirty = false;

  if(patchBlock.empty())
    return;

  const size_t headerSize = patchBlock.size()*sizeof(Path);
  const size_t dataSize   = patchData .size()*sizeof(LightSsbo);
  for(auto& i:patchBlock) {
    i.dst  *= uint32_t(sizeof(LightSsbo));
    i.src  *= uint32_t(sizeof(LightSsbo));
    i.size *= uint32_t(sizeof(LightSsbo));

    i.src  += uint32_t(headerSize);

    // uint's in shader
    i.dst  /= sizeof(uint32_t);
    i.src  /= sizeof(uint32_t);
    i.size /= sizeof(uint32_t);
    }

  const size_t totalBytes = headerSize + dataSize;
  scratchPatchBytes.resize(totalBytes);
  std::memcpy(scratchPatchBytes.data(),              patchBlock.data(), headerSize);
  std::memcpy(scratchPatchBytes.data() + headerSize, patchData.data(),  dataSize);

  auto& device  = Resources::device();
  auto& patch   = patchSsbo[fId];
  if(patch.byteSize()<totalBytes) {
    Resources::recycle(std::move(patch));
    patch = device.ssbo(Tempest::BufferHeap::Upload, Tempest::Uninitialized, totalBytes);
    }
  patch.update(scratchPatchBytes.data(), 0, totalBytes);

  if(GlobalsOpt::isProfileMarkersEnabled())
    cmd.setDebugMarker("Globals-lights");
  cmd.setFramebuffer({});
  cmd.setBinding(0, lightSourceSsbo);
  cmd.setBinding(1, patch);
  cmd.setPipeline(Shaders::inst().patch);
  cmd.dispatch(patchBlock.size());
  }

static_assert(VobLayer::DefaultLightSourceCm==6.f, "LightGroup::LightSsbo::sourceSize defaults to it");
