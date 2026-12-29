#pragma once

#include <Tempest/Point>
#include <Tempest/Log>

#include <rapidjson/document.h>

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <vector>

#include "watermaterialswitch.h"

// Smooth per-pixel rock & shoreline wetting zones around waterfalls and rapids
// (worlds/<WORLD>/wet-zones.d/*.json -> SceneDesc::wetZone in mainGBuffer).
namespace WetZones {

static constexpr size_t MaxZones = 16;

struct Zone final {
  Tempest::Vec3 center     = {};
  float         radiusCm   = 0.f;
  float         halfHeight = 0.f;
  float         fadeCm     = 100.f;
  float         strength   = 0.85f;
  };

inline void pack(const Zone& z, float out[8]) {
  out[0] = z.center.x;
  out[1] = z.center.y;
  out[2] = z.center.z;
  out[3] = z.radiusCm;
  out[4] = z.halfHeight;
  out[5] = std::max(z.fadeCm, 1.f);
  out[6] = std::clamp(z.strength, 0.f, 1.f);
  out[7] = 0.f;
  }

inline std::vector<Zone> load(const std::filesystem::path& worldContentDir) {
  std::vector<Zone> out;
  if(!WaterMaterial::enabled() || worldContentDir.empty())
    return out;
  const auto dir = worldContentDir / "wet-zones.d";
  std::error_code ec;
  if(!std::filesystem::is_directory(dir, ec))
    return out;

  std::vector<std::filesystem::path> files;
  for(const auto& entry : std::filesystem::directory_iterator(dir, ec)) {
    if(entry.is_regular_file(ec) && entry.path().extension()==".json")
      files.push_back(entry.path());
    }
  std::sort(files.begin(), files.end());

  for(const auto& path : files) {
    std::ifstream in(path, std::ios::binary);
    if(!in)
      continue;
    std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    rapidjson::Document doc;
    doc.Parse(text.c_str(), text.size());
    if(doc.HasParseError() || !doc.IsObject() || !doc.HasMember("format") || !doc["format"].IsInt() ||
       doc["format"].GetInt()!=1 || !doc.HasMember("zones") || !doc["zones"].IsArray()) {
      Tempest::Log::e("wet-zones: skipped invalid ", path.string());
      continue;
      }
    for(const auto& item : doc["zones"].GetArray()) {
      if(!item.IsObject() || !item.HasMember("center") || !item["center"].IsArray() || item["center"].Size()!=3)
        continue;
      auto num = [&](const char* k, float def, float lo, float hi) -> float {
        const auto it = item.FindMember(k);
        if(it==item.MemberEnd() || !it->value.IsNumber())
          return def;
        const double v = it->value.GetDouble();
        if(!std::isfinite(v))
          return def;
        return float(std::clamp(v, double(lo), double(hi)));
        };
      const auto& c = item["center"];
      if(!c[0].IsNumber() || !c[1].IsNumber() || !c[2].IsNumber())
        continue;
      Zone z;
      z.center     = Tempest::Vec3(float(c[0].GetDouble()), float(c[1].GetDouble()), float(c[2].GetDouble()));
      z.radiusCm   = num("radius_cm",      300.f,  10.f, 20000.f);
      z.halfHeight = num("half_height_cm", 200.f,  10.f, 20000.f);
      z.fadeCm     = num("fade_cm",        180.f,  10.f,  5000.f);
      z.strength   = num("strength",        0.85f,  0.f,     1.f);
      out.push_back(z);
      }
    }
  if(!out.empty())
    Tempest::Log::i("wet-zones: loaded ", out.size(), " zones from ", dir.string());
  return out;
  }

}
