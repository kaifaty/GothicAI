#pragma once

// A part of mesh_gltf_test.cpp, included inside its unnamed namespace after `require`: the bytes of its GLB
// fixtures, and the cases of COLOR_0. An own GLB carries data for the vertex shader in its vertex colour (the
// tree's wind, reports/engine/2026-11-16-modern-trees): the four bytes must reach Resources::Vertex::color of the
// static mesh as they are, and a mesh without the attribute must keep the ones it had.

void word(std::vector<uint8_t>& bytes, uint32_t value) {
  for(size_t i=0;i<4;++i)
    bytes.push_back(uint8_t(value>>(i*8)));
  }

void real(std::vector<uint8_t>& bytes, float value) {
  uint32_t bits = 0;
  static_assert(sizeof(bits)==sizeof(value));
  std::memcpy(&bits,&value,sizeof(bits));
  word(bytes,bits);
  }

// R | G<<8 | B<<16 | A<<24: the first set of bytes, one colour a vertex; the second set, the same at each vertex;
// and what the float RGB (0.2, 0.4, 1) without alpha must become
constexpr uint32_t ColorFirst[3] = {0x281E140Au, 0x078000FFu, 0x04030201u};
constexpr uint32_t ColorSecond   = 0x06070809u;
constexpr uint32_t ColorReal     = 0xFFFF6633u;

// One triangle without indices. first: the accessor of COLOR_0 (2: bytes RGBA, 3: the second set of them,
// 4: float RGB), or 0 for none; second: the same for a second primitive of the same material, positions and normals
void colorGlbFile(const std::filesystem::path& path, unsigned first, unsigned second = 0, bool invalid = false) {
  std::vector<uint8_t> binary;
  for(float v:{1.f,2.f,3.f, 4.f,2.f,3.f, 1.f,6.f,3.f})
    real(binary,v);
  for(size_t i=0;i<3;++i)
    for(float v:{0.f,0.f,1.f})
      real(binary,v);
  for(uint32_t c:ColorFirst)
    word(binary,c);
  for(size_t i=0;i<3;++i)
    word(binary,ColorSecond);
  for(size_t i=0;i<3;++i)
    for(float v:{0.2f,0.4f,1.f})
      real(binary,v);

  auto primitive = [](unsigned color) {
    std::string p = R"({"attributes":{"POSITION":0,"NORMAL":1)";
    if(color!=0)
      p += ",\"COLOR_0\":"+std::to_string(color);
    return p + R"(},"material":0,"mode":4})";
    };
  std::string json = R"({"asset":{"version":"2.0"},"scene":0,"scenes":[{"nodes":[0]}],"nodes":[{"mesh":0}],)"
                     R"("buffers":[{"byteLength":132}],"bufferViews":[{"buffer":0,"byteOffset":0,"byteLength":36},)"
                     R"({"buffer":0,"byteOffset":36,"byteLength":36},{"buffer":0,"byteOffset":72,"byteLength":12},)"
                     R"({"buffer":0,"byteOffset":84,"byteLength":12},{"buffer":0,"byteOffset":96,"byteLength":36}],)"
                     R"("accessors":[{"bufferView":0,"componentType":5126,"count":3,"type":"VEC3","min":[1,2,3],"max":[4,6,3]},)"
                     R"({"bufferView":1,"componentType":5126,"count":3,"type":"VEC3"},)"
                     R"({"bufferView":2,"componentType":5121,"normalized":true,"count":3,"type":"VEC4"},)"
                     R"({"bufferView":3,"componentType":5121,"normalized":true,"count":3,"type":"VEC4"},)"
                     R"({"bufferView":4,"componentType":5126,"count":3,"type":"VEC3"}],)"
                     R"("materials":[{"name":"OWN_TEST_BARREL_WOOD","extras":{"group":"WOOD"}}],)"
                     R"("meshes":[{"primitives":[)";
  json += primitive(first);
  if(second!=0)
    json += ","+primitive(second);
  json += "]}]}";
  if(invalid)
    json.replace(json.find("true",json.find(R"("bufferView":3)")),4,"false");
  while(json.size()%4!=0)
    json.push_back(' ');
  std::vector<uint8_t> bytes;
  word(bytes,0x46546c67);
  word(bytes,2);
  word(bytes,uint32_t(12+8+json.size()+8+binary.size()));
  word(bytes,uint32_t(json.size()));
  word(bytes,0x4e4f534a);
  bytes.insert(bytes.end(),json.begin(),json.end());
  word(bytes,uint32_t(binary.size()));
  word(bytes,0x004e4942);
  bytes.insert(bytes.end(),binary.begin(),binary.end());
  std::ofstream out(path,std::ios::binary);
  out.write(reinterpret_cast<const char*>(bytes.data()),std::streamsize(bytes.size()));
  if(!out)
    throw std::runtime_error("unable to write GLB colour fixture");
  }

void packedColors(const asset::StaticMesh& mesh) {
  PackedMesh packed(mesh,PackedMesh::PK_Visual);
  for(const auto& wedge:mesh.sub_meshes.at(0).wedges) {
    const auto& at = mesh.positions.at(wedge.index);
    require(std::any_of(packed.indices.begin(),packed.indices.end(),[&](uint32_t index) {
      const auto& v = packed.vertices.at(index);
      return v.pos[0]==at.x && v.pos[1]==at.y && v.pos[2]==at.z && v.color==wedge.color;
      }),"each wedge must retain its colour on an indexed vertex");
    }
  }

void colorCases(const std::filesystem::path& path) {
  colorGlbFile(path,2);
  auto mesh = loadGltfMesh(path);
  require(mesh.hasVertexColors && mesh.sub_meshes.size()==1 && mesh.sub_meshes[0].wedges.size()==3,
          "a triangle with COLOR_0 must load with a colour for each wedge");
  for(size_t i=0;i<3;++i)
    require(mesh.sub_meshes[0].wedges[i].color==ColorFirst[i],"RGBA must start with red in the low byte");
  packedColors(mesh);

  colorGlbFile(path,4);
  mesh = loadGltfMesh(path);
  require(mesh.hasVertexColors,"float RGB must load");
  for(const auto& wedge:mesh.sub_meshes.at(0).wedges)
    require(wedge.color==ColorReal,"float RGB must become bytes without a gamma curve, with alpha one");

  colorGlbFile(path,0);
  mesh = loadGltfMesh(path);
  require(!mesh.hasVertexColors,"missing COLOR_0 must remain distinguishable from explicit white");
  for(const auto& wedge:mesh.sub_meshes.at(0).wedges)
    require(wedge.color==0xFFFFFFFFu,"uncoloured wedges must default to white");
  packedColors(mesh);

  colorGlbFile(path,2,2);
  mesh = loadGltfMesh(path);
  require(mesh.sub_meshes.at(0).wedges.size()==3,"identical streams must share wedges");

  colorGlbFile(path,2,3);
  mesh = loadGltfMesh(path);
  const auto& sub = mesh.sub_meshes.at(0);
  require(sub.wedges.size()==6 && sub.triangles.size()==2,"distinct colour streams must split wedges");
  for(size_t i=0;i<3;++i) {
    const auto& a = sub.wedges.at(sub.triangles[0].wedges[i]);
    const auto& b = sub.wedges.at(sub.triangles[1].wedges[i]);
    require(a.index==b.index && a.index<3 && a.color==ColorFirst[a.index] && b.color==ColorSecond,
            "each triangle must use its own colours at the same positions");
    }
  packedColors(mesh);

  colorGlbFile(path,2,3,true);
  bool rejected = false;
  try {
    loadGltfMesh(path);
    }
  catch(const std::runtime_error&) {
    rejected = true;
    }
  require(rejected,"unnormalized integer colours must be rejected by strict imports");
  std::string warning;
  mesh = loadGltfMesh(path,nullptr,&warning);
  require(!warning.empty() && !mesh.hasVertexColors,"visual fallback must report invalid colours");
  for(const auto& wedge:mesh.sub_meshes.at(0).wedges)
    require(wedge.color==0xFFFFFFFFu,"fallback must clear colours from earlier primitives too");
  }

void resourceColorCase(Tempest::Device& device, const std::filesystem::path& path) {
  const auto* proto = Resources::loadMesh("OWN_COLOR.3DS");
  require(proto!=nullptr && proto->attach.size()==1,"the own GLB must load as a ProtoMesh");
  const auto& attachment = proto->attach[0];
  std::vector<Resources::Vertex> vertices(attachment.vbo.size());
  std::vector<uint32_t> indices(attachment.ibo.size());
  require(!vertices.empty() && !indices.empty(),"the own GLB must upload indexed vertices");
  device.readBytes(attachment.vbo,vertices.data(),vertices.size()*sizeof(vertices[0]));
  device.readBytes(attachment.ibo,indices.data(),indices.size()*sizeof(indices[0]));

  const auto mesh = loadGltfMesh(path);
  const auto& wedges = mesh.sub_meshes.at(0).wedges;
  require(wedges.size()==std::size(ColorFirst),"the colour fixture must contain three wedges");
  for(size_t i=0;i<wedges.size();++i) {
    const auto& at = mesh.positions.at(wedges[i].index);
    require(std::any_of(indices.begin(),indices.end(),[&](uint32_t index) {
      const auto& v = vertices.at(index);
      return v.pos[0]==at.x && v.pos[1]==at.y && v.pos[2]==at.z && v.color==ColorFirst[i];
      }),"Resources::loadMesh must preserve COLOR_0 for each indexed vertex");
    }
  }
