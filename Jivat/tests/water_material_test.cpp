// Water and waterfall v2 material contract (reports/engine/2026-12-waterfall-st-flip):
// JSON parsing, range validation, kind defaults, GPU struct packing, WaterV2 switch,
// and Material::AlphaFunc::Waterfall pipeline predicates. CPU only: no device, no game data.
#include "graphics/material.h"
#include "graphics/riverflow.h"
#include "graphics/riverstate.h"
#include "graphics/watermap.h"
#include "graphics/watermaterial.h"
#include "graphics/wateroptics.h"
#include "graphics/waterrain.h"
#include "graphics/watersplash.h"
#include "graphics/waterfallstream.h"
#include "asset/worldmesh.h"
#include "physics/dynamicworld.h"
#include "physics/livewater.h"
#include "physics/watervelocityfield.h"

#include <rapidjson/document.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <limits>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace {
size_t assertions = 0;

void require(bool condition, const std::string& message) {
  ++assertions;
  if(!condition)
    throw std::runtime_error(message);
  }

bool parseWater(const char* json, WaterMaterial::Params& out, std::string& flow, std::string* vatOut = nullptr) {
  rapidjson::Document d;
  d.Parse(json);
  require(!d.HasParseError(), std::string("test json error: ") + json);
  flow.clear();
  std::string vat;
  auto pathFn = [](const rapidjson::Value& obj, const char* field, std::string& dst) {
    const auto it = obj.FindMember(field);
    if(it==obj.MemberEnd())
      return true;
    if(!it->value.IsString())
      return false;
    dst.assign(it->value.GetString(), it->value.GetStringLength());
    return !dst.empty();
    };
  const bool ok = WaterMaterial::parse(d, out, flow, vat, pathFn, pathFn);
  if(vatOut!=nullptr)
    *vatOut = std::move(vat);
  return ok;
  }

void testParsing() {
  WaterMaterial::Params p;
  std::string flow;
  require(!p.on, "default WaterMaterial::Params must be off");

  // Waterfall defaults
  require(parseWater(R"({"kind":"waterfall","flow":"wfall_flow.dds"})", p, flow), "valid waterfall record");
  require(p.on && p.kind==WaterMaterial::Kind::Waterfall, "waterfall kind");
  require(flow=="wfall_flow.dds", "flow path preserved");
  require(p.softEdgeCm==40.f && p.waveScale==0.f && p.roughness==0.25f && p.opacity==0.85f &&
          p.curlWarp==0.f && p.boilHeightCm==0.f && p.foamScatter==0.f &&
          p.vatScaleCm==0.f && p.vatFps==24.f,
          "waterfall kind defaults");

  // Stage 4 VAT fields (vat, vat_scale_cm, vat_fps)
  std::string vat;
  require(parseWater(R"({"kind":"waterfall","vat":"xardas-waterfall/wfall_vat.png","vat_scale_cm":160.0,"vat_fps":24.0})", p, flow, &vat),
          "valid waterfall VAT record");
  require(vat=="xardas-waterfall/wfall_vat.png" && std::fabs(p.vatScaleCm - 160.f)<1e-6f && std::fabs(p.vatFps - 24.f)<1e-6f,
          "VAT path and params preserved");

  // New v2 fields (curl_warp, boil_height_cm, foam_scatter)
  require(parseWater(R"({"kind":"waterfall","curl_warp":0.32})", p, flow), "waterfall curl_warp");
  require(std::fabs(p.curlWarp - 0.32f)<1e-6f && p.boilHeightCm==0.f && p.foamScatter==0.f,
          "curl_warp parsed and others default to 0");
  require(parseWater(R"({"kind":"lake","boil_height_cm":52.5,"foam_scatter":0.75})", p, flow),
          "lake boil_height_cm and foam_scatter");
  require(p.curlWarp==0.f && std::fabs(p.boilHeightCm - 52.5f)<1e-6f && std::fabs(p.foamScatter - 0.75f)<1e-6f,
          "boil_height_cm and foam_scatter parsed");
  require(parseWater(R"({"kind":"sea","curl_warp":2.0,"boil_height_cm":250.0,"foam_scatter":1.0})", p, flow),
          "upper boundary values for v2 fields");
  require(std::fabs(p.curlWarp - 2.0f)<1e-6f && std::fabs(p.boilHeightCm - 250.0f)<1e-6f &&
          std::fabs(p.foamScatter - 1.0f)<1e-6f, "upper boundary values preserved");

  // Stream defaults & overrides
  require(parseWater(R"({"kind":"stream","flow_speed":1.8,"flow_distort":0.35,"detail_uv_scale":32,"foam_strength":1.2,"absorption":[3.5,1.8,0.9],"absorption_depth_cm":1200})", p, flow),
          "valid stream record");
  require(p.kind==WaterMaterial::Kind::Stream && p.waveScale==0.f, "stream defaults waveScale to 0");
  require(std::fabs(p.flowSpeed - 1.8f)<1e-6f && std::fabs(p.detailUvScale - 32.f)<1e-6f, "stream overrides");
  require(std::fabs(p.absorption[0] - 3.5f)<1e-6f && std::fabs(p.absorptionDepthCm - 1200.f)<1e-6f, "absorption overrides");

  // Swamp & sea defaults
  require(parseWater(R"({"kind":"swamp","indoor_sky_vis":0.1})", p, flow), "valid swamp record");
  require(p.kind==WaterMaterial::Kind::Swamp && std::fabs(p.waveScale - 0.15f)<1e-6f && std::fabs(p.indoorSkyVis - 0.1f)<1e-6f,
          "swamp defaults and indoor_sky_vis");
  require(parseWater(R"({"kind":"sea","wave_scale":1.25})", p, flow), "valid sea record");
  require(p.kind==WaterMaterial::Kind::Sea && std::fabs(p.waveScale - 1.25f)<1e-6f, "sea wave_scale");
  require(parseWater(R"({"kind":"lake"})", p, flow) && p.kind==WaterMaterial::Kind::Lake, "lake kind");

  // Invalid inputs must be rejected without modifying `out`
  const WaterMaterial::Params kept = p;
  for(const char* bad : {
      "null", "[]", "42",
      R"({"kind":"lava"})",
      R"({"kind":123})",
      R"({"flow_speed":-0.1})",
      R"({"flow_speed":999})",
      R"({"flow_distort":5})",
      R"({"detail_uv_scale":0})",
      R"({"soft_edge_cm":-1})",
      R"({"wave_scale":-0.5})",
      R"({"roughness":0.0})",
      R"({"roughness":1.5})",
      R"({"indoor_sky_vis":1.2})",
      R"({"absorption":[1,2]})",
      R"({"absorption":[1,-1,2]})",
      R"({"absorption_depth_cm":0})",
      R"({"opacity":1.1})",
      R"({"curl_warp":-0.01})",
      R"({"curl_warp":2.01})",
      R"({"curl_warp":"0.3"})",
      R"({"boil_height_cm":-1.0})",
      R"({"boil_height_cm":250.1})",
      R"({"boil_height_cm":true})",
      R"({"foam_scatter":-0.1})",
      R"({"foam_scatter":1.01})",
      R"({"foam_scatter":null})",
      R"({"flow":123})",
      R"({"flow":""})",
      R"({"vat":123})",
      R"({"vat":""})",
      R"({"vat_scale_cm":-1.0})",
      R"({"vat_scale_cm":501.0})",
      R"({"vat_fps":-1.0})",
      R"({"vat_fps":121.0})"
      }) {
    WaterMaterial::Params out = kept;
    require(!parseWater(bad, out, flow), std::string("must reject invalid water json: ") + bad);
    require(out==kept, std::string("rejected json must not mutate out: ") + bad);
    }
  }

void testGpuPackAndSwitch() {
  static_assert(sizeof(WaterMaterial::GpuParams)==80, "WaterParams GPU struct must be 80 bytes std430");
  const auto defWf = WaterMaterial::defaultWaterfall();
  const auto gpu   = WaterMaterial::packGpu(defWf, true, true);
  require((gpu.flags & WaterMaterial::WF_WATERFALL)!=0u, "WF_WATERFALL flag set");
  require((gpu.flags & WaterMaterial::WF_HAS_NORMAL)!=0u, "WF_HAS_NORMAL flag set");
  require((gpu.flags & WaterMaterial::WF_HAS_FLOW)!=0u, "WF_HAS_FLOW flag set");
  require((gpu.flags & WaterMaterial::WF_STREAM)==0u, "WF_STREAM flag clear on waterfall");
  require(gpu.waveScale==0.f && gpu.softEdgeCm==40.f &&
          gpu.curlWarp==0.f && gpu.boilHeightCm==0.f && gpu.foamScatter==0.f &&
          gpu.vatScaleCm==0.f && gpu.vatFps==0.f && (gpu.flags & WaterMaterial::WF_HAS_VAT)==0u,
          "default waterfall GPU params");

  WaterMaterial::Params custom;
  custom.on           = true;
  custom.kind         = WaterMaterial::Kind::Lake;
  custom.curlWarp     = 0.28f;
  custom.boilHeightCm = 54.0f;
  custom.foamScatter  = 0.76f;
  custom.vatScaleCm   = 150.0f;
  custom.vatFps       = 24.0f;
  const auto customGpu = WaterMaterial::packGpu(custom, false, true, false);
  require(std::fabs(customGpu.curlWarp - 0.28f)<1e-6f &&
          std::fabs(customGpu.boilHeightCm - 54.0f)<1e-6f &&
          std::fabs(customGpu.foamScatter - 0.76f)<1e-6f &&
          customGpu.vatScaleCm==0.f && customGpu.vatFps==0.f &&
          (customGpu.flags & WaterMaterial::WF_HAS_VAT)==0u, "packGpu clears VAT when hasVat=false");

  const auto vatGpu = WaterMaterial::packGpu(custom, true, true, true);
  require((vatGpu.flags & WaterMaterial::WF_HAS_VAT)!=0u &&
          std::fabs(vatGpu.vatScaleCm - 150.0f)<1e-6f &&
          std::fabs(vatGpu.vatFps - 24.0f)<1e-6f, "packGpu sets WF_HAS_VAT and params when hasVat=true");

  WaterMaterial::Params off = custom;
  off.on = false;
  const auto offGpu = WaterMaterial::packGpu(off, true, true);
  require(offGpu.curlWarp==0.f && offGpu.boilHeightCm==0.f && offGpu.foamScatter==0.f &&
          offGpu.flags==0u, "packGpu zeroes struct when off");

  WaterMaterial::setEnabled(false);
  require(!WaterMaterial::enabled(), "WaterV2 override off");
  WaterMaterial::setEnabled(true);
  require(WaterMaterial::enabled(), "WaterV2 override on");
  WaterMaterial::clearOverride();
  WaterMaterial::syncSetting(false);
  require(!WaterMaterial::enabled() || std::getenv("JIVAT_WATER_V2")!=nullptr, "syncSetting off");
  WaterMaterial::syncSetting(true);
  }

void testWaterfallMaterialContract() {
  require(Material::isForwardShading(Material::Waterfall), "Waterfall is forward shaded");
  require(Material::isSceneInfoRequired(Material::Waterfall), "Waterfall reads sceneColor & sceneDepth");
  require(Material::isShadowmapRequired(Material::Waterfall), "Waterfall reads sun shadow maps");
  require(Material::isFogRequired(Material::Waterfall), "Waterfall applies own-depth fog post-fog");
  require(!Material::isTesselated(Material::Waterfall), "Waterfall is not tessellated");
  require(!Material::isTextureInShadowPass(Material::Waterfall), "Waterfall casts no shadow pass");

  Material m;
  m.alpha = Material::Waterfall;
  require(!m.isSolid(), "Waterfall is not solid");
  require(m.taaReactive()==1.f, "Waterfall writes TAA reactive mask = 1");
  }
}

// The solver's water as the physics sees it: answers come late, the level never leaps, and a lost window fades out.
void testLiveWater() {
  LiveWater   live;
  const float x = -1234.f, z = 5678.f;
  uint64_t    time = 1000;
  // A frame of 20 ms: the GPU answers what the frame before asked for.
  const auto frame = [&](std::optional<float> offset, float speed = 0.f, float cameraX = -1234.f) {
    if(offset) {
      std::vector<LiveWater::Block> blocks(live.wanted().begin(), live.wanted().end());
      LiveWater::Cells cell = {};
      cell.offset.fill(*offset);
      cell.rest.fill(300.f);
      cell.speedX.fill(speed);
      std::vector<LiveWater::Cells> cells(blocks.size(), cell);
      live.answer(blocks, cells);
      }
    time += 20;
    live.advance({cameraX, 0, z}, time, {});
    };
  require(!live.at(x, z) && live.revision(x, z)==0, "nothing is known before anyone asks");
  live.ask(x, z);
  frame({});
  require(live.wanted().size()==9 && !live.at(x, z), "one asks for his block and those around it, and has the map until the answer");
  float last = 0.f, most = 0.f;
  for(int i=0; i<600; ++i) {
    live.ask(x, z);
    frame(40.f, 1.5f);
    const auto s = live.at(x, z);
    require(s.has_value(), "the answer is there a frame later");
    most = std::max(most, std::abs(s->calm+s->wave-last));
    last = s->calm+s->wave;
    }
  auto s = live.at(x, z);
  require(most<=LiveWater::MaxRise*0.02f+1e-3f && std::abs(last-40.f)<0.01f, "the level goes to the solver's without a leap");
  require(s->covers(300.f) && s->covers(360.f) && !s->covers(420.f), "it belongs to one sheet of water");
  require(s->flows && std::abs(s->speed.x-1.5f)<1e-4f && live.revision(x, z)!=0, "and so does the current");
  // The camera jumps away while someone swims there.
  most = 0.f;
  for(int i=0; i<600; ++i) {
    live.ask(x, z);
    frame({}, 0.f, 90000.f);
    s = live.at(x, z);
    require(s.has_value(), "who still asks keeps his water");
    most = std::max(most, std::abs(s->calm+s->wave-last));
    last = s->calm+s->wave;
    }
  require(most<=LiveWater::MaxRise*0.02f+1e-3f && std::abs(last)<0.01f && !s->flows, "a lost window returns to the map and its current without a leap");
  for(int i=0; i<70; ++i)
    frame({});
  require(live.blocksHeld()==0 && !live.at(x, z), "what nobody asks for is forgotten");
  // The nearest are asked for first.
  for(int i=0; i<60; ++i)
    for(int k=0; k<60; ++k)
      live.ask(x+float(i-30)*200.f, z+float(k-30)*200.f);
  frame({});
  require(live.wanted().size()==LiveWater::MaxBlocks && live.revision(x, z)!=0, "the list is bounded and starts at the camera");
  // All of them go on asking when the camera comes to another swimmer.
  const float swimmer = x+4000.f;
  for(int k=0; k<3; ++k) {
    for(const auto& b : std::vector<LiveWater::Block>(live.wanted().begin(), live.wanted().end()))
      live.ask((float(b.x)+0.5f)*LiveWater::BlockCm, (float(b.z)+0.5f)*LiveWater::BlockCm);
    live.ask(swimmer, z);
    frame({}, 0.f, swimmer);
    }
  require(live.wanted().size()==LiveWater::MaxBlocks && live.revision(swimmer, z)!=0, "a full list yields to the nearest");
  // Bodies keep their volume in the column the solver gets.
  for(float volume:{0.01f, 0.1f, 0.5f}) {
    const auto  b = LiveWater::body({}, 0.f, 30.f, volume, {});
    require(std::abs(b.height*b.radius*b.radius*3.14159f/3.f-volume)<volume*0.01f, "a body displaces its volume");
    }
  live.splash({x, 0, z});
  require(!live.stirred({x+500.f, 0, z}), "a wave takes its time");
  for(int i=0; i<150; ++i)
    frame({});
  require(live.stirred({x+500.f, 0, z}) && !live.stirred({x+900.f, 0, z}), "and reaches what floats nearby");
  }

void testWaterVelocityField() {
  namespace fs = std::filesystem;
  const fs::path tmpRoot = fs::temp_directory_path() / "gothic_water_field_unit_test";
  std::error_code ec;
  fs::remove_all(tmpRoot, ec);
  const fs::path dir = tmpRoot / "water-fields.d";
  fs::create_directories(dir);

  // Build a 4x4x4 linear-ramp velocity grid in Gothic world cm:
  // min=(0,0,0), max=(300,300,300), vx = +2.0 * (ix/3), vy = -6.0, vz = +3.0 * (iz/3)
  const uint32_t nx = 4, ny = 4, nz = 4;
  const float maxSpeed = 10.f;
  std::vector<uint8_t> raw(size_t(nx) * ny * nz * 3u * 2u, 0);
  auto putI16 = [&](size_t idx, float vMs) {
    const int32_t q = int32_t(std::lround(std::clamp(vMs / maxSpeed, -1.f, 1.f) * 32767.f));
    const uint16_t u = uint16_t(int16_t(q));
    raw[idx * 2 + 0] = uint8_t(u & 0xFFu);
    raw[idx * 2 + 1] = uint8_t((u >> 8) & 0xFFu);
    };
  for(uint32_t iz = 0; iz < nz; ++iz)
    for(uint32_t iy = 0; iy < ny; ++iy)
      for(uint32_t ix = 0; ix < nx; ++ix) {
        const size_t base = ((size_t(iz) * ny + iy) * nx + ix) * 3u;
        putI16(base + 0, 2.f * float(ix) / 3.f);
        putI16(base + 1, -6.f);
        putI16(base + 2, 3.f * float(iz) / 3.f);
        }
  {
    std::ofstream bin(dir / "pilot.wvf", std::ios::binary);
    bin.write(reinterpret_cast<const char*>(raw.data()), std::streamsize(raw.size()));
    }
  {
    std::ofstream js(dir / "pilot.json", std::ios::binary);
    js << R"({
      "format": 1,
      "volumes": [
        {
          "name": "pilot",
          "min_cm": [0, 0, 0],
          "max_cm": [300, 300, 300],
          "dims": [4, 4, 4],
          "max_speed_m_s": 10.0,
          "strength": 1.0,
          "npc_scale": 0.75,
          "air_drag": 0.85,
          "data": "pilot.wvf"
        },
        {
          "name": "bad_traversal",
          "min_cm": [0, 0, 0],
          "max_cm": [100, 100, 100],
          "dims": [2, 2, 2],
          "max_speed_m_s": 5.0,
          "data": "../escape.wvf"
        },
        {
          "name": "river",
          "surface_current": true,
          "min_cm": [0, 0, 0],
          "max_cm": [300, 300, 300],
          "dims": [4, 4, 4],
          "max_speed_m_s": 10.0,
          "data": "pilot.wvf"
        }
      ]
    })";
    }

  WaterMaterial::setEnabled(true);
  const auto field = WaterVelocityField::load(tmpRoot);
  require(field!=nullptr && field->size()==1u, "loaded valid volume and skipped the traversal and the river current");

  // Midpoint (150, 150, 150) -> exact trilinear midpoint (1.0, -6.0, 1.5)
  const auto mid = field->sample(Tempest::Vec3(150.f, 150.f, 150.f));
  require(std::fabs(mid.velocityMs.x - 1.0f)<0.01f &&
          std::fabs(mid.velocityMs.y + 6.0f)<0.01f &&
          std::fabs(mid.velocityMs.z - 1.5f)<0.01f, "trilinear interpolation at midpoint");
  require(std::fabs(mid.npcScale - 0.75f)<1e-5f && std::fabs(mid.airDrag - 0.85f)<1e-5f,
          "volume npcScale and airDrag preserved");

  // Outside AABB -> strictly zero
  const auto out = field->sample(Tempest::Vec3(-5.f, 150.f, 150.f));
  require(out.velocityMs.x==0.f && out.velocityMs.y==0.f && out.velocityMs.z==0.f &&
          out.npcScale==0.f && out.airDrag==0.f, "outside AABB returns zero");

  // A straight, 10 m/s stream crosses a pair of overlapping bodies.
  const auto streamFile = tmpRoot/"waterfall-streams.json";
  std::ofstream(streamFile) << R"({"format":1,"fps":30,"streams":[{
    "hits":[[0,0,1]],"lanes":[[[0,0,1000,0,1000,15],[1,0,0,0,1000,15]]]
  }]})";
  auto crossing = [&](int hz, int count, const DynamicWorld* world = nullptr) {
    WaterfallStream stream;
    stream.load(tmpRoot);
    for(int frame=0;frame<=hz*2;++frame) {
      stream.beginContacts();
      if(frame<=hz/2)
        for(int i=0;i<count;++i)
          stream.obstacle(uint64_t(i+1),{-40,500,0},{70,40,70},{},true);
      stream.advance(world,uint64_t(frame*1000/hz));
      if(frame==hz/2 && count>0)
        require(stream.stats().diverted>0 && stream.stats().landed==0,"impact is delayed");
      }
    return stream.stats();
    };
  const auto one = crossing(30,1);
  const auto both = crossing(60,2);
  require(crossing(30,0).diverted==0,"camera cannot displace water");
  require(one.diverted==one.landed && one.diverted==both.diverted && both.landed==one.landed,
          "each packet reaches the pool once across frame rates and overlapping obstacles");
  const float flight = (std::sqrt(280.f*280.f+2.f*981.f*one.firstContact.y)-280.f)/981.f;
  require(std::abs(one.firstFlight-flight)<1.f/120.f && one.firstImpact.y==0.f &&
          std::abs((one.firstImpact-one.firstContact).length()-
                   std::hypot(one.firstContact.y,360.f*flight))<1.f,"ballistic impact time and position");
  require((both.firstImpact-one.firstImpact).length()<1.f,"consistent impact at 30 and 60 Hz");
  asset::WorldMesh rock;
  rock.vertices = {{100,0,-500},{100,800,-500},{100,800,500},{100,0,500}};
  rock.materials.resize(1);
  rock.materials[0].group = asset::MaterialGroup::STONE;
  rock.polygons.vertex_indices = {0,1,2,0,2,3,2,1,0,3,2,0};
  rock.polygons.material_indices = {0,0,0,0};
  DynamicWorld wall(nullptr,rock);
  auto bounced = crossing(30,1,&wall);
  require(one.firstImpact.x>100 && bounced.rockHits>0 && bounced.firstImpact.x<100 &&
          bounced.diverted==bounced.landed,"rock deflects the stream before the pool");
  // One measured section over a masked pool. Check the delayed response
  // away from the source, after the actual physics step, without a renderer.
  std::ofstream(streamFile) << R"({"format":1,"fps":30,"pool":[0,0,0,25],"frames":2,"mask":")"
                            << std::string(65*65,'1') << R"(","streams":[{
    "hits":[[0,0,1]],"lanes":[[[0,0,1000,0,1000,15],[1,0,0,0,1000,15]]]
  }]})";
  const float profile[]={0,0,10,.2f, 1,0,10,.2f, 0,0,14,.7f, 1,0,14,.7f};
  std::ofstream(tmpRoot/"waterfall-streams.flow",std::ios::binary)
      .write(reinterpret_cast<const char*>(profile),sizeof(profile));
  WaterfallStream waves;
  waves.load(tmpRoot);
  waves.advance(&wall,0);
  require(waves.height({150,0,0})==0,"pool excitation stays local at first");
  float crest=0;
  for(uint64_t t=10;t<1200;t+=10) {
    waves.advance(&wall,t);
    crest=std::max(crest,std::abs(waves.height({150,0,0})));
    }
  require(crest>.001f && waves.height({150,300,0})==0 && waves.height({1000,0,0})==0,
          "waves propagate only inside the receiving lake");
  // A split release transports the same total flux through two trajectories.
  // The second crosses the far side of the gap and misses the obstacle.
  std::ofstream(streamFile) << R"({"format":2,"fps":30,"pool":[0,0,0,25],"frames":2,"mask":")"
                            << std::string(65*65,'1') << R"(","streams":[{
    "hits":[[0,0,1]],"lanes":[[[0,0,1000,0,1000,15],[1,0,0,0,1000,15]],
                               [[0,0,1000,0,1000,15],[1,0,0,0,1000,15]]]
  }]})";
  auto branches = [&](float second, float flux) {
    std::ofstream out(tmpRoot/"waterfall-streams.flow",std::ios::binary);
    for(int i=0;i<8;++i) {
      const float row[]={i<4 ? -40.f : second,0,15,.3f,6,.8f,0,-1000,0,i<4 ? flux : 1.f-flux};
      out.write(reinterpret_cast<const char*>(row),sizeof(row));
      }
    };
  branches(130.f,.25f);
  // A tall obstacle inside the lane bounds but outside both actual streams
  // brings releases into the contact loop early. Compare with deferred
  // flight, including zero and multiple steps, a clock reset and a rock.
  WaterfallStream early, deferred;
  early.load(tmpRoot);
  deferred.load(tmpRoot);
  uint64_t clockMs=4217;
  bool equal=true, bouncedBranch=false;
  for(int frame=0;frame<380;++frame) {
    if(frame==190)
      clockMs=700;
    for(auto* flow : {&early,&deferred}) {
      flow->beginContacts();
      if(flow==&early)
        flow->obstacle(3,{40,850,0},{1,140,1},{},true);
      if(frame%190>=70 && frame%190<92) {
        const float y=500.f+float(frame%12);
        flow->obstacle(1,{-65,y,0},{70,40,70},{},true);
        flow->obstacle(2,{-65,y,0},{70,40,70},{},false);
        }
      flow->advance(&wall,clockMs);
      }
    const auto& x=early.stats();
    const auto& y=deferred.stats();
    bouncedBranch |= x.rockHits>0;
    equal &= x.diverted==y.diverted && x.onActors==y.onActors && x.landed==y.landed &&
             x.rockHits==y.rockHits && x.settled==y.settled && x.firstContact==y.firstContact &&
             x.firstImpact==y.firstImpact && x.firstFlight==y.firstFlight &&
             x.divertedFlux==y.divertedFlux && x.landedFlux==y.landedFlux &&
             x.flyingFlux==y.flyingFlux && x.settledFlux==y.settledFlux;
    for(float px : {-40.f,0.f,100.f,130.f}) {
      const Tempest::Vec3 at(px,0,0);
      equal &= early.height(at)==deferred.height(at) && early.velocity(at)==deferred.velocity(at);
      }
    clockMs+=frame%3==0 ? 1 : (frame%3==1 ? 25 : 11);
    }
  require(equal && deferred.stats().onActors>0 && deferred.stats().landed>0 && bouncedBranch,
          "deferred flight preserves ordered contacts, rock hits, flux and waves");
  // Jump directly to a non-integral phase and compare with ordinary
  // 120 Hz flight. The new obstacle must never affect historical packets.
  WaterfallStream continuous, jumped;
  continuous.load(tmpRoot);
  jumped.load(tmpRoot);
  for(uint64_t ms=0;ms<4217;ms+=19)
    continuous.advance(nullptr,ms);
  // Both paths start including the collider on step 506.
  continuous.advance(nullptr,4216);
  for(uint64_t ms=4217;ms<6400;ms+=17) {
    for(auto* flow : {&continuous,&jumped}) {
      flow->beginContacts();
      if(ms<4620)
        flow->obstacle(1,{-40,500,0},{70,40,70},{},true);
      flow->advance(nullptr,ms);
      }
    }
  const auto& a=continuous.stats();
  const auto& b=jumped.stats();
  require(a.diverted>0 && a.diverted==a.landed && a.diverted==b.diverted && a.landed==b.landed &&
          a.firstContact==b.firstContact && a.firstImpact==b.firstImpact && a.firstFlight==b.firstFlight &&
          a.landedFlux==b.landedFlux,"a flat replay matches continuous flight across the loop boundary");
  const auto split=crossing(30,1);
  require(split.diverted>0 && split.diverted==split.landed &&
          std::abs(split.landedFlux-.25*split.diverted)<1e-5,"only the intersected branch transfers flux");
  branches(-40.f,.25f);
  const auto merged=crossing(60,2);
  require(std::abs(merged.landedFlux-merged.divertedFlux)<1e-5 &&
          std::abs(merged.landedFlux-split.landedFlux*4)<1,"merging preserves the source budget");
  // Repeated bounces in a stone pocket must not inject a second impulse
  // into the lake. Keep enough packets in flight to exercise batched rays.
  asset::WorldMesh pocket;
  pocket.materials=rock.materials;
  pocket.vertices={{-150,200,-110},{100,200,-110},{100,200,110},{-150,200,110},
                   {-150,800,-110},{100,800,-110},{100,800,110},{-150,800,110}};
  pocket.polygons.vertex_indices={0,1,2,0,2,3, 0,5,1,0,4,5, 1,6,2,1,5,6,
                                   2,7,3,2,6,7, 3,4,0,3,7,4};
  pocket.polygons.material_indices.resize(10);
  DynamicWorld trap(nullptr,pocket);
  WaterfallStream trapped;
  trapped.load(tmpRoot);
  bool balanced=true;
  for(uint64_t ms=0;ms<8000;ms+=17) {
    trapped.beginContacts();
    if(ms<1000)
      trapped.obstacle(1,{-65,500,0},{70,40,70},{},true);
    trapped.advance(&trap,ms);
    const auto& s=trapped.stats();
    balanced &= s.divertedFlux==s.settledFlux+s.flyingFlux+s.landedFlux;
    }
  const auto& retained=trapped.stats();
  require(balanced && retained.diverted>48 && retained.diverted==retained.settled &&
          retained.landed==0 && retained.flyingFlux==0,"rock pocket retains the full diverted flux");
  branches(-40.f,0.f);
  const auto dry=crossing(30,1);
  require(dry.diverted>0 && dry.diverted==dry.landed && dry.divertedFlux==dry.diverted,
          "dry branch emits no contacts");
  // Check the final phase at load, even if it is never displayed.
  std::ifstream input(streamFile);
  std::string json((std::istreambuf_iterator<char>(input)),{});
  input.close();
  json.insert(1,R"("surface":[[3,1],[3,1]],)");
  std::ofstream(streamFile) << json;
  auto surface=[&](uint16_t last) {
    std::ofstream out(tmpRoot/"waterfall-streams.surface",std::ios::binary);
    for(int phase=0;phase<2;++phase) {
      const char vertices[36]={};
      const uint16_t indices[]={0,1,phase==0 ? uint16_t(2) : last};
      out.write(vertices,sizeof(vertices));
      out.write(reinterpret_cast<const char*>(indices),sizeof(indices));
      }
    };
  surface(2);
  WaterfallStream complete;
  complete.load(tmpRoot);
  surface(3);
  bool badIndex=false;
  try { WaterfallStream invalid; invalid.load(tmpRoot); }
  catch(const std::runtime_error& e) { badIndex=std::string_view(e.what()).find("phase 1")!=std::string_view::npos; }
  require(badIndex,"reject invalid index in the second surface frame");

  std::ofstream(streamFile) << R"({"format":1,"fps":0,"streams":[{}]})";
  bool rejected = false;
  try { WaterfallStream invalid; invalid.load(tmpRoot); }
  catch(const std::runtime_error&) { rejected = true; }
  require(rejected,"invalid stream timing is rejected");

  // Disabled via JIVAT_WATER_V2=0 override -> nullptr
  WaterMaterial::setEnabled(false);
  require(WaterVelocityField::load(tmpRoot)==nullptr, "WaterVelocityField disabled when WaterV2 is off");
  WaterMaterial::clearOverride();

  fs::remove_all(tmpRoot, ec);
  }

// A river with a boulder and a waterfall, a separate lake and an open sea, on both sides of the world's origin.
void testWaterMap() {
  namespace fs = std::filesystem;
  using namespace RiverFlow;
  asset::WorldMesh mesh;
  mesh.materials.resize(5);
  mesh.materials[0].group = asset::MaterialGroup::WATER;
  mesh.materials[0].name  = "NW_MISC_SWAMPWATER_01_SEA_01";
  mesh.materials[1].group = asset::MaterialGroup::WATER;
  mesh.materials[1].name  = "NW_WATER_LAKE01__OCEAN_CLOSE_01";
  mesh.materials[2].group = asset::MaterialGroup::STONE;
  mesh.materials[3].group = asset::MaterialGroup::WATER;
  mesh.materials[3].name  = "DECOR";
  mesh.materials[3].disable_collision = true;
  mesh.materials[4].group   = asset::MaterialGroup::WATER;
  mesh.materials[4].texture = "OWODWFALL_A0.TGA";
  const auto quad = [&](std::array<asset::Vec3,4> v, uint32_t material, bool up) {
    const auto i = uint32_t(mesh.vertices.size());
    mesh.vertices.insert(mesh.vertices.end(), v.begin(), v.end());
    const std::array<uint32_t,6> order = up ? std::array<uint32_t,6>{i,i+2,i+1,i,i+3,i+2} : std::array<uint32_t,6>{i,i+1,i+2,i,i+2,i+3};
    mesh.polygons.vertex_indices.insert(mesh.polygons.vertex_indices.end(), order.begin(), order.end());
    mesh.polygons.material_indices.insert(mesh.polygons.material_indices.end(), 2, material);
    };
  // The vertices run along +X, then +Z: up gives a normal with +Y.
  quad({{{-9000,900,-700},{3000,300,-700},{3000,300,900},{-9000,900,900}}}, 0, true);     // river
  quad({{{3000,300,-700},{3100,-600,-700},{3100,-600,900},{3000,300,900}}}, 4, true);     // falling sheet
  quad({{{-3300,800,-150},{-2900,800,-150},{-2900,800,250},{-3300,800,250}}}, 2, true);   // boulder
  quad({{{4000,-600,-20000},{30000,-600,-20000},{30000,-600,20000},{4000,-600,20000}}}, 1, true); // sea
  quad({{{-9000,2000,5000},{-6000,2000,5000},{-6000,2000,8000},{-9000,2000,8000}}}, 0, false); // a face seen from above only
  quad({{{-2000,1000,5000},{0,1000,5000},{0,1000,7000},{-2000,1000,7000}}}, 3, true);     // water nobody swims in

  std::array<WaterMap::Cell,1> cell;
  cell[0].add(mesh);
  const auto map = WaterMap::build(cell);

  // Heights.
  const auto level = [&](float x, float z, float from, bool backfaces=false) { return map->above(x, z, from, 20000.f, backfaces); };
  require(level(-3000.f, 100.f, 0.f) && std::abs(*level(-3000.f, 100.f, 0.f) - 600.f) < 0.01f, "sloped river height");
  require(!level(-3000.f, 100.f, 601.f), "no water above the surface");
  require(!level(-7000.f, 6000.f, 0.f) && level(-7000.f, 6000.f, 0.f, true), "single-sided water needs backfaces");
  require(!level(-1000.f, 6000.f, 0.f), "disable_collision water is not swimmable");
  float y = 0.f, d = 0.f;
  require(map->nearest(-1000.f, 6000.f, 50.f, y, d) && y == 1000.f && d == 0.f, "plants still see it");
  require(map->nearest(3950.f, 5000.f, 100.f, y, d) && y == -600.f && std::abs(d - 50.f) < 0.01f, "distance to the sea");
  require(map->mayMeet(-3000.f, 100.f, 0.f) && !map->mayMeet(-3000.f, 100.f, 1000.f) && !map->mayMeet(-1000.f, 60000.f, 0.f),
          "coarse water test");
  require(std::abs(map->height(-6000.f, 0.f) - 750.f) < 3.f && map->height(-6000.f, 3000.f) == EmptyWaterY, "height grid");
  require(map->current(-6000.f, 0.f).vx > 0.5f && map->current(-6000.f, 0.f).openWater > 0.9f, "river current runs downhill");
  require(map->current(20000.f, 0.f).vx == 0.f && map->current(-3100.f, 50.f).openWater == 0.f, "calm sea and a boulder");
  require(map->stats().flowBlocks < map->stats().flowTiles && map->stats().shoreBlocks < map->stats().shoreTiles,
          "equal sea tiles share a block");

  // The windows are the rasterisers' output, away from the edge where a window used to cut the flow.
  std::vector<WaterShore::Tri> shore;
  for(size_t i=0; i<map->triangles().size(); ++i)
    if(map->triangleUses()[i] & WaterMap::Shore)
      shore.push_back(map->triangles()[i]);
  std::vector<Tri> flow;
  std::vector<ObstacleTri> rocks;
  for(size_t i=0; i<mesh.polygons.material_indices.size(); ++i) {
    const auto m = mesh.polygons.material_indices[i];
    const auto v = [&](size_t k) { const auto& p = mesh.vertices[mesh.polygons.vertex_indices[i*3+k]]; return Tempest::Vec3(p.x,p.y,p.z); };
    const auto t = makeWaterTri(v(0), v(1), v(2), {}, {}, {}, {}, m==1, m==4);
    if(m!=2) {
      flow.push_back(t);
      continue;
      }
    ObstacleTri o;
    for(size_t k=0; k<3; ++k) { o.x[k]=v(k).x; o.y[k]=v(k).y; o.z[k]=v(k).z; }
    o.minX=t.minX; o.maxX=t.maxX; o.minY=t.minY; o.maxY=t.maxY; o.minZ=t.minZ; o.maxZ=t.maxZ;
    rocks.push_back(o);
    }
  for(const auto& camera : {Tempest::Vec2(0,0), Tempest::Vec2(-3111,87), Tempest::Vec2(4777,-6123), Tempest::Vec2(-7000,6000)}) {
    float ox=0, oz=0;
    std::vector<float> expected, got;
    WaterShore::snapOrigin(camera.x, camera.y, ox, oz);
    const bool any = WaterShore::rasterize(shore, ox, oz, expected);
    require(map->shoreWindow(ox, oz, got) == any && got == expected, "shore window equals the rasteriser");
    std::vector<uint8_t> pixels, mapPixels;
    std::vector<float>   heights, mapHeights;
    snapFlowOrigin(camera.x, camera.y, ox, oz);
    const bool wet = rasterizeFlowField(flow, rocks, ox, oz, pixels, heights);
    require(map->flowWindow(ox, oz, mapPixels, mapHeights) == wet && mapHeights == heights, "flow window heights equal the rasteriser");
    for(int z=14; z<FlowGridSize-14; ++z) {
      const size_t row = (size_t(z)*size_t(FlowGridSize)+14u)*4u, size = size_t(FlowGridSize-28)*4u;
      require(std::memcmp(pixels.data()+row, mapPixels.data()+row, size)==0, "flow window equals the rasteriser");
      }
    }
  std::vector<float> none;
  require(!map->shoreWindow(-60000.f, -60000.f, none), "a dry window is empty");

  // The derived file.
  const auto root = fs::temp_directory_path()/"gothic_water_map_unit_test";
  fs::remove_all(root);
  const WaterMap::Cache cache{root, "0a", "TEST", "content"};
  require(WaterMap::read(cache) == nullptr, "missing file is a miss");
  map->save(cache);
  const auto copy = WaterMap::read(cache);
  require(copy && copy->stats().cacheHit && copy->triangleUses() == map->triangleUses() && copy->triangles() == map->triangles(),
          "cached triangles");
  std::vector<uint8_t> a, b;
  std::vector<float>   ha, hb;
  require(copy->flowWindow(-4800.f, -4800.f, a, ha) && map->flowWindow(-4800.f, -4800.f, b, hb) && a == b && ha == hb, "cached flow");
  require(WaterMap::read({root, "0a", "TEST", "other content"}) == nullptr, "other content is a miss");
  const auto file = root/"derived"/"0a"/"TEST.water";
  {
  std::fstream io(file, std::ios::in | std::ios::out | std::ios::binary);
  io.seekp(400);
  io.put(char(0x5a));
  }
  require(WaterMap::read(cache) == nullptr, "a damaged file is a miss");
  fs::resize_file(file, 90);
  require(WaterMap::read(cache) == nullptr, "a truncated file is a miss");
  fs::remove_all(root);
  }

// The colour of water by body and by material, over the world of testWaterBed.
void testWaterOptics(const WaterMap& map) {
  const auto bake = [&](std::string_view json, std::vector<std::string>& errors) {
    std::vector<WaterOptics::Entry> entries;
    WaterOptics::parse(json, "a.json", entries, errors);
    return WaterOptics::bake(map, entries, errors);
    };
  // red absorption in 1/m and what is there (255 water, 1 bank, 0 land), in a cell of the world
  const auto at = [](const WaterOptics::Baked& b, int32_t x, int32_t z) {
    WaterOptics::Header h;
    std::memcpy(&h, b.bytes.data(), sizeof(h));
    WaterOptics::Cell c;
    if(x >= h.x && z >= h.z && x < h.x + h.w && z < h.z + h.h)
      std::memcpy(&c, b.bytes.data() + sizeof(h) + size_t((z - h.z) * h.w + x - h.x) * sizeof(c), sizeof(c));
    const uint16_t v = c.medium[0];
    const float    a = std::ldexp(1.f + float(v & 0x3ffu) / 1024.f, int(v >> 10u) - 15);
    return std::pair(int(c.foam[3]), a);
    };
  require(WaterOptics::half(1.f) == 0x3c00 && WaterOptics::half(0.f) == 0 && WaterOptics::half(65504.f) == 0x7bff && WaterOptics::half(0.99999f) == 0x3c00, "half floats");

  std::vector<std::string> errors;
  const auto none = bake(R"({"format":1,"waters":[]})", errors);
  require(errors.empty() && none.waters == 0 && none.bytes.size() == sizeof(WaterOptics::Header), "a world without data has no grid");

  // the water over the fall is brown, that under it is like all others
  const auto brown = bake(R"({"format":1,"waters":[{"at":[7000,5000,500],"absorption":[1,2,4],"scattering":[0.1,0.1,0.1],"blend_m":16}]})", errors);
  require(errors.empty() && brown.waters == 1, "a body named by a point");
  float before = 1.f;
  for(int32_t x = 15; x < 25; ++x) {
    const auto [wet, red] = at(brown, x, 1);
    require(wet == 255 && red <= before + 1e-3f && before - red < 0.25f, "two waters change over without a step");
    before = red;
    }
  require(std::abs(at(brown, 15, 1).second - 1.f) < 1e-3f && std::abs(before - 0.2f) < 1e-3f, "and are themselves away from there");
  const auto shore = at(brown, 15, 0), bank = at(brown, 15, -WaterOptics::BankCells);
  require(shore.first == 255 && bank == std::pair(1, shore.second) && at(brown, 15, -WaterOptics::BankCells - 1).first == 0, "the bank has the colour of its water");
  const auto sharp = bake(R"({"format":1,"waters":[{"at":[7000,5000,500],"absorption":[1,2,4],"blend_m":0},{"at":[9000,4000,500],"blend_m":0}]})", errors);
  require(errors.empty() && std::abs(at(sharp, 19, 1).second - 1.f) < 1e-3f && std::abs(at(sharp, 20, 1).second - 0.2f) < 1e-3f, "a border without a blend");

  const auto sea = bake(R"({"format":1,"waters":[{"at":[45000,0,5000],"absorption":[0.5,0.5,0.5]},{"texture":"sea.tga","absorption":[3,3,3]}]})", errors);
  require(errors.empty() && std::abs(at(sea, 110, 12).second - 0.5f) < 1e-3f, "a point is stronger than a material");

  const auto fails = [&](std::string_view json, std::string_view field) {
    errors.clear();
    bake(json, errors);
    require(errors.size() == 1 && errors[0].starts_with("a.json") && errors[0].find(field) != std::string::npos, field.data());
    };
  fails(R"({"format":2,"waters":[]})", "format");
  fails(R"({"format":1})", "waters");
  fails(R"({"format":1,"waters":[{"texture":"SEA.TGA"},{"texture":"SEA.TGA","absorption":[1,-1,0]}]})", "waters[1].absorption");
  fails(R"({"format":1,"waters":[{"texture":"SEA.TGA","blend_m":99}]})", "waters[0].blend_m");
  fails(R"({"format":1,"waters":[{"texture":"SEA.TGA","colour":1}]})", "waters[0].colour");
  fails(R"({"format":1,"waters":[{"texture":"LAVA.TGA"}]})", "waters[0].texture");
  fails(R"({"format":1,"waters":[{"at":[-50000,0,0]}]})", "waters[0].at");
  fails("{", "byte");
  }

// The bed, the bodies and the shoreline: a lake over a cave with its own pool, a bridge, two pools joined by a fall
// and a sea that runs off the ground. The ground lies in another cell than the water.
void testWaterBed() {
  using asset::MaterialGroup;
  const std::array<std::string_view,1> ungrouped = {"DRY_SOIL"};
  const auto classify = [&](MaterialGroup group, const char* name, bool collision=true) {
    asset::Material m;
    m.group             = group;
    m.name              = name;
    m.disable_collision = !collision;
    return WaterBed::classify(m, ungrouped);
    };
  require(classify(MaterialGroup::EARTH, "SWEETGRASS") == WaterBed::Ground::Bed && classify(MaterialGroup::UNDEFINED, "DRY_SOIL") == WaterBed::Ground::Bed &&
          classify(MaterialGroup::UNDEFINED, "WATER_LILY") == WaterBed::Ground::Ignored && classify(MaterialGroup::WOOD, "BARK") == WaterBed::Ground::Support &&
          classify(MaterialGroup::STONE, "SPRAY_ROCK", false) == WaterBed::Ground::Ignored, "bed materials");
  enum : uint32_t { Water, Sea, Rock, Wood, Weed, Decor, Bowl };
  std::array<asset::WorldMesh,2> mesh;
  for(auto& m : mesh) {
    m.materials.resize(7);
    m.materials[Water].group = MaterialGroup::WATER;
    m.materials[Water].name  = "NW_MISC_SWAMPWATER_SEA_01";
    m.materials[Sea].group   = MaterialGroup::WATER;
    m.materials[Sea].name    = "NW_WATER_LAKE01__OCEAN_CLOSE_01";
    m.materials[Sea].texture = "SEA.TGA";
    m.materials[Sea].wave_mode = asset::WaveMode::WIND;
    m.materials[Sea].wave_max_amplitude = 30.f;
    m.materials[Rock].group  = MaterialGroup::STONE;
    m.materials[Wood].group  = MaterialGroup::WOOD;
    m.materials[Weed].name   = "NW_MISC_DUCKWEED_01";
    m.materials[Decor].group = MaterialGroup::STONE;
    m.materials[Decor].disable_collision = true;
    m.materials[Bowl].group   = MaterialGroup::WATER;
    m.materials[Bowl].texture = "BOWL.TGA";
    }
  // Corners in the order (x0,z0) (x1,z0) (x1,z1) (x0,z1): up is seen from above.
  const auto quad = [&](std::array<asset::Vec3,4> v, uint32_t material, bool up=true) {
    auto&      m = mesh[material==Water || material==Sea || material==Bowl ? 0 : 1];
    const auto i = uint32_t(m.vertices.size());
    m.vertices.insert(m.vertices.end(), v.begin(), v.end());
    const std::array<uint32_t,6> order = up ? std::array<uint32_t,6>{i,i+1,i+2,i,i+2,i+3} : std::array<uint32_t,6>{i,i+2,i+1,i,i+3,i+2};
    m.polygons.vertex_indices.insert(m.polygons.vertex_indices.end(), order.begin(), order.end());
    m.polygons.material_indices.insert(m.polygons.material_indices.end(), 2, material);
    };
  const auto flat = [&](float x0, float x1, float z0, float z1, float y0, float y1, uint32_t material, bool up=true) {
    quad({{{x0,y0,z0},{x1,y1,z0},{x1,y1,z1},{x0,y0,z1}}}, material, up);
    };
  // The lake, its floor and a bank that meets the water at x = 3500.
  flat(0, 4000, 0, 4000, 1000, 1000, Water);
  flat(0, 3000, 0, 4000, 700, 700, Rock);
  flat(3000, 5000, 0, 4000, 700, 1900, Rock);
  flat(0, 3000, 0, 4000, 1001, 1001, Weed);
  flat(0, 3000, 0, 4000, 900, 1100, Decor);
  // A bridge with one pier, and two logs that lie across the water, one of them on the floor.
  flat(1000, 1400, 0, 4000, 1200, 1200, Wood);
  flat(1000, 1400, 0, 4000, 1190, 1190, Wood, false);
  quad({{{1210,690,2010},{1240,690,2010},{1240,1195,2010},{1210,1195,2010}}}, Wood);
  quad({{{1240,690,2010},{1240,690,2040},{1240,1195,2040},{1240,1195,2010}}}, Wood);
  quad({{{100,950,3010},{900,950,3010},{900,1050,3010},{100,1050,3010}}}, Wood);
  quad({{{100,680,3510},{900,680,3510},{900,1050,3510},{100,1050,3510}}}, Wood);
  // The cave under it.
  flat(500, 1500, 500, 1500, -500, -500, Water);
  flat(300, 1700, 300, 1700, -700, -700, Rock);
  flat(300, 1700, 300, 1700, -100, -100, Rock, false);
  // Two pools under one sheet: the strip between them has no ground.
  flat(0, 1500, 6000, 6500, 2000, 2000, Water);
  flat(0, 500, 6000, 6500, 1800, 1800, Rock);
  flat(1000, 1500, 6000, 6500, 1700, 1700, Rock);
  // A sloping river whose bank hangs over a pond.
  flat(11000, 14000, 8000, 8500, 1500, 0, Water);
  flat(11000, 14000, 7900, 8600, 1400, -100, Rock);
  flat(11200, 11600, 8800, 9200, 0, 0, Water);
  flat(11600, 11680, 8800, 9200, 0, 0, Bowl); // one sheet with the pond
  flat(11100, 11700, 8700, 9300, -100, -100, Rock);
  // Above and below a fall.
  flat(6000, 8000, 0, 1000, 5000, 5000, Water);
  flat(6000, 8000, 0, 1000, 4900, 4900, Rock);
  flat(8000, 10000, 0, 1000, 4000, 4000, Water);
  flat(8000, 10000, 0, 1000, 3800, 3800, Rock);
  // The sea: its floor ends 40 m from the shoreline at x = 21000.
  flat(20000, 90000, 0, 10000, 0, 0, Sea);
  flat(20000, 25000, 0, 10000, 100, -400, Rock);

  std::array<WaterMap::Cell,2> cells;
  cells[0].add(mesh[0]);
  cells[1].add(mesh[1]);
  const auto  map    = WaterMap::build(cells);
  const auto& sheets = map->waterSheets();
  const auto& bodies = map->waterBodies();
  require(sheets.size() == 8 && bodies.size() == 9, "one body in every sheet but the parted one");
  const auto near = [](std::optional<float> v, float expected, float slack) { return v && std::abs(*v - expected) <= slack; };

  const auto lake = map->ground(2025.f, 2025.f, 1000.f), cave = map->ground(1025.f, 1025.f, -500.f);
  require(lake && near(lake->level, 1000.f, 0.f) && near(lake->bed, 700.f, 0.f), "lake level and floor, water weed is not a floor");
  require(cave && near(cave->level, -500.f, 0.f) && near(cave->bed, -700.f, 0.f) && cave->body != lake->body, "the pool in the cave below");
  const auto bridge = map->ground(1025.f, 525.f, 1000.f), log = map->ground(525.f, 3025.f, 1000.f), pier = map->ground(1225.f, 2025.f, 1000.f);
  require(bridge && near(bridge->bed, 700.f, 0.f) && bridge->body == lake->body, "open water under the bridge");
  require(log && near(log->bed, 700.f, 0.f) && log->shoreCm > 0.f, "a floating log is not a floor");
  require(near(map->ground(525.f, 3525.f, 1000.f)->bed, 700.f, 0.f), "nor is a log that lies on the bottom");
  require(pier && pier->bed && *pier->bed > 1000.f && pier->shoreCm < 0.f && pier->body == lake->body, "a pier stands in the water");
  const auto beside = map->ground(1325.f, 2025.f, 1000.f);
  require(beside && beside->shoreCm > 0.f && beside->shoreCm < 100.f && beside->dirX < -0.9f, "the way to the pier");

  const auto wet = map->ground(3325.f, 1025.f, 1000.f), bank = map->ground(3725.f, 1025.f, 1000.f), dry = map->ground(4225.f, 1025.f, 1000.f);
  require(wet && near(wet->shoreCm, 175.f, 2.f) && wet->dirX > 0.99f, "distance to the crossing of the sheet and the bank");
  require(bank && near(bank->level, 1000.f, 0.f) && near(bank->shoreCm, -225.f, 2.f) && bank->dirX < -0.99f && near(bank->bed, 1135.f, 0.5f), "the buried part of the sheet");
  require(dry && dry->shoreCm < 0.f && near(dry->level, 1000.f, 0.f) && near(dry->bed, 1435.f, 0.5f) && dry->body == lake->body, "ground beside the sheet");
  require(!map->ground(4900.f, 1025.f, 1000.f) && !map->ground(-60000.f, 0.f, 0.f), "nothing is known far from the water");

  const auto top = map->ground(7975.f, 525.f, 5000.f), foot = map->ground(8025.f, 525.f, 4000.f), beyond = map->ground(8025.f, 525.f, 5000.f);
  require(top && foot && top->body != foot->body && near(top->bed, 4900.f, 0.f) && near(foot->bed, 3800.f, 0.f), "a fall parts two bodies");
  require(std::abs(top->dirX) < 0.1f && near(top->shoreCm, 475.f, 30.f), "the rim of a fall is not a shore");
  require(beyond && beyond->shoreCm <= 0.f && near(beyond->level, 5000.f, 0.f) && near(beyond->bed, 3800.f, 0.f), "the drop beyond the rim");

  const auto left = map->ground(225.f, 6225.f, 2000.f), gap = map->ground(725.f, 6225.f, 2000.f), right = map->ground(1225.f, 6225.f, 2000.f);
  require(left && right && gap && left->body != right->body && gap->shoreCm < 0.f && !gap->bed, "a strip without ground parts two pools");
  require(bodies[left->body].area == 25.f && near(bodies[left->body].depth, 200.f, 0.f) && near(bodies[right->body].depth, 300.f, 0.f), "each pool has its own size");
  const auto slope = map->ground(11425.f, 9025.f, 1287.5f), pond = map->ground(11425.f, 9025.f, 500.f);
  require(slope && slope->shoreCm <= 0.f && near(slope->level, 1287.5f, 1.f), "the river's bank knows the river's level there");
  require(pond && pond->shoreCm > 0.f && near(pond->level, 0.f, 0.f) && pond->body != slope->body, "the pond below the river's bank");

  const auto surf = map->ground(22050.f, 5050.f, 0.f), deep = map->ground(45050.f, 5050.f, 0.f);
  const auto& seaSheet = sheets[bodies[surf->body].sheet];
  const auto lookOf = [&](const WaterMap::Sheet& s) { return map->looks()[s.look]; };
  require(std::string_view(lookOf(seaSheet).texture.data()) == "SEA.TGA" && lookOf(seaSheet).waveCm == 30.f && lookOf(sheets[bodies[lake->body].sheet]).waveCm == 0.f, "the look of a sheet");
  std::array<WaterMap::Column,20> across;
  map->columns(452, 360, 20, 1, 25.f, across.data()); // over the pond from x = 11300 on
  require(across[0].look == int32_t(sheets[bodies[pond->body].sheet].look) && across[0].depth > 0.f, "the pond's own material");
  require(across[13].look >= 0 && std::string_view(map->looks()[size_t(across[13].look)].texture.data()) == "BOWL.TGA", "a part of the pond with another one");
  require(surf && near(surf->shoreCm, 1050.f, 2.f) && surf->dirX < -0.99f && near(surf->bed, -105.f, 0.5f), "depth and way to the beach");
  require(deep && near(deep->level, 0.f, 0.f) && !deep->bed && near(deep->shoreCm, WaterBed::ReachCm, 0.f), "open sea without ground");
  const auto& sea = bodies[surf->body];
  require(sheets[sea.sheet].cellCm == WaterBed::CoarseCm && sheets[bodies[lake->body].sheet].cellCm == WaterBed::FineCm, "cell sizes");
  require(std::abs(sea.area - 69000.f) < 1.f && std::abs(sea.openSea - 65000.f) < 1.f && sea.highest == 0.f, "sea areas");
  require(map->stats().bedBlocks < map->stats().bedTiles, "equal tiles of the open sea share a block");
  testWaterOptics(*map);

  namespace fs = std::filesystem;
  const auto root = fs::temp_directory_path()/"gothic_water_bed_unit_test";
  fs::remove_all(root);
  const WaterMap::Cache cache{root, "0a", "TEST", "content"};
  map->save(cache);
  const auto copy = WaterMap::read(cache);
  require(copy && copy->waterSheets().size() == 8 && copy->waterBodies().size() == 9, "cached sheets");
  const auto again = copy->ground(1225.f, 2025.f, 1000.f);
  require(again && again->bed == pier->bed && again->shoreCm == pier->shoreCm && again->body == pier->body, "cached bed");
  fs::remove_all(root);
  }

// The steady state of a short river between two lakes.
void testRiverState() {
  std::array<asset::WorldMesh,2> mesh;
  for(auto& m : mesh) {
    m.materials.resize(2);
    m.materials[0].group = asset::MaterialGroup::WATER;
    m.materials[0].name  = "NW_MISC_SWAMPWATER_SEA_01";
    m.materials[1].group = asset::MaterialGroup::STONE;
    }
  const auto level = [](float x) { return 4000.f-std::clamp(x-3000.f, 0.f, 2000.f)*0.03f; };
  const auto add = [&](float x0, float x1, float side, bool water, auto&& height) {
    auto& m = mesh[water ? 0 : 1];
    for(float x=x0; x<x1; x+=100.f)
      for(float z=-side; z<side; z+=100.f) {
        const auto i = uint32_t(m.vertices.size());
        for(const auto& [px,pz] : {std::pair(x,z), std::pair(x+100.f,z), std::pair(x+100.f,z+100.f), std::pair(x,z+100.f)})
          m.vertices.push_back({px, height(px,pz), pz});
        m.polygons.vertex_indices.insert(m.polygons.vertex_indices.end(), {i,i+1,i+2,i,i+2,i+3});
        m.polygons.material_indices.insert(m.polygons.material_indices.end(), 2, water ? 0u : 1u);
        }
    };
  const auto top  = [&](float x, float) { return level(x); };
  const auto lake = [&](float x, float z) {
    const float out = std::max(std::abs(z), 1500.f-std::min(x, 8000.f-x));
    return level(x)-200.f+500.f*std::clamp((out-1000.f)/500.f, 0.f, 1.f);
    };
  add(0, 3000, 1500, false, lake);
  add(5000, 8000, 1500, false, lake);
  add(3000, 5000, 1500, false, [&](float x, float z) { return level(x)-80.f+0.0005f*z*z; });
  add(100, 3000, 1400, true, top);
  add(3000, 5000, 400, true, top);
  add(5000, 7900, 1400, true, top);
  // A spring on a slope that runs over a cliff: no lake feeds it.
  const auto spring = [](float x, float) { return 6000.f-(x-12000.f)*0.2f; };
  add(12000, 13500, 600, false, [&](float x, float z) { return spring(x,z)-60.f+0.001f*z*z+std::max(12300.f-x, 0.f); });
  add(13500, 15000, 600, false, [](float, float) { return 5000.f; });
  add(12000, 13500, 300, true, spring);
  std::array<WaterMap::Cell,2> cells;
  cells[0].add(mesh[0]);
  cells[1].add(mesh[1]);
  const auto map = WaterMap::build(cells);

  const std::atomic_bool on = false, off = true;
  require(RiverState::solve(*map, 1, off)==nullptr, "a calculation can be given up");
  const auto one = RiverState::solve(*map, 1, on), three = RiverState::solve(*map, 3, on);
  const auto& s  = one->stats();
  std::cout << "river state: " << s.tiles << " tiles of " << s.solved << ", " << s.seconds << " s, level " << s.drift
            << " cm, speed " << s.speed << " m/s by " << s.speedDrift << ", " << s.ms << " and " << three->stats().ms << " ms\n";
  RiverState::Water middle, bank;
  require(one->water(160, 0, middle) && middle.speedX>0.3f && std::abs(middle.speedZ)<0.2f, "the river runs down its bed");
  require(std::abs(middle.rest-level(4012.5f))<2.f && std::abs(middle.over)<60.f, "its level belongs to the map's");
  require(one->water(160, 50, bank) && bank.rest<LiveWater::NoWater, "a bank has no water of the map");
  require(!one->water(4000, 0, middle) && one->cell(4000, 0)==nullptr, "nothing is known far from it");

  WaterMap::Column pool, reach;
  map->columns(504, 0, 1, 1, 25.f, &pool);
  map->columns(160, 0, 1, 1, 25.f, &reach);
  const auto* kept = one->cell(504, 0);
  const auto* lip  = one->cell(530, 0);
  require(pool.depth>0.4f && pool.hold==-1.f && reach.hold==0.f, "a spring keeps its water, a river between lakes runs");
  require(kept!=nullptr && lip!=nullptr, "a spring is a river");
  std::cout << "spring: " << kept->depth << " of " << pool.depth*1000.f << " mm, " << kept->speedX << " of " << pool.currentX*1000.f
            << " mm/s, foam " << kept->foam << ", before the cliff " << lip->depth << " mm, " << lip->speedX << " mm/s\n";
  // Six metres from where it starts the water is not yet as fast as the map has it.
  require(float(kept->depth)>pool.depth*750.f && float(kept->depth)<pool.depth*1100.f, "it lies on its slope as the map has it");
  require(float(kept->speedX)>pool.currentX*500.f && float(kept->speedX)<pool.currentX*1100.f, "with the map's current");
  require(lip->depth>200 && lip->speedX>1000, "and runs over the cliff");

  namespace fs = std::filesystem;
  const auto root = fs::temp_directory_path()/"gothic_river_state_unit_test";
  fs::remove_all(root);
  const WaterMap::Cache cache{root/"one", "0a", "TEST", "content"}, other{root/"three", "0a", "TEST", "content"};
  one->save(cache);
  three->save(other);
  const auto bytes = [](const WaterMap::Cache& c) {
    std::ifstream in(WaterMap::cachePath(c, ".rivers"), std::ios::binary);
    return std::string(std::istreambuf_iterator<char>(in), {});
    };
  require(!bytes(cache).empty() && bytes(cache)==bytes(other), "every calculation gives the same file, on any number of threads");
  const auto copy = RiverState::read(cache);
  require(copy && copy->stats().tiles==s.tiles && copy->cell(160, 0)->speedX==one->cell(160, 0)->speedX, "the cached state");
  require(!RiverState::read({root/"one", "0a", "TEST", "other content"}), "another world's file is a miss");

  // Someone in the river far from any solver.
  LiveWater live;
  live.setRivers(std::make_shared<const RiverStateLoad>(map, cache));
  const auto at = live.at(4012.5f, 12.5f);
  require(at && at->flows && at->speed.x>0.3f && at->covers(level(4012.5f)) && at->wave==0.f, "the river carries far from the camera");
  live.ask(4012.5f, 12.5f);
  live.advance({}, 1000, {});
  const auto held = live.at(4012.5f, 12.5f);
  require(held && std::abs(held->calm-at->calm)<1e-3f && std::abs(held->speed.x-at->speed.x)<1e-3f, "and a block starts from there");
  {
  std::fstream damage(WaterMap::cachePath(cache, ".rivers"), std::ios::binary | std::ios::in | std::ios::out);
  damage.seekp(500);
  damage.put('\x5a');
  damage.put('\xa5');
  }
  require(!RiverState::read(cache), "a damaged file is a miss");
  fs::remove_all(root);
  }

// The shader's own formulas, compiled here.
namespace RainShader {
#if defined(__GNUC__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wconversion"
#endif
using uint = uint32_t;
using vec2 = Tempest::Vec2;
using vec3 = Tempest::Vec3;
using std::abs;
using std::exp2;
using std::floor;
using std::log2;
using std::pow;
using std::sin;
using std::sqrt;
double min(double a, double b) { return a<b ? a : b; }
double max(double a, double b) { return a>b ? a : b; }
double smoothstep(double a, double b, double v) { v = min(max((v - a)/(b - a), 0.0), 1.0); return v*v*(3.0 - 2.0*v); }
#include <water/water_rain.glsl>
#if defined(__GNUC__)
#pragma GCC diagnostic pop
#endif
}

void testRainRings() {
  using Tempest::Vec2;
  using namespace RainShader;
  const auto length = [](Tempest::Vec3 v) { return std::sqrt(v.x*v.x + v.y*v.y); }; // of the slope
  float crown = 0.f, none = 0.f, steep = 0.f, leap = 0.f, wet = 0.f, drizzle = 0.f;
  constexpr float dt = 1.f/240.f;
  for(int i = 0; i < 4000; ++i) {
    // whole cycles and their thirds are among the times: a generation ends there
    const Vec2  at(float(i%80)*0.037f - 900.f, float(i/80)*0.041f + 350.f);
    const float t = (float(i%31)/12.f + 60.f)*RainCycle;
    const auto  now = rainRings(at, {}, t, 1.f);
    none   = std::max(none, length(rainRings(at, {}, t, 0.f)));
    steep  = std::max(steep, length(now));
    crown  = std::max(crown, now.z);
    leap   = std::max(leap, length(rainRings(at, {}, t + dt*0.5f, 1.f) - rainRings(at, {}, t - dt*0.5f, 1.f)));
    wet   += length(now);
    drizzle += length(rainRings(at, {}, t, 0.2f));
    }
  require(none == 0.f, "no rain, no rings");
  require(steep > 0.3f && steep < 1.5f, "the steepest ring");
  require(crown > 0.3f && crown <= 1.f, "a drop throws up a white crown");
  require(leap < 0.25f*steep, "rings do not leap where a generation ends");
  require(drizzle > 0.f && drizzle < 0.45f*wet, "less rain has fewer rings");

  // Followed down the current the water changes only by the rings' age, less than at a fixed place.
  const Vec2 v(2.f, 1.f);
  float along = 0.f, fixed = 0.f;
  for(int i = 0; i < 1600; ++i) {
    const Vec2  at(float(i%40)*0.05f, float(i/40)*0.05f);
    const float t = 60.7f*RainCycle, step = 0.02f;
    const auto  a = rainRings(at, v, t, 1.f);
    along += length(rainRings(at + v*step, v, t + step, 1.f) - a);
    fixed += length(rainRings(at, v, t + step, 1.f) - a);
    }
  require(along > 0.f && along < 0.6f*fixed, "rings go with the current");

  // With the distance the water boils on, a little weaker, and grows still only where a pixel covers half a metre and more.
  // From one size of the rings to the next nothing leaps.
  const auto mean = [&](float footprint) {
    float sum = 0.f;
    for(int i = 0; i < 6400; ++i)
      sum += length(rainSeen({float(i%80)*0.31f, float(i/80)*0.29f}, {}, 60.7f*RainCycle, 1.f, footprint))/6400.f;
    return sum;
    };
  const float close = mean(0.005f);
  float before = close;
  for(float footprint = 0.01f; footprint < 0.3f; footprint *= 1.05f) {
    const float now = mean(footprint);
    require(now > 0.25f*close && now < 1.3f*close, "rings are seen from afar");
    require(std::abs(now - before) < 0.25f*close, "without a leap in between");
    before = now;
    }
  float white = 0.f, spots = 0.f;
  for(int i = 0; i < 6400; ++i) {
    const Vec2 at(float(i%80)*0.031f, float(i/80)*0.029f);
    spots = std::max(spots, rainSeen(at, {}, 60.7f*RainCycle, 1.f, 0.005f).z);
    white = std::max(white, rainSeen(at, {}, 60.7f*RainCycle, 1.f, 0.025f).z);
    }
  require(spots == 0.f && white > 0.1f, "white crowns only where they are fine");
  require(mean(1.f) == 0.f, "and not where a pixel is wider than a ring");
  }

void testRainShelter() {
  std::vector<WaterMap::Cell> cells(1);
  asset::WorldMesh mesh;
  mesh.materials.resize(1);
  mesh.materials[0].group = asset::MaterialGroup::WATER;
  mesh.materials[0].name  = "NW_WATER_LAKE01__OCEAN_CLOSE_01";
  mesh.vertices = {{-20000,0,-20000}, {20000,0,-20000}, {20000,0,20000}, {-20000,0,20000}};
  mesh.polygons.vertex_indices = {0, 2, 1, 0, 3, 2};
  mesh.polygons.material_indices.resize(2);
  cells[0].add(mesh);
  const auto map = WaterMap::build(cells);
  WaterRain rain;
  rain.setWater(map, nullptr);
  size_t asked = 0;
  bool   loaded = false;
  const auto slab = [&](const Tempest::Vec3& from, const Tempest::Vec3& to) -> std::optional<bool> {
    ++asked;
    if(!loaded)
      return std::nullopt;
    require(from.x == to.x && from.z == to.z && to.y > from.y, "the ray goes up");
    return from.x > 600.f && from.x < 1200.f;
    };
  const Tempest::Vec3 camera(900.f, 200.f, 900.f);
  uint64_t tick = 1000;
  const auto run = [&](const Tempest::Vec3& at, float strength, int frames) {
    for(int i = 0; i < frames; ++i, tick += 16)
      rain.update(at, tick, strength, slab);
    };
  run(camera, 0.f, 10);
  require(asked == 0 && rain.strength() == 0.f && rain.splashes().empty(), "dry weather asks nothing");
  run(camera, 1.f, 3);
  require(asked > 0 && !rain.roofAt(900.f, 900.f) && rain.strength() > 0.f && rain.strength() < 0.1f, "rain comes on slowly, unloaded ground is open");
  loaded = true;
  run(camera, 1.f, 200);
  require(rain.strength() == 1.f && rain.roofAt(900.f, 900.f) && !rain.roofAt(300.f, 900.f) && !rain.roofAt(1500.f, 900.f), "a slab keeps the rain off");
  size_t splashes = 0;
  asked = 0;
  for(int i = 0; i < 120; ++i) {
    run(camera, 1.f, 1);
    require(rain.raysCast() <= WaterRain::AgainAFrame, "few rays once all is known");
    for(const auto& at : rain.splashes()) {
      ++splashes;
      require(!rain.roofAt(at.x, at.z) && at.y == 0.f, "a splash stands on open water");
      }
    }
  require(splashes > 50, "splashes near the camera");
  run(camera + Tempest::Vec3(float(WaterRain::Side)*WaterRain::CellCm, 0.f, 0.f), 1.f, 1);
  require(!rain.roofAt(900.f, 900.f), "the map has left");
  run(camera, 1.f, 1);
  require(rain.roofAt(900.f, 900.f), "back again the nearest cells come first");
  run(camera, 0.f, 10);
  require(rain.strength() > 0.9f, "rings thin out after the rain");
  run(camera, 0.f, 200);
  asked = 0;
  run(camera, 0.f, 10);
  require(rain.strength() == 0.f && asked == 0 && !rain.roofAt(900.f, 900.f), "nothing is left of it");
  }

// A step, a stone, a barrel and a jump throw up different water (graphics/watersplash.h).
void testSplashes() {
  using WaterSplash::of;
  const auto of_ = [](float down, float along, float radius, float mass, float depth) {
    return of({{100.f, 50.f, -300.f}, {along, -down, 0.f}, radius, mass}, depth);
    };
  const auto top = [](const WaterSplash::Splash& s) {
    float v = 0.f;
    for(const auto& d : s.all())
      v = std::max(v, d.speedMax);
    return v;
    };
  const auto calm   = of_(0.1f,  0.3f, 38.f, 80.f,  20.f);
  const auto step   = of_(0.3f,  2.5f, 38.f, 80.f,  20.f);
  const auto stone  = of_(6.f,   0.f,  10.f,  4.f,  300.f);
  const auto barrel = of_(4.f,   0.f,  45.f, 60.f,  300.f);
  const auto jump   = of_(12.f,  2.f,  38.f, 80.f,  300.f);
  const auto shoal  = of_(12.f,  2.f,  38.f, 80.f,  20.f);
  require(calm.count()==0u && calm.foam.strength==0.f, "who sinks in slowly throws nothing up");
  require(step.count()>0u && step.kinds<=2u, "a step throws up a few drops together");
  require(step.count()<barrel.count() && stone.count()<barrel.count() && barrel.count()<jump.count(), "more energy throws up more drops");
  require(top(step)<top(barrel) && top(barrel)<top(jump), "a faster fall throws them higher");
  require(stone.drops[0].radius<barrel.drops[0].radius, "the ring is as wide as the body");
  require(barrel.kinds>=2u*WaterSplash::Petals, "the drops of a fall fly apart from its rim");
  require(top(jump)>1.2f*top(shoal), "only deep water closes into a jet");
  require(step.foam.strength<barrel.foam.strength && barrel.foam.strength<=jump.foam.strength && jump.foam.strength<=1.f, "and more foam stays");
  for(const auto& s : {step, stone, barrel, jump, shoal}) {
    require(s.count()<=WaterSplash::MostDrops, "a splash has a ceiling");
    require(s.kinds<=s.drops.size(), "and room for its parts");
    }
  const auto foot = [](float down, float pace) {
    return of(WaterImpact::ofStep({10.f, 0.f, 20.f}, 5.f, down, {pace, 0.f, 0.f}), 10.f);
    };
  require(foot(1.5f, 1.5f).count()>0u && foot(4.6f, 3.7f).count()<barrel.count(), "each step splashes a little");
  require(foot(4.6f, 3.7f).count()>2u*foot(1.5f, 1.5f).count() && top(foot(4.6f, 3.7f))>top(foot(1.5f, 1.5f)), "a run splashes more than a walk");
  require(of({{}, {0.f, -12.f, 0.f}, 38.f, 80.f}, 300.f, 10u).count()<=10u, "it takes no more than the frame has left");
  require(of({{}, {0.f, -12.f, 0.f}, 38.f, 80.f}, 300.f, 0u).count()==0u, "nor anything from nothing");
  require(of({{}, {0.f, std::numeric_limits<float>::quiet_NaN(), 0.f}, 38.f, 80.f}, 300.f).count()==0u, "a broken speed throws nothing");
  }

int main() {
  try {
    testParsing();
    testSplashes();
    testRainRings();
    testRainShelter();
    testGpuPackAndSwitch();
    testWaterfallMaterialContract();
    testWaterVelocityField();
    testLiveWater();
    testWaterMap();
    testWaterBed();
    testRiverState();
    std::cout << "water_material_test: " << assertions << " assertions passed\n";
    return 0;
    }
  catch(const std::exception& e) {
    std::cerr << "water_material_test failed: " << e.what() << "\n";
    return 1;
    }
  }
