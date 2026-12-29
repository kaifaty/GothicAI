#include "worldchunkcook.h"

#include <Tempest/Log>

#include <algorithm>
#include <atomic>
#include <bit>
#include <cctype>
#include <cerrno>
#include <chrono>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <functional>
#include <iterator>
#include <limits>
#include <new>
#include <unordered_map>
#include <stdexcept>
#include <thread>
#include <tuple>
#include <type_traits>
#include <utility>

#include "gothicglb.h"
#include "physics/worldclothbundle.h"
#include "utils/fileext.h"

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <process.h>
#else
#include <fcntl.h>
#include <sys/file.h>
#include <unistd.h>
#endif

namespace fs = std::filesystem;

namespace {

constexpr uint32_t Unset = 0xFFFFFFFFu;

struct ChunkHierarchy {
  std::vector<wcb::VertexRef> vertices;
  ClusterLod::Graph graph;

  wcb::HierarchyView view() const {
    return {vertices,graph.clusters,graph.groups,graph.vertexIndices,graph.indices};
    }
  };

struct DdsProbe {
  bool                    opaque    = false;
  bool                    hasHeader = false;
  uint64_t                fileSize  = 0;
  std::array<uint8_t,128> header    = {};
  };

DdsProbe probeDds(const fs::path& path) {
  DdsProbe out;
  std::ifstream file(path,std::ios::binary|std::ios::ate);
  if(!file)
    return out;
  const auto size = file.tellg();
  if(size<0)
    return out;
  out.fileSize = uint64_t(size);
  if(size<std::streamoff(out.header.size()))
    return out;
  file.seekg(0);
  if(!file.read(reinterpret_cast<char*>(out.header.data()),std::streamsize(out.header.size())))
    return out;
  out.hasHeader = true;
  const auto u32 = [&](size_t offset) { return wcb::le32(out.header.data()+offset); };
  const auto width=u32(16), height=u32(12), mips=std::max(1u,u32(28));
  // Match the renderer's accepted 2D DXT1 format and validate the advertised
  // mip chain by file length, without loading its texel payload.
  if(std::memcmp(out.header.data(),"DDS ",4)!=0 || u32(4)!=124 || u32(76)!=32 ||
     width==0 || height==0 || u32(24)>1 || (u32(112)&(0xfe00u|0x200000u))!=0 ||
     std::memcmp(out.header.data()+84,"DXT1",4)!=0 || mips>uint32_t(std::bit_width(std::max(width,height))))
    return out;
  uintmax_t available = uintmax_t(size)-out.header.size();
  for(uint32_t mip=0; mip<mips; ++mip) {
    const uint64_t blocksX=(uint64_t(std::max(1u,width>>mip))+3)/4;
    const uint64_t blocksY=(uint64_t(std::max(1u,height>>mip))+3)/4;
    if(blocksX>available/8/blocksY)
      return out;
    available -= blocksX*blocksY*8;
    }
  out.opaque = true;
  return out;
  }

class TextureInputIndex {
  public:
    explicit TextureInputIndex(const fs::path& worldDir) {
      std::error_code error;
      const auto world = fs::canonical(worldDir,error);
      folder = error ? fs::path() : world.parent_path().parent_path()/"textures";
      if(!folder.empty()) {
        std::ifstream file(folder/"textures.json",std::ios::binary);
        if(file) {
          const std::string json{std::istreambuf_iterator<char>(file),std::istreambuf_iterator<char>()};
          index.Parse<rapidjson::kParseValidateEncodingFlag>(json.data(),json.size());
          }
        }
      textures = !index.HasParseError() && index.IsObject() && index.HasMember("textures") &&
                 index["textures"].IsObject() ? &index["textures"] : nullptr;
      }

    bool indexPresent() const { return textures!=nullptr; }

    ClusterLodMaterialInput evaluate(std::span<const asset::Material> materials) {
      enum Status : uint8_t {
        NoTextureOpaque  = 0,
        MaterialLocked   = 1,
        NonTgaTexture    = 2,
        IndexMissing     = 3,
        NotInIndex       = 4,
        DdsNotOpaque     = 5,
        DdsOpaque        = 6,
        };
      ClusterLodMaterialInput out;
      out.locked.reserve(materials.size());
      out.summary.flags = indexPresent() ? wcb::TextureIndexPresent : 0u;
      out.summary.materialCount = wcb::count32(materials.size(),"materials");

      wcb::Writer digest;
      static constexpr char tag[] = "gothic-wcb-texture-input-v1";
      digest.out.insert(digest.out.end(),tag,tag+sizeof(tag));
      digest.u8(uint8_t(indexPresent()));
      digest.u32(out.summary.materialCount);

      const auto writeStr = [&](std::string_view text) {
        digest.u32(wcb::count32(text.size(),"texture input string"));
        digest.out.insert(digest.out.end(),text.begin(),text.end());
        };

      for(const auto& material : materials) {
        bool locked = true;
        uint8_t status = MaterialLocked;
        std::string key;
        std::string ddsName;
        DdsProbe dds;

        const auto alpha = material.alpha_func;
        if(material.dont_collapse || material.group==asset::MaterialGroup::WATER || material.color.a!=255 ||
           material.wave_mode!=asset::WaveMode::NONE ||
           (alpha!=asset::AlphaFunction::DEFAULT && alpha!=asset::AlphaFunction::NONE && alpha!=asset::AlphaFunction::BLEND)) {
          locked = true;
          status = MaterialLocked;
          }
        else if(material.texture.empty()) {
          locked = (alpha==asset::AlphaFunction::BLEND);
          status = locked ? MaterialLocked : NoTextureOpaque;
          }
        else if(!FileExt::hasExt(material.texture,"TGA")) {
          locked = true;
          status = NonTgaTexture;
          }
        else if(textures==nullptr) {
          locked = true;
          status = IndexMissing;
          }
        else {
          key = material.texture.substr(0,material.texture.size()-4);
          for(char& c : key)
            c = char(std::toupper(static_cast<unsigned char>(c)));
          const auto member = textures->FindMember(rapidjson::StringRef(key.data(),rapidjson::SizeType(key.size())));
          if(member==textures->MemberEnd() || !member->value.IsString()) {
            locked = true;
            status = NotInIndex;
            }
          else {
            const std::string path(member->value.GetString(),member->value.GetStringLength());
            if(!FileExt::hasExt(path,"DDS") || path.find_first_of("/\\:")!=std::string::npos || path.find('\0')!=std::string::npos) {
              locked = true;
              status = NotInIndex;
              }
            else {
              ddsName = path;
              const auto [cached,inserted] = probed.try_emplace(key);
              if(inserted)
                cached->second = probeDds(folder/path);
              dds = cached->second;
              locked = !dds.opaque;
              status = dds.opaque ? DdsOpaque : DdsNotOpaque;
              if(dds.opaque)
                ++out.summary.opaqueDdsCount;
              }
            }
          }

        out.locked.push_back(uint8_t(locked));
        if(locked)
          ++out.summary.lockedCount;
        digest.u8(uint8_t(locked));
        digest.u8(status);
        writeStr(key);
        writeStr(ddsName);
        digest.u8(uint8_t(dds.hasHeader));
        digest.u64(dds.fileSize);
        if(dds.hasHeader)
          digest.out.insert(digest.out.end(),dds.header.begin(),dds.header.end());
        }

      const auto sha = sha256Bytes(digest.out);
      std::copy(sha.begin(),sha.end(),out.summary.sha256);
      return out;
      }

  private:
    fs::path                                  folder;
    rapidjson::Document                       index;
    const rapidjson::Value*                   textures = nullptr;
    std::unordered_map<std::string,DdsProbe>  probed;
  };

std::array<uint32_t,3> normalizedPosBits(float x, float y, float z) {
  const auto bits = [](float v) { return v==0.f ? 0u : std::bit_cast<uint32_t>(v); };
  return {bits(x),bits(y),bits(z)};
  }

ChunkHierarchy buildHierarchy(std::span<const wcb::Position> positions, std::span<const wcb::Feature> features,
                              std::span<const wcb::Triangle> triangles, std::span<const uint8_t> lockedMaterials,
                              std::span<const wcb::ContactPin> contacts = {}) {
  ChunkHierarchy out;
  std::unordered_map<uint64_t,uint32_t> local;
  std::vector<ClusterLod::Vertex> vertices;
  std::vector<uint32_t> posToVertex(positions.size(),Unset);
  std::vector<ClusterLod::Triangle> input;
  input.reserve(triangles.size());
  // Assign IDs in GLB corner order. The lookup table's order is never used.
  for(const auto& triangle:triangles) {
    ClusterLod::Triangle t {{},triangle.material,lockedMaterials[triangle.material]!=0};
    for(size_t c=0;c<t.vertices.size();++c) {
      const auto p = triangle.vertex[c], f = triangle.feature[c];
      const auto key = (uint64_t(p)<<32) | f;
      const auto [it,inserted] = local.try_emplace(key,uint32_t(vertices.size()));
      if(inserted) {
        const auto& position = positions[p];
        const auto& feature = features[f];
        const auto argb = feature.light;
        const auto rgba = (argb&0xff00ff00u) | ((argb&0x00ff0000u)>>16) | ((argb&0x000000ffu)<<16);
        vertices.push_back({{position.x,position.y,position.z},{feature.nx,feature.ny,feature.nz},
                            {feature.u,feature.v},rgba});
        out.vertices.push_back({p,f});
        }
      if(posToVertex[p]==Unset)
        posToVertex[p] = it->second;
      t.vertices[c] = it->second;
      }
    input.push_back(t);
    }
  std::vector<uint8_t> boundary(vertices.size());
  std::vector<ClusterLod::Edge> pinnedEdges;
  pinnedEdges.reserve(contacts.size());
  for(const auto& pin:contacts) {
    const auto va = pin.a<posToVertex.size() ? posToVertex[pin.a] : Unset;
    if(va==Unset)
      continue;
    boundary[va] = 1;
    if(pin.b!=wcb::None) {
      const auto vb = pin.b<posToVertex.size() ? posToVertex[pin.b] : Unset;
      if(vb!=Unset) {
        boundary[vb] = 1;
        pinnedEdges.push_back({va,vb});
        }
      }
    }
  // Open borders and two-sided sheet borders come from the GLB; contacts pin rare
  // cross-chunk non-manifold interior contacts so mixed cuts cannot split them.
  out.graph = ClusterLod::build(vertices,input,boundary,pinnedEdges);
  return out;
  }

template<class T>
bool sameSection(std::span<const T> a, std::span<const T> b) {
  const auto bytes = std::as_bytes(a);
  const auto expected = std::as_bytes(b);
  return std::equal(bytes.begin(),bytes.end(),expected.begin(),expected.end());
  }

const char* differentSection(const wcb::HierarchyView& a, const wcb::HierarchyView& b) {
  if(!sameSection(a.clusters,b.clusters))           return "clusters";
  if(!sameSection(a.groups,b.groups))               return "groups";
  if(!sameSection(a.indices,b.indices))             return "indices";
  if(!sameSection(a.vertexIndices,b.vertexIndices)) return "vertex indices";
  if(!sameSection(a.vertices,b.vertices))           return "vertex references";
  return nullptr;
  }

[[noreturn]] void fail(const std::string& reason) {
  throw std::runtime_error("cooked world: " + reason);
  }

std::string cellName(ChunkId id) {
  return std::to_string(id.x) + "," + std::to_string(id.z);
  }

bool sameBits(const asset::Vec3& a, const asset::Vec3& b) {
  for(unsigned axis=0;axis<3;++axis)
    if(std::bit_cast<uint32_t>(a[axis])!=std::bit_cast<uint32_t>(b[axis]))
      return false;
  return true;
  }

uint64_t processId() {
#ifdef _WIN32
  return uint64_t(_getpid());
#else
  return uint64_t(getpid());
#endif
  }

// The stitched rank readWorldChunks gives a source triangle of this order: its
// orders are sorted, so the order less the missing orders below it.
uint32_t sourceRank(const std::vector<uint32_t>& missing, uint32_t order) {
  return order-uint32_t(std::lower_bound(missing.begin(),missing.end(),order)-missing.begin());
  }

// Appends the local indices of one cell whose stitched id is not their source key.
wci::Range exceptions(std::vector<wci::Exception>& out, const std::vector<uint32_t>& ids,
                      const std::vector<uint32_t>& sources) {
  wci::Range r {uint32_t(out.size()),0};
  for(size_t local=0;local<ids.size();++local)
    if(ids[local]!=sources[local])
      out.push_back({uint32_t(local),ids[local]});
  r.count = uint32_t(out.size()-r.first);
  return r;
  }

inline uint64_t splitmix64(uint64_t x) noexcept {
  x += 0x9e3779b97f4a7c15ull;
  x = (x ^ (x >> 30)) * 0xbf58476d1ce4e5b9ull;
  x = (x ^ (x >> 27)) * 0x94d049bb133111ebull;
  return x ^ (x >> 31);
  }

struct HashU32 {
  size_t operator()(uint32_t v) const noexcept {
    return static_cast<size_t>(splitmix64(uint64_t(v)));
    }
  };

struct HashEdge {
  size_t operator()(const ClusterLod::Edge& e) const noexcept {
    return static_cast<size_t>(splitmix64((uint64_t(e[0]) << 32) | uint64_t(e[1])));
    }
  };

struct HashPosBits {
  size_t operator()(const std::array<uint32_t, 3>& k) const noexcept {
    uint64_t h = splitmix64((uint64_t(k[0]) << 32) | uint64_t(k[1]));
    h = splitmix64(h ^ uint64_t(k[2]));
    return static_cast<size_t>(h);
    }
  };

template<class Key, class Value, class Hash, bool TrackActive = false>
class FlatHashMap {
  public:
    struct Slot {
      Key      key {};
      Value    value {};
      uint32_t stamp = 0; // 0 = empty/never used; occupied iff stamp == gen
      };

    size_t size() const noexcept { return count; }

    void reserve(size_t n) {
      if(n <= maxLoad(slots.size()))
        return;
      size_t cap = std::max<size_t>(16u, slots.size());
      const size_t target = std::max(n, count);
      while(maxLoad(cap) < target)
        cap *= 2u;
      rehash(cap);
      }

    void clear() noexcept {
      count = 0;
      if constexpr(TrackActive)
        active.clear();
      if(gen < std::numeric_limits<uint32_t>::max()) {
        ++gen;
        }
      else {
        for(auto& slot : slots)
          slot.stamp = 0u;
        gen = 1u;
        }
      }

    Value* find(const Key& key) noexcept {
      if(count == 0 || slots.empty())
        return nullptr;
      const size_t mask = slots.size() - 1u;
      size_t idx = static_cast<size_t>(uint64_t(Hash{}(key)) & uint64_t(mask));
      while(slots[idx].stamp == gen) {
        if(slots[idx].key == key)
          return &slots[idx].value;
        idx = (idx + 1u) & mask;
        }
      return nullptr;
      }

    const Value* find(const Key& key) const noexcept {
      if(count == 0 || slots.empty())
        return nullptr;
      const size_t mask = slots.size() - 1u;
      size_t idx = static_cast<size_t>(uint64_t(Hash{}(key)) & uint64_t(mask));
      while(slots[idx].stamp == gen) {
        if(slots[idx].key == key)
          return &slots[idx].value;
        idx = (idx + 1u) & mask;
        }
      return nullptr;
      }

    template<class... Args>
    std::pair<Value*, bool> tryEmplace(const Key& key, Args&&... args) {
      if(slots.empty())
        rehash(16u);
      else if(count + 1u > maxLoad(slots.size()))
        rehash(slots.size() * 2u);
      const size_t mask = slots.size() - 1u;
      size_t idx = static_cast<size_t>(uint64_t(Hash{}(key)) & uint64_t(mask));
      while(slots[idx].stamp == gen) {
        if(slots[idx].key == key)
          return {&slots[idx].value, false};
        idx = (idx + 1u) & mask;
        }
      slots[idx].stamp = gen;
      slots[idx].key = key;
      slots[idx].value = Value(std::forward<Args>(args)...);
      ++count;
      if constexpr(TrackActive)
        active.push_back(static_cast<uint32_t>(idx));
      return {&slots[idx].value, true};
      }

    const std::vector<uint32_t>& activeIndices() const noexcept
      requires TrackActive {
      return active;
      }

    const Slot& slotAt(uint32_t idx) const noexcept {
      return slots[idx];
      }

  private:
    struct EmptyActive {};
    using ActiveStorage = std::conditional_t<TrackActive, std::vector<uint32_t>, EmptyActive>;

    static constexpr size_t maxLoad(size_t cap) noexcept {
      return static_cast<size_t>((uint64_t(cap) * 7ull) / 10ull);
      }

    void rehash(size_t newCap) {
      const uint32_t oldGen = gen;
      gen = 1u;
      std::vector<Slot> next(newCap);
      if constexpr(TrackActive) {
        active.clear();
        active.reserve(count);
        }
      const size_t mask = newCap - 1u;
      for(auto& slot : slots) {
        if(slot.stamp != oldGen)
          continue;
        size_t idx = static_cast<size_t>(uint64_t(Hash{}(slot.key)) & uint64_t(mask));
        while(next[idx].stamp == 1u)
          idx = (idx + 1u) & mask;
        next[idx].key = std::move(slot.key);
        next[idx].value = std::move(slot.value);
        next[idx].stamp = 1u;
        if constexpr(TrackActive)
          active.push_back(static_cast<uint32_t>(idx));
        }
      slots = std::move(next);
      }

    std::vector<Slot> slots;
    ActiveStorage     active {};
    size_t            count = 0;
    uint32_t          gen   = 1u;
  };

struct SharedEdgeState {
  uint32_t firstCell     = 0;
  uint8_t  count         = 0; // capped at 2
  bool     firstInterior = false;
  };

void nextStampGen(std::vector<uint32_t>& stamps, uint32_t& gen) {
  if(gen == std::numeric_limits<uint32_t>::max()) {
    std::fill(stamps.begin(), stamps.end(), 0u);
    gen = 1u;
    }
  else {
    ++gen;
    }
  }

}

ClusterLodMaterialInput clusterLodMaterialInput(const fs::path& worldDir, std::span<const asset::Material> materials) {
  TextureInputIndex index(worldDir);
  return index.evaluate(materials);
  }

std::vector<uint8_t> clusterLodLockedMaterials(const fs::path& worldDir, std::span<const asset::Material> materials) {
  return clusterLodMaterialInput(worldDir,materials).locked;
  }

WorldChunkContacts worldChunkContacts(const asset::WorldMesh& mesh, const ChunkTable& table) {
  WorldChunkContacts out;
  const auto lists = chunkTriangleLists(mesh,table);
  out.cells.resize(lists.size());
  out.vertexPositions.reserve(mesh.vertices.size());

  FlatHashMap<std::array<uint32_t,3>,uint32_t,HashPosBits> unique;
  unique.reserve(mesh.vertices.size());
  for(const auto& v:mesh.vertices) {
    const auto bits = normalizedPosBits(v.x,v.y,v.z);
    const auto [valPtr,inserted] = unique.tryEmplace(bits,uint32_t(out.positionBits.size()));
    if(inserted)
      out.positionBits.push_back(bits);
    out.vertexPositions.push_back(*valPtr);
    }

  constexpr uint32_t Shared = Unset-1;
  std::vector<uint32_t> owner(out.positionBits.size(),Unset);
  for(size_t t=0;t<table.triangleChunks.size();++t) {
    const uint32_t cell = table.triangleChunks[t];
    for(size_t c=0;c<3;++c) {
      const uint32_t p = out.vertexPositions[mesh.polygons.vertex_indices[t*3+c]];
      if(owner[p]==Unset)
        owner[p] = cell;
      else if(owner[p]!=cell)
        owner[p] = Shared;
      }
    }

  FlatHashMap<ClusterLod::Edge,SharedEdgeState,HashEdge> sharedEdges;
  FlatHashMap<ClusterLod::Edge,ClusterLod::EdgeIncidence,HashEdge,true> edges;
  std::vector<uint32_t> cellSharedStamp(out.positionBits.size(),0u);
  std::vector<uint32_t> cellSharedList;
  uint32_t cellSharedGen = 1u;
  std::vector<uint32_t> openPosStamp(out.positionBits.size(),0u);
  uint32_t openPosGen = 1u;

  for(size_t ci=0;ci<lists.size();++ci) {
    edges.clear();
    nextStampGen(cellSharedStamp,cellSharedGen);
    cellSharedList.clear();
    nextStampGen(openPosStamp,openPosGen);
    for(const uint32_t tri:lists[ci]) {
      const uint32_t p0 = out.vertexPositions[mesh.polygons.vertex_indices[size_t(tri)*3+0]];
      const uint32_t p1 = out.vertexPositions[mesh.polygons.vertex_indices[size_t(tri)*3+1]];
      const uint32_t p2 = out.vertexPositions[mesh.polygons.vertex_indices[size_t(tri)*3+2]];
      for(const uint32_t p:{p0,p1,p2}) {
        if(owner[p]==Shared && cellSharedStamp[p]!=cellSharedGen) {
          cellSharedStamp[p] = cellSharedGen;
          cellSharedList.push_back(p);
          }
        }
      if(p0==p1 || p1==p2 || p2==p0)
        continue;
      const auto face = ClusterLod::canonicalFace(p0,p1,p2);
      const std::array<uint32_t,3> corners = {p0,p1,p2};
      for(size_t j=0;j<3;++j) {
        const uint32_t a = corners[j], b = corners[(j+1)%3];
        edges.tryEmplace(ClusterLod::Edge{std::min(a,b),std::max(a,b)}).first->add(a,b,face);
        }
      }
    for(const uint32_t slotIdx:edges.activeIndices()) {
      const auto& slot = edges.slotAt(slotIdx);
      const auto& edge = slot.key;
      const bool interior = slot.value.isInterior();
      if(!interior) {
        openPosStamp[edge[0]] = openPosGen;
        openPosStamp[edge[1]] = openPosGen;
        }
      if(owner[edge[0]]==Shared && owner[edge[1]]==Shared) {
        const auto [s,inserted] = sharedEdges.tryEmplace(edge);
        if(inserted) {
          s->firstCell = static_cast<uint32_t>(ci);
          s->count = 1u;
          s->firstInterior = interior;
          }
        else if(s->count==1u) {
          s->count = 2u;
          if(s->firstInterior)
            out.cells[s->firstCell].edges.push_back(edge);
          if(interior)
            out.cells[ci].edges.push_back(edge);
          }
        else {
          if(interior)
            out.cells[ci].edges.push_back(edge);
          }
        }
      }
    for(const uint32_t p:cellSharedList)
      if(openPosStamp[p]!=openPosGen)
        out.cells[ci].positions.push_back(p);
    std::sort(out.cells[ci].positions.begin(),out.cells[ci].positions.end());
    }

  for(auto& cell:out.cells) {
    if(cell.edges.empty())
      continue;
    std::sort(cell.edges.begin(),cell.edges.end());
    cell.edges.erase(std::unique(cell.edges.begin(),cell.edges.end()),cell.edges.end());
    nextStampGen(openPosStamp,openPosGen);
    for(const auto& edge:cell.edges) {
      openPosStamp[edge[0]] = openPosGen;
      openPosStamp[edge[1]] = openPosGen;
      }
    std::erase_if(cell.positions,[&](uint32_t p) { return openPosStamp[p]==openPosGen; });
    }
  return out;
  }

std::vector<wcb::ContactPin> WorldChunkContacts::localPins(size_t cell, std::span<const wcb::Position> positions) const {
  if(cell>=cells.size())
    return {};
  const auto& c = cells[cell];
  if(c.edges.empty() && c.positions.empty())
    return {};

  FlatHashMap<std::array<uint32_t,3>,uint32_t,HashPosBits> needed;
  needed.reserve(c.edges.size()*2u+c.positions.size());
  for(const auto& edge:c.edges) {
    needed.tryEmplace(positionBits[edge[0]],edge[0]);
    needed.tryEmplace(positionBits[edge[1]],edge[1]);
    }
  for(const uint32_t p:c.positions)
    needed.tryEmplace(positionBits[p],p);

  FlatHashMap<uint32_t,uint32_t,HashU32> localOf;
  localOf.reserve(needed.size());
  for(size_t i=0;i<positions.size();++i) {
    if(const uint32_t* p = needed.find(normalizedPosBits(positions[i].x,positions[i].y,positions[i].z)))
      localOf.tryEmplace(*p,static_cast<uint32_t>(i));
    }

  std::vector<wcb::ContactPin> pins;
  pins.reserve(c.edges.size()+c.positions.size());
  std::vector<uint8_t> covered(positions.size(),0u);
  for(const auto& edge:c.edges) {
    const uint32_t* ia = localOf.find(edge[0]);
    const uint32_t* ib = localOf.find(edge[1]);
    if(ia==nullptr || ib==nullptr || *ia==*ib)
      continue;
    const uint32_t a = std::min(*ia,*ib), b = std::max(*ia,*ib);
    pins.push_back({a,b});
    covered[a] = 1u;
    covered[b] = 1u;
    }
  for(const uint32_t p:c.positions) {
    const uint32_t* lp = localOf.find(p);
    if(lp!=nullptr && covered[*lp]==0u)
      pins.push_back({*lp,wcb::None});
    }
  std::sort(pins.begin(),pins.end(),[](const wcb::ContactPin& x, const wcb::ContactPin& y) {
    return x.a<y.a || (x.a==y.a && x.b<y.b);
    });
  pins.erase(std::unique(pins.begin(),pins.end()),pins.end());
  return pins;
  }

fs::path chunkGlbPath(const fs::path& dir, const fs::path& overrideDir, const std::string& file) {
  // The same rule as readWorldChunks.
  if(!overrideDir.empty() && fs::exists(overrideDir/file))
    return overrideDir/file;
  return dir/file;
  }

fs::path cookedChunkPath(const fs::path& dir, const fs::path& overrideDir, const std::string& file, const fs::path& outDir) {
  auto path = outDir.empty() ? chunkGlbPath(dir,overrideDir,file) : outDir/file;
  path.replace_extension(".wcb");
  return path;
  }

fs::path cookedIndexPath(const fs::path& dir, const fs::path& overrideDir, const fs::path& outDir) {
  if(!outDir.empty())
    return outDir/wci::FileName;
  return (overrideDir.empty() ? dir : overrideDir)/wci::FileName;
  }

fs::path cookedTemporaryPath(const fs::path& path) {
  static std::atomic<uint64_t> calls {0};
  auto temporary = path;
  temporary += "."+std::to_string(processId())+"-"+std::to_string(++calls)+".tmp";
  return temporary;
  }

namespace {

// One cook per directory at a time: an exclusive lock on the directory that holds the index, for the whole cook.
// POSIX: flock on the directory's descriptor; Windows: a named mutex whose name comes from its canonical path.
// Both go with the process. A cook nested in another's hook on the same thread takes no second lock.
class CookLock {
  public:
    explicit CookLock(const fs::path& dir) {
      std::error_code error;
      fs::create_directories(dir,error);
      auto canonical = fs::weakly_canonical(dir,error);
      if(error)
        canonical = fs::absolute(dir);
      const auto utf8 = canonical.generic_u8string();
      key.assign(reinterpret_cast<const char*>(utf8.data()),utf8.size());
      for(const auto& held:holding())
        if(held==key)
          return;
#ifdef _WIN32
      std::string lower;
      for(const auto c:key)
        lower += char(std::tolower(static_cast<unsigned char>(c)));
      const auto hash = sha256Bytes({reinterpret_cast<const uint8_t*>(lower.data()),lower.size()});
      std::wstring name = L"Local\\gothic-ai-cook-";
      static constexpr wchar_t digits[] = L"0123456789abcdef";
      for(const auto b:hash) {
        name += digits[b>>4];
        name += digits[b&15];
        }
      handle = CreateMutexW(nullptr,FALSE,name.c_str());
      if(handle==nullptr) {
        warn("CreateMutexW failed with error "+std::to_string(GetLastError()));
        return;
        }
      const auto wait = WaitForSingleObject(handle,INFINITE);
      if(wait!=WAIT_OBJECT_0 && wait!=WAIT_ABANDONED) {
        warn("waiting for the mutex failed with error "+std::to_string(GetLastError()));
        CloseHandle(handle);
        handle = nullptr;
        return;
        }
#else
      fd = ::open(canonical.c_str(),O_RDONLY | O_CLOEXEC | O_DIRECTORY);
      if(fd<0) {
        warn(std::string("cannot open the directory: ")+std::strerror(errno));
        return;
        }
      while(::flock(fd,LOCK_EX)!=0) {
        if(errno==EINTR)
          continue;
        warn(std::string("flock failed: ")+std::strerror(errno));
        ::close(fd);
        fd = -1;
        return;
        }
#endif
      holding().push_back(key);
      locked = true;
      }
    ~CookLock() {
      if(!locked)
        return;
      auto& held = holding();
      held.erase(std::find(held.begin(),held.end(),key));
#ifdef _WIN32
      ReleaseMutex(handle);
      CloseHandle(handle);
#else
      ::flock(fd,LOCK_UN);
      ::close(fd);
#endif
      }
    CookLock(const CookLock&) = delete;
    CookLock& operator=(const CookLock&) = delete;

  private:
    std::string key;
    bool        locked = false;
#ifdef _WIN32
    HANDLE      handle = nullptr;
#else
    int         fd = -1;
#endif
    static std::vector<std::string>& holding() {
      thread_local std::vector<std::string> held;
      return held;
      }
    void warn(const std::string& reason) const {
      Tempest::Log::e("cooked world: no lock on ",key,", the cook runs without one: ",reason);
      }
  };

// Windows refuses to delete or replace a file another process holds open, as a concurrent cook does while it
// compares the file; that read ends within milliseconds, so the callers retry for up to a second.
template<class Step>
void retryFileStep(Step&& step, std::error_code& error) {
  for(int attempt=0;;++attempt) {
    step(error);
    if(!error || attempt==100)
      return;
    std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
  }

}

bool writeCookedFile(const fs::path& path, std::span<const uint8_t> bytes, const std::function<void()>& beforeWrite,
                     const std::function<void(const fs::path&)>& checkTemporary) {
  std::error_code error;
  const auto size = fs::file_size(path,error);
  if(!error && size==bytes.size()) {
    // A file that cannot be read, as when a reader meets another cook's rename on Windows, counts as different.
    try {
      const auto old = gothicglb::readFile(path);
      if(std::equal(old.begin(),old.end(),bytes.begin(),bytes.end()))
        return false;
      }
    catch(const std::exception&) {
      }
    }
  if(beforeWrite)
    beforeWrite();
  // Unique to the process and the call: two cooks into the same files never share a temporary.
  const auto temporary = cookedTemporaryPath(path);
  if(!path.parent_path().empty())
    fs::create_directories(path.parent_path());
  {
  std::ofstream file(temporary,std::ios::binary | std::ios::trunc);
  file.write(reinterpret_cast<const char*>(bytes.data()),std::streamsize(bytes.size()));
  file.close();
  if(!file) {
    fs::remove(temporary,error);
    fail("cannot write "+temporary.string());
    }
  }
  if(checkTemporary) {
    try {
      checkTemporary(temporary);
      }
    catch(...) {
      fs::remove(temporary,error);
      throw;
      }
    }
  retryFileStep([&](std::error_code& e) { fs::rename(temporary,path,e); },error);
  if(error) {
    std::error_code ignored;
    fs::remove(temporary,ignored);
    fail("cannot rename "+temporary.string()+" to "+path.string()+": "+error.message());
    }
  return true;
  }

CookedWorldStats cookWorldChunks(const fs::path& dir, const fs::path& overrideDir, const fs::path& outDir,
                                 const std::function<void()>& beforeIndex, const std::function<void()>& afterCheck) {
  const auto indexPath = cookedIndexPath(dir,overrideDir,outDir);
  const CookLock lock(indexPath.parent_path());
  const auto manifest = readWorldChunkManifest(dir);
  // The index goes before the first cell or bundle file is created or replaced and comes back last: a cook
  // stopped at any point leaves either no index, and the game reads the GLBs, or a consistent set.
  bool indexRemoved = false;
  const std::function<void()> removeIndex = [&] {
    if(indexRemoved)
      return;
    std::error_code error;
    retryFileStep([&](std::error_code& e) { fs::remove(indexPath,e); },error);
    if(error)
      fail("cannot remove "+indexPath.string()+" before writing cells: "+error.message());
    indexRemoved = true;
    };
  // Each GLB's length and time before the read: the bytes hashed below must be the ones the mesh came from.
  std::vector<std::pair<uintmax_t,fs::file_time_type>> inputs;
  for(const auto& cell:manifest.cells) {
    const auto glb = chunkGlbPath(dir,overrideDir,cell.drawFile());
    inputs.emplace_back(fs::file_size(glb),fs::last_write_time(glb));
    }
  ChunkTable table;
  WorldChunkTrace trace;
  auto mesh = readWorldChunks(dir,overrideDir,&table,&trace);
  const auto& p = mesh.polygons;
  const size_t n = p.material_indices.size();
  if(table.entries.size()!=manifest.cells.size() || table.triangleChunks.size()!=n ||
     table.triangleSources.size()!=n || trace.orders.size()!=n || trace.corners.size()!=n*3)
    fail("the stitched mesh of "+dir.string()+" and its chunk table disagree");
  const auto lists = chunkTriangleLists(mesh,table);
  const auto worldContacts = worldChunkContacts(mesh,table);
  // Compute stitched world-wide smooth positional displacement normals on the global world grid
  // so adjacent 64 m chunks receive bit-identical displacement directions across chunk borders.
  ClusterPages::SmoothNormalAccumulator worldSmoothAccum(ClusterPages::DefaultWorldPositionStep);
  for(size_t tri=0; tri<n; ++tri) {
    const auto& v0 = mesh.vertices[p.vertex_indices[tri*3+0]];
    const auto& v1 = mesh.vertices[p.vertex_indices[tri*3+1]];
    const auto& v2 = mesh.vertices[p.vertex_indices[tri*3+2]];
    const auto& f0 = mesh.features[p.feature_indices[tri*3+0]];
    const auto& f1 = mesh.features[p.feature_indices[tri*3+1]];
    const auto& f2 = mesh.features[p.feature_indices[tri*3+2]];
    worldSmoothAccum.addTriangle({v0.x,v0.y,v0.z}, {v1.x,v1.y,v1.z}, {v2.x,v2.y,v2.z},
                                 {f0.normal.x,f0.normal.y,f0.normal.z},
                                 {f1.normal.x,f1.normal.y,f1.normal.z},
                                 {f2.normal.x,f2.normal.y,f2.normal.z}, true);
    }
  TextureInputIndex textureIndex(dir);

  // Source triangles come first, in ascending order: the orders they skip are the missing ones.
  CookedIndexData index;
  uint32_t sourceTriangles = 0;
  for(uint32_t expected=0;sourceTriangles<n && trace.orders[sourceTriangles]>=0;++sourceTriangles) {
    const auto order = uint32_t(trace.orders[sourceTriangles]);
    if(order<expected)
      fail("the source triangles of the stitched mesh are not in ascending order");
    while(expected<order)
      index.missing.push_back(expected++);
    expected = order+1;
    }
  for(size_t rank=sourceTriangles;rank<n;++rank)
    if(trace.orders[rank]>=0)
      fail("a source triangle follows an added one in the stitched mesh");

  const size_t baseMaterials = manifest.materials.size();
  // Stitched index -> index in the current cell's arrays; reset after each cell.
  std::vector<uint32_t> vertexLocal(mesh.vertices.size(),Unset), featureLocal(mesh.features.size(),Unset),
                        materialLocal(mesh.materials.size(),Unset);
  uint32_t addedNext = sourceTriangles;
  CookedWorldStats stats;
  stats.textureIndexPresent = textureIndex.indexPresent();
  for(size_t cell=0;cell<table.entries.size();++cell) {
    const auto& entry = table.entries[cell];
    const auto& ranks = lists[cell];
    std::vector<uint32_t> byOrdinal(ranks.size(),Unset);
    for(const auto rank:ranks) {
      const auto ordinal = table.triangleSources[rank];
      if(ordinal>=ranks.size() || byOrdinal[ordinal]!=Unset)
        fail(entry.file+": its GLB triangle ordinals are not 0.."+std::to_string(ranks.size())+" once each");
      byOrdinal[ordinal] = rank;
      }

    // The cell's arrays in first use; per local index its stitched id and its source key.
    CookedChunkData data;
    data.triangles.reserve(ranks.size());
    std::vector<uint32_t> vertexIds, vertexSources, featureIds, featureSources, materialIds, materialSources;
    auto local = [&](std::vector<uint32_t>& map, std::vector<uint32_t>& ids, std::vector<uint32_t>& sources,
                     uint32_t id, uint32_t source, size_t sourceLimit, const char* kind) {
      auto& slot = map[id];
      if(slot==Unset) {
        // Below world.json's count a stitched id is its own source key; appended ids are past it.
        if(id<sourceLimit && source!=id)
          fail(entry.file+": "+kind+" "+std::to_string(id)+" carries the source key "+std::to_string(source));
        slot = uint32_t(ids.size());
        ids.push_back(id);
        sources.push_back(source);
        return std::make_pair(slot,true);
        }
      if(sources[slot]!=source)
        fail(entry.file+": "+kind+" "+std::to_string(id)+" carries two source keys");
      return std::make_pair(slot,false);
      };
    uint32_t added = 0;
    for(const auto rank:byOrdinal) {
      wcb::Triangle t {};
      for(unsigned c=0;c<3;++c) {
        const auto [vertexSource,featureSource] = trace.corners[size_t(rank)*3+c];
        const auto v = p.vertex_indices[size_t(rank)*3+c];
        const auto [vl,newVertex] = local(vertexLocal,vertexIds,vertexSources,v,vertexSource,manifest.vertices,"vertex");
        if(newVertex) {
          const auto& x = mesh.vertices[v];
          data.positions.push_back({x.x,x.y,x.z,vertexSource});
          }
        t.vertex[c] = vl;
        const auto f = p.feature_indices[size_t(rank)*3+c];
        const auto [fl,newFeature] = local(featureLocal,featureIds,featureSources,f,featureSource,manifest.features,"feature");
        if(newFeature) {
          const auto& x = mesh.features[f];
          data.features.push_back({x.texture.x,x.texture.y,x.light,x.normal.x,x.normal.y,x.normal.z,featureSource});
          }
        t.feature[c] = fl;
        }
      // A material below world.json's count is its record there (readWorldChunks keeps the index only then).
      const auto m = p.material_indices[rank];
      const auto materialSource = m<baseMaterials ? m : wcb::None;
      const auto [ml,newMaterial] = local(materialLocal,materialIds,materialSources,m,materialSource,baseMaterials,"material");
      if(newMaterial)
        data.materials.emplace_back(materialSource,mesh.materials[m]);
      t.material = ml;
      // The index must place every triangle where readWorldChunks put it.
      const auto order = trace.orders[rank];
      const auto expected = order<0 ? addedNext+added : sourceRank(index.missing,uint32_t(order));
      if(rank!=expected)
        fail(entry.file+": a triangle of rank "+std::to_string(rank)+" would be placed at "+std::to_string(expected));
      if(order<0)
        ++added;
      t.order    = order<0 ? wcb::Added : uint32_t(order);
      t.lightmap = p.lightmap_indices[rank];
      t.flags    = wcb::packFlags(p.flags[rank]);
      t.sector   = p.flags[rank].sector_index;
      data.triangles.push_back(t);
      }
    for(const auto id:vertexIds)
      vertexLocal[id] = Unset;
    for(const auto id:featureIds)
      featureLocal[id] = Unset;
    for(const auto id:materialIds)
      materialLocal[id] = Unset;

    const auto glb = chunkGlbPath(dir,overrideDir,entry.file);
    const auto bytes = gothicglb::readFile(glb);
    if(bytes.size()!=inputs[cell].first || fs::file_size(glb)!=inputs[cell].first ||
       fs::last_write_time(glb)!=inputs[cell].second)
      fail(glb.string()+" changed while it was cooked");
    auto& h = data.header;
    h.cell       = entry.id;
    h.min        = entry.min;
    h.max        = entry.max;
    h.glbSize    = bytes.size();
    h.glbSha256  = sha256Bytes(bytes);
    h.worldSize  = manifest.source.size;
    h.worldCrc32 = manifest.source.crc32;
    if(entry.triangleCount!=data.triangles.size())
      fail(entry.file+": the chunk table counts "+std::to_string(entry.triangleCount)+" triangles, the mesh has "+
           std::to_string(data.triangles.size()));

    wci::Cell ic {};
    ic.x          = entry.id.x;
    ic.z          = entry.id.z;
    ic.glbSize    = h.glbSize;
    std::copy(h.glbSha256.begin(),h.glbSha256.end(),ic.glbSha256);
    ic.addedStart = addedNext;
    ic.vertices   = exceptions(index.vertices,vertexIds,vertexSources);
    ic.features   = exceptions(index.features,featureIds,featureSources);
    ic.materials  = exceptions(index.materials,materialIds,materialSources);
    index.cells.push_back(ic);
    addedNext += added;

    std::vector<asset::Material> cellMaterials;
    cellMaterials.reserve(materialIds.size());
    for(const auto id:materialIds)
      cellMaterials.push_back(mesh.materials[id]);
    const auto materialInput = textureIndex.evaluate(cellMaterials);
    data.contacts = worldContacts.localPins(cell,data.positions);
    const auto hierarchy = buildHierarchy(data.positions,data.features,data.triangles,materialInput.locked,data.contacts);
    data.hierarchy = hierarchy.view();
    data.textureInput = materialInput.summary;
    std::vector<ClusterLod::Point> cellSmoothNormals(data.positions.size(), {0.f, 1.f, 0.f});
    for(size_t i=0; i<data.positions.size(); ++i) {
      const auto& pos = data.positions[i];
      cellSmoothNormals[i] = worldSmoothAccum.resolve({pos.x, pos.y, pos.z}, {0.f, 1.f, 0.f});
      }
    data.clusterPages = buildChunkClusterPages(data.positions,data.features,data.hierarchy,cellSmoothNormals);
    const auto encoded = encodeCookedChunk(data);
    if(writeCookedFile(cookedChunkPath(dir,overrideDir,entry.file,outDir),encoded,removeIndex))
      ++stats.written;
    else
      ++stats.left;
    ++stats.cells;
    stats.contactPins += data.contacts.size();
    stats.triangles += data.triangles.size();
    stats.glbBytes  += bytes.size();
    stats.wcbBytes  += encoded.size();
    stats.hierarchyBytes += data.hierarchy.byteSize();
    }
  if(addedNext!=n)
    fail("the cells hold "+std::to_string(addedNext)+" triangles, the stitched mesh "+std::to_string(n));

  auto& h = index.header;
  h.worldSize       = manifest.source.size;
  h.worldCrc32      = manifest.source.crc32;
  h.vertices        = wcb::count32(mesh.vertices.size(),"vertices");
  h.features        = wcb::count32(mesh.features.size(),"features");
  h.materials       = wcb::count32(mesh.materials.size(),"materials");
  h.triangles       = wcb::count32(n,"triangles");
  h.sourceTriangles = sourceTriangles;
  index.appended.assign(mesh.materials.begin()+ptrdiff_t(baseMaterials),mesh.materials.end());
  const auto encoded = encodeCookedIndex(index);

  // The world cloth bundle: the island search on this stitched mesh and table, for exactly these index bytes.
  const auto cloth = cookClothBundle(mesh,table,manifest.source,sha256Bytes(encoded));
  const auto clothBytes = encodeClothBundle(cloth);
  stats.clothWritten   = writeCookedFile(cookedClothPath(dir,overrideDir,outDir),clothBytes,removeIndex);
  stats.clothBytes     = clothBytes.size();
  stats.clothSurfaces  = cloth.cloth.surfaces.size();
  stats.clothTriangles = cloth.cloth.original.polygons.material_indices.size();

  if(beforeIndex)
    beforeIndex();
  // A GLB that changed since it was read must not get this snapshot's index. Another cook cannot have changed
  // anything meanwhile (the lock), but an edit can.
  for(size_t cell=0;cell<manifest.cells.size();++cell) {
    const auto glb = chunkGlbPath(dir,overrideDir,manifest.cells[cell].drawFile());
    std::error_code error;
    const auto size = fs::file_size(glb,error);
    if(error || size!=inputs[cell].first || fs::last_write_time(glb,error)!=inputs[cell].second || error)
      fail(glb.string()+" changed while the world was cooked: its index is not written");
    }
  if(afterCheck)
    afterCheck();
  stats.indexWritten = writeCookedFile(indexPath,encoded);
  stats.indexBytes   = encoded.size();
  return stats;
  }

void checkCookedIndex(const CookedIndex& index, const WorldCellManifest& manifest) {
  const auto& h = index.header();
  const auto& name = index.name();
  if(h.worldSize!=manifest.source.size || h.worldCrc32!=manifest.source.crc32)
    fail(name+" names another source world than "+manifest.source.world);
  if(index.cells().size()!=manifest.cells.size())
    fail(name+" lists "+std::to_string(index.cells().size())+" cells, world.json "+
         std::to_string(manifest.cells.size()));
  for(size_t i=0;i<manifest.cells.size();++i) {
    const auto& c = index.cells()[i];
    if(!(ChunkId{c.x,c.z}==manifest.cells[i].id))
      fail(name+": entry "+std::to_string(i)+" is cell "+cellName({c.x,c.z})+", world.json lists cell "+
           cellName(manifest.cells[i].id)+" there: another cell order");
    }
  if(h.vertices<manifest.vertices || h.features<manifest.features ||
     h.materials!=manifest.materials.size()+index.appendedMaterials())
    fail(name+": the stitched mesh's "+std::to_string(h.vertices)+" vertices, "+std::to_string(h.features)+
         " features and "+std::to_string(h.materials)+" materials do not fit world.json's "+
         std::to_string(manifest.vertices)+", "+std::to_string(manifest.features)+" and "+
         std::to_string(manifest.materials.size())+" with "+std::to_string(index.appendedMaterials())+" appended");
  // An exception names an appended id: below world.json's count a stitched id is its own source key.
  for(size_t i=0;i<index.cells().size();++i) {
    const std::pair<std::span<const wci::Exception>,size_t> lists[] = {
      {index.vertexExceptions(i),manifest.vertices},{index.featureExceptions(i),manifest.features},
      {index.materialExceptions(i),manifest.materials.size()}};
    for(const auto& [list,base]:lists)
      for(const auto& e:list)
        if(e.id<base)
          fail(name+": cell "+cellName(manifest.cells[i].id)+": an exception gives local "+std::to_string(e.local)+
               " the source id "+std::to_string(e.id));
    }
  }

void checkCookedCell(const CookedChunk& chunk, size_t i, const WorldCellManifest& manifest, const CookedIndex& index,
                     const fs::path& glb) {
  const auto name = glb.filename().replace_extension(".wcb").string();
  checkCookedCell(chunk,i,manifest.cells.at(i).id,manifest.source,index,name);
  const auto stale = cookedChunkStale(chunk,glb,false);
  if(!stale.empty())
    fail(name+" is stale: "+stale);
  }

void checkCookedCell(const CookedChunk& chunk, size_t i, ChunkId id, const WorldChunkSource& source,
                     const CookedIndex& index, const std::string& name) {
  const auto& h = chunk.header();
  if(!(h.cell==id))
    fail(name+" was cooked for cell "+cellName(h.cell)+", world.json lists it for cell "+cellName(id));
  if(h.worldSize!=source.size || h.worldCrc32!=source.crc32)
    fail(name+" was cooked for another source world than "+source.world);
  const auto& entry = index.cells()[i];
  if(entry.glbSize!=h.glbSize || !std::equal(h.glbSha256.begin(),h.glbSha256.end(),entry.glbSha256))
    fail(index.name()+" lists cell "+cellName(id)+" with another GLB (length or SHA-256) than "+name+
         ": the cell was re-cooked without the index");
  const std::tuple<std::span<const wci::Exception>,size_t,const char*> lists[] = {
    {index.vertexExceptions(i),chunk.positions().size(),"positions"},
    {index.featureExceptions(i),chunk.features().size(),"features"},
    {index.materialExceptions(i),chunk.materials().size(),"materials"}};
  for(const auto& [list,count,kind]:lists)
    if(!list.empty() && list.back().local>=count)
      fail(index.name()+": cell "+cellName(id)+": an exception points to local "+
           std::to_string(list.back().local)+", past the "+std::to_string(count)+" "+kind+" of "+name);
  if(uint64_t(entry.addedStart)+chunk.added()!=index.addedEnd(i))
    fail(index.name()+": cell "+cellName(id)+" places "+std::to_string(index.addedEnd(i)-entry.addedStart)+
         " added triangles, "+name+" holds "+std::to_string(chunk.added()));
  }

CookedWorld readCookedWorld(const fs::path& dir, const fs::path& overrideDir, const fs::path& outDir) {
  CookedWorld world;
  world.dir = dir;
  world.manifest = readWorldChunkManifest(dir);
  const auto indexPath = cookedIndexPath(dir,overrideDir,outDir);
  if(!fs::exists(indexPath))
    fail("the index "+indexPath.string()+" is missing: cook the world again");
  world.index = CookedIndex::read(indexPath);
  checkCookedIndex(world.index,world.manifest);
  world.cells.reserve(world.manifest.cells.size());
  for(size_t i=0;i<world.manifest.cells.size();++i) {
    const auto& file = world.manifest.cells[i].drawFile();
    auto chunk = CookedChunk::read(cookedChunkPath(dir,overrideDir,file,outDir),true);
    checkCookedCell(chunk,i,world.manifest,world.index,chunkGlbPath(dir,overrideDir,file));
    world.cells.push_back(std::move(chunk));
    }
  return world;
  }

std::string compareChunkTables(const ChunkTable& e, const ChunkTable& a) {
  if(e.entries.size()!=a.entries.size())
    return "entries: "+std::to_string(e.entries.size())+" vs "+std::to_string(a.entries.size());
  for(size_t i=0;i<e.entries.size();++i) {
    const auto& x = e.entries[i];
    const auto& y = a.entries[i];
    const auto where = "entry "+std::to_string(i)+" (cell "+cellName(x.id)+")";
    if(!(x.id==y.id) || x.file!=y.file || !(x.meshes==y.meshes))
      return where+": cell, file or meshes differ";
    if(x.triangleCount!=y.triangleCount)
      return where+": "+std::to_string(x.triangleCount)+" vs "+std::to_string(y.triangleCount)+" triangles";
    if(!sameBits(x.min,y.min) || !sameBits(x.max,y.max))
      return where+": bounds differ";
    }
  if(e.triangleChunks.size()!=a.triangleChunks.size())
    return "triangle ownership: "+std::to_string(e.triangleChunks.size())+" vs "+std::to_string(a.triangleChunks.size());
  for(size_t t=0;t<e.triangleChunks.size();++t)
    if(e.triangleChunks[t]!=a.triangleChunks[t])
      return "triangle "+std::to_string(t)+" is owned by entry "+std::to_string(e.triangleChunks[t])+" vs "+
             std::to_string(a.triangleChunks[t]);
  if(e.triangleSources.size()!=a.triangleSources.size())
    return "GLB ordinals: "+std::to_string(e.triangleSources.size())+" vs "+std::to_string(a.triangleSources.size());
  for(size_t t=0;t<e.triangleSources.size();++t)
    if(e.triangleSources[t]!=a.triangleSources[t])
      return "triangle "+std::to_string(t)+" has GLB ordinal "+std::to_string(e.triangleSources[t])+" vs "+
             std::to_string(a.triangleSources[t]);
  return {};
  }

std::string verifyCookedWorld(const fs::path& dir, const fs::path& overrideDir, const fs::path& outDir, bool hash) {
  ChunkTable expectedTable, actualTable;
  auto expected = readWorldChunks(dir,overrideDir,&expectedTable);
  const auto world = readCookedWorld(dir,overrideDir,outDir);
  const auto expectedContacts = worldChunkContacts(expected,expectedTable);
  TextureInputIndex textureIndex(dir);
  for(size_t i=0;i<world.cells.size();++i) {
    const auto& chunk = world.cells[i];
    const auto& file = world.manifest.cells[i].drawFile();
    const auto glb = chunkGlbPath(dir,overrideDir,file);
    if(chunk.version()>=wcb::MinHierarchyVersion) {
      try {
        const auto source = recoverIndexedChunk(glb,world.index,i,world.manifest.materials);
        std::vector<asset::Material> cellMaterials;
        cellMaterials.reserve(source.materials().size());
        const auto exceptions = world.index.materialExceptions(i);
        for(size_t m=0; m<source.materials().size(); ++m) {
          const auto id = CookedIndex::resolve(exceptions,uint32_t(m),source.materials()[m].source);
          cellMaterials.push_back(expected.materials.at(id));
          }
        const auto materialInput = textureIndex.evaluate(cellMaterials);
        const auto& recorded = chunk.textureInput();
        if(recorded!=materialInput.summary) {
          const bool wasPresent = (recorded.flags & wcb::TextureIndexPresent)!=0u;
          const bool nowPresent = (materialInput.summary.flags & wcb::TextureIndexPresent)!=0u;
          if(wasPresent!=nowPresent)
            return file+": cluster hierarchy texture input differs: cooked "+
                   (wasPresent ? "with" : "without")+" base textures.json, now "+
                   (nowPresent ? "available" : "unavailable");
          return file+": cluster hierarchy texture input differs (locked "+std::to_string(recorded.lockedCount)+
                 " vs "+std::to_string(materialInput.summary.lockedCount)+", opaque DDS "+
                 std::to_string(recorded.opaqueDdsCount)+" vs "+
                 std::to_string(materialInput.summary.opaqueDdsCount)+")";
          }
        const auto cellContacts = expectedContacts.localPins(i,source.positions());
        if(chunk.contacts().size()!=cellContacts.size() ||
           !std::equal(chunk.contacts().begin(),chunk.contacts().end(),cellContacts.begin()))
          return file+": cluster hierarchy cross-chunk contacts differ ("+std::to_string(chunk.contacts().size())+
                 " vs "+std::to_string(cellContacts.size())+" pins)";
        const auto fresh = buildHierarchy(source.positions(),source.features(),source.triangles(),
                                          materialInput.locked,cellContacts);
        if(const auto* part = differentSection(chunk.hierarchy(),fresh.view()))
          return file+": cluster hierarchy "+part+" differ from a rebuild from the GLB";
        }
      catch(const std::runtime_error&) {
        const auto stale = cookedChunkStale(chunk,glb,true);
        if(!stale.empty())
          return file+": "+stale;
        throw;
        }
      }
    else if(hash) {
      const auto stale = cookedChunkStale(chunk,glb,true);
      if(!stale.empty())
        return file+": "+stale;
      }
    }
  const auto actual = assembleCookedWorld(world,&actualTable);
  auto difference = compareWorldMeshes(expected,actual);
  if(!difference.empty())
    return "mesh: "+difference;
  difference = compareChunkTables(expectedTable,actualTable);
  if(!difference.empty())
    return "chunk table: "+difference;

  const auto clothPath = cookedClothPath(dir,overrideDir,outDir);
  if(!fs::exists(clothPath))
    return "the world cloth bundle "+clothPath.string()+" is missing: cook the world again";
  const auto bundle = ClothBundle::read(clothPath).data();
  const auto indexBytes = gothicglb::readFile(cookedIndexPath(dir,overrideDir,outDir));
  const auto fresh = cookClothBundle(expected,expectedTable,world.manifest.source,sha256Bytes(indexBytes));
  difference = compareClothBundles(fresh,bundle);
  if(!difference.empty())
    return "world cloth bundle "+clothPath.string()+": "+difference;
  return {};
  }
