#pragma once

#include "asset/modeltypes.h"
#include "asset/staticmesh.h"

#include <cstdint>
#include <filesystem>
#include <memory>
#include <string_view>
#include <utility>
#include <vector>

class Animation;
class ProtoMesh;

struct GltfSkinnedModel {
  asset::ModelHierarchy              hierarchy;
  asset::ModelMesh                   mesh;
  asset::ModelScript                 script;
  std::vector<asset::ModelAnimation> animations;
  bool                               synthesizedIdleOnly = false;
  };

// Lightweight probe: returns true when `path` is a valid GLB 2.0 container declaring at least one skin.
bool isGltfSkinnedModel(const std::filesystem::path& path);

// Loads a skinned glTF 2.0 (.glb) model with its node hierarchy, soft-skin mesh weights,
// and embedded animations converted into OpenGothic's left-handed centimetre convention.
GltfSkinnedModel loadGltfSkinnedModel(const std::filesystem::path& path,
                                      std::vector<uint8_t>* source = nullptr);

// Adds standard Gothic AnimationSolver state aliases (Idle/Walk/Run/1H/2H/Fist/Parry/Dodge/Death/Stumble)
// for any missing target state whose backing clip is present in `script`.
void addDefaultGltfAliases(asset::ModelScript& script);

// Finalizes a loaded (and optionally retargeted) GltfSkinnedModel into runtime ProtoMesh + Animation.
std::pair<std::unique_ptr<ProtoMesh>, std::unique_ptr<Animation>>
buildGltfSkinnedProtoMesh(GltfSkinnedModel&& loaded,
                          std::string_view visualName,
                          std::string_view key);

std::pair<std::unique_ptr<ProtoMesh>, std::unique_ptr<Animation>>
loadGltfSkinnedProtoMesh(const std::filesystem::path& path,
                         std::string_view visualName,
                         std::string_view key);
