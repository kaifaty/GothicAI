#include "gltfskin.h"
#include "gltfskin_internal.h"

#include "cookedglb.h"
#include "engineconstants.h"

#ifndef CONTENT_CONVERT_PACKED_MESH
#include "animation.h"
#include "protomesh.h"
#include "skeleton.h"
#endif

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <limits>
#include <memory>
#include <stdexcept>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace {

using gltf_skin_internal::Mat4f;
using gltf_skin_internal::decodedString;
using gltf_skin_internal::gltfTrsToSample;
using gltf_skin_internal::quatFromGltfMatrix;
using gltf_skin_internal::toAssetMat4;
using gltf_skin_internal::toUpperAscii;

constexpr const char* ErrPrefix = "glTF skin: ";
constexpr size_t MrmLimit = 65535;
constexpr float  DefaultBakeFps = 30.f;

[[noreturn]] void reject(const std::string& reason) {
  throw std::runtime_error(std::string(ErrPrefix) + reason);
  }

const char* resultName(cgltf_result result) {
  switch(result) {
    case cgltf_result_success:         return "success";
    case cgltf_result_data_too_short:  return "data too short";
    case cgltf_result_unknown_format:  return "unknown format";
    case cgltf_result_invalid_json:    return "invalid JSON";
    case cgltf_result_invalid_gltf:    return "invalid glTF";
    case cgltf_result_invalid_options: return "invalid parser options";
    case cgltf_result_file_not_found:  return "file not found";
    case cgltf_result_io_error:        return "I/O error";
    case cgltf_result_out_of_memory:   return "out of memory";
    case cgltf_result_legacy_gltf:     return "legacy glTF";
    default:                           return "unknown error";
    }
  }

std::vector<uint8_t> readGlbFile(const std::filesystem::path& path) {
  std::ifstream file(path, std::ios::binary | std::ios::ate);
  if(!file)
    reject("cannot open " + path.string());
  const auto end = file.tellg();
  if(end <= 0)
    reject("empty file " + path.string());
  std::vector<uint8_t> bytes(static_cast<size_t>(end));
  file.seekg(0);
  if(!file.read(reinterpret_cast<char*>(bytes.data()), std::streamsize(bytes.size())))
    reject("cannot read " + path.string());
  return bytes;
  }

void validateSkinnedSubset(cgltf_data& data) {
  if(data.file_type != cgltf_file_type_glb || data.asset.version == nullptr || std::strcmp(data.asset.version, "2.0") != 0)
    reject("expected glTF asset version 2.0");
  if(data.asset.min_version != nullptr && std::strcmp(data.asset.min_version, "2.0") != 0)
    reject("unsupported glTF minimum version");
  if(data.extensions_required_count != 0)
    reject("extensionsRequired is not supported");
  if(data.buffers_count != 1 || data.buffers[0].uri != nullptr || data.bin == nullptr)
    reject("expected one embedded buffer without an external URI");
  if(data.buffers[0].size > data.bin_size || data.bin_size - data.buffers[0].size > 3)
    reject("embedded buffer length does not match BIN chunk");
  if(data.skins_count == 0)
    reject("glTF file has no skins");
  for(size_t i = 0; i < data.buffer_views_count; ++i) {
    const auto& view = data.buffer_views[i];
    if(view.buffer != &data.buffers[0] || view.offset > data.buffers[0].size ||
       view.size > data.buffers[0].size - view.offset)
      reject("buffer view is outside embedded buffer");
    }
  for(size_t i = 0; i < data.accessors_count; ++i) {
    const auto& accessor = data.accessors[i];
    if(accessor.is_sparse)
      reject("sparse accessors are not supported");
    if(accessor.count == 0 || accessor.type == cgltf_type_invalid || accessor.component_type == cgltf_component_type_invalid)
      reject("invalid accessor count or type");
    const size_t elementSize = cgltf_calc_size(accessor.type, accessor.component_type);
    if(elementSize == 0 || accessor.stride < elementSize)
      reject("accessor stride is smaller than its element");
    if(accessor.buffer_view != nullptr) {
      const auto size = accessor.buffer_view->size;
      if(accessor.offset > size || elementSize > size - accessor.offset ||
         accessor.count - 1 > (size - accessor.offset - elementSize) / accessor.stride)
        reject("accessor is outside its buffer view");
      }
    }
  data.buffers[0].data = const_cast<void*>(data.bin);
  const auto result = cgltf_validate(&data);
  if(result != cgltf_result_success)
    reject(std::string("validation failed: ") + resultName(result));
  if(data.scene == nullptr)
    reject("a default scene is required");
  }

asset::Material convertMaterial(const cgltf_material* source) {
  if(source == nullptr || source->name == nullptr || source->name[0] == '\0')
    reject("each primitive needs a named material");
  if(source->alpha_mode != cgltf_alpha_mode_opaque && source->alpha_mode != cgltf_alpha_mode_mask)
    reject("unsupported skinned material alphaMode");
  asset::Material material;
  material.name = decodedString(source->name);
  if(material.name.empty())
    reject("each primitive needs a named material");
  material.texture = material.name;
  if(!std::filesystem::path(material.texture).has_extension())
    material.texture += ".TGA";
  material.color = {255, 255, 255, 255};
  material.alpha_func = source->alpha_mode == cgltf_alpha_mode_mask
                            ? asset::AlphaFunction::DEFAULT
                            : asset::AlphaFunction::NONE;
  return material;
  }

Mat4f mat4Identity() {
  return {1,0,0,0, 0,1,0,0, 0,0,1,0, 0,0,0,1};
  }

Mat4f mat4Mul(const Mat4f& a, const Mat4f& b) {
  Mat4f out{};
  for(size_t col = 0; col < 4; ++col) {
    for(size_t row = 0; row < 4; ++row) {
      double sum = 0.0;
      for(size_t k = 0; k < 4; ++k)
        sum += double(a[k * 4 + row]) * double(b[col * 4 + k]);
      out[col * 4 + row] = float(sum);
      }
    }
  return out;
  }

std::array<float, 3> mat4MulPoint(const Mat4f& m, const float p[3]) {
  return {
    float(double(m[0]) * p[0] + double(m[4]) * p[1] + double(m[8])  * p[2] + double(m[12])),
    float(double(m[1]) * p[0] + double(m[5]) * p[1] + double(m[9])  * p[2] + double(m[13])),
    float(double(m[2]) * p[0] + double(m[6]) * p[1] + double(m[10]) * p[2] + double(m[14])),
    };
  }

std::array<float, 3> mat4MulVec(const Mat4f& m, const float v[3]) {
  return {
    float(double(m[0]) * v[0] + double(m[4]) * v[1] + double(m[8])  * v[2]),
    float(double(m[1]) * v[0] + double(m[5]) * v[1] + double(m[9])  * v[2]),
    float(double(m[2]) * v[0] + double(m[6]) * v[1] + double(m[10]) * v[2]),
    };
  }

struct BindTrs {
  std::array<float, 3> t = {0.f, 0.f, 0.f};
  std::array<float, 4> q = {0.f, 0.f, 0.f, 1.f}; // glTF (x, y, z, w)
  };

BindTrs extractBindTrs(const cgltf_node& node) {
  BindTrs out;
  if(node.has_matrix) {
    Mat4f m{};
    std::memcpy(m.data(), node.matrix, sizeof(m));
    out.t = {m[12], m[13], m[14]};
    out.q = quatFromGltfMatrix(m);
    return out;
    }
  if(node.has_translation)
    out.t = {node.translation[0], node.translation[1], node.translation[2]};
  if(node.has_rotation) {
    const double len = std::sqrt(
        double(node.rotation[0]) * node.rotation[0] +
        double(node.rotation[1]) * node.rotation[1] +
        double(node.rotation[2]) * node.rotation[2] +
        double(node.rotation[3]) * node.rotation[3]);
    if(len > 1e-12)
      out.q = {float(node.rotation[0] / len), float(node.rotation[1] / len),
               float(node.rotation[2] / len), float(node.rotation[3] / len)};
    }
  return out;
  }

const cgltf_accessor* findAttribute(const cgltf_primitive& prim, cgltf_attribute_type type, int index = 0) {
  const cgltf_accessor* result = nullptr;
  for(size_t i = 0; i < prim.attributes_count; ++i) {
    const auto& attr = prim.attributes[i];
    if(attr.type == type && attr.index == index) {
      if(result != nullptr)
        reject("duplicate vertex attribute");
      result = attr.data;
      }
    }
  return result;
  }

} // namespace

void addDefaultGltfAliases(asset::ModelScript& script) {
  // Map every clip or alias name -> its real backing clip in script.animations (required by Animation::setupIndex,
  // which resolves alias targets against Sequence::askName of real animations rather than chained aliases).
  std::unordered_map<std::string, std::string> backingClip;
  for(const auto& a : script.animations)
    backingClip[a.name] = a.name;
  for(const auto& al : script.aliases) {
    auto it = backingClip.find(al.alias);
    backingClip[al.name] = (it != backingClip.end()) ? it->second : al.alias;
    }

  auto tryAlias = [&](std::string_view target, std::string_view aliasName, bool loop, asset::AnimationFlags flags,
                      std::string_view nextOverride = {}) {
    auto it = backingClip.find(std::string(target));
    if(it == backingClip.end() || backingClip.count(std::string(aliasName)) != 0)
      return;
    const std::string resolvedTarget = it->second;
    asset::MdsAnimationAlias al{};
    al.name      = std::string(aliasName);
    al.alias     = resolvedTarget;
    al.layer     = 1;
    al.next      = !nextOverride.empty() ? std::string(nextOverride) : (loop ? std::string(aliasName) : "S_RUN");
    al.blend_in  = 0.1f;
    al.blend_out = 0.1f;
    al.flags     = flags;
    al.direction = asset::AnimationDirection::FORWARD;
    script.aliases.push_back(std::move(al));
    backingClip[std::string(aliasName)] = resolvedTarget;
    };

  // Bridge generic DCC clip names (Idle / Walk / Run / Attack / Parry / Dodge / Death / Hit / Jump / Fall)
  // into Gothic's AnimationSolver state names.
  tryAlias("IDLE",   "S_RUN",         true,  asset::AnimationFlags::IDLE);
  tryAlias("WALK",   "S_WALKL",       true,  asset::AnimationFlags::MOVE);
  tryAlias("RUN",    "S_RUNL",        true,  asset::AnimationFlags::MOVE);
  tryAlias("ATTACK", "S_1HATTACK",    false, asset::AnimationFlags::NONE, "");
  tryAlias("ATTACK", "T_1HATTACK",    false, asset::AnimationFlags::NONE);
  tryAlias("PARRY",  "T_1HPARADE_0",  false, asset::AnimationFlags::NONE);
  tryAlias("BLOCK",  "T_1HPARADE_0",  false, asset::AnimationFlags::NONE);
  tryAlias("DODGE",  "T_1HJUMPB",     false, asset::AnimationFlags::MOVE);
  tryAlias("HIT",    "T_STUMBLE",     false, asset::AnimationFlags::NONE);
  tryAlias("DEATH",  "T_DEAD",        false, asset::AnimationFlags::NONE, "S_DEAD");
  tryAlias("DEAD",   "S_DEAD",        true,  asset::AnimationFlags::IDLE);
  tryAlias("JUMP",   "S_JUMP",        false, asset::AnimationFlags::MOVE);
  tryAlias("FALL",   "S_FALLDN",      true,  asset::AnimationFlags::FLY);

  // Stance & locomotion fallbacks for weapon modes (NoWeapon / Fist / 1H / 2H) and walk/run transitions.
  tryAlias("S_RUN",      "S_FISTRUN",   true,  asset::AnimationFlags::IDLE);
  tryAlias("S_RUN",      "S_1HRUN",     true,  asset::AnimationFlags::IDLE);
  tryAlias("S_RUN",      "S_2HRUN",     true,  asset::AnimationFlags::IDLE);
  tryAlias("S_RUN",      "S_WALK",      true,  asset::AnimationFlags::IDLE);
  tryAlias("S_RUN",      "S_FISTWALK",  true,  asset::AnimationFlags::IDLE);
  tryAlias("S_RUN",      "S_1HWALK",    true,  asset::AnimationFlags::IDLE);
  tryAlias("S_RUN",      "S_2HWALK",    true,  asset::AnimationFlags::IDLE);
  tryAlias("S_RUNL",     "S_FISTRUNL",  true,  asset::AnimationFlags::MOVE);
  tryAlias("S_RUNL",     "S_1HRUNL",    true,  asset::AnimationFlags::MOVE);
  tryAlias("S_RUNL",     "S_2HRUNL",    true,  asset::AnimationFlags::MOVE);
  tryAlias("S_WALKL",    "S_FISTWALKL", true,  asset::AnimationFlags::MOVE);
  tryAlias("S_WALKL",    "S_1HWALKL",   true,  asset::AnimationFlags::MOVE);
  tryAlias("S_WALKL",    "S_2HWALKL",   true,  asset::AnimationFlags::MOVE);
  tryAlias("S_RUNL",     "S_WALKL",     true,  asset::AnimationFlags::MOVE);

  // Melee attacks across 1H / 2H / Fist & moving attack fallbacks.
  tryAlias("S_1HATTACK",  "T_1HATTACK",      false, asset::AnimationFlags::NONE);
  tryAlias("T_1HATTACK",  "S_1HATTACK",      false, asset::AnimationFlags::NONE, "");
  tryAlias("S_1HATTACK",  "S_FISTATTACK",    false, asset::AnimationFlags::NONE, "");
  tryAlias("T_1HATTACK",  "T_FISTATTACK",    false, asset::AnimationFlags::NONE);
  tryAlias("S_1HATTACK",  "S_2HATTACK",      false, asset::AnimationFlags::NONE, "");
  tryAlias("T_1HATTACK",  "T_2HATTACK",      false, asset::AnimationFlags::NONE);
  tryAlias("S_1HATTACK",  "T_1HATTACKMOVE",  false, asset::AnimationFlags::MOVE);
  tryAlias("S_1HATTACK",  "T_2HATTACKMOVE",  false, asset::AnimationFlags::MOVE);
  tryAlias("S_1HATTACK",  "T_FISTATTACKMOVE",false, asset::AnimationFlags::MOVE);
  tryAlias("T_1HATTACKL", "T_2HATTACKL",     false, asset::AnimationFlags::NONE);
  tryAlias("T_1HATTACKR", "T_2HATTACKR",     false, asset::AnimationFlags::NONE);

  // Parry variants across 1H / 2H / Fist.
  tryAlias("T_1HPARADE_0", "T_1HPARADE_0_A2", false, asset::AnimationFlags::NONE);
  tryAlias("T_1HPARADE_0", "T_1HPARADE_0_A3", false, asset::AnimationFlags::NONE);
  tryAlias("T_1HPARADE_0", "T_2HPARADE_0",    false, asset::AnimationFlags::NONE);
  tryAlias("T_1HPARADE_0", "T_FISTPARADE_0",  false, asset::AnimationFlags::NONE);

  // Jump-back & directional melee dodges across 1H / 2H / Fist + strafe fallbacks.
  tryAlias("T_1HJUMPB", "T_JUMPB",           false, asset::AnimationFlags::MOVE);
  tryAlias("T_1HJUMPB", "T_2HJUMPB",         false, asset::AnimationFlags::MOVE);
  tryAlias("T_1HJUMPB", "T_FISTPARADEJUMPB", false, asset::AnimationFlags::MOVE);
  tryAlias("T_1HJUMPB", "T_1HDASHB",         false, asset::AnimationFlags::MOVE);
  tryAlias("T_1HJUMPB", "T_2HDASHB",         false, asset::AnimationFlags::MOVE);
  tryAlias("T_1HJUMPB", "T_FISTDASHB",       false, asset::AnimationFlags::MOVE);
  tryAlias("T_1HDASHL", "T_2HDASHL",         false, asset::AnimationFlags::MOVE);
  tryAlias("T_1HDASHL", "T_FISTDASHL",       false, asset::AnimationFlags::MOVE);
  tryAlias("T_1HDASHL", "T_RUNSTRAFEL",      false, asset::AnimationFlags::MOVE);
  tryAlias("T_1HDASHL", "T_1HRUNSTRAFEL",    false, asset::AnimationFlags::MOVE);
  tryAlias("T_1HDASHR", "T_2HDASHR",         false, asset::AnimationFlags::MOVE);
  tryAlias("T_1HDASHR", "T_FISTDASHR",       false, asset::AnimationFlags::MOVE);
  tryAlias("T_1HDASHR", "T_RUNSTRAFER",      false, asset::AnimationFlags::MOVE);
  tryAlias("T_1HDASHR", "T_1HRUNSTRAFER",    false, asset::AnimationFlags::MOVE);
  tryAlias("T_1HDASHF", "T_2HDASHF",         false, asset::AnimationFlags::MOVE);
  tryAlias("T_1HDASHF", "T_FISTDASHF",       false, asset::AnimationFlags::MOVE);

  // Bow / Crossbow aiming & shooting aliases (bridges T_BOW_AIM/T_BOW_SHOOT <-> AnimationSolver's S_BOWAIM/S_BOWSHOOT).
  tryAlias("T_BOW_AIM",    "S_BOWAIM",     true,  asset::AnimationFlags::IDLE);
  tryAlias("T_BOW_AIM",    "S_CBOWAIM",    true,  asset::AnimationFlags::IDLE);
  tryAlias("T_BOW_SHOOT",  "S_BOWSHOOT",   false, asset::AnimationFlags::NONE, "S_BOWAIM");
  tryAlias("T_BOW_SHOOT",  "S_CBOWSHOOT",  false, asset::AnimationFlags::NONE, "S_CBOWAIM");
  tryAlias("T_BOWRELOAD",  "T_CBOWRELOAD", false, asset::AnimationFlags::NONE, "S_CBOWAIM");
  tryAlias("S_BOWAIM",     "T_BOW_AIM",    true,  asset::AnimationFlags::IDLE);
  tryAlias("S_BOWSHOOT",   "T_BOW_SHOOT",  false, asset::AnimationFlags::NONE);
  tryAlias("S_RUN",       "S_BOWRUN",    true,  asset::AnimationFlags::IDLE);
  tryAlias("S_RUN",       "S_CBOWRUN",   true,  asset::AnimationFlags::IDLE);
  tryAlias("S_RUN",       "S_MAGRUN",    true,  asset::AnimationFlags::IDLE);
  tryAlias("S_RUNL",      "S_BOWRUNL",   true,  asset::AnimationFlags::MOVE);
  tryAlias("S_RUNL",      "S_CBOWRUNL",  true,  asset::AnimationFlags::MOVE);
  tryAlias("S_RUNL",      "S_MAGRUNL",   true,  asset::AnimationFlags::MOVE);
  tryAlias("S_WALK",      "S_BOWWALK",   true,  asset::AnimationFlags::IDLE);
  tryAlias("S_WALK",      "S_CBOWWALK",  true,  asset::AnimationFlags::IDLE);
  tryAlias("S_WALK",      "S_MAGWALK",   true,  asset::AnimationFlags::IDLE);
  tryAlias("S_WALKL",     "S_BOWWALKL",  true,  asset::AnimationFlags::MOVE);
  tryAlias("S_WALKL",     "S_CBOWWALKL", true,  asset::AnimationFlags::MOVE);
  tryAlias("S_WALKL",     "S_MAGWALKL",  true,  asset::AnimationFlags::MOVE);

  // Hit stagger & death fallbacks.
  tryAlias("T_STUMBLE",  "T_STUMBLEB", false, asset::AnimationFlags::NONE);
  tryAlias("T_STUMBLEB", "T_STUMBLE",  false, asset::AnimationFlags::NONE);
  tryAlias("T_DEAD",     "T_DEADB",    false, asset::AnimationFlags::NONE, "S_DEAD");
  tryAlias("S_DEAD",     "S_DEADB",    true,  asset::AnimationFlags::IDLE);
  }

bool isGltfSkinnedModel(const std::filesystem::path& path) {
  try {
    if(CookedGlb::matches(path)) {
      std::ifstream in(path, std::ios::binary);
      char magic[CookedGlb::Magic.size()];
      return in.read(magic, sizeof(magic)) && std::string_view(magic, sizeof(magic)) == CookedGlb::Magic;
      }
    auto bytes = readGlbFile(path);
    cgltf_options options = {};
    options.type = cgltf_file_type_glb;
    cgltf_data* parsed = nullptr;
    if(cgltf_parse(&options, bytes.data(), bytes.size(), &parsed) != cgltf_result_success || parsed == nullptr)
      return false;
    const std::unique_ptr<cgltf_data, decltype(&cgltf_free)> data(parsed, cgltf_free);
    return data->skins_count > 0;
    }
  catch(...) {
    return false;
    }
  }

GltfSkinnedModel loadGltfSkinnedModel(const std::filesystem::path& path, std::vector<uint8_t>* source) {
  auto bytes = readGlbFile(path);
  cgltf_options options = {};
  options.type = cgltf_file_type_glb;
  cgltf_data* parsed = nullptr;
  const auto result = cgltf_parse(&options, bytes.data(), bytes.size(), &parsed);
  if(result != cgltf_result_success || parsed == nullptr)
    reject(std::string("parse failed: ") + resultName(result));
  const std::unique_ptr<cgltf_data, decltype(&cgltf_free)> data(parsed, cgltf_free);
  validateSkinnedSubset(*data);

  const cgltf_skin& skin = data->skins[0];
  if(skin.joints_count == 0)
    reject("skin has no joints");
  if(skin.joints_count > MaxSkeletalNodes)
    reject("skin exceeds MAX_NUM_SKELETAL_NODES (" + std::to_string(MaxSkeletalNodes) + ")");

  // 1. Collect all required skeleton nodes: every joint, all their ancestors, and any non-mesh
  //    child nodes under joints (equipment sockets like ZS_RIGHTHAND / socket_*).
  std::unordered_set<const cgltf_node*> needed;
  for(size_t j = 0; j < skin.joints_count; ++j) {
    const cgltf_node* cur = skin.joints[j];
    if(cur == nullptr)
      reject("null joint in skin");
    while(cur != nullptr && needed.insert(cur).second)
      cur = cur->parent;
    }
  // Include empty child attachment sockets directly under any joint.
  std::vector<const cgltf_node*> socketQueue(needed.begin(), needed.end());
  while(!socketQueue.empty()) {
    const cgltf_node* cur = socketQueue.back();
    socketQueue.pop_back();
    for(size_t c = 0; c < cur->children_count; ++c) {
      const cgltf_node* child = cur->children[c];
      if(child != nullptr && child->mesh == nullptr && child->skin == nullptr && needed.insert(child).second)
        socketQueue.push_back(child);
      }
    }

  // Order nodes topologically (parent before child) using DFS from scene roots.
  std::vector<const cgltf_node*> orderedNodes;
  std::unordered_map<const cgltf_node*, size_t> nodeToIndex;
  std::vector<const cgltf_node*> skinnedMeshNodes;
  std::vector<bool> visited(data->nodes_count, false);

  auto visit = [&](auto&& self, const cgltf_node* node) -> void {
    const size_t rawIdx = size_t(node - data->nodes);
    if(visited[rawIdx])
      reject("a scene node is referenced more than once");
    visited[rawIdx] = true;
    if(needed.count(node) != 0) {
      nodeToIndex[node] = orderedNodes.size();
      orderedNodes.push_back(node);
      }
    if(node->mesh != nullptr && node->skin != nullptr) {
      if(node->skin != &skin)
        reject("multiple skins in one glTF file are not supported");
      skinnedMeshNodes.push_back(node);
      }
    for(size_t c = 0; c < node->children_count; ++c)
      self(self, node->children[c]);
    };
  for(size_t i = 0; i < data->scene->nodes_count; ++i)
    visit(visit, data->scene->nodes[i]);

  if(orderedNodes.empty())
    reject("skin joints are not attached to the default scene");
  if(orderedNodes.size() > MaxSkeletalNodes)
    reject("skeleton node count exceeds MAX_NUM_SKELETAL_NODES (" + std::to_string(MaxSkeletalNodes) + ")");
  if(skinnedMeshNodes.empty())
    reject("default scene contains no skinned mesh nodes");

  // Map skin.joints[j] -> hierarchy node index.
  std::vector<uint8_t> jointToBone(skin.joints_count);
  for(size_t j = 0; j < skin.joints_count; ++j) {
    auto it = nodeToIndex.find(skin.joints[j]);
    if(it == nodeToIndex.end())
      reject("skin joint is missing from the default scene");
    jointToBone[j] = uint8_t(it->second);
    }

  // 2. Build asset::ModelHierarchy & bind global transforms in both glTF and Gothic space.
  GltfSkinnedModel out;
  out.hierarchy.nodes.resize(orderedNodes.size());
  std::vector<Mat4f> globalGltf(orderedNodes.size());
  std::vector<Mat4f> globalGothic(orderedNodes.size());
  std::vector<BindTrs> bindTrs(orderedNodes.size());

  for(size_t i = 0; i < orderedNodes.size(); ++i) {
    const cgltf_node* node = orderedNodes[i];
    bindTrs[i] = extractBindTrs(*node);
    Mat4f localGltf{};
    cgltf_node_transform_local(node, localGltf.data());
    const Mat4f localGothic = gltf_skin_internal::gltfMatrixToGothic(localGltf, ErrPrefix);

    int16_t parentIdx = -1;
    if(node->parent != nullptr) {
      auto pit = nodeToIndex.find(node->parent);
      if(pit != nodeToIndex.end())
        parentIdx = int16_t(pit->second);
      }

    if(parentIdx >= 0) {
      globalGltf[i]   = mat4Mul(globalGltf[size_t(parentIdx)], localGltf);
      globalGothic[i] = mat4Mul(globalGothic[size_t(parentIdx)], localGothic);
      } else {
      globalGltf[i]   = localGltf;
      globalGothic[i] = localGothic;
      }

    auto& dst = out.hierarchy.nodes[i];
    dst.parent_index = parentIdx;
    dst.name         = node->name != nullptr ? decodedString(node->name) : ("bone_" + std::to_string(i));
    dst.transform    = toAssetMat4(localGothic);
    }
  out.hierarchy.root_translation = {0.f, 0.f, 0.f};

  // Read inverse bind matrices (default identity when omitted per glTF 2.0 spec).
  std::vector<Mat4f> ibmGltf(skin.joints_count, mat4Identity());
  if(skin.inverse_bind_matrices != nullptr) {
    if(skin.inverse_bind_matrices->type != cgltf_type_mat4 ||
       skin.inverse_bind_matrices->component_type != cgltf_component_type_r_32f ||
       skin.inverse_bind_matrices->count < skin.joints_count)
      reject("invalid inverseBindMatrices accessor");
    for(size_t j = 0; j < skin.joints_count; ++j) {
      if(!cgltf_accessor_read_float(skin.inverse_bind_matrices, j, ibmGltf[j].data(), 16))
        reject("cannot read inverseBindMatrices");
      for(float v : ibmGltf[j])
        if(!std::isfinite(v))
          reject("non-finite inverseBindMatrices element");
      }
    }

  // 3. Build SoftSkinMesh from all skinned mesh primitives.
  asset::SoftSkinMesh softSkin;
  softSkin.mesh.alpha_test = false;
  std::vector<const cgltf_material*> seenMaterials;

  auto materialIndex = [&](const cgltf_material* mat) -> size_t {
    for(size_t i = 0; i < seenMaterials.size(); ++i)
      if(seenMaterials[i] == mat)
        return i;
    auto converted = convertMaterial(mat);
    if(mat->alpha_mode == cgltf_alpha_mode_mask)
      softSkin.mesh.alpha_test = true;
    softSkin.mesh.materials.push_back(converted);
    softSkin.mesh.sub_meshes.emplace_back();
    softSkin.mesh.sub_meshes.back().mat = std::move(converted);
    seenMaterials.push_back(mat);
    return seenMaterials.size() - 1;
    };

  for(const cgltf_node* meshNode : skinnedMeshNodes) {
    const cgltf_mesh& gmesh = *meshNode->mesh;
    for(size_t p = 0; p < gmesh.primitives_count; ++p) {
      const auto& prim = gmesh.primitives[p];
      if(prim.type != cgltf_primitive_type_triangles)
        reject("only triangle primitives are supported");

      const auto* posAcc = findAttribute(prim, cgltf_attribute_type_position);
      const auto* nrmAcc = findAttribute(prim, cgltf_attribute_type_normal);
      const auto* uvAcc  = findAttribute(prim, cgltf_attribute_type_texcoord);
      const auto* jntAcc = findAttribute(prim, cgltf_attribute_type_joints);
      const auto* wgtAcc = findAttribute(prim, cgltf_attribute_type_weights);

      if(posAcc == nullptr || posAcc->type != cgltf_type_vec3 || posAcc->component_type != cgltf_component_type_r_32f)
        reject("skinned primitive requires float VEC3 POSITION");
      if(nrmAcc == nullptr || nrmAcc->type != cgltf_type_vec3 || nrmAcc->component_type != cgltf_component_type_r_32f)
        reject("skinned primitive requires float VEC3 NORMAL");
      if(jntAcc == nullptr || jntAcc->type != cgltf_type_vec4 ||
         (jntAcc->component_type != cgltf_component_type_r_8u && jntAcc->component_type != cgltf_component_type_r_16u))
        reject("skinned primitive requires unsigned byte/short VEC4 JOINTS_0");
      if(wgtAcc == nullptr || wgtAcc->type != cgltf_type_vec4 ||
         !(wgtAcc->component_type == cgltf_component_type_r_32f ||
           ((wgtAcc->component_type == cgltf_component_type_r_8u || wgtAcc->component_type == cgltf_component_type_r_16u) && wgtAcc->normalized)))
        reject("skinned primitive requires float or normalized unsigned VEC4 WEIGHTS_0");
      if(nrmAcc->count != posAcc->count || jntAcc->count != posAcc->count || wgtAcc->count != posAcc->count ||
         (uvAcc != nullptr && uvAcc->count != posAcc->count))
        reject("skinned vertex attribute counts do not match");

      const size_t idxCount = prim.indices == nullptr ? posAcc->count : prim.indices->count;
      if(idxCount == 0 || idxCount % 3 != 0)
        reject("triangle index count must be a non-zero multiple of three");

      const size_t matIdx = materialIndex(prim.material);
      auto& sub = softSkin.mesh.sub_meshes[matIdx];

      const size_t vCount = posAcc->count;
      if(vCount > MrmLimit - softSkin.mesh.positions.size())
        reject("skinned mesh exceeds 65535 positions");
      if(vCount > MrmLimit - sub.wedges.size())
        reject("skinned submesh exceeds 65535 wedges");

      const size_t posBase   = softSkin.mesh.positions.size();
      const size_t wedgeBase = sub.wedges.size();

      for(size_t i = 0; i < vCount; ++i) {
        float pos[3], nrm[3], uv[2] = {0.f, 0.f}, wgt[4] = {};
        cgltf_uint jnt[4] = {};
        if(!cgltf_accessor_read_float(posAcc, i, pos, 3) ||
           !cgltf_accessor_read_float(nrmAcc, i, nrm, 3) ||
           !cgltf_accessor_read_uint(jntAcc, i, jnt, 4) ||
           !cgltf_accessor_read_float(wgtAcc, i, wgt, 4) ||
           (uvAcc != nullptr && !cgltf_accessor_read_float(uvAcc, i, uv, 2)))
          reject("cannot read skinned vertex attributes");

        for(int k = 0; k < 3; ++k)
          if(!std::isfinite(pos[k]) || !std::isfinite(nrm[k]))
            reject("non-finite POSITION or NORMAL");
        if(!std::isfinite(uv[0]) || !std::isfinite(uv[1]))
          reject("non-finite TEXCOORD_0");

        // Merge duplicate joint influences, discard <= 0, normalize to sum == 1.
        std::array<uint8_t, 4> bones{};
        std::array<size_t, 4>  joints{};
        std::array<float, 4>   weights{};
        size_t active = 0;
        double wSum = 0.0;
        for(int k = 0; k < 4; ++k) {
          if(!std::isfinite(wgt[k]) || wgt[k] < 0.f)
            reject("invalid vertex skin weight");
          if(wgt[k] <= 1e-6f)
            continue;
          if(jnt[k] >= skin.joints_count)
            reject("vertex JOINTS_0 index out of skin bounds");
          const uint8_t b = jointToBone[jnt[k]];
          bool merged = false;
          for(size_t m = 0; m < active; ++m) {
            if(bones[m] == b) {
              weights[m] += wgt[k];
              merged = true;
              break;
              }
            }
          if(!merged) {
            bones[active]   = b;
            joints[active]  = jnt[k];
            weights[active] = wgt[k];
            ++active;
            }
          wSum += double(wgt[k]);
          }
        if(active == 0 || wSum <= 1e-6)
          reject("vertex has zero total skin weight");

        std::vector<asset::SkinWeight> vWeights;
        vWeights.reserve(active);
        double bindPos[3] = {0.0, 0.0, 0.0};
        double bindNrm[3] = {0.0, 0.0, 0.0};

        for(size_t m = 0; m < active; ++m) {
          const float nw = float(double(weights[m]) / wSum);
          const auto localGltf = mat4MulPoint(ibmGltf[joints[m]], pos);
          const asset::Vec3 localGothic(-localGltf[0] * 100.f, localGltf[1] * 100.f, localGltf[2] * 100.f);
          vWeights.push_back(asset::SkinWeight{nw, localGothic, bones[m]});

          const float lg[3] = {localGothic.x, localGothic.y, localGothic.z};
          const auto worldGothic = mat4MulPoint(globalGothic[bones[m]], lg);
          bindPos[0] += double(nw) * worldGothic[0];
          bindPos[1] += double(nw) * worldGothic[1];
          bindPos[2] += double(nw) * worldGothic[2];

          const Mat4f skinM = mat4Mul(globalGltf[bones[m]], ibmGltf[joints[m]]);
          const auto wn = mat4MulVec(skinM, nrm);
          bindNrm[0] += double(nw) * wn[0];
          bindNrm[1] += double(nw) * wn[1];
          bindNrm[2] += double(nw) * wn[2];
          }

        double nLen = std::sqrt(bindNrm[0] * bindNrm[0] + bindNrm[1] * bindNrm[1] + bindNrm[2] * bindNrm[2]);
        asset::Vec3 finalNormal;
        if(nLen > 1e-8)
          finalNormal = asset::Vec3(float(-bindNrm[0] / nLen), float(bindNrm[1] / nLen), float(bindNrm[2] / nLen));
        else {
          const double fallbackLen = std::sqrt(double(nrm[0]) * nrm[0] + double(nrm[1]) * nrm[1] + double(nrm[2]) * nrm[2]);
          if(fallbackLen <= 1e-8)
            finalNormal = asset::Vec3(0.f, 1.f, 0.f);
          else
            finalNormal = asset::Vec3(float(-nrm[0] / fallbackLen), float(nrm[1] / fallbackLen), float(nrm[2] / fallbackLen));
          }

        softSkin.mesh.positions.emplace_back(float(bindPos[0]), float(bindPos[1]), float(bindPos[2]));
        softSkin.weights.push_back(std::move(vWeights));
        sub.wedges.push_back(asset::MeshWedge{finalNormal, {uv[0], uv[1]}, uint16_t(posBase + i)});
        }

      for(size_t i = 0; i < idxCount; i += 3) {
        asset::MeshTriangle tri{};
        for(unsigned c = 0; c < 3; ++c) {
          const size_t idx = prim.indices == nullptr ? (i + c) : cgltf_accessor_read_index(prim.indices, i + c);
          if(idx >= vCount)
            reject("triangle index out of POSITION range");
          tri.wedges[c] = uint16_t(wedgeBase + idx);
          }
        sub.triangles.push_back(tri);
        }
      }
    }

  if(softSkin.mesh.positions.empty())
    reject("skinned mesh contains no vertices");

  // Compute tight bind-pose AABB & OBB for SoftSkinMesh and ModelHierarchy.
  asset::Aabb bbox{softSkin.mesh.positions.front(), softSkin.mesh.positions.front()};
  for(const auto& p : softSkin.mesh.positions) {
    for(unsigned axis = 0; axis < 3; ++axis) {
      bbox.min[axis] = std::min(bbox.min[axis], p[axis]);
      bbox.max[axis] = std::max(bbox.max[axis], p[axis]);
      }
    }
  softSkin.mesh.bbox = bbox;
  for(unsigned axis = 0; axis < 3; ++axis) {
    softSkin.mesh.obbox.center[axis]     = float((double(bbox.min[axis]) + bbox.max[axis]) * 0.5);
    softSkin.mesh.obbox.half_width[axis] = float((double(bbox.max[axis]) - bbox.min[axis]) * 0.5);
    }
  softSkin.mesh.obbox.axes[0] = {1, 0, 0};
  softSkin.mesh.obbox.axes[1] = {0, 1, 0};
  softSkin.mesh.obbox.axes[2] = {0, 0, 1};
  softSkin.bboxes.push_back(softSkin.mesh.obbox);

  out.hierarchy.bbox = bbox;
  // Physics capsule reads collision_bbox height and XZ radius; clamp horizontal half-extent to sensible bounds.
  const float halfX = std::clamp(softSkin.mesh.obbox.half_width.x, 18.f, 55.f);
  const float halfZ = std::clamp(softSkin.mesh.obbox.half_width.z, 18.f, 55.f);
  const float colMinY = bbox.min.y;
  const float colMaxY = std::max(bbox.max.y, colMinY + 60.f);
  out.hierarchy.collision_bbox.min = asset::Vec3(-halfX, colMinY, -halfZ);
  out.hierarchy.collision_bbox.max = asset::Vec3( halfX, colMaxY,  halfZ);

  out.mesh.meshes.push_back(std::move(softSkin));

  // 4. Bake embedded glTF animations into asset::ModelAnimation + asset::ModelScript.
  out.script.skeleton.name = path.filename().string();
  out.script.skeleton.disable_mesh = false;

  std::unordered_set<std::string> usedClipNames;
  for(size_t a = 0; a < data->animations_count; ++a) {
    const auto& ganim = data->animations[a];
    struct NodeChannels {
      const cgltf_animation_sampler* translation = nullptr;
      const cgltf_animation_sampler* rotation    = nullptr;
      };
    std::unordered_map<size_t, NodeChannels> targeted;
    float duration = 0.f;

    for(size_t c = 0; c < ganim.channels_count; ++c) {
      const auto& ch = ganim.channels[c];
      if(ch.target_node == nullptr || ch.sampler == nullptr || ch.sampler->input == nullptr)
        continue;
      auto it = nodeToIndex.find(ch.target_node);
      if(it == nodeToIndex.end())
        continue;
      if(ch.target_path != cgltf_animation_path_type_translation &&
         ch.target_path != cgltf_animation_path_type_rotation)
        continue;
      auto& nc = targeted[it->second];
      if(ch.target_path == cgltf_animation_path_type_translation)
        nc.translation = ch.sampler;
      else
        nc.rotation = ch.sampler;
      const size_t cnt = ch.sampler->input->count;
      if(cnt > 0) {
        float lastT = 0.f;
        if(cgltf_accessor_read_float(ch.sampler->input, cnt - 1, &lastT, 1) && std::isfinite(lastT))
          duration = std::max(duration, lastT);
        }
      }

    if(targeted.empty())
      continue;

    std::vector<uint32_t> animNodes;
    animNodes.reserve(targeted.size());
    for(const auto& [idx, _] : targeted)
      animNodes.push_back(uint32_t(idx));
    std::sort(animNodes.begin(), animNodes.end());

    const float fps = DefaultBakeFps;
    const uint32_t frameCount = duration <= 1e-5f
                                    ? 1u
                                    : std::max<uint32_t>(2u, uint32_t(std::ceil(double(duration) * double(fps))) + 1u);

    std::string clipName = (ganim.name != nullptr && ganim.name[0] != '\0')
                               ? toUpperAscii(decodedString(ganim.name))
                               : ("ANIM_" + std::to_string(a));
    if(!usedClipNames.insert(clipName).second)
      clipName += "_" + std::to_string(a);

    asset::ModelAnimation man{};
    man.name         = clipName;
    man.layer        = 1;
    man.frame_count  = frameCount;
    man.node_count   = uint32_t(animNodes.size());
    man.fps          = fps;
    man.node_indices = animNodes;
    man.samples.resize(size_t(frameCount) * animNodes.size());

    for(uint32_t f = 0; f < frameCount; ++f) {
      const float time = frameCount <= 1u ? 0.f : std::min(duration, float(f) / fps);
      for(size_t n = 0; n < animNodes.size(); ++n) {
        const size_t boneIdx = animNodes[n];
        const auto& nc = targeted[boneIdx];
        auto t = bindTrs[boneIdx].t;
        auto q = bindTrs[boneIdx].q;
        if(nc.translation != nullptr)
          t = gltf_skin_internal::evalCgltfSampler<3>(*nc.translation, time, false, ErrPrefix);
        if(nc.rotation != nullptr)
          q = gltf_skin_internal::evalCgltfSampler<4>(*nc.rotation, time, true, ErrPrefix);
        man.samples[size_t(f) * animNodes.size() + n] = gltfTrsToSample(t, q);
        }
      }

    out.animations.push_back(std::move(man));
    }

  // If the glTF has a skin but zero animation clips, synthesize a 1-frame bind-pose S_RUN clip
  // so AnimationSolver and Pose always have a valid stance sequence.
  if(out.animations.empty()) {
    asset::ModelAnimation man{};
    man.name        = "S_RUN";
    man.layer       = 1;
    man.frame_count = 1;
    man.node_count  = 1;
    man.fps         = DefaultBakeFps;
    man.node_indices = {0u};
    man.samples.push_back(gltfTrsToSample(bindTrs[0].t, bindTrs[0].q));

    out.animations.push_back(std::move(man));
    out.synthesizedIdleOnly = true;
    }

  buildGltfAnimationScript(out);

  if(source != nullptr)
    *source = std::move(bytes);
  return out;
  }

void buildGltfAnimationScript(GltfSkinnedModel& out) {
  for(const auto& man : out.animations) {
    const auto& clipName = man.name;
    const auto frameCount = man.frame_count;
    const bool isLoop = (clipName.rfind("S_", 0) == 0) ||
                        clipName == "IDLE" || clipName == "WALK" || clipName == "RUN";
    const bool isMove = clipName.find("RUNL") != std::string::npos ||
                        clipName.find("WALKL") != std::string::npos ||
                        clipName.find("WALKBL") != std::string::npos ||
                        clipName.find("STRAFE") != std::string::npos ||
                        clipName == "WALK" || clipName == "RUN";

    asset::MdsAnimation hdr{};
    hdr.name        = clipName;
    hdr.layer       = 1;
    hdr.next        = isLoop ? clipName : "S_RUN";
    hdr.blend_in    = 0.1f;
    hdr.blend_out   = 0.1f;
    hdr.flags       = isMove ? asset::AnimationFlags::MOVE
                             : (isLoop ? asset::AnimationFlags::IDLE : asset::AnimationFlags::NONE);
    hdr.direction   = asset::AnimationDirection::FORWARD;
    hdr.first_frame = 0;
    hdr.last_frame  = int32_t(frameCount > 0 ? frameCount - 1 : 0);

    out.script.animations.push_back(std::move(hdr));
    }
  addDefaultGltfAliases(out.script);
  }

#ifndef CONTENT_CONVERT_PACKED_MESH
std::pair<std::unique_ptr<ProtoMesh>, std::unique_ptr<Animation>>
buildGltfSkinnedProtoMesh(GltfSkinnedModel&& loaded,
                          std::string_view visualName,
                          std::string_view key) {
  addDefaultGltfAliases(loaded.script);
  auto anim  = std::make_unique<Animation>(loaded.script, key, loaded.animations);
  if(loaded.prepared) {
    auto sk = std::make_unique<Skeleton>(loaded.prepared->rig, anim.get(), visualName);
    auto proto = std::make_unique<ProtoMesh>(std::move(loaded.prepared->mesh), std::move(sk), visualName);
    return {std::move(proto), std::move(anim)};
    }
  auto sk    = std::make_unique<Skeleton>(loaded.hierarchy, anim.get(), visualName);
  auto proto = std::make_unique<ProtoMesh>(loaded.hierarchy, loaded.mesh, std::move(sk), visualName, true);
  return {std::move(proto), std::move(anim)};
  }

std::pair<std::unique_ptr<ProtoMesh>, std::unique_ptr<Animation>>
loadGltfSkinnedProtoMesh(const std::filesystem::path& path,
                         std::string_view visualName,
                         std::string_view key) {
  auto loaded = CookedGlb::matches(path) ? CookedGlb::read(path) : loadGltfSkinnedModel(path);
  return buildGltfSkinnedProtoMesh(std::move(loaded), visualName, key);
  }
#endif
