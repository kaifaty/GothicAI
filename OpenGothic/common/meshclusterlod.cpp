#include "meshclusterlod.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstring>
#include <fstream>
#include <stdexcept>
#include <type_traits>

#include <miniz.h>

#include "worldchunkcook.h"

namespace MeshClusterLod {

namespace {

using ClusterLod::Cluster;
using ClusterLod::Group;
using ClusterLod::NoGroup;
using ClusterLod::Sphere;
using ClusterLod::Vertex;

constexpr size_t SectionCountV2 = 5;
constexpr uint32_t LoaderVersion  = 1;
constexpr uint32_t BuilderVersion = 1;

struct HeaderV2 {
  std::array<char,4>                   magic = {'G','C','L','D'};
  uint32_t                             version = LegacyVersion;
  // Bump the relevant revision when GLB decoding or graph construction changes the cooked output.
  // The content set validator in scripts/content/building_set.py checks the same revisions.
  uint32_t                             loaderVersion = LoaderVersion;
  uint32_t                             builderVersion = BuilderVersion;
  uint32_t                             glbSize = 0;
  uint32_t                             glbCrc32 = 0;
  uint32_t                             payloadCrc32 = 0;
  std::array<uint32_t,SectionCountV2>  counts = {};
  };

struct HeaderV3 {
  std::array<char,4> magic          = {'G','C','L','D'};
  uint32_t           version        = CurrentVersion;
  uint32_t           loaderVersion  = LoaderVersion;
  uint32_t           builderVersion = BuilderVersion;
  uint32_t           glbSize        = 0;
  uint32_t           glbCrc32       = 0;
  uint32_t           payloadCrc32   = 0;
  uint32_t           pageSize       = ClusterPages::PageSizeBytes;
  uint32_t           rootPageCount  = 0;
  uint32_t           totalPageCount = 0;
  uint32_t           bvhNodeCount   = 0;
  uint32_t           groupCount     = 0;
  uint32_t           clusterCount   = 0;
  uint32_t           depCount       = 0;
  uint32_t           pageBlobBytes  = 0;
  float              positionStep   = ClusterPages::MinObjectPositionStep;
  };

struct HeaderV4 {
  HeaderV3 base {};
  uint32_t boneCount          = 0;
  uint32_t headerFlags        = 0; // PagedFlag*
  float    rigHeightCm        = 0.f;
  float    rigMaxWindTravelCm = 0.f;
  };

static_assert(std::endian::native==std::endian::little);
static_assert(sizeof(float)==4 && std::numeric_limits<float>::is_iec559);
static_assert(sizeof(HeaderV2)==48 && sizeof(HeaderV3)==64 && sizeof(HeaderV4)==80);
static_assert(sizeof(Vertex)==36 && sizeof(Cluster)==48 && sizeof(Group)==20);
constexpr size_t StridesV2[SectionCountV2] = {sizeof(Vertex),sizeof(uint32_t),sizeof(uint8_t),sizeof(Cluster),sizeof(Group)};

std::filesystem::path pathFor(const std::filesystem::path& glb) {
  auto path = glb;
  return path.replace_extension(".clod");
  }

uint32_t narrow(size_t size) {
  if(size>std::numeric_limits<uint32_t>::max())
    throw std::runtime_error("mesh cluster LOD: array or GLB exceeds 32-bit size");
  return uint32_t(size);
  }

template<class T>
void put(uint8_t*& out, const std::vector<T>& data) {
  static_assert(std::is_trivially_copyable_v<T>);
  if(data.empty())
    return;
  const size_t size = data.size()*sizeof(T);
  std::memcpy(out,data.data(),size);
  out += size;
  }

template<class T>
void get(const uint8_t*& in, std::vector<T>& data, size_t count) {
  static_assert(std::is_trivially_copyable_v<T>);
  if(count==0)
    return;
  data.resize(count);
  const size_t size = count*sizeof(T);
  std::memcpy(data.data(),in,size);
  in += size;
  }

bool finite(std::span<const float> values) {
  return std::all_of(values.begin(),values.end(),[](float value) { return std::isfinite(value); });
  }

bool valid(const Sphere& sphere) {
  return finite(sphere.center) && std::isfinite(sphere.radius) && sphere.radius>=0;
  }

bool valid(const Graph& graph, const asset::StaticMesh& mesh, std::span<const uint8_t> twoSided) {
  if(twoSided.size()!=mesh.sub_meshes.size())
    return false;
  for(const auto& v:graph.vertices)
    if(!finite(v.position) || !finite(v.normal) || !finite(v.uv))
      return false;
  for(auto i:graph.vertexIndices)
    if(i>=graph.vertices.size())
      return false;
  for(const auto& group:graph.groups)
    if(!valid(group.bounds) || !(group.errorCm>=0))
      return false;

  std::vector<size_t> sourceTriangles(mesh.sub_meshes.size());
  for(const auto& c:graph.clusters) {
    if(!valid(c.bounds) || c.material>=mesh.sub_meshes.size() || c.parentGroup>=graph.groups.size() ||
       c.vertexCount==0 || c.vertexCount>ClusterLod::MaxVertices ||
       c.triangleCount==0 || c.triangleCount>ClusterLod::MaxTriangles ||
       size_t(c.vertexOffset)+c.vertexCount>graph.vertexIndices.size() ||
       size_t(c.indexOffset)+c.triangleCount*3>graph.indices.size())
      return false;
    for(uint32_t i=0; i<c.triangleCount*3; ++i)
      if(graph.indices[c.indexOffset+i]>=c.vertexCount)
        return false;

    const auto& parent = graph.groups[c.parentGroup];
    if(locked(mesh.sub_meshes[c.material].mat,twoSided[c.material]!=0) && (c.level!=0 || !std::isinf(parent.errorCm)))
      return false;
    if(c.level==0) {
      if(c.refinedGroup!=NoGroup)
        return false;
      sourceTriangles[c.material] += c.triangleCount;
      } else {
      if(c.refinedGroup>=c.parentGroup || !std::isfinite(graph.groups[c.refinedGroup].errorCm) ||
         graph.groups[c.refinedGroup].errorCm>parent.errorCm)
        return false;
      }
    }
  for(size_t i=0; i<sourceTriangles.size(); ++i)
    if(sourceTriangles[i]!=mesh.sub_meshes[i].triangles.size())
      return false;
  return true;
  }

std::optional<Graph> parseV2(std::span<const uint8_t> bytes, size_t glbSize, uint32_t glbCrc32) {
  if(bytes.size()<sizeof(HeaderV2))
    return std::nullopt;
  HeaderV2 h;
  std::memcpy(&h,bytes.data(),sizeof(h));
  if(h.magic!=std::array<char,4>{'G','C','L','D'} || h.version!=LegacyVersion ||
     h.loaderVersion!=LoaderVersion || h.builderVersion!=BuilderVersion ||
     h.glbSize!=glbSize || h.glbCrc32!=glbCrc32)
    return std::nullopt;
  uint64_t payloadSize = 0;
  for(size_t i=0; i<h.counts.size(); ++i)
    payloadSize += uint64_t(h.counts[i])*StridesV2[i];
  if(payloadSize!=bytes.size()-sizeof(HeaderV2))
    return std::nullopt;
  const uint8_t* payload = bytes.data()+sizeof(HeaderV2);
  if(uint32_t(mz_crc32(0,payload,size_t(payloadSize)))!=h.payloadCrc32)
    return std::nullopt;
  Graph graph;
  const auto* p = payload;
  get(p,graph.vertices,h.counts[0]);
  get(p,graph.vertexIndices,h.counts[1]);
  get(p,graph.indices,h.counts[2]);
  get(p,graph.clusters,h.counts[3]);
  get(p,graph.groups,h.counts[4]);
  return graph;
  }

std::optional<PagedFile> parseV3ToV5(std::span<const uint8_t> bytes, size_t glbSize, uint32_t glbCrc32) {
  if(bytes.size()<sizeof(HeaderV3))
    return std::nullopt;
  HeaderV3 h;
  std::memcpy(&h,bytes.data(),sizeof(h));
  const bool isV4Plus = (h.version==SkinnedVersion || h.version==VoxelVersion);
  if(h.magic!=std::array<char,4>{'G','C','L','D'} || (h.version!=CurrentVersion && !isV4Plus) ||
     h.loaderVersion!=LoaderVersion || h.builderVersion!=BuilderVersion ||
     h.glbSize!=glbSize || h.glbCrc32!=glbCrc32 || h.pageSize!=ClusterPages::PageSizeBytes)
    return std::nullopt;
  uint32_t boneCount = 0;
  float rigHeightCm = 0.f, rigMaxWindTravelCm = 0.f;
  size_t headerSize = sizeof(HeaderV3);
  if(isV4Plus) {
    if(bytes.size()<sizeof(HeaderV4))
      return std::nullopt;
    HeaderV4 h4 {};
    std::memcpy(&h4,bytes.data(),sizeof(h4));
    boneCount = h4.boneCount;
    rigHeightCm = h4.rigHeightCm;
    rigMaxWindTravelCm = h4.rigMaxWindTravelCm;
    if(boneCount>ClusterPages::MaxTreeBones || !std::isfinite(rigHeightCm) || !std::isfinite(rigMaxWindTravelCm))
      return std::nullopt;
    headerSize = sizeof(HeaderV4);
    }
  const uint64_t metaSize =
    uint64_t(h.groupCount)*sizeof(Group) +
    uint64_t(h.groupCount)*sizeof(uint32_t) +
    uint64_t(h.bvhNodeCount)*sizeof(ClusterPages::BvhNode) +
    uint64_t(h.totalPageCount)*sizeof(ClusterPages::PageHeader) +
    uint64_t(h.depCount)*sizeof(uint32_t) +
    uint64_t(boneCount)*sizeof(ClusterPages::TreeBone);
  const uint64_t payloadSize = metaSize + uint64_t(h.pageBlobBytes);
  if(payloadSize!=bytes.size()-headerSize)
    return std::nullopt;
  const uint8_t* payload = bytes.data()+headerSize;
  if(uint32_t(mz_crc32(0,payload,size_t(payloadSize)))!=h.payloadCrc32)
    return std::nullopt;

  PagedFile out;
  out.version = h.version;
  out.pageBlobFileOffset = headerSize + metaSize;
  out.asset.positionStep       = h.positionStep;
  out.asset.rootPageCount      = h.rootPageCount;
  out.asset.clusterCount       = h.clusterCount;
  out.asset.rigHeightCm        = rigHeightCm;
  out.asset.rigMaxWindTravelCm = rigMaxWindTravelCm;

  const auto* p = payload;
  get(p,out.asset.groups,h.groupCount);
  get(p,out.asset.groupChildPage,h.groupCount);
  get(p,out.asset.bvhNodes,h.bvhNodeCount);
  get(p,out.asset.pages,h.totalPageCount);
  get(p,out.asset.pageDeps,h.depCount);
  get(p,out.asset.rigBones,boneCount);
  get(p,out.asset.pageBlob,h.pageBlobBytes);
  if(!ClusterPages::validate(out.asset))
    return std::nullopt;
  return out;
  }

std::optional<std::vector<uint8_t>> readAllBytes(const std::filesystem::path& path) {
  std::ifstream file(path,std::ios::binary|std::ios::ate);
  if(!file)
    return std::nullopt;
  const auto size = file.tellg();
  if(size<8 || !file.seekg(0))
    return std::nullopt;
  std::vector<uint8_t> bytes((size_t(size)));
  if(!file.read(reinterpret_cast<char*>(bytes.data()),std::streamsize(bytes.size())))
    return std::nullopt;
  return bytes;
  }

}

bool alphaTest(const asset::Material& material) {
  return material.alpha_func==asset::AlphaFunction::DEFAULT;
  }

bool locked(const asset::Material& material, bool twoSided) {
  return twoSided || material.alpha_func!=asset::AlphaFunction::NONE || material.wave_mode!=asset::WaveMode::NONE;
  }

Graph build(const asset::StaticMesh& mesh, const GltfMeshColors& colors, std::span<const uint8_t> twoSided) {
  if(twoSided.size()!=mesh.sub_meshes.size() || (!colors.empty() && colors.size()!=mesh.sub_meshes.size()))
    throw std::invalid_argument("mesh cluster LOD: expected material flags and optional colors for each submesh");
  std::vector<Vertex> vertices;
  std::vector<ClusterLod::Triangle> triangles;
  for(size_t i=0; i<mesh.sub_meshes.size(); ++i) {
    const auto& sub = mesh.sub_meshes[i];
    const uint32_t start = narrow(vertices.size());
    const bool isLocked = locked(sub.mat,twoSided[i]!=0);
    if(!colors.empty() && colors[i].size()!=sub.wedges.size())
      throw std::invalid_argument("mesh cluster LOD: expected one color per wedge");
    for(size_t w=0; w<sub.wedges.size(); ++w) {
      const auto& wedge = sub.wedges[w];
      const auto& p = mesh.positions.at(wedge.index);
      const auto& n = wedge.normal;
      const auto& uv = wedge.texture;
      vertices.push_back({{p.x,p.y,p.z},{n.x,n.y,n.z},{uv.x,uv.y},colors.empty() ? 0xffffffffu : colors[i][w]});
      }
    for(const auto& t:sub.triangles)
      triangles.push_back({{start+t.wedges[0],start+t.wedges[1],start+t.wedges[2]},narrow(i),isLocked});
    }
  return ClusterLod::build(vertices,triangles,std::vector<uint8_t>(vertices.size()));
  }

void write(const std::filesystem::path& glb, size_t glbSize, uint32_t glbCrc32, const Graph& graph,
           uint32_t version) {
  if(version==LegacyVersion) {
    HeaderV2 header;
    header.glbSize  = narrow(glbSize);
    header.glbCrc32 = glbCrc32;
    header.counts   = {narrow(graph.vertices.size()),narrow(graph.vertexIndices.size()),narrow(graph.indices.size()),
                       narrow(graph.clusters.size()),narrow(graph.groups.size())};
    std::vector<uint8_t> bytes(sizeof(HeaderV2)+graph.byteSize());
    auto* p = bytes.data()+sizeof(HeaderV2);
    put(p,graph.vertices);
    put(p,graph.vertexIndices);
    put(p,graph.indices);
    put(p,graph.clusters);
    put(p,graph.groups);
    header.payloadCrc32 = uint32_t(mz_crc32(0,bytes.data()+sizeof(HeaderV2),graph.byteSize()));
    std::memcpy(bytes.data(),&header,sizeof(HeaderV2));
    writeCookedFile(pathFor(glb),bytes);
    return;
    }
  if(version!=CurrentVersion && version!=SkinnedVersion)
    throw std::invalid_argument("mesh cluster LOD: unsupported .clod version "+std::to_string(version));

  const auto asset = ClusterPages::build(graph, ClusterPages::BuildOptions{
    .minPositionStep = ClusterPages::MinObjectPositionStep,
    .minUvStep       = ClusterPages::MinUvStep,
    });
  writePagedAsset(glb, glbSize, glbCrc32, asset, 0u);
  }

void writePagedAsset(const std::filesystem::path& glb, size_t glbSize, uint32_t glbCrc32,
                     const ClusterPages::Asset& asset, uint32_t headerFlags) {
  const bool hasVoxels = asset.hasVoxels() || (headerFlags & PagedFlagVoxels) != 0u;
  const bool useV4     = hasVoxels || !asset.rigBones.empty() || headerFlags != 0u;
  HeaderV4 h4 {};
  auto& header = h4.base;
  header.version        = hasVoxels ? VoxelVersion : (useV4 ? SkinnedVersion : CurrentVersion);
  header.glbSize        = narrow(glbSize);
  header.glbCrc32       = glbCrc32;
  header.rootPageCount  = asset.rootPageCount;
  header.totalPageCount = narrow(asset.pages.size());
  header.bvhNodeCount   = narrow(asset.bvhNodes.size());
  header.groupCount     = narrow(asset.groups.size());
  header.clusterCount   = asset.clusterCount;
  header.depCount       = narrow(asset.pageDeps.size());
  header.pageBlobBytes  = narrow(asset.pageBlob.size());
  header.positionStep   = asset.positionStep;
  h4.boneCount          = narrow(asset.rigBones.size());
  h4.headerFlags        = headerFlags |
                          (asset.rigBones.empty() ? 0u : PagedFlagOfflineWindBounds) |
                          (hasVoxels ? PagedFlagVoxels : 0u);
  h4.rigHeightCm        = asset.rigHeightCm;
  h4.rigMaxWindTravelCm = asset.rigMaxWindTravelCm;

  const size_t headerSize  = useV4 ? sizeof(HeaderV4) : sizeof(HeaderV3);
  const size_t payloadSize = asset.totalByteSize();
  std::vector<uint8_t> bytes(headerSize + payloadSize);
  auto* p = bytes.data() + headerSize;
  put(p,asset.groups);
  put(p,asset.groupChildPage);
  put(p,asset.bvhNodes);
  put(p,asset.pages);
  put(p,asset.pageDeps);
  if(useV4)
    put(p,asset.rigBones);
  put(p,asset.pageBlob);
  header.payloadCrc32 = uint32_t(mz_crc32(0,bytes.data()+headerSize,payloadSize));
  std::memcpy(bytes.data(),&h4,headerSize);
  writeCookedFile(pathFor(glb),bytes);
  }

std::optional<PagedFile> readPaged(const std::filesystem::path& glb, size_t glbSize, uint32_t glbCrc32) {
  const auto bytes = readAllBytes(pathFor(glb));
  if(!bytes || bytes->size()<8)
    return std::nullopt;
  uint32_t version = 0;
  std::memcpy(&version,bytes->data()+4,4);
  if(version==CurrentVersion || version==SkinnedVersion || version==VoxelVersion)
    return parseV3ToV5(*bytes,glbSize,glbCrc32);
  if(version==LegacyVersion) {
    const auto graph = parseV2(*bytes,glbSize,glbCrc32);
    if(!graph)
      return std::nullopt;
    PagedFile out;
    out.version = LegacyVersion;
    out.asset   = ClusterPages::build(*graph, ClusterPages::BuildOptions{
      .minPositionStep = ClusterPages::MinObjectPositionStep,
      .minUvStep       = ClusterPages::MinUvStep,
      });
    return out;
    }
  return std::nullopt;
  }

std::optional<PagedMetadata> readPagedMetadata(const std::filesystem::path& glb, size_t glbSize, uint32_t glbCrc32) {
  const auto path = pathFor(glb);
  std::ifstream file(path,std::ios::binary|std::ios::ate);
  if(!file)
    return std::nullopt;
  const auto size = file.tellg();
  if(size<std::streamoff(sizeof(HeaderV3)) || !file.seekg(0))
    return std::nullopt;
  HeaderV3 h {};
  if(!file.read(reinterpret_cast<char*>(&h),sizeof(h)))
    return std::nullopt;
  const bool isV4Plus = (h.version==SkinnedVersion || h.version==VoxelVersion);
  if(h.magic!=std::array<char,4>{'G','C','L','D'} || (h.version!=CurrentVersion && !isV4Plus) ||
     h.loaderVersion!=LoaderVersion || h.builderVersion!=BuilderVersion ||
     h.glbSize!=glbSize || h.glbCrc32!=glbCrc32 || h.pageSize!=ClusterPages::PageSizeBytes)
    return std::nullopt;
  uint32_t boneCount = 0;
  uint32_t headerFlags = 0;
  float rigHeightCm = 0.f, rigMaxWindTravelCm = 0.f;
  size_t headerSize = sizeof(HeaderV3);
  if(isV4Plus) {
    if(size<std::streamoff(sizeof(HeaderV4)))
      return std::nullopt;
    struct V4Ext { uint32_t boneCount, headerFlags; float rigHeightCm, rigMaxWindTravelCm; } ext {};
    if(!file.read(reinterpret_cast<char*>(&ext),sizeof(ext)))
      return std::nullopt;
    boneCount          = ext.boneCount;
    headerFlags        = ext.headerFlags;
    rigHeightCm        = ext.rigHeightCm;
    rigMaxWindTravelCm = ext.rigMaxWindTravelCm;
    if(boneCount>ClusterPages::MaxTreeBones || !std::isfinite(rigHeightCm) || !std::isfinite(rigMaxWindTravelCm))
      return std::nullopt;
    headerSize = sizeof(HeaderV4);
    }
  if(!(h.positionStep>0.f) || !std::isfinite(h.positionStep))
    return std::nullopt;
  if(h.totalPageCount==0u || h.rootPageCount==0u || h.rootPageCount>h.totalPageCount || h.bvhNodeCount==0u)
    return std::nullopt;

  const uint64_t metaSize =
    uint64_t(h.groupCount)*sizeof(Group) +
    uint64_t(h.groupCount)*sizeof(uint32_t) +
    uint64_t(h.bvhNodeCount)*sizeof(ClusterPages::BvhNode) +
    uint64_t(h.totalPageCount)*sizeof(ClusterPages::PageHeader) +
    uint64_t(h.depCount)*sizeof(uint32_t) +
    uint64_t(boneCount)*sizeof(ClusterPages::TreeBone);
  const uint64_t payloadSize = metaSize + uint64_t(h.pageBlobBytes);
  if(payloadSize!=uint64_t(size)-headerSize || metaSize>std::numeric_limits<size_t>::max())
    return std::nullopt;

  std::vector<uint8_t> metaBuf((size_t(metaSize)));
  if(!file.read(reinterpret_cast<char*>(metaBuf.data()),std::streamsize(metaBuf.size())))
    return std::nullopt;

  PagedMetadata out;
  out.filePath           = path;
  out.pageBlobFileOffset = headerSize + metaSize;
  out.positionStep       = h.positionStep;
  out.rootPageCount      = h.rootPageCount;
  out.clusterCount       = h.clusterCount;
  out.headerFlags        = headerFlags;
  out.rigHeightCm        = rigHeightCm;
  out.rigMaxWindTravelCm = rigMaxWindTravelCm;

  const auto* p = metaBuf.data();
  get(p,out.groups,h.groupCount);
  get(p,out.groupChildPage,h.groupCount);
  get(p,out.bvhNodes,h.bvhNodeCount);
  get(p,out.pages,h.totalPageCount);
  get(p,out.pageDeps,h.depCount);
  get(p,out.rigBones,boneCount);
  if(!out.rigBones.empty() && !ClusterPages::validateTreeRig(out.rigBones))
    return std::nullopt;

  // Validate page headers, deps, and compute contiguous Root Pages prefix size.
  uint64_t rootEnd = 0;
  uint64_t totalClusters = 0;
  for(uint32_t pid=0; pid<out.pages.size(); ++pid) {
    const auto& ph = out.pages[pid];
    if(ph.byteSize<sizeof(ClusterPages::InPageHeader) || ph.byteSize>ClusterPages::PageSizeBytes ||
       (ph.byteSize%ClusterPages::PageAlignBytes)!=0u ||
       (ph.blobOffset%ClusterPages::PageAlignBytes)!=0u ||
       ph.blobOffset>h.pageBlobBytes || ph.byteSize>h.pageBlobBytes-ph.blobOffset ||
       ph.depOffset>out.pageDeps.size() || ph.depCount>out.pageDeps.size()-ph.depOffset)
      return std::nullopt;
    for(uint32_t d=0; d<ph.depCount; ++d)
      if(out.pageDeps[ph.depOffset+d]>=out.pages.size())
        return std::nullopt;
    if(pid<out.rootPageCount)
      rootEnd = std::max(rootEnd, ph.blobOffset + ph.byteSize);
    totalClusters += ph.clusterCount;
    }
  if(totalClusters!=out.clusterCount || rootEnd>h.pageBlobBytes)
    return std::nullopt;
  for(uint32_t g : out.groupChildPage)
    if(g!=ClusterPages::InvalidIndex && g>=out.pages.size())
      return std::nullopt;
  if(!ClusterPages::validateBvh(out.bvhNodes, out.pages))
    return std::nullopt;

  out.rootPagesBlob.resize(size_t(rootEnd));
  if(rootEnd>0 && !file.read(reinterpret_cast<char*>(out.rootPagesBlob.data()),std::streamsize(rootEnd)))
    return std::nullopt;

  // Validate Root Pages strictly before returning (Streaming Pages validate upon async load).
  for(uint32_t pid=0; pid<out.rootPageCount; ++pid) {
    const auto& ph = out.pages[pid];
    std::span<const uint8_t> pageBytes(out.rootPagesBlob.data()+ph.blobOffset, ph.byteSize);
    if(!ClusterPages::validatePageBytes(pageBytes, pid, ph.clusterCount, out.positionStep,
                                        uint32_t(out.groups.size()), out.clusterCount))
      return std::nullopt;
    }
  return out;
  }

std::optional<Graph> read(const std::filesystem::path& glb, size_t glbSize, uint32_t glbCrc32,
                          const asset::StaticMesh& mesh, std::span<const uint8_t> twoSided) {
  const auto bytes = readAllBytes(pathFor(glb));
  if(!bytes || bytes->size()<8)
    return std::nullopt;
  uint32_t version = 0;
  std::memcpy(&version,bytes->data()+4,4);
  std::optional<Graph> graph;
  if(version==LegacyVersion) {
    graph = parseV2(*bytes,glbSize,glbCrc32);
    } else if(version==CurrentVersion || version==SkinnedVersion) {
    const auto paged = parseV3ToV5(*bytes,glbSize,glbCrc32);
    if(!paged)
      return std::nullopt;
    graph = ClusterPages::decodeToGraph(paged->asset);
    }
  if(!graph || !valid(*graph,mesh,twoSided))
    return std::nullopt;
  return graph;
  }

}
