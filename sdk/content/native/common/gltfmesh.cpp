#include "gltfmesh.h"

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
#include <vector>

// Keep upstream C implementation warnings out of the engine's -Wconversion.
#if defined(__GNUC__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wconversion"
#endif
#define CGLTF_IMPLEMENTATION
#include "../lib/cgltf/cgltf.h"
#if defined(__GNUC__)
#pragma GCC diagnostic pop
#endif

namespace {

constexpr size_t mrmLimit = 65535;

[[noreturn]] void reject(const std::string& reason) {
  throw std::runtime_error("glTF mesh: " + reason);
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
    default:                          return "parser error";
    }
  }

uint32_t readU32(const std::vector<uint8_t>& bytes, size_t offset) {
  return uint32_t(bytes[offset]) | (uint32_t(bytes[offset+1]) << 8) |
         (uint32_t(bytes[offset+2]) << 16) | (uint32_t(bytes[offset+3]) << 24);
  }

std::vector<uint8_t> readGlb(const std::filesystem::path& path) {
  std::ifstream file(path, std::ios::binary | std::ios::ate);
  if(!file)
    reject("cannot open " + path.string());
  const auto size = file.tellg();
  if(size < 0 || uint64_t(size) > std::numeric_limits<uint32_t>::max())
    reject("invalid GLB file size");
  std::vector<uint8_t> bytes(static_cast<size_t>(size));
  file.seekg(0);
  if(!bytes.empty() && !file.read(reinterpret_cast<char*>(bytes.data()), std::streamsize(bytes.size())))
    reject("cannot read " + path.string());

  if(bytes.size()<28 || readU32(bytes,0)!=0x46546C67 || readU32(bytes,4)!=2)
    reject("expected a binary glTF 2.0 GLB");
  if(readU32(bytes,8)!=bytes.size())
    reject("GLB header length does not match file size");
  size_t offset = 12;
  for(uint32_t chunk : {0x4E4F534Au, 0x004E4942u}) {
    if(bytes.size()-offset<8)
      reject("GLB must contain JSON and one embedded BIN chunk");
    const size_t length = readU32(bytes,offset);
    if(length%4!=0 || readU32(bytes,offset+4)!=chunk || length>bytes.size()-offset-8)
      reject("invalid GLB chunk type, length or alignment");
    offset += 8+length;
    }
  if(offset!=bytes.size())
    reject("GLB must contain exactly one JSON and one BIN chunk");
  return bytes;
  }

std::string decodedString(std::string value) {
  value.resize(cgltf_decode_string(value.data()));
  if(value.find('\0')!=std::string::npos)
    reject("NUL in a glTF string");
  return value;
  }

asset::MaterialGroup materialGroup(const cgltf_material& material) {
  if(material.extras.data==nullptr)
    return asset::MaterialGroup::UNDEFINED;

  // cgltf already vendors this JSON tokenizer. Reuse it for the one extras
  // field instead of adding a JSON dependency to the standalone converter.
  const std::string_view json(material.extras.data);
  std::vector<jsmntok_t> tokens(json.size()+1);
  jsmn_parser parser;
  jsmn_init(&parser);
  const int count = jsmn_parse(&parser,json.data(),json.size(),tokens.data(),tokens.size());
  if(count<=0 || tokens[0].type!=JSMN_OBJECT)
    return asset::MaterialGroup::UNDEFINED;
  for(size_t i=1; i<size_t(count); ) {
    const auto& key = tokens[i++];
    if(i>=size_t(count))
      reject("invalid material extras");
    const auto& value = tokens[i];
    const auto keyText = decodedString(std::string(json.substr(size_t(key.start),size_t(key.end-key.start))));
    if(keyText=="group") {
      if(value.type!=JSMN_STRING)
        reject("material extras.group must be a string");
      const auto group = decodedString(std::string(json.substr(size_t(value.start),size_t(value.end-value.start))));
      if(group=="UNDEF") return asset::MaterialGroup::UNDEFINED;
      if(group=="METAL") return asset::MaterialGroup::METAL;
      if(group=="STONE") return asset::MaterialGroup::STONE;
      if(group=="WOOD")  return asset::MaterialGroup::WOOD;
      if(group=="EARTH") return asset::MaterialGroup::EARTH;
      if(group=="WATER") return asset::MaterialGroup::WATER;
      if(group=="SNOW")  return asset::MaterialGroup::SNOW;
      reject("unknown material extras.group: " + group);
      }
    const auto end = value.end;
    do { ++i; } while(i<size_t(count) && tokens[i].start<end);
    }
  return asset::MaterialGroup::UNDEFINED;
  }

asset::Material convertMaterial(const cgltf_material* source) {
  if(source==nullptr || source->name==nullptr || source->name[0]=='\0')
    reject("each primitive needs a named material");
  if(source->alpha_mode!=cgltf_alpha_mode_opaque && source->alpha_mode!=cgltf_alpha_mode_mask &&
     source->alpha_mode!=cgltf_alpha_mode_blend)
    reject("unsupported material alphaMode");
  asset::Material material;
  material.name = decodedString(source->name);
  if(material.name.empty())
    reject("each primitive needs a named material");
  material.texture = material.name;
  if(!std::filesystem::path(material.texture).has_extension())
    material.texture += ".TGA";
  material.group = materialGroup(*source);
  // Water in a pot or a bucket: the engine's water surface (refraction, depth, reflection) on a static
  // visual. It is the one translucent material, and the two flags say it together: WATER alone would
  // override an OPAQUE/MASK policy, BLEND alone has no surface of its own here.
  const bool water = material.group==asset::MaterialGroup::WATER;
  if(water!=(source->alpha_mode==cgltf_alpha_mode_blend))
    reject("water belongs to extras.group WATER with alphaMode BLEND, and BLEND only to water");
  material.color = {255,255,255,255};
  material.alpha_func = water ? asset::AlphaFunction::BLEND :
                        source->alpha_mode==cgltf_alpha_mode_mask ? asset::AlphaFunction::DEFAULT :
                                                                     asset::AlphaFunction::NONE;
  // Things dropped in sink to the bottom of the pot instead of resting on the surface.
  material.disable_collision = water;
  return material;
  }

void validateSubset(cgltf_data& data, bool head) {
  if(data.file_type!=cgltf_file_type_glb || data.asset.version==nullptr || std::strcmp(data.asset.version,"2.0")!=0)
    reject("expected glTF asset version 2.0");
  if(data.asset.min_version!=nullptr && std::strcmp(data.asset.min_version,"2.0")!=0)
    reject("unsupported glTF minimum version");
  if(data.extensions_required_count!=0)
    reject("extensionsRequired is not supported");
  if(data.buffers_count!=1 || data.buffers[0].uri!=nullptr || data.bin==nullptr)
    reject("expected one embedded buffer without an external URI");
  if(data.buffers[0].size>data.bin_size || data.bin_size-data.buffers[0].size>3)
    reject("embedded buffer length does not match BIN chunk");
  for(size_t i=0; i<data.images_count; ++i)
    if(data.images[i].uri!=nullptr) {
      const auto uri = decodedString(data.images[i].uri);
      if(uri.compare(0,5,"data:")!=0)
        reject("external image URI is not supported");
      }
  if(!head && data.skins_count!=0)
    reject("skins are not supported");
  if(head && data.skins_count>1)
    reject("at most one skin is supported for heads");
  if(head && data.skins_count==1) {
    const auto& skin = data.skins[0];
    if(skin.joints_count==0 || skin.joints_count>65535)
      reject("head skin must reference 1..65535 joints");
    for(size_t j=0; j<skin.joints_count; ++j)
      if(skin.joints[j]==nullptr || skin.joints[j]->name==nullptr || skin.joints[j]->name[0]=='\0')
        reject("each head skin joint must have a non-empty name");
    }
  for(size_t i=0; i<data.nodes_count; ++i) {
    if(!head && data.nodes[i].skin!=nullptr)
      reject("skins are not supported");
    if(head && data.nodes[i].skin!=nullptr && (data.skins_count==0 || data.nodes[i].skin!=&data.skins[0]))
      reject("head node references unknown skin");
    if(!head && data.nodes[i].weights_count!=0)
      reject("morph targets are not supported");
    if(data.nodes[i].has_mesh_gpu_instancing)
      reject("GPU mesh instancing is not supported");
    }
  for(size_t i=0; i<data.meshes_count; ++i) {
    const auto& mesh = data.meshes[i];
    if(!head && mesh.weights_count!=0)
      reject("morph targets are not supported");
    for(size_t p=0; p<mesh.primitives_count; ++p) {
      if(!head && mesh.primitives[p].targets_count!=0)
        reject("morph targets are not supported");
      bool hasJoints=false, hasWeights=false;
      for(size_t a=0; head && a<mesh.primitives[p].attributes_count; ++a) {
        const auto& attr=mesh.primitives[p].attributes[a];
        if(attr.type==cgltf_attribute_type_joints) {
          if(attr.index!=0)
            reject("only JOINTS_0 is supported for heads");
          hasJoints=true;
          }
        if(attr.type==cgltf_attribute_type_weights) {
          if(attr.index!=0)
            reject("only WEIGHTS_0 is supported for heads");
          hasWeights=true;
          }
        }
      if(hasJoints!=hasWeights)
        reject("head skinning requires both JOINTS_0 and WEIGHTS_0");
      if(hasJoints && data.skins_count==0)
        reject("JOINTS_0/WEIGHTS_0 requires a glTF skin");
      if(mesh.primitives[p].has_draco_mesh_compression)
        reject("compressed primitives are not supported");
      }
    }
  for(size_t i=0; i<data.buffer_views_count; ++i) {
    const auto& view = data.buffer_views[i];
    if(view.has_meshopt_compression)
      reject("compressed buffer views are not supported");
    if(view.buffer!=&data.buffers[0] || view.offset>data.buffers[0].size || view.size>data.buffers[0].size-view.offset)
      reject("buffer view is outside the embedded buffer");
    }
  for(size_t i=0; i<data.accessors_count; ++i) {
    const auto& accessor = data.accessors[i];
    if(!head && accessor.is_sparse)
      reject("sparse accessors are not supported");
    if(accessor.count==0 || accessor.type==cgltf_type_invalid || accessor.component_type==cgltf_component_type_invalid)
      reject("invalid accessor count or type");
    const size_t elementSize = cgltf_calc_size(accessor.type,accessor.component_type);
    if(elementSize==0 || accessor.stride<elementSize)
      reject("accessor stride is smaller than its element");
    if(accessor.buffer_view!=nullptr) {
      const auto size = accessor.buffer_view->size;
      if(accessor.offset>size || elementSize>size-accessor.offset ||
         accessor.count-1>(size-accessor.offset-elementSize)/accessor.stride)
        reject("accessor is outside its buffer view");
      }
    }
  // Attach only the already validated BIN bytes. Never call cgltf's URI loader.
  data.buffers[0].data = const_cast<void*>(data.bin);
  const auto result = cgltf_validate(&data);
  if(result!=cgltf_result_success)
    reject(std::string("validation failed: ")+resultName(result));
  if(data.scene==nullptr)
    reject("a default scene is required");
  }

struct Transform {
  std::array<float,16> matrix;
  std::array<double,9> cofactor;
  double determinant;

  explicit Transform(const cgltf_node& node) {
    cgltf_node_transform_world(&node,matrix.data());
    for(const auto value:matrix)
      if(!std::isfinite(value))
        reject("non-finite node transform");
    if(matrix[3]!=0 || matrix[7]!=0 || matrix[11]!=0 || matrix[15]!=1)
      reject("node transform must be affine");
    const double a=matrix[0], b=matrix[4], c=matrix[8];
    const double d=matrix[1], e=matrix[5], f=matrix[9];
    const double g=matrix[2], h=matrix[6], k=matrix[10];
    cofactor = {e*k-f*h, f*g-d*k, d*h-e*g,
                c*h-b*k, a*k-c*g, b*g-a*h,
                b*f-c*e, c*d-a*f, a*e-b*d};
    determinant = a*cofactor[0]+b*cofactor[1]+c*cofactor[2];
    if(!std::isfinite(determinant) || determinant==0)
      reject("singular node transform");
    }

  asset::Vec3 position(const float* value) const {
    asset::Vec3 result;
    for(unsigned axis=0; axis<3; ++axis) {
      const double v = double(matrix[axis])*value[0] + double(matrix[axis+4])*value[1] +
                       double(matrix[axis+8])*value[2] + matrix[axis+12];
      result[axis] = float(v * (axis==0 ? -100.0 : 100.0));
      if(!std::isfinite(result[axis]))
        reject("non-finite transformed POSITION");
      }
    return result;
    }

  asset::Vec3 normal(const float* value) const {
    double transformed[3];
    for(unsigned axis=0; axis<3; ++axis)
      transformed[axis] = (cofactor[axis*3]*value[0] + cofactor[axis*3+1]*value[1] +
                           cofactor[axis*3+2]*value[2])/determinant;
    const double length = std::hypot(transformed[0],transformed[1],transformed[2]);
    if(!std::isfinite(length) || length==0)
      reject("NORMAL must be finite and non-zero");
    return {float(-transformed[0]/length),float(transformed[1]/length),float(transformed[2]/length)};
    }

  asset::Vec3 delta(const float* value, const float* baseNormal = nullptr) const {
    double scale = 100;
    if(baseNormal!=nullptr) {
      double base[3];
      for(unsigned a=0; a<3; ++a)
        base[a]=(cofactor[a*3]*baseNormal[0]+cofactor[a*3+1]*baseNormal[1]+
                 cofactor[a*3+2]*baseNormal[2])/determinant;
      scale=1/std::hypot(base[0],base[1],base[2]);
      }
    asset::Vec3 result;
    for(unsigned a=0; a<3; ++a) {
      const double v=baseNormal==nullptr ?
          double(matrix[a])*value[0]+double(matrix[a+4])*value[1]+double(matrix[a+8])*value[2] :
          (cofactor[a*3]*value[0]+cofactor[a*3+1]*value[1]+cofactor[a*3+2]*value[2])/determinant;
      result[a]=float(v*scale*(a==0 ? -1 : 1));
      if(!std::isfinite(result[a]))
        reject("non-finite morph delta");
      }
    return result;
    }
  };

std::vector<std::string> targetNames(const cgltf_mesh& mesh) {
  size_t count=0;
  for(size_t p=0; p<mesh.primitives_count; ++p)
    count=std::max(count,size_t(mesh.primitives[p].targets_count));
  if(count==0)
    return {};
  // cgltf extracts Blender's mesh.extras.targetNames into this dedicated field.
  if(mesh.target_names==nullptr || mesh.target_names_count!=count)
    reject("missing or mismatched mesh.extras.targetNames");
  std::vector<std::string> names;
  for(size_t i=0; i<count; ++i) {
    auto name=decodedString(mesh.target_names[i]);
    if(name.empty() || std::find(names.begin(),names.end(),name)!=names.end())
      reject("targetNames must be non-empty and unique within a mesh");
    names.push_back(std::move(name));
    }
  return names;
  }

const cgltf_accessor* attribute(const cgltf_primitive& primitive, cgltf_attribute_type type, int index=0) {
  const cgltf_accessor* result = nullptr;
  for(size_t i=0; i<primitive.attributes_count; ++i) {
    const auto& value = primitive.attributes[i];
    if(value.type==type && value.index==index) {
      if(result!=nullptr)
        reject("duplicate vertex attribute");
      result = value.data;
      }
    }
  return result;
  }

void requireVector(const cgltf_accessor* accessor, cgltf_type type, const char* name) {
  if(accessor==nullptr)
    reject(std::string("missing ")+name);
  if(accessor->type!=type || accessor->component_type!=cgltf_component_type_r_32f || accessor->normalized)
    reject(std::string(name)+" must use non-normalized float vectors");
  }

struct PositionStream {
  const cgltf_accessor* source;
  size_t base;
  };

struct ColorError : std::runtime_error {
  using std::runtime_error::runtime_error;
  };

void requireColor(const cgltf_accessor& color, size_t count) {
  const bool real = color.component_type==cgltf_component_type_r_32f && !color.normalized;
  const bool norm = (color.component_type==cgltf_component_type_r_8u || color.component_type==cgltf_component_type_r_16u) &&
                    color.normalized;
  if((color.type!=cgltf_type_vec3 && color.type!=cgltf_type_vec4) || !(real || norm))
    throw ColorError("COLOR_0 must use float or normalized unsigned RGB or RGBA");
  if(color.count!=count)
    throw ColorError("COLOR_0 count does not match POSITION");
  }

uint32_t vertexColor(const cgltf_accessor& color, size_t index) {
  float c[4] = {1.f,1.f,1.f,1.f};
  if(!cgltf_accessor_read_float(&color,index,c,color.type==cgltf_type_vec3 ? 3 : 4))
    throw ColorError("COLOR_0 cannot be read");
  uint32_t ret = 0;
  for(unsigned i=0; i<4; ++i) {
    if(!std::isfinite(c[i]))
      throw ColorError("COLOR_0 is not finite");
    ret |= uint32_t(std::lround(std::clamp(c[i],0.f,1.f)*255.f)) << (8u*i);
    }
  return ret;
  }

struct WedgeStream {
  const cgltf_node* node;
  const cgltf_accessor* position;
  const cgltf_accessor* normal;
  const cgltf_accessor* uv;
  const cgltf_accessor* color;
  size_t base;
  std::vector<bool> used;
  std::unordered_map<uint64_t,uint16_t> splits;
  };

struct MaterialState {
  const cgltf_material* source;
  std::vector<WedgeStream> streams;
  };

class Converter {
  public:
    asset::StaticMesh mesh;

    Converter(GltfHeadMesh* head, bool readColors):head(head),readColors(readColors) {
      mesh.alpha_test = false;
      }

    void addNode(const cgltf_node& node) {
      if(node.mesh==nullptr)
        return;
      const Transform transform(node);
      std::vector<std::string> names;
      const size_t first=mesh.positions.size();
      std::string part;
      if(head!=nullptr) {
        part=node.name==nullptr ? "" : decodedString(node.name);
        const std::array<std::string_view,9> allowed={"face","brows","lashes","beard","eye_L","eye_R","teeth","tongue","hair"};
        if(std::find(allowed.begin(),allowed.end(),part)==allowed.end())
          reject("unknown head mesh node: "+part);
        names=targetNames(*node.mesh);
        }
      std::vector<PositionStream> positions;
      for(size_t p=0; p<node.mesh->primitives_count; ++p)
        addPrimitive(node,node.mesh->primitives[p],transform,positions,names);
      if(head!=nullptr)
        head->parts.push_back({std::move(part),first,mesh.positions.size()-first});
      }

    void finish() {
      if(mesh.positions.empty())
        reject("default scene contains no mesh triangles");
      mesh.bbox.min = mesh.positions.front();
      mesh.bbox.max = mesh.positions.front();
      for(const auto& position:mesh.positions)
        for(unsigned axis=0; axis<3; ++axis) {
          mesh.bbox.min[axis] = std::min(mesh.bbox.min[axis],position[axis]);
          mesh.bbox.max[axis] = std::max(mesh.bbox.max[axis],position[axis]);
          }
      for(unsigned axis=0; axis<3; ++axis) {
        mesh.obbox.center[axis] = float((double(mesh.bbox.min[axis])+mesh.bbox.max[axis])*0.5);
        mesh.obbox.half_width[axis] = float((double(mesh.bbox.max[axis])-mesh.bbox.min[axis])*0.5);
        }
      mesh.obbox.axes[0] = {1,0,0};
      mesh.obbox.axes[1] = {0,1,0};
      mesh.obbox.axes[2] = {0,0,1};
      }

  private:
    GltfHeadMesh* head;
    bool readColors;
    std::vector<MaterialState> materials;

    size_t materialIndex(const cgltf_material* source) {
      for(size_t i=0; i<materials.size(); ++i)
        if(materials[i].source==source)
          return i;
      auto material = convertMaterial(source);
      if(source->alpha_mode==cgltf_alpha_mode_mask)
        mesh.alpha_test = true;
      mesh.materials.push_back(material);
      mesh.sub_meshes.emplace_back();
      mesh.sub_meshes.back().mat = std::move(material);
      materials.push_back({source,{}});
      return materials.size()-1;
      }

    size_t positionBase(const cgltf_accessor& source, const Transform& transform, std::vector<PositionStream>& streams) {
      for(const auto& stream:streams)
        if(head==nullptr && stream.source==&source)
          return stream.base;
      if(source.count>mrmLimit-mesh.positions.size())
        reject("more than 65535 MRM positions");
      const size_t base = mesh.positions.size();
      for(size_t i=0; i<source.count; ++i) {
        float value[3];
        if(!cgltf_accessor_read_float(&source,i,value,3))
          reject("cannot read POSITION");
        mesh.positions.push_back(transform.position(value));
        }
      streams.push_back({&source,base});
      return base;
      }

    // Only a colour seam needs a second wedge. Disjoint index sets can share
    // even a full 65535-element POSITION accessor.
    uint16_t colorWedge(asset::SubMesh& sub, WedgeStream& stream, size_t index, uint32_t rgba) {
      const auto base = uint16_t(stream.base+index);
      auto& wedge = sub.wedges[base];
      if(!stream.used[index]) {
        stream.used[index] = true;
        wedge.color = rgba;
        }
      if(wedge.color==rgba)
        return base;
      const uint64_t key = (uint64_t(index)<<32) | rgba;
      if(auto it=stream.splits.find(key); it!=stream.splits.end())
        return it->second;
      if(sub.wedges.size()==mrmLimit)
        throw ColorError("COLOR_0 exceeds 65535 MRM wedges for material " + sub.mat.name);
      const auto split = uint16_t(sub.wedges.size());
      sub.wedges.push_back(wedge);
      sub.wedges.back().color = rgba;
      stream.splits.emplace(key,split);
      return split;
      }

    void addPrimitive(const cgltf_node& node, const cgltf_primitive& primitive, const Transform& transform,
                      std::vector<PositionStream>& positions, const std::vector<std::string>& names) {
      if(primitive.type!=cgltf_primitive_type_triangles)
        reject("only triangle primitives are supported");
      const auto* position = attribute(primitive,cgltf_attribute_type_position);
      const auto* normal = attribute(primitive,cgltf_attribute_type_normal);
      const auto* uv = attribute(primitive,cgltf_attribute_type_texcoord);
      requireVector(position,cgltf_type_vec3,"POSITION");
      requireVector(normal,cgltf_type_vec3,"NORMAL");
      if(normal->count!=position->count || (uv!=nullptr && uv->count!=position->count))
        reject("vertex attribute counts do not match");
      if(uv!=nullptr && (uv->type!=cgltf_type_vec2 ||
         !((uv->component_type==cgltf_component_type_r_32f && !uv->normalized) ||
           ((uv->component_type==cgltf_component_type_r_8u || uv->component_type==cgltf_component_type_r_16u) && uv->normalized))))
        reject("TEXCOORD_0 must use float or normalized unsigned vectors");
      const size_t count = primitive.indices==nullptr ? position->count : primitive.indices->count;
      if(count==0 || count%3!=0)
        reject("triangle index count must be a non-zero multiple of three");
      if(primitive.indices!=nullptr && primitive.indices->normalized)
        reject("triangle indices must not be normalized");

      const size_t material = materialIndex(primitive.material);
      auto& submesh = mesh.sub_meshes[material];
      auto& state = materials[material];
      const size_t posBase = positionBase(*position,transform,positions);
      const auto* color = readColors ? attribute(primitive,cgltf_attribute_type_color) : nullptr;
      WedgeStream* stream = nullptr;
      for(auto& entry:state.streams)
        if(head==nullptr && entry.node==&node && entry.position==position && entry.normal==normal && entry.uv==uv) {
          stream = &entry;
          break;
          }
      if(color!=nullptr) {
        requireColor(*color,position->count);
        mesh.hasVertexColors = true;
        }
      if(stream==nullptr) {
        if(position->count>mrmLimit-submesh.wedges.size()) {
          if(std::any_of(state.streams.begin(),state.streams.end(),[](const auto& s){ return !s.splits.empty(); }))
            throw ColorError("COLOR_0 exceeds 65535 MRM wedges for material " + submesh.mat.name);
          reject("more than 65535 MRM wedges for material " + submesh.mat.name);
          }
        state.streams.push_back({&node,position,normal,uv,color,submesh.wedges.size(),{},{}});
        stream = &state.streams.back();
        for(size_t i=0; i<position->count; ++i) {
          float n[3], tex[2] = {};
          if(!cgltf_accessor_read_float(normal,i,n,3) || (uv!=nullptr && !cgltf_accessor_read_float(uv,i,tex,2)))
            reject("cannot read NORMAL or TEXCOORD_0");
          if(!std::isfinite(tex[0]) || !std::isfinite(tex[1]))
            reject("non-finite TEXCOORD_0");
          submesh.wedges.push_back({transform.normal(n),{tex[0],tex[1]},uint16_t(posBase+i)});
          if(color!=nullptr)
            submesh.wedges.back().color = vertexColor(*color,i);
          if(head!=nullptr)
            mesh.normals.push_back(submesh.wedges.back().normal);
          }
        }
      else if(stream->color!=color && stream->used.empty()) {
        // No bookkeeping on the common path with a single colour stream.
        stream->used.resize(position->count);
        for(const auto& triangle:submesh.triangles)
          for(auto wedge:triangle.wedges)
            if(wedge>=stream->base && wedge-stream->base<position->count)
              stream->used[wedge-stream->base] = true;
        }
      if(head!=nullptr) {
        addSkin(node,primitive,position->count);
        addTargets(primitive,transform,names,posBase,*normal);
        }
      for(size_t i=0; i<count; i+=3) {
        asset::MeshTriangle triangle;
        for(unsigned corner=0; corner<3; ++corner) {
          const size_t index = primitive.indices==nullptr ? i+corner : cgltf_accessor_read_index(primitive.indices,i+corner);
          if(index>=position->count)
            reject("triangle index is outside POSITION");
          triangle.wedges[corner] = stream->used.empty() ? uint16_t(stream->base+index) :
              colorWedge(submesh,*stream,index,color==nullptr ? 0xFFFFFFFFu : vertexColor(*color,index));
          }
        // Original NW_HARBOUR_BARREL_01: 180/180 wedge normals oppose the
        // MRM face cross product. Mirroring X already changes glTF's CCW
        // front into that convention; only a mirrored WORLD node needs a swap.
        if(transform.determinant<0)
          std::swap(triangle.wedges[1],triangle.wedges[2]);
        submesh.triangles.push_back(triangle);
        }
      }

    void addSkin(const cgltf_node& node, const cgltf_primitive& primitive, size_t vertexCount) {
      if(head==nullptr || head->skin.jointNames.empty())
        return;
      const auto* joints  = attribute(primitive,cgltf_attribute_type_joints,0);
      const auto* weights = attribute(primitive,cgltf_attribute_type_weights,0);
      if(node.skin==nullptr || joints==nullptr || weights==nullptr) {
        head->skin.vertices.resize(head->skin.vertices.size()+vertexCount);
        return;
        }
      if(joints->count!=vertexCount || weights->count!=vertexCount)
        reject("JOINTS_0/WEIGHTS_0 count does not match POSITION");
      if(joints->type!=cgltf_type_vec4 || joints->normalized ||
         !(joints->component_type==cgltf_component_type_r_8u || joints->component_type==cgltf_component_type_r_16u))
        reject("JOINTS_0 must use non-normalized UNSIGNED_BYTE or UNSIGNED_SHORT VEC4");
      if(weights->type!=cgltf_type_vec4 ||
         !((weights->component_type==cgltf_component_type_r_32f && !weights->normalized) ||
           ((weights->component_type==cgltf_component_type_r_8u || weights->component_type==cgltf_component_type_r_16u) && weights->normalized)))
        reject("WEIGHTS_0 must use float or normalized unsigned VEC4");

      const size_t jointCount = head->skin.jointNames.size();
      const size_t base = head->skin.vertices.size();
      head->skin.vertices.resize(base+vertexCount);
      for(size_t i=0; i<vertexCount; ++i) {
        cgltf_uint jv[4] = {};
        cgltf_float wv[4] = {};
        if(!cgltf_accessor_read_uint(joints,i,jv,4) || !cgltf_accessor_read_float(weights,i,wv,4))
          reject("cannot read JOINTS_0 or WEIGHTS_0");
        std::array<std::pair<float,uint16_t>,4> pairs;
        float sum = 0.f;
        for(size_t k=0; k<4; ++k) {
          if(!std::isfinite(wv[k]) || wv[k]<0.f)
            reject("invalid negative or non-finite skin weight");
          if(wv[k]>1e-6f) {
            if(jv[k]>=jointCount)
              reject("JOINTS_0 index out of range");
            pairs[k] = {wv[k], uint16_t(jv[k])};
            sum += wv[k];
            } else {
            pairs[k] = {0.f, 0u};
            }
          }
        if(sum<=1e-6f)
          continue;
        std::sort(pairs.begin(),pairs.end(),[](const auto& a, const auto& b) { return a.first>b.first; });
        auto& inf = head->skin.vertices[base+i];
        for(size_t k=0; k<4; ++k) {
          inf.joints[k]  = pairs[k].second;
          inf.weights[k] = pairs[k].first/sum;
          }
        }
      }

    void addTargets(const cgltf_primitive& primitive, const Transform& transform,
                    const std::vector<std::string>& names, size_t base, const cgltf_accessor& normals) {
      if(primitive.targets_count!=names.size())
        reject("targetNames count must match each primitive's morph targets");
      for(size_t t=0; t<primitive.targets_count; ++t) {
        cgltf_primitive attributes={};
        attributes.attributes=primitive.targets[t].attributes;
        attributes.attributes_count=primitive.targets[t].attributes_count;
        const auto* dp=attribute(attributes,cgltf_attribute_type_position);
        const auto* dn=attribute(attributes,cgltf_attribute_type_normal);
        requireVector(dp,cgltf_type_vec3,"morph POSITION");
        requireVector(dn,cgltf_type_vec3,"morph NORMAL");
        if(dp->count!=normals.count || dn->count!=normals.count)
          reject("morph attribute counts do not match base vertices");
        std::vector<float> pos(dp->count*3), norm(dn->count*3);
        if(cgltf_accessor_unpack_floats(dp,pos.data(),pos.size())!=pos.size() ||
           cgltf_accessor_unpack_floats(dn,norm.data(),norm.size())!=norm.size())
          reject("cannot unpack morph POSITION or NORMAL");
        auto it=std::find_if(head->targets.begin(),head->targets.end(),[&](const auto& v) { return v.name==names[t]; });
        if(it==head->targets.end()) {
          head->targets.push_back({names[t],{}});
          it=head->targets.end()-1;
          }
        for(size_t i=0; i<dp->count; ++i) {
          float n[3];
          if(!cgltf_accessor_read_float(&normals,i,n,3))
            reject("cannot read base NORMAL");
          const auto p=transform.delta(pos.data()+i*3);
          // Linear inverse transpose, scaled like the neutral normal. Normalize
          // only after all active targets have been mixed, preserving additivity.
          const auto d=transform.delta(norm.data()+i*3,n);
          if(std::hypot(p.x,p.y,p.z)<1e-6f && std::hypot(d.x,d.y,d.z)<1e-6f)
            continue;
          it->vertices.push_back({uint32_t(base+i),p,d});
          }
        }
      }
  };

std::vector<GltfMeshNode> convertScene(const cgltf_data& data, bool splitNodes, GltfHeadMesh* head, bool readColors) {
  Converter converter(head,readColors);
  std::vector<GltfMeshNode> meshes;
  std::vector<const cgltf_node*> pending;
  std::vector<bool> visited(data.nodes_count,false);
  for(size_t i=0; i<data.scene->nodes_count; ++i)
    pending.push_back(data.scene->nodes[i]);
  while(!pending.empty()) {
    const auto* node = pending.back();
    pending.pop_back();
    const size_t index = size_t(node-data.nodes);
    if(visited[index])
      reject("a scene node is referenced more than once");
    visited[index] = true;
    if(splitNodes && node->mesh!=nullptr) {
      Converter part(nullptr,readColors);
      part.addNode(*node);
      part.finish();
      meshes.push_back({node->name==nullptr ? "" : decodedString(node->name),std::move(part.mesh)});
      }
    else if(!splitNodes)
      converter.addNode(*node);
    for(size_t i=0; i<node->children_count; ++i)
      pending.push_back(node->children[i]);
    }
  if(!splitNodes) {
    converter.finish();
    meshes.push_back({{},std::move(converter.mesh)});
    }
  if(meshes.empty())
    reject("default scene contains no mesh triangles");
  return meshes;
  }

std::vector<GltfMeshNode> loadScene(const std::filesystem::path& path, std::vector<uint8_t>* source, bool splitNodes,
                                    GltfHeadMesh* head = nullptr, std::string* colorWarning = nullptr) {
  auto bytes = readGlb(path);
  cgltf_options options = {};
  options.type = cgltf_file_type_glb;
  cgltf_data* parsed = nullptr;
  const auto result = cgltf_parse(&options,bytes.data(),bytes.size(),&parsed);
  if(result!=cgltf_result_success)
    reject(std::string("parse failed: ")+resultName(result));
  const std::unique_ptr<cgltf_data,decltype(&cgltf_free)> data(parsed,cgltf_free);
  validateSubset(*data,head!=nullptr);
  if(head!=nullptr && data->skins_count==1) {
    head->skin.jointNames.reserve(data->skins[0].joints_count);
    for(size_t j=0; j<data->skins[0].joints_count; ++j)
      head->skin.jointNames.push_back(decodedString(data->skins[0].joints[j]->name));
    }
  if(colorWarning!=nullptr)
    colorWarning->clear();
  std::vector<GltfMeshNode> meshes;
  try {
    meshes = convertScene(*data,splitNodes,head,head==nullptr);
    }
  catch(const ColorError& error) {
    if(colorWarning==nullptr)
      throw;
    *colorWarning = error.what();
    // Retry only the conversion on the parsed scene, with no colour splits.
    meshes = convertScene(*data,splitNodes,nullptr,false);
    }
  if(source!=nullptr)
    *source = std::move(bytes);
  return meshes;
  }

}

asset::StaticMesh loadGltfMesh(const std::filesystem::path& path, std::vector<uint8_t>* source,
                               std::string* colorWarning) {
  auto meshes = loadScene(path,source,false,nullptr,colorWarning);
  return std::move(meshes.front().mesh);
  }

std::vector<GltfMeshNode> loadGltfMeshNodes(const std::filesystem::path& path, std::vector<uint8_t>* source,
                                             std::string* colorWarning) {
  return loadScene(path,source,true,nullptr,colorWarning);
  }

GltfHeadMesh loadGltfHeadMesh(const std::filesystem::path& path) {
  GltfHeadMesh head;
  auto meshes=loadScene(path,nullptr,false,&head);
  head.mesh=std::move(meshes.front().mesh);
  return head;
  }
