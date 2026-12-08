#include "worlddecaldata.h"

#include <Tempest/Log>
#include <rapidjson/document.h>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <fstream>
#include <iterator>
#include <unordered_set>

namespace {

bool isFinite(float v) {
  return std::isfinite(v);
  }

bool readFloat(const rapidjson::Value& obj, const char* key, float& out,
               float minVal, float maxVal, std::string& error) {
  if(!obj.HasMember(key))
    return true;
  const auto& v = obj[key];
  if(!v.IsNumber()) {
    error = std::string(key) + ": expected number";
    return false;
    }
  const float f = float(v.GetDouble());
  if(!isFinite(f) || f < minVal || f > maxVal) {
    error = std::string(key) + ": value out of range";
    return false;
    }
  out = f;
  return true;
  }

bool readVec3(const rapidjson::Value& v, Tempest::Vec3& out, const char* key, std::string& error) {
  if(!v.IsArray() || v.Size()!=3) {
    error = std::string(key) + ": expected array of 3 numbers";
    return false;
    }
  float c[3] = {};
  for(rapidjson::SizeType i=0; i<3; ++i) {
    if(!v[i].IsNumber()) {
      error = std::string(key) + ": elements must be numbers";
      return false;
      }
    c[i] = float(v[i].GetDouble());
    if(!isFinite(c[i])) {
      error = std::string(key) + ": non-finite value";
      return false;
      }
    }
  out = {c[0], c[1], c[2]};
  return true;
  }

uint32_t hashSeed(std::string_view s, const Tempest::Vec3& pos, size_t idx) {
  uint32_t h = 2166136261u;
  auto mix = [&](uint32_t x) {
    h ^= x;
    h *= 16777619u;
    };
  for(char ch : s)
    mix(uint8_t(ch));
  mix(uint32_t(int32_t(std::lround(pos.x * 0.1f))));
  mix(uint32_t(int32_t(std::lround(pos.y * 0.1f))));
  mix(uint32_t(int32_t(std::lround(pos.z * 0.1f))));
  mix(uint32_t(idx));
  return h;
  }

std::string toLowerCopy(std::string_view s) {
  std::string out(s);
  for(char& c : out)
    c = char(std::tolower(static_cast<unsigned char>(c)));
  return out;
  }

} // namespace

bool WorldDecalData::parsePreset(std::string_view name, Preset& out) {
  const std::string low = toLowerCopy(name);
  if(low=="custom") { out = Preset::Custom; return true; }
  if(low=="damp")   { out = Preset::Damp;   return true; }
  if(low=="grime")  { out = Preset::Grime;  return true; }
  if(low=="soot")   { out = Preset::Soot;   return true; }
  if(low=="moss")   { out = Preset::Moss;   return true; }
  if(low=="mud")    { out = Preset::Mud;    return true; }
  if(low=="wear")   { out = Preset::Wear;   return true; }
  if(low=="puddle") { out = Preset::Puddle; return true; }
  return false;
  }

const char* WorldDecalData::presetName(Preset preset) {
  switch(preset) {
    case Preset::Custom: return "custom";
    case Preset::Damp:   return "damp";
    case Preset::Grime:  return "grime";
    case Preset::Soot:   return "soot";
    case Preset::Moss:   return "moss";
    case Preset::Mud:    return "mud";
    case Preset::Wear:   return "wear";
    case Preset::Puddle: return "puddle";
    }
  return "custom";
  }

void WorldDecalData::applyPresetDefaults(Preset preset, Decal& d) {
  d.preset = preset;
  switch(preset) {
    case Preset::Custom:
      d.mode           = BlendMode::Blend;
      d.tint           = {1.f, 1.f, 1.f};
      d.opacity        = 0.85f;
      d.roughness      = 0.78f;
      d.ao             = 0.85f;
      d.metallic       = 0.f;
      d.ormWeight      = 1.f;
      d.normalStrength = 0.7f;
      d.flattenNormal  = 0.f;
      d.angleFade      = 0.35f;
      break;
    case Preset::Damp:
      // Porous wet stone darkening + subtle GGX sheen (aligned with wet_surface.frag dampTarget 0.46).
      d.mode           = BlendMode::Stain;
      d.tint           = {0.48f, 0.47f, 0.45f};
      d.opacity        = 0.85f;
      d.roughness      = 0.46f;
      d.ao             = 0.82f;
      d.metallic       = 0.f;
      d.ormWeight      = 1.f;
      d.normalStrength = 0.25f;
      d.flattenNormal  = 0.15f;
      d.angleFade      = 0.30f;
      break;
    case Preset::Grime:
      d.mode           = BlendMode::Stain;
      d.tint           = {0.42f, 0.39f, 0.34f};
      d.opacity        = 0.80f;
      d.roughness      = 0.86f;
      d.ao             = 0.72f;
      d.metallic       = 0.f;
      d.ormWeight      = 0.90f;
      d.normalStrength = 0.35f;
      d.flattenNormal  = 0.f;
      d.angleFade      = 0.30f;
      break;
    case Preset::Soot:
      d.mode           = BlendMode::Stain;
      d.tint           = {0.18f, 0.17f, 0.16f};
      d.opacity        = 0.88f;
      d.roughness      = 0.92f;
      d.ao             = 0.58f;
      d.metallic       = 0.f;
      d.ormWeight      = 0.95f;
      d.normalStrength = 0.25f;
      d.flattenNormal  = 0.f;
      d.angleFade      = 0.30f;
      break;
    case Preset::Moss:
      d.mode           = BlendMode::Blend;
      d.tint           = {0.34f, 0.42f, 0.22f};
      d.opacity        = 0.88f;
      d.roughness      = 0.84f;
      d.ao             = 0.68f;
      d.metallic       = 0.f;
      d.ormWeight      = 1.f;
      d.normalStrength = 0.85f;
      d.flattenNormal  = 0.f;
      d.angleFade      = 0.35f;
      break;
    case Preset::Mud:
      d.mode           = BlendMode::Blend;
      d.tint           = {0.32f, 0.26f, 0.19f};
      d.opacity        = 0.85f;
      d.roughness      = 0.58f;
      d.ao             = 0.74f;
      d.metallic       = 0.f;
      d.ormWeight      = 1.f;
      d.normalStrength = 0.70f;
      d.flattenNormal  = 0.10f;
      d.angleFade      = 0.35f;
      break;
    case Preset::Wear:
      d.mode           = BlendMode::Blend;
      d.tint           = {0.48f, 0.41f, 0.31f};
      d.opacity        = 0.72f;
      d.roughness      = 0.88f;
      d.ao             = 0.85f;
      d.metallic       = 0.f;
      d.ormWeight      = 0.85f;
      d.normalStrength = 0.45f;
      d.flattenNormal  = 0.f;
      d.angleFade      = 0.40f;
      break;
    case Preset::Puddle:
      // Low roughness triggers GI specular + RT SurfaceRefl automatically.
      d.mode           = BlendMode::Stain;
      d.tint           = {0.40f, 0.41f, 0.42f};
      d.opacity        = 0.92f;
      d.roughness      = 0.06f;
      d.ao             = 0.86f;
      d.metallic       = 0.f;
      d.ormWeight      = 1.f;
      d.normalStrength = 0.10f;
      d.flattenNormal  = 0.92f;
      d.angleFade      = 0.55f;
      break;
    }
  }

void WorldDecalData::buildBasis(const Decal& d,
                                Tempest::Vec3& axisU,
                                Tempest::Vec3& axisV,
                                Tempest::Vec3& axisW) {
  auto norm = [](Tempest::Vec3 v, Tempest::Vec3 fallback) {
    const float l = v.length();
    return l > 1e-4f ? (v / l) : fallback;
    };
  const Tempest::Vec3 n = norm(d.normal, {0.f, 1.f, 0.f});
  Tempest::Vec3 t = d.dir - n * Tempest::Vec3::dotProduct(d.dir, n);
  if(t.length() < 1e-3f) {
    const Tempest::Vec3 up = std::abs(n.y) < 0.9f ? Tempest::Vec3{0.f, 1.f, 0.f} : Tempest::Vec3{1.f, 0.f, 0.f};
    t = Tempest::Vec3::crossProduct(up, n);
    }
  t = norm(t, {1.f, 0.f, 0.f});
  const Tempest::Vec3 b = norm(Tempest::Vec3::crossProduct(n, t), {0.f, 0.f, 1.f});

  axisU = t * std::max(d.halfSize.x, 1.f);
  axisV = n * std::max(d.halfSize.y, 1.f);
  axisW = b * std::max(d.halfSize.z, 1.f);
  }

bool WorldDecalData::validateRelativeTexturePath(std::string_view rel, std::string& error) {
  if(rel.empty()) {
    error = "empty texture path";
    return false;
    }
  if(rel.size() > 260) {
    error = "texture path too long";
    return false;
    }
  if(rel.front()=='/' || rel.front()=='\\') {
    error = "texture path must be relative";
    return false;
    }
  for(char ch : rel) {
    const auto uc = static_cast<unsigned char>(ch);
    if(uc < 0x20u || ch=='\\' || ch==':') {
      error = "texture path contains disallowed characters";
      return false;
      }
    }
  std::filesystem::path p(rel);
  if(p.is_absolute()) {
    error = "texture path must be relative";
    return false;
    }
  for(const auto& part : p) {
    if(part=="..") {
      error = "texture path must not escape content root";
      return false;
      }
    }
  const std::string ext = toLowerCopy(p.extension().string());
  if(ext!=".dds" && ext!=".png" && ext!=".tga") {
    error = "texture path must end with .dds, .png, or .tga";
    return false;
    }
  return true;
  }

bool WorldDecalData::parseJson(std::string_view text,
                               std::vector<Decal>& out,
                               std::string& error) {
  rapidjson::Document doc;
  doc.Parse(text.data(), text.size());
  if(doc.HasParseError()) {
    error = "invalid JSON";
    return false;
    }
  if(!doc.IsObject()) {
    error = "root must be a JSON object";
    return false;
    }
  if(doc.HasMember("version")) {
    const auto& ver = doc["version"];
    if(!ver.IsUint() || ver.GetUint()!=CurrentVersion) {
      error = "unsupported version (expected 1)";
      return false;
      }
    }
  if(!doc.HasMember("decals") || !doc["decals"].IsArray()) {
    error = "missing \"decals\" array";
    return false;
    }

  const auto& arr = doc["decals"];
  std::vector<Decal> parsed;
  parsed.reserve(arr.Size());

  static const std::unordered_set<std::string_view> AllowedKeys = {
    "id", "preset", "mode", "pos", "normal", "dir", "size",
    "tint", "opacity", "roughness", "ao", "metallic", "orm_weight",
    "normal_strength", "flatten_normal", "angle_fade", "fade_dist_cm",
    "sort_order", "seed", "albedo", "normal_map", "orm"
    };

  for(rapidjson::SizeType i=0; i<arr.Size(); ++i) {
    const auto& e = arr[i];
    const std::string prefix = "decals[" + std::to_string(i) + "]: ";
    if(!e.IsObject()) {
      error = prefix + "entry must be an object";
      return false;
      }
    for(auto it = e.MemberBegin(); it!=e.MemberEnd(); ++it) {
      const std::string_view k(it->name.GetString(), it->name.GetStringLength());
      if(AllowedKeys.find(k)==AllowedKeys.end()) {
        error = prefix + "unknown field \"" + std::string(k) + "\"";
        return false;
        }
      }

    Decal d;
    bool hasPreset = false;
    if(e.HasMember("preset")) {
      if(!e["preset"].IsString()) {
        error = prefix + "preset must be a string";
        return false;
        }
      Preset pr = Preset::Custom;
      if(!parsePreset(std::string_view(e["preset"].GetString(), e["preset"].GetStringLength()), pr)) {
        error = prefix + "unknown preset";
        return false;
        }
      applyPresetDefaults(pr, d);
      hasPreset = true;
      } else {
      applyPresetDefaults(Preset::Custom, d);
      }

    if(e.HasMember("id")) {
      if(!e["id"].IsString()) {
        error = prefix + "id must be a string";
        return false;
        }
      d.id.assign(e["id"].GetString(), e["id"].GetStringLength());
      }

    auto readTex = [&](const char* key, std::string& dst) -> bool {
      if(!e.HasMember(key))
        return true;
      if(!e[key].IsString()) {
        error = prefix + std::string(key) + " must be a string";
        return false;
        }
      const std::string_view sv(e[key].GetString(), e[key].GetStringLength());
      std::string pathErr;
      if(!validateRelativeTexturePath(sv, pathErr)) {
        error = prefix + std::string(key) + ": " + pathErr;
        return false;
        }
      dst.assign(sv);
      return true;
      };
    if(!readTex("albedo",     d.albedoPath)) return false;
    if(!readTex("normal_map", d.normalPath)) return false;
    if(!readTex("orm",        d.ormPath))    return false;

    if(!hasPreset && d.albedoPath.empty()) {
      error = prefix + "requires either \"preset\" or \"albedo\"";
      return false;
      }
    if(d.preset==Preset::Custom && d.albedoPath.empty()) {
      error = prefix + "preset \"custom\" requires \"albedo\"";
      return false;
      }

    if(e.HasMember("mode")) {
      if(!e["mode"].IsString()) {
        error = prefix + "mode must be a string";
        return false;
        }
      const std::string m = toLowerCopy(std::string_view(e["mode"].GetString(), e["mode"].GetStringLength()));
      if(m=="blend")
        d.mode = BlendMode::Blend;
      else if(m=="stain")
        d.mode = BlendMode::Stain;
      else {
        error = prefix + "mode must be \"blend\" or \"stain\"";
        return false;
        }
      }

    if(!e.HasMember("pos")) {
      error = prefix + "missing \"pos\"";
      return false;
      }
    if(!readVec3(e["pos"], d.pos, "pos", error)) {
      error = prefix + error;
      return false;
      }

    if(e.HasMember("normal")) {
      if(!readVec3(e["normal"], d.normal, "normal", error)) {
        error = prefix + error;
        return false;
        }
      const float nl = d.normal.length();
      if(nl < 1e-4f) {
        error = prefix + "normal must be non-zero";
        return false;
        }
      d.normal = d.normal / nl;
      }

    if(e.HasMember("dir")) {
      if(!readVec3(e["dir"], d.dir, "dir", error)) {
        error = prefix + error;
        return false;
        }
      const float dl = d.dir.length();
      if(dl < 1e-4f) {
        error = prefix + "dir must be non-zero";
        return false;
        }
      d.dir = d.dir / dl;
      }

    if(e.HasMember("size")) {
      const auto& sv = e["size"];
      if(!sv.IsArray() || (sv.Size()!=2 && sv.Size()!=3)) {
        error = prefix + "size must be an array of 2 or 3 positive numbers (half-extents in cm)";
        return false;
        }
      float vals[3] = {};
      for(rapidjson::SizeType k=0; k<sv.Size(); ++k) {
        if(!sv[k].IsNumber()) {
          error = prefix + "size elements must be numbers";
          return false;
          }
        vals[k] = float(sv[k].GetDouble());
        if(!isFinite(vals[k]) || vals[k] < 1.f || vals[k] > 5000.f) {
          error = prefix + "size elements must be in [1, 5000] cm";
          return false;
          }
        }
      if(sv.Size()==2) {
        const float depth = std::clamp(std::max(vals[0], vals[1]) * 0.4f, 12.f, 80.f);
        d.halfSize = {vals[0], depth, vals[1]};
        } else {
        d.halfSize = {vals[0], vals[1], vals[2]};
        }
      }

    if(e.HasMember("tint")) {
      if(!readVec3(e["tint"], d.tint, "tint", error)) {
        error = prefix + error;
        return false;
        }
      if(d.tint.x < 0.f || d.tint.x > 1.f ||
         d.tint.y < 0.f || d.tint.y > 1.f ||
         d.tint.z < 0.f || d.tint.z > 1.f) {
        error = prefix + "tint components must be in [0, 1]";
        return false;
        }
      }

    std::string fieldErr;
    if(!readFloat(e, "opacity",        d.opacity,        0.f,   1.f,     fieldErr) ||
       !readFloat(e, "roughness",      d.roughness,      0.02f, 1.f,     fieldErr) ||
       !readFloat(e, "ao",             d.ao,             0.f,   1.f,     fieldErr) ||
       !readFloat(e, "metallic",       d.metallic,       0.f,   1.f,     fieldErr) ||
       !readFloat(e, "orm_weight",     d.ormWeight,      0.f,   1.f,     fieldErr) ||
       !readFloat(e, "normal_strength",d.normalStrength, 0.f,   2.f,     fieldErr) ||
       !readFloat(e, "flatten_normal", d.flattenNormal,  0.f,   1.f,     fieldErr) ||
       !readFloat(e, "angle_fade",     d.angleFade,      0.f,   0.95f,   fieldErr) ||
       !readFloat(e, "fade_dist_cm",   d.fadeDistCm,     200.f, 50000.f, fieldErr)) {
      error = prefix + fieldErr;
      return false;
      }

    if(e.HasMember("sort_order")) {
      if(!e["sort_order"].IsInt()) {
        error = prefix + "sort_order must be an integer";
        return false;
        }
      d.sortOrder = e["sort_order"].GetInt();
      }

    if(e.HasMember("seed")) {
      if(!e["seed"].IsUint()) {
        error = prefix + "seed must be an unsigned integer";
        return false;
        }
      d.seed = e["seed"].GetUint();
      } else {
      d.seed = hashSeed(d.id, d.pos, size_t(i));
      }

    parsed.push_back(std::move(d));
    }

  if(out.size() + parsed.size() > MaxDecalsPerWorld) {
    error = "world decal limit exceeded (" + std::to_string(MaxDecalsPerWorld) + ")";
    return false;
    }

  out.insert(out.end(), std::make_move_iterator(parsed.begin()), std::make_move_iterator(parsed.end()));
  return true;
  }

bool WorldDecalData::parseFile(const std::filesystem::path& file,
                               std::vector<Decal>& out,
                               std::string& error) {
  std::ifstream in(file, std::ios::binary);
  if(!in) {
    error = "unable to open file";
    return false;
    }
  const std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
  return parseJson(text, out, error);
  }

void WorldDecalData::sortDecals(std::vector<Decal>& list) {
  std::stable_sort(list.begin(), list.end(), [](const Decal& a, const Decal& b) {
    return a.sortOrder < b.sortOrder;
    });
  }

std::vector<WorldDecalData::Decal> WorldDecalData::loadWorldDecals(const std::vector<std::filesystem::path>& worldDirs) {
  std::vector<Decal> result;
  std::error_code ec;
  for(const auto& worldDir : worldDirs) {
    if(worldDir.empty())
      continue;
    const auto dir = worldDir / "decals.d";
    if(!std::filesystem::is_directory(dir, ec))
      continue;
    std::vector<std::filesystem::path> files;
    for(const auto& entry : std::filesystem::directory_iterator(dir, ec)) {
      if(entry.is_regular_file(ec) && entry.path().extension()==".json")
        files.push_back(entry.path());
      }
    std::sort(files.begin(), files.end());
    for(const auto& file : files) {
      std::string error;
      if(!parseFile(file, result, error)) {
        // Atomic rejection: a malformed file leaves decals from earlier files intact.
        Tempest::Log::e("decals: ", file.generic_string(), ": ", error);
        }
      }
    }
  sortDecals(result);
  return result;
  }
