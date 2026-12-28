#pragma once

#include <Tempest/Log>
#include <Tempest/Point>

#include <rapidjson/document.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <memory>
#include <string>
#include <vector>

#include "graphics/watermaterial.h"
#include "utils/fileext.h"

// Baked 3D ST-FLIP water velocity fields for Jolt buoyancy and character swimming currents
// (worlds/<WORLD>/water-fields.d/*.json + compact int16 *.wvf grids; reports/engine/2026-12-waterfall-st-flip/block-b-physics.md).
// Immutable after load so CollisionWorld::applyBuoyancyStep can sample lock-free inside Jolt's step listener.
class WaterVelocityField final {
  public:
    struct Sample final {
      Tempest::Vec3 velocityMs = {}; // world Gothic axes (m/s)
      float         npcScale   = 0.f;
      float         airDrag    = 0.f;
      };

    struct Volume final {
      Tempest::Vec3        minCm      = {};
      Tempest::Vec3        maxCm      = {};
      uint32_t             dims[3]    = {0, 0, 0}; // nx, ny, nz
      float                maxSpeedMs = 0.f;
      float                strength   = 1.f;
      float                npcScale   = 0.75f;
      float                airDrag    = 0.85f;
      bool                 surfaceCurrent = false;
      std::vector<int16_t> samples; // [nz][ny][nx][3], quantized to [-32767..+32767]

      bool contains(const Tempest::Vec3& p) const {
        return p.x>=minCm.x && p.x<=maxCm.x &&
               p.y>=minCm.y && p.y<=maxCm.y &&
               p.z>=minCm.z && p.z<=maxCm.z;
        }

      Tempest::Vec3 sampleVelocity(const Tempest::Vec3& p) const {
        if(dims[0]<2 || dims[1]<2 || dims[2]<2 || samples.empty() || !contains(p))
          return {};
        const float spanX = maxCm.x - minCm.x;
        const float spanY = maxCm.y - minCm.y;
        const float spanZ = maxCm.z - minCm.z;
        if(!(spanX>0.f && spanY>0.f && spanZ>0.f))
          return {};

        const float fx = std::clamp((p.x - minCm.x) / spanX, 0.f, 1.f) * float(dims[0] - 1);
        const float fy = std::clamp((p.y - minCm.y) / spanY, 0.f, 1.f) * float(dims[1] - 1);
        const float fz = std::clamp((p.z - minCm.z) / spanZ, 0.f, 1.f) * float(dims[2] - 1);

        const uint32_t x0 = std::min(uint32_t(fx), dims[0] - 1);
        const uint32_t y0 = std::min(uint32_t(fy), dims[1] - 1);
        const uint32_t z0 = std::min(uint32_t(fz), dims[2] - 1);
        const uint32_t x1 = std::min(x0 + 1u, dims[0] - 1);
        const uint32_t y1 = std::min(y0 + 1u, dims[1] - 1);
        const uint32_t z1 = std::min(z0 + 1u, dims[2] - 1);

        const float tx = fx - float(x0);
        const float ty = fy - float(y0);
        const float tz = fz - float(z0);

        const size_t nx = dims[0];
        const size_t ny = dims[1];
        auto at = [&](uint32_t ix, uint32_t iy, uint32_t iz) -> Tempest::Vec3 {
          const size_t idx = ((size_t(iz) * ny + size_t(iy)) * nx + size_t(ix)) * 3u;
          return Tempest::Vec3(float(samples[idx + 0]), float(samples[idx + 1]), float(samples[idx + 2]));
          };

        const auto c000 = at(x0, y0, z0);
        const auto c100 = at(x1, y0, z0);
        const auto c010 = at(x0, y1, z0);
        const auto c110 = at(x1, y1, z0);
        const auto c001 = at(x0, y0, z1);
        const auto c101 = at(x1, y0, z1);
        const auto c011 = at(x0, y1, z1);
        const auto c111 = at(x1, y1, z1);

        const auto c00 = c000 * (1.f - tx) + c100 * tx;
        const auto c10 = c010 * (1.f - tx) + c110 * tx;
        const auto c01 = c001 * (1.f - tx) + c101 * tx;
        const auto c11 = c011 * (1.f - tx) + c111 * tx;

        const auto c0 = c00 * (1.f - ty) + c10 * ty;
        const auto c1 = c01 * (1.f - ty) + c11 * ty;
        const auto c  = c0  * (1.f - tz) + c1  * tz;

        const float scale = (maxSpeedMs / 32767.f) * strength;
        return c * scale;
        }
      };

    bool empty() const { return volumes.empty(); }
    size_t size() const { return volumes.size(); }

    // Only authored channel currents drive the river map. Impact volumes
    // are already represented by the local plunge solver.
    Tempest::Vec3 surfaceCurrent(const Tempest::Vec3& posCm) const {
      Tempest::Vec3 result = {};
      for(const auto& v:volumes)
        if(v.surfaceCurrent)
          result+=v.sampleVelocity(posCm);
      return result;
      }

    Sample sample(const Tempest::Vec3& posCm) const {
      Sample out;
      if(volumes.empty())
        return out;
      for(const auto& vol : volumes) {
        if(!vol.contains(posCm))
          continue;
        const auto v = vol.sampleVelocity(posCm);
        out.velocityMs += v;
        out.npcScale = std::max(out.npcScale, vol.npcScale);
        out.airDrag  = std::max(out.airDrag,  vol.airDrag);
        }
      return out;
      }

    static std::shared_ptr<const WaterVelocityField> load(const std::filesystem::path& worldContentDir) {
      if(!WaterMaterial::enabled() || worldContentDir.empty())
        return nullptr;
      const auto dir = worldContentDir / "water-fields.d";
      std::error_code ec;
      if(!std::filesystem::is_directory(dir, ec))
        return nullptr;

      std::vector<std::filesystem::path> files;
      for(const auto& entry : std::filesystem::directory_iterator(dir, ec)) {
        if(entry.is_regular_file(ec) && entry.path().extension()==".json")
          files.push_back(entry.path());
        }
      std::sort(files.begin(), files.end());

      auto field = std::make_shared<WaterVelocityField>();
      for(const auto& path : files) {
        std::ifstream in(path, std::ios::binary);
        if(!in)
          continue;
        std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
        rapidjson::Document doc;
        doc.Parse(text.c_str(), text.size());
        if(doc.HasParseError() || !doc.IsObject() || !doc.HasMember("format") || !doc["format"].IsInt() ||
           doc["format"].GetInt()!=1 || !doc.HasMember("volumes") || !doc["volumes"].IsArray()) {
          Tempest::Log::e("water-fields: skipped invalid ", path.string());
          continue;
          }
        for(const auto& item : doc["volumes"].GetArray()) {
          if(!item.IsObject())
            continue;
          auto vec3 = [&](const char* k, Tempest::Vec3& dst) -> bool {
            const auto it = item.FindMember(k);
            if(it==item.MemberEnd() || !it->value.IsArray() || it->value.Size()!=3)
              return false;
            float v[3] = {};
            for(uint32_t i=0; i<3; ++i) {
              if(!it->value[i].IsNumber())
                return false;
              const double d = it->value[i].GetDouble();
              if(!std::isfinite(d))
                return false;
              v[i] = float(d);
              }
            dst = Tempest::Vec3(v[0], v[1], v[2]);
            return true;
            };
          auto num = [&](const char* k, float def, float lo, float hi) -> float {
            const auto it = item.FindMember(k);
            if(it==item.MemberEnd() || !it->value.IsNumber())
              return def;
            const double d = it->value.GetDouble();
            if(!std::isfinite(d))
              return def;
            return float(std::clamp(d, double(lo), double(hi)));
            };

          Volume vol;
          if(!vec3("min_cm", vol.minCm) || !vec3("max_cm", vol.maxCm))
            continue;
          if(!(vol.maxCm.x>vol.minCm.x && vol.maxCm.y>vol.minCm.y && vol.maxCm.z>vol.minCm.z))
            continue;

          const auto dIt = item.FindMember("dims");
          if(dIt==item.MemberEnd() || !dIt->value.IsArray() || dIt->value.Size()!=3)
            continue;
          bool okDims = true;
          for(uint32_t i=0; i<3; ++i) {
            if(!dIt->value[i].IsInt()) { okDims = false; break; }
            const int d = dIt->value[i].GetInt();
            if(d<2 || d>128) { okDims = false; break; }
            vol.dims[i] = uint32_t(d);
            }
          if(!okDims)
            continue;

          const auto dataIt = item.FindMember("data");
          if(dataIt==item.MemberEnd() || !dataIt->value.IsString())
            continue;
          const std::string rel(dataIt->value.GetString(), dataIt->value.GetStringLength());
          const std::filesystem::path relPath(rel);
          if(rel.empty() || rel.find('\0')!=std::string::npos || relPath.is_absolute() || !FileExt::hasExt(rel, "WVF"))
            continue;
          bool badRel = false;
          for(const auto& comp : relPath)
            if(comp=="..") { badRel = true; break; }
          if(badRel)
            continue;

          if(item.HasMember("surface_current")) {
            if(!item["surface_current"].IsBool()) {
              Tempest::Log::e("water-fields: invalid surface_current in ",path.string());
              continue;
              }
            vol.surfaceCurrent=item["surface_current"].GetBool();
            }
          vol.maxSpeedMs = num("max_speed_m_s", 0.f, 0.01f, 100.f);
          vol.strength   = num("strength",      1.f, 0.f,    10.f);
          vol.npcScale   = num("npc_scale",    0.75f, 0.f,    4.f);
          vol.airDrag    = num("air_drag",     0.85f, 0.f,   10.f);

          const size_t expectedSamples = size_t(vol.dims[0]) * size_t(vol.dims[1]) * size_t(vol.dims[2]) * 3u;
          const size_t expectedBytes   = expectedSamples * sizeof(int16_t);
          const auto   wvfPath         = (dir / relPath).lexically_normal();
          std::ifstream bin(wvfPath, std::ios::binary | std::ios::ate);
          if(!bin) {
            Tempest::Log::e("water-fields: missing data file ", wvfPath.string());
            continue;
            }
          const auto sz = bin.tellg();
          if(sz<0 || size_t(sz)!=expectedBytes) {
            Tempest::Log::e("water-fields: invalid size in ", wvfPath.string());
            continue;
            }
          bin.seekg(0, std::ios::beg);
          std::vector<uint8_t> raw(expectedBytes);
          if(!bin.read(reinterpret_cast<char*>(raw.data()), std::streamsize(expectedBytes)))
            continue;
          vol.samples.resize(expectedSamples);
          for(size_t i=0; i<expectedSamples; ++i) {
            const uint16_t lo = raw[i*2 + 0];
            const uint16_t hi = raw[i*2 + 1];
            const uint16_t u  = uint16_t(lo | (hi << 8));
            int16_t s = 0;
            std::memcpy(&s, &u, sizeof(s));
            vol.samples[i] = s;
            }
          field->volumes.push_back(std::move(vol));
          }
        }
      if(field->volumes.empty())
        return nullptr;
      Tempest::Log::i("water-fields: loaded ", field->volumes.size(), " volume(s) from ", dir.string());
      return field;
      }

  private:
    std::vector<Volume> volumes;
  };
