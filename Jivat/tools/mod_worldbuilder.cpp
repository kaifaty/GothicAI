#include "mod_worldbuilder.h"

#include "asset/worldmesh.h"
#include "gothicglb.h"
#include "physics/dynamicworld.h"
#include "physics/navmesh.h"
#include "worldchunks.h"

#include <rapidjson/document.h>
#include <rapidjson/prettywriter.h>
#include <rapidjson/stringbuffer.h>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <limits>
#include <sstream>
#include <stdexcept>
#include <unordered_map>

namespace modkit {

namespace {

std::string toUpperAscii(std::string_view s) {
  std::string out(s);
  for(auto& c : out)
    c = char(std::toupper(static_cast<unsigned char>(c)));
  return out;
  }

std::string sanitizeSlug(std::string_view s) {
  std::string out;
  out.reserve(s.size());
  for(char ch : s) {
    const unsigned char u = static_cast<unsigned char>(ch);
    if(std::isalnum(u))
      out.push_back(char(std::tolower(u)));
    else if(ch == '_' || ch == '-' || ch == ' ' || ch == '.')
      out.push_back('_');
    }
  while(!out.empty() && out.front() == '_')
    out.erase(out.begin());
  while(!out.empty() && out.back() == '_')
    out.pop_back();
  return out.empty() ? std::string("unnamed") : out;
  }

bool startsWithCI(std::string_view text, std::string_view prefix) {
  if(text.size() < prefix.size())
    return false;
  for(size_t i = 0; i < prefix.size(); ++i) {
    if(std::toupper(static_cast<unsigned char>(text[i])) !=
       std::toupper(static_cast<unsigned char>(prefix[i])))
      return false;
    }
  return true;
  }

bool equalsCI(std::string_view a, std::string_view b) {
  return a.size() == b.size() && startsWithCI(a, b);
  }

bool containsCI(std::string_view text, std::string_view needle) {
  return toUpperAscii(text).find(toUpperAscii(needle)) != std::string::npos;
  }

bool isMarkerNodeName(std::string_view name) {
  return equalsCI(name, "START") ||
         startsWithCI(name, "WP_") ||
         startsWithCI(name, "FP_") ||
         startsWithCI(name, "ZONE_") ||
         startsWithCI(name, "SPAWN_") ||
         startsWithCI(name, "MOB_") ||
         startsWithCI(name, "LIGHT_");
  }

asset::MaterialGroup guessMaterialGroup(std::string_view name) {
  if(containsCI(name, "WATER") || containsCI(name, "RIVER") || containsCI(name, "LAKE"))
    return asset::MaterialGroup::WATER;
  if(containsCI(name, "WOOD") || containsCI(name, "PLANK") || containsCI(name, "TIMBER"))
    return asset::MaterialGroup::WOOD;
  if(containsCI(name, "STONE") || containsCI(name, "ROCK") || containsCI(name, "BRICK") || containsCI(name, "COBBLE"))
    return asset::MaterialGroup::STONE;
  if(containsCI(name, "METAL") || containsCI(name, "IRON") || containsCI(name, "STEEL"))
    return asset::MaterialGroup::METAL;
  if(containsCI(name, "SNOW"))
    return asset::MaterialGroup::SNOW;
  return asset::MaterialGroup::EARTH;
  }

uint8_t clampByte(float v) {
  const float c = std::max(0.f, std::min(1.f, v));
  return uint8_t(std::lround(c * 255.f));
  }

asset::Material materialFromGltf(const cgltf_material* mat, size_t fallbackIndex) {
  asset::Material out{};
  out.name = (mat != nullptr && mat->name != nullptr && mat->name[0] != '\0')
                 ? std::string(mat->name)
                 : ("MAT_" + std::to_string(fallbackIndex));
  out.group             = guessMaterialGroup(out.name);
  out.color             = asset::Color{200, 200, 200, 255};
  out.texture           = "DEFAULT.TGA";
  out.disable_collision = false;

  if(mat != nullptr && mat->has_pbr_metallic_roughness) {
    const auto& pbr = mat->pbr_metallic_roughness;
    out.color = asset::Color{
        clampByte(pbr.base_color_factor[0]),
        clampByte(pbr.base_color_factor[1]),
        clampByte(pbr.base_color_factor[2]),
        clampByte(pbr.base_color_factor[3]),
      };
    if(pbr.base_color_texture.texture != nullptr && pbr.base_color_texture.texture->image != nullptr) {
      const cgltf_image* img = pbr.base_color_texture.texture->image;
      if(img->uri != nullptr && img->uri[0] != '\0')
        out.texture = std::filesystem::path(img->uri).filename().string();
      else if(img->name != nullptr && img->name[0] != '\0')
        out.texture = std::string(img->name);
      }
    }
  return out;
  }

struct Vec3 {
  float x = 0.f, y = 0.f, z = 0.f;
  };

Vec3 transformPoint(const cgltf_float m[16], float x, float y, float z) {
  return {
      m[0] * x + m[4] * y + m[8]  * z + m[12],
      m[1] * x + m[5] * y + m[9]  * z + m[13],
      m[2] * x + m[6] * y + m[10] * z + m[14],
    };
  }

Vec3 transformDir(const cgltf_float m[16], float x, float y, float z) {
  return {
      m[0] * x + m[4] * y + m[8]  * z,
      m[1] * x + m[5] * y + m[9]  * z,
      m[2] * x + m[6] * y + m[10] * z,
    };
  }

float det3x3(const cgltf_float m[16]) {
  return m[0] * (m[5] * m[10] - m[6] * m[9])
       - m[4] * (m[1] * m[10] - m[2] * m[9])
       + m[8] * (m[1] * m[6]  - m[2] * m[5]);
  }

Vec3 normalizeOr(Vec3 v, Vec3 fallback) {
  const float len = std::sqrt(v.x * v.x + v.y * v.y + v.z * v.z);
  if(len < 1e-6f)
    return fallback;
  return {v.x / len, v.y / len, v.z / len};
  }

// glTF right-handed metres -> Gothic left-handed centimetres (mirrors X).
std::array<float, 3> gltfToGothicCm(Vec3 p) {
  return {-p.x * 100.f, p.y * 100.f, p.z * 100.f};
  }

void computeMeshWorldBoundsCm(const cgltf_node& node,
                              const cgltf_float worldMat[16],
                              bool& hasBounds,
                              std::array<float, 3>& outCenter,
                              std::array<float, 3>& outHalfExtents) {
  hasBounds = false;
  if(node.mesh == nullptr)
    return;
  float bmin[3] = { std::numeric_limits<float>::infinity(),
                    std::numeric_limits<float>::infinity(),
                    std::numeric_limits<float>::infinity() };
  float bmax[3] = {-std::numeric_limits<float>::infinity(),
                   -std::numeric_limits<float>::infinity(),
                   -std::numeric_limits<float>::infinity() };
  for(cgltf_size pi = 0; pi < node.mesh->primitives_count; ++pi) {
    const auto& prim = node.mesh->primitives[pi];
    const auto* posAcc = gothicglb::findAttribute(prim, cgltf_attribute_type_position);
    if(posAcc == nullptr)
      continue;
    for(cgltf_size vi = 0; vi < posAcc->count; ++vi) {
      cgltf_float p[3] = {0, 0, 0};
      cgltf_accessor_read_float(posAcc, vi, p, 3);
      const auto wp = gltfToGothicCm(transformPoint(worldMat, p[0], p[1], p[2]));
      for(int ax = 0; ax < 3; ++ax) {
        bmin[ax] = std::min(bmin[ax], wp[size_t(ax)]);
        bmax[ax] = std::max(bmax[ax], wp[size_t(ax)]);
        }
      hasBounds = true;
      }
    }
  if(hasBounds) {
    for(size_t ax = 0; ax < 3; ++ax) {
      outCenter[ax]      = 0.5f * (bmin[ax] + bmax[ax]);
      outHalfExtents[ax] = std::max(50.f, 0.5f * (bmax[ax] - bmin[ax]));
      }
    }
  }

void appendJsonVec3(rapidjson::Value& parent,
                    const char* key,
                    const std::array<float, 3>& v,
                    rapidjson::Document::AllocatorType& alloc) {
  rapidjson::Value arr(rapidjson::kArrayType);
  arr.PushBack(v[0], alloc);
  arr.PushBack(v[1], alloc);
  arr.PushBack(v[2], alloc);
  rapidjson::Value k(key, alloc);
  parent.AddMember(k, arr, alloc);
  }

void writeWorldsJson(const std::filesystem::path& path,
                     const std::string& modId,
                     const std::string& worldId,
                     const std::filesystem::path& outDir,
                     const WorldBuildReport& report) {
  if(path.has_parent_path())
    std::filesystem::create_directories(path.parent_path());

  rapidjson::Document doc;
  doc.SetObject();
  auto& alloc = doc.GetAllocator();

  rapidjson::Value worlds(rapidjson::kArrayType);
  rapidjson::Value w(rapidjson::kObjectType);

  w.AddMember("id", rapidjson::Value(worldId.c_str(), alloc), alloc);
  w.AddMember("world_file", rapidjson::Value(report.worldName.c_str(), alloc), alloc);

  std::string relDir = outDir.filename().string();
  if(!relDir.empty())
    relDir = "content/worlds/" + relDir;
  w.AddMember("content_dir", rapidjson::Value(relDir.c_str(), alloc), alloc);
  w.AddMember("start_waypoint", rapidjson::Value(report.startWaypoint.c_str(), alloc), alloc);
  appendJsonVec3(w, "start_point", report.startPoint, alloc);
  if(report.navmeshBaked)
    w.AddMember("navmesh", rapidjson::Value("navmesh.bin", alloc), alloc);

  rapidjson::Value zones(rapidjson::kArrayType);
  for(const auto& z : report.zones) {
    rapidjson::Value zObj(rapidjson::kObjectType);
    zObj.AddMember("id", rapidjson::Value(z.id.c_str(), alloc), alloc);
    zObj.AddMember("shape", rapidjson::Value(z.shape.c_str(), alloc), alloc);
    appendJsonVec3(zObj, "center", z.center, alloc);
    appendJsonVec3(zObj, "half_extents", z.halfExtents, alloc);
    zones.PushBack(zObj, alloc);
    }
  w.AddMember("zones", zones, alloc);

  rapidjson::Value spawns(rapidjson::kArrayType);
  for(const auto& s : report.spawns) {
    rapidjson::Value sObj(rapidjson::kObjectType);
    const std::string archId = s.archetype.find(':') == std::string::npos
                                   ? (modId + ":" + s.archetype)
                                   : s.archetype;
    sObj.AddMember("npc_id", rapidjson::Value(archId.c_str(), alloc), alloc);
    appendJsonVec3(sObj, "pos", s.pos, alloc);
    sObj.AddMember("count", s.count, alloc);
    spawns.PushBack(sObj, alloc);
    }
  w.AddMember("spawns", spawns, alloc);

  worlds.PushBack(w, alloc);
  doc.AddMember("worlds", worlds, alloc);

  rapidjson::StringBuffer sb;
  rapidjson::PrettyWriter<rapidjson::StringBuffer> writer(sb);
  writer.SetIndent(' ', 2);
  doc.Accept(writer);

  std::ofstream fout(path, std::ios::binary | std::ios::trunc);
  if(!fout)
    throw std::runtime_error("cannot write worlds.json to " + path.string());
  fout << sb.GetString() << "\n";
  }

} // namespace

WorldBuildReport buildWorldFromGlb(const WorldBuildOptions& opts) {
  WorldBuildReport report;
  try {
    if(opts.glbPath.empty() || !std::filesystem::is_regular_file(opts.glbPath))
      throw std::runtime_error("input GLB does not exist: " + opts.glbPath.string());
    if(opts.outDir.empty())
      throw std::runtime_error("output directory is empty");

    const auto parsed = gothicglb::parseGlb(opts.glbPath);
    const cgltf_data& gltf = *parsed.data;

    std::string worldName = opts.worldName;
    if(worldName.empty())
      worldName = toUpperAscii(opts.glbPath.stem().string()) + ".ZEN";
    else
      worldName = toUpperAscii(worldName);
    report.worldName = worldName;

    asset::WorldMesh mesh;
    mesh.name = worldName;

    std::unordered_map<const cgltf_material*, uint32_t> materialMap;
    auto internMaterial = [&](const cgltf_material* mat) -> uint32_t {
      auto it = materialMap.find(mat);
      if(it != materialMap.end())
        return it->second;
      const uint32_t idx = uint32_t(mesh.materials.size());
      mesh.materials.push_back(materialFromGltf(mat, idx));
      materialMap.emplace(mat, idx);
      return idx;
      };

    bool hasStartPoint = false;
    bool hasMeshBounds = false;
    asset::Vec3 bmin{ std::numeric_limits<float>::infinity(),
                      std::numeric_limits<float>::infinity(),
                      std::numeric_limits<float>::infinity() };
    asset::Vec3 bmax{-std::numeric_limits<float>::infinity(),
                     -std::numeric_limits<float>::infinity(),
                     -std::numeric_limits<float>::infinity() };

    auto processNode = [&](const cgltf_node& node) {
      cgltf_float worldMat[16] = {};
      cgltf_node_transform_world(&node, worldMat);

      const std::string nodeName = node.name != nullptr ? std::string(node.name) : std::string();
      const Vec3 worldPosGltf = {worldMat[12], worldMat[13], worldMat[14]};
      const auto posCm = gltfToGothicCm(worldPosGltf);

      const Vec3 fwdGltf = normalizeOr(transformDir(worldMat, 0.f, 0.f, 1.f), {0.f, 0.f, 1.f});
      const Vec3 fwdGothic = normalizeOr({-fwdGltf.x, fwdGltf.y, fwdGltf.z}, {0.f, 0.f, 1.f});
      const std::array<float, 3> dirGothic = {fwdGothic.x, fwdGothic.y, fwdGothic.z};

      const auto axisLen = [&](int col) -> float {
        const float x = worldMat[col * 4 + 0];
        const float y = worldMat[col * 4 + 1];
        const float z = worldMat[col * 4 + 2];
        return std::sqrt(x * x + y * y + z * z);
        };
      const std::array<float, 3> scaleCm = {
          std::max(1.f, axisLen(0) * 100.f),
          std::max(1.f, axisLen(1) * 100.f),
          std::max(1.f, axisLen(2) * 100.f),
        };

      if(equalsCI(nodeName, "START") || equalsCI(nodeName, "WP_START")) {
        hasStartPoint        = true;
        report.startPoint    = posCm;
        report.startWaypoint = toUpperAscii(nodeName);
        report.waypoints.push_back(BuiltWaypoint{toUpperAscii(nodeName), posCm, dirGothic, false});
        return;
        }
      if(startsWithCI(nodeName, "WP_")) {
        report.waypoints.push_back(BuiltWaypoint{toUpperAscii(nodeName), posCm, dirGothic, false});
        return;
        }
      if(startsWithCI(nodeName, "FP_")) {
        report.waypoints.push_back(BuiltWaypoint{toUpperAscii(nodeName), posCm, dirGothic, true});
        return;
        }
      if(startsWithCI(nodeName, "ZONE_")) {
        BuiltZone z;
        z.id          = sanitizeSlug(std::string_view(nodeName).substr(5));
        z.shape       = "box";
        z.center      = posCm;
        z.halfExtents = scaleCm;
        bool hasZoneMeshBounds = false;
        computeMeshWorldBoundsCm(node, worldMat, hasZoneMeshBounds, z.center, z.halfExtents);
        report.zones.push_back(std::move(z));
        return;
        }
      if(startsWithCI(nodeName, "SPAWN_")) {
        BuiltSpawn s;
        s.name      = nodeName;
        s.archetype = sanitizeSlug(std::string_view(nodeName).substr(6));
        s.pos       = posCm;
        s.count     = 1;
        report.spawns.push_back(std::move(s));
        return;
        }
      if(startsWithCI(nodeName, "MOB_")) {
        BuiltMobPlacement m;
        m.name = nodeName;
        m.mob  = sanitizeSlug(std::string_view(nodeName).substr(4));
        m.pos  = posCm;
        m.yaw  = std::atan2(fwdGothic.x, fwdGothic.z) * (180.f / 3.14159265358979323846f);
        report.mobs.push_back(std::move(m));
        return;
        }
      if(startsWithCI(nodeName, "LIGHT_")) {
        BuiltLight l;
        l.name  = nodeName;
        l.pos   = posCm;
        l.range = std::max(300.f, scaleCm[0]);
        report.lights.push_back(std::move(l));
        return;
        }

      if(node.mesh == nullptr || isMarkerNodeName(nodeName))
        return;

      const bool flipWinding = det3x3(worldMat) < 0.f;
      for(cgltf_size pi = 0; pi < node.mesh->primitives_count; ++pi) {
        const auto& prim = node.mesh->primitives[pi];
        if(prim.type != cgltf_primitive_type_triangles)
          continue;
        const auto* posAcc = gothicglb::findAttribute(prim, cgltf_attribute_type_position);
        if(posAcc == nullptr || posAcc->count == 0)
          continue;
        const auto* nrmAcc = gothicglb::findAttribute(prim, cgltf_attribute_type_normal);
        const auto* uvAcc  = gothicglb::findAttribute(prim, cgltf_attribute_type_texcoord);
        const auto* colAcc = gothicglb::findAttribute(prim, cgltf_attribute_type_color);

        const uint32_t matIdx  = internMaterial(prim.material);
        const uint32_t baseVtx = uint32_t(mesh.vertices.size());

        mesh.vertices.reserve(mesh.vertices.size() + posAcc->count);
        mesh.features.reserve(mesh.features.size() + posAcc->count);

        for(cgltf_size vi = 0; vi < posAcc->count; ++vi) {
          cgltf_float p[3] = {0, 0, 0};
          cgltf_accessor_read_float(posAcc, vi, p, 3);
          const auto wp = gltfToGothicCm(transformPoint(worldMat, p[0], p[1], p[2]));
          mesh.vertices.push_back(asset::Vec3{wp[0], wp[1], wp[2]});
          bmin.x = std::min(bmin.x, wp[0]); bmin.y = std::min(bmin.y, wp[1]); bmin.z = std::min(bmin.z, wp[2]);
          bmax.x = std::max(bmax.x, wp[0]); bmax.y = std::max(bmax.y, wp[1]); bmax.z = std::max(bmax.z, wp[2]);
          hasMeshBounds = true;

          asset::VertexFeature feat{};
          if(nrmAcc != nullptr && vi < nrmAcc->count) {
            cgltf_float n[3] = {0, 1, 0};
            cgltf_accessor_read_float(nrmAcc, vi, n, 3);
            const auto wn = normalizeOr(transformDir(worldMat, n[0], n[1], n[2]), {0.f, 1.f, 0.f});
            feat.normal = asset::Vec3{-wn.x, wn.y, wn.z};
            }
          else {
            feat.normal = asset::Vec3{0.f, 1.f, 0.f};
            }

          if(uvAcc != nullptr && vi < uvAcc->count) {
            cgltf_float t[2] = {0, 0};
            cgltf_accessor_read_float(uvAcc, vi, t, 2);
            feat.texture = asset::Vec2{t[0], t[1]};
            }

          if(colAcc != nullptr && vi < colAcc->count) {
            cgltf_float c[4] = {1, 1, 1, 1};
            cgltf_accessor_read_float(colAcc, vi, c, 4);
            const uint32_t r = clampByte(c[0]);
            const uint32_t g = clampByte(c[1]);
            const uint32_t b = clampByte(c[2]);
            const uint32_t a = clampByte(c[3]);
            feat.light = (a << 24) | (r << 16) | (g << 8) | b;
            }
          else {
            feat.light = 0xFFFFFFFFu;
            }
          mesh.features.push_back(feat);
          }

        const cgltf_size idxCount = prim.indices != nullptr ? prim.indices->count : posAcc->count;
        const cgltf_size triCount = idxCount / 3;
        for(cgltf_size ti = 0; ti < triCount; ++ti) {
          cgltf_size i0 = ti * 3 + 0;
          cgltf_size i1 = ti * 3 + 1;
          cgltf_size i2 = ti * 3 + 2;
          if(prim.indices != nullptr) {
            i0 = cgltf_accessor_read_index(prim.indices, i0);
            i1 = cgltf_accessor_read_index(prim.indices, i1);
            i2 = cgltf_accessor_read_index(prim.indices, i2);
            }
          if(i0 >= posAcc->count || i1 >= posAcc->count || i2 >= posAcc->count)
            throw std::runtime_error("triangle index out of range in GLB primitive");
          if(flipWinding)
            std::swap(i1, i2);

          const uint32_t v0 = baseVtx + uint32_t(i0);
          const uint32_t v1 = baseVtx + uint32_t(i1);
          const uint32_t v2 = baseVtx + uint32_t(i2);
          mesh.polygons.vertex_indices.push_back(v0);
          mesh.polygons.vertex_indices.push_back(v1);
          mesh.polygons.vertex_indices.push_back(v2);
          mesh.polygons.feature_indices.push_back(v0);
          mesh.polygons.feature_indices.push_back(v1);
          mesh.polygons.feature_indices.push_back(v2);
          mesh.polygons.material_indices.push_back(matIdx);
          mesh.polygons.lightmap_indices.push_back(-1);
          asset::PolygonFlagSet flg{};
          flg.is_outdoor   = 1;
          flg.sector_index = -1;
          mesh.polygons.flags.push_back(flg);
          }
        }
      };

    for(cgltf_size ni = 0; ni < gltf.nodes_count; ++ni)
      processNode(gltf.nodes[ni]);

    if(mesh.polygons.material_indices.empty())
      throw std::runtime_error("GLB contains no world mesh triangles");

    if(hasMeshBounds)
      mesh.bbox = asset::Aabb{bmin, bmax};

    if(!hasStartPoint) {
      report.startPoint = {
          0.5f * (bmin.x + bmax.x),
          bmax.y + 50.f,
          0.5f * (bmin.z + bmax.z),
        };
      report.startWaypoint = "START";
      }

    WorldChunkSource src;
    src.world = worldName;
    src.size  = parsed.bytes.size();
    src.crc32 = worldChunkCrc32(parsed.bytes.data(), parsed.bytes.size());

    std::filesystem::create_directories(opts.outDir);
    const auto manifest = writeWorldChunks(mesh, src, opts.outDir, opts.chunkSize);
    report.triangles = manifest.triangles;
    report.vertices  = manifest.vertices;
    report.chunks    = manifest.chunks.size();
    report.materials = manifest.materials.size();

    if(opts.verifyCollision || opts.bakeNavmesh) {
      DynamicWorld physics(nullptr, mesh, nullptr);
      const auto navGeo = physics.navigationGeometry();
      report.collisionVerified  = true;
      report.collisionTriangles = navGeo.triangles.size() / 3;
      if(report.collisionTriangles == 0)
        throw std::runtime_error("Jolt StaticCollision produced 0 solid triangles");

      if(opts.bakeNavmesh) {
        const auto tmpCache = opts.outDir / ".navmesh_tmp";
        std::error_code ec;
        std::filesystem::remove_all(tmpCache, ec);
        std::filesystem::create_directories(tmpCache, ec);

        NavMesh nav;
        NavMesh::Params params;
        nav.buildOrLoad(navGeo, params, tmpCache, worldName);
        const auto& st = nav.stats();
        if(!st.complete || st.cacheFile.empty() || !std::filesystem::is_regular_file(st.cacheFile))
          throw std::runtime_error("Recast/Detour navmesh bake did not produce a cache file");

        const auto navDest = opts.outDir / "navmesh.bin";
        std::filesystem::copy_file(st.cacheFile, navDest,
                                   std::filesystem::copy_options::overwrite_existing);
        std::filesystem::remove_all(tmpCache, ec);

        report.navmeshBaked    = true;
        report.navmeshTiles    = st.tiles;
        report.navmeshPolygons = st.polygons;
        report.navmeshBytes    = std::filesystem::file_size(navDest);
        }
      }

    // Enrich world.json with standalone spawn, waypoints, zones, mobs, lights, and navmesh reference.
    {
      const auto worldJsonPath = opts.outDir / "world.json";
      std::ifstream fin(worldJsonPath, std::ios::binary);
      if(!fin)
        throw std::runtime_error("cannot reopen world.json for metadata enrichment");
      std::ostringstream ss;
      ss << fin.rdbuf();
      fin.close();

      rapidjson::Document doc;
      doc.Parse(ss.str().c_str());
      if(doc.HasParseError() || !doc.IsObject())
        throw std::runtime_error("invalid world.json produced by writeWorldChunks");

      auto& alloc = doc.GetAllocator();
      const std::string provider=opts.worldId.empty() ? (opts.modId.empty() ? "my_game" : opts.modId)
                                                      : opts.worldId.substr(0,opts.worldId.find(':'));
      doc.AddMember("provider", rapidjson::Value(provider.c_str(),alloc),alloc);
      appendJsonVec3(doc, "start_point", report.startPoint, alloc);
      doc.AddMember("start_waypoint", rapidjson::Value(report.startWaypoint.c_str(), alloc), alloc);
      if(report.navmeshBaked)
        doc.AddMember("navmesh", rapidjson::Value("navmesh.bin", alloc), alloc);

      rapidjson::Value wps(rapidjson::kArrayType);
      for(const auto& wp : report.waypoints) {
        rapidjson::Value o(rapidjson::kObjectType);
        o.AddMember("name", rapidjson::Value(wp.name.c_str(), alloc), alloc);
        appendJsonVec3(o, "pos", wp.pos, alloc);
        appendJsonVec3(o, "dir", wp.dir, alloc);
        o.AddMember("free_point", wp.freePoint, alloc);
        wps.PushBack(o, alloc);
        }
      doc.AddMember("waypoints", wps, alloc);

      rapidjson::Value zones(rapidjson::kArrayType);
      for(const auto& z : report.zones) {
        rapidjson::Value o(rapidjson::kObjectType);
        o.AddMember("id", rapidjson::Value(z.id.c_str(), alloc), alloc);
        o.AddMember("shape", rapidjson::Value(z.shape.c_str(), alloc), alloc);
        appendJsonVec3(o, "center", z.center, alloc);
        appendJsonVec3(o, "half_extents", z.halfExtents, alloc);
        zones.PushBack(o, alloc);
        }
      doc.AddMember("zones", zones, alloc);

      rapidjson::Value spawns(rapidjson::kArrayType);
      for(const auto& s : report.spawns) {
        rapidjson::Value o(rapidjson::kObjectType);
        o.AddMember("name", rapidjson::Value(s.name.c_str(), alloc), alloc);
        o.AddMember("archetype", rapidjson::Value(s.archetype.c_str(), alloc), alloc);
        appendJsonVec3(o, "pos", s.pos, alloc);
        o.AddMember("count", s.count, alloc);
        spawns.PushBack(o, alloc);
        }
      doc.AddMember("spawns", spawns, alloc);

      rapidjson::Value mobs(rapidjson::kArrayType);
      for(const auto& m : report.mobs) {
        rapidjson::Value o(rapidjson::kObjectType);
        o.AddMember("name", rapidjson::Value(m.name.c_str(), alloc), alloc);
        o.AddMember("mob", rapidjson::Value(m.mob.c_str(), alloc), alloc);
        appendJsonVec3(o, "pos", m.pos, alloc);
        o.AddMember("yaw", m.yaw, alloc);
        mobs.PushBack(o, alloc);
        }
      doc.AddMember("mobs", mobs, alloc);

      rapidjson::Value lights(rapidjson::kArrayType);
      for(const auto& l : report.lights) {
        rapidjson::Value o(rapidjson::kObjectType);
        o.AddMember("key", rapidjson::Value(l.name.c_str(), alloc), alloc);
        o.AddMember("name", rapidjson::Value(l.name.c_str(), alloc), alloc);
        appendJsonVec3(o, "pos", l.pos, alloc);
        o.AddMember("range", l.range, alloc);
        lights.PushBack(o, alloc);
        }
      doc.AddMember("lights", lights, alloc);

      rapidjson::StringBuffer sb;
      rapidjson::PrettyWriter<rapidjson::StringBuffer> writer(sb);
      writer.SetIndent(' ', 2);
      doc.Accept(writer);

      std::ofstream fout(worldJsonPath, std::ios::binary | std::ios::trunc);
      if(!fout)
        throw std::runtime_error("cannot write enriched world.json");
      fout << sb.GetString() << "\n";
      }

    if(!opts.worldsJsonPath.empty()) {
      const std::string modId = opts.modId.empty() ? std::string("my_game") : opts.modId;
      const std::string worldId = opts.worldId.empty()
                                      ? (modId + ":" + sanitizeSlug(opts.glbPath.stem().string()))
                                      : opts.worldId;
      writeWorldsJson(opts.worldsJsonPath, modId, worldId, opts.outDir, report);
      }

    report.ok = true;
    }
  catch(const std::exception& ex) {
    report.ok    = false;
    report.error = ex.what();
    }
  return report;
  }

} // namespace modkit
