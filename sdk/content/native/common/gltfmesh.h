#pragma once

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <mutex>
#include <string>
#include <vector>
#include "asset/staticmesh.h"

// Loads the supported static, embedded-buffer glTF 2.0 subset into Gothic
// centimetres. No resources, graphics device or archive access is involved.
// Throws std::runtime_error with the rejection reason on invalid input.
// Optionally returns the exact GLB bytes used by the successful conversion.
// Pass colorWarning to keep the geometry with white vertices on a COLOR_0 decoding error.
asset::StaticMesh loadGltfMesh(const std::filesystem::path& path, std::vector<uint8_t>* source = nullptr,
                               std::string* colorWarning = nullptr);

struct GltfMeshNode {
  std::string name;
  asset::StaticMesh mesh;
  };

// One mesh per mesh-bearing scene node, still in model space after its world
// transform. Empty nodes are ignored; names are the decoded glTF node names.
// With colorWarning, a colour failure makes all attachments white together.
std::vector<GltfMeshNode> loadGltfMeshNodes(const std::filesystem::path& path, std::vector<uint8_t>* source = nullptr,
                                             std::string* colorWarning = nullptr);

struct GltfHeadMesh {
  struct Part {
    std::string name;
    size_t firstVertex = 0;
    size_t vertexCount = 0;
    };
  struct Delta {
    uint32_t vertex = 0;
    asset::Vec3 position;
    asset::Vec3 normal;
    };
  struct Target {
    std::string name;
    std::vector<Delta> vertices;
    };
  struct Skin {
    struct Influence {
      uint16_t joints[4]  = {};
      float    weights[4] = {};
      };
    std::vector<std::string> jointNames;
    std::vector<Influence>   vertices;  // parallel to mesh.positions when non-empty
    bool empty() const { return jointNames.empty() || vertices.empty(); }
    };

  // Parts and targets address these logical vertices, before meshlet duplication.
  // normals is parallel to positions. Normalize normals after blending deltas.
  asset::StaticMesh mesh;
  std::vector<Part> parts;
  std::vector<Target> targets;
  Skin skin;
  // Filled when uploaded: render vertex -> logical vertex, UINT32_MAX for padding.
  // Expand blended logical positions/normals through this map for setDeformation.
  std::vector<uint32_t> renderVertexIds;

  struct CacheId final {
    uint64_t value = next();

    CacheId() = default;
    CacheId(const CacheId&) : value(next()) {}
    CacheId& operator=(const CacheId&) { value = next(); return *this; }
    CacheId(CacheId&& other) noexcept : value(other.value) { other.value = next(); }
    CacheId& operator=(CacheId&& other) noexcept {
      if(this != &other) {
        value = other.value;
        other.value = next();
        }
      return *this;
      }

    static uint64_t next() noexcept {
      static std::atomic<uint64_t> seq{1};
      return seq.fetch_add(1, std::memory_order_relaxed);
      }
    };

  struct CacheSlot final {
    mutable std::atomic<bool>           ready{false};
    mutable std::mutex                  mutex;
    mutable std::shared_ptr<const void> data;
    mutable size_t                      bytes = 0;

    CacheSlot() = default;
    CacheSlot(const CacheSlot&) {}
    CacheSlot& operator=(const CacheSlot& other) {
      if(this != &other) {
        std::lock_guard<std::mutex> lock(mutex);
        data.reset();
        bytes = 0;
        ready.store(false, std::memory_order_release);
        }
      return *this;
      }
    CacheSlot(CacheSlot&& other) noexcept {
      std::lock_guard<std::mutex> lock(other.mutex);
      data  = std::move(other.data);
      bytes = other.bytes;
      ready.store(other.ready.load(std::memory_order_relaxed), std::memory_order_relaxed);
      other.bytes = 0;
      other.ready.store(false, std::memory_order_relaxed);
      }
    CacheSlot& operator=(CacheSlot&& other) noexcept {
      if(this != &other) {
        std::scoped_lock lock(mutex, other.mutex);
        data  = std::move(other.data);
        bytes = other.bytes;
        ready.store(other.ready.load(std::memory_order_relaxed), std::memory_order_relaxed);
        other.bytes = 0;
        other.ready.store(false, std::memory_order_relaxed);
        }
      return *this;
      }

    template<class T, class Fn>
    std::shared_ptr<const T> getOrBuild(Fn&& build) const {
      if(ready.load(std::memory_order_acquire))
        return std::static_pointer_cast<const T>(data);
      std::lock_guard<std::mutex> lock(mutex);
      if(!ready.load(std::memory_order_relaxed)) {
        size_t builtBytes = 0;
        auto   built      = build(builtBytes);
        data  = std::move(built);
        bytes = builtBytes;
        ready.store(true, std::memory_order_release);
        }
      return std::static_pointer_cast<const T>(data);
      }

    size_t cachedBytes() const noexcept {
      return ready.load(std::memory_order_acquire) ? bytes : 0;
      }
    };

  uint64_t         cacheId() const noexcept { return cacheUid.value; }
  const CacheSlot& faceRigCache() const noexcept { return faceRigSlot; }
  const CacheSlot& headSkinCache() const noexcept { return headSkinSlot; }
  size_t           cachedBytes() const noexcept { return faceRigSlot.cachedBytes() + headSkinSlot.cachedBytes(); }

  private:
    CacheId   cacheUid;
    CacheSlot faceRigSlot;
    CacheSlot headSkinSlot;
  };

GltfHeadMesh loadGltfHeadMesh(const std::filesystem::path& path);
