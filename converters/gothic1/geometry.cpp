#include "import.h"

#include <zenkit/MultiResolutionMesh.hh>
#include <zenkit/Stream.hh>
#include <zenkit/Texture.hh>
#include <zenkit/World.hh>

#include <algorithm>
#include <array>
#include <cmath>
#include <map>

namespace Gothic1 {
namespace {
using namespace zenkit;

std::unique_ptr<Read> open(const Vfs& files, const std::string& name) {
  const auto* node=files.find(name);
  require(node && node->type()==VfsNodeType::FILE,"missing geometry asset: "+name);
  return node->open_read();
  }

// Match the SDK static mesh convention. Mirror X for both points and normals.
void vector3(Writer& out, Vec3 p) {
  require(std::isfinite(p.x) && std::isfinite(p.y) && std::isfinite(p.z),"nonfinite geometry");
  out.StartArray(); out.Double(-p.x); out.Double(p.y); out.Double(p.z); out.EndArray();
  }

void material(Writer& out, const Vfs& files, const Material& surface) {
  const auto stem=std::filesystem::path(surface.texture).stem().string();
  require(!stem.empty(),"missing material texture");
  const auto name=upper(stem)+"-C.TEX";
  Texture texture;
  texture.load(open(files,name).get());
  require(texture.width() && texture.height(),"empty material texture: "+name);
  out.StartObject();
  out.Key("texture"); out.String(name.c_str());
  out.Key("width"); out.Uint(texture.width());
  out.Key("height"); out.Uint(texture.height());
  out.EndObject();
  }

void corner(Writer& out, size_t vertex, Vec3 normal, Vec2 uv) {
  require(std::isfinite(uv.x) && std::isfinite(uv.y),"nonfinite texture coordinates");
  out.StartObject();
  out.Key("vertex"); out.Uint64(vertex);
  out.Key("normal"); vector3(out,normal);
  out.Key("uv"); out.StartArray(); out.Double(uv.x); out.Double(uv.y); out.EndArray();
  out.EndObject();
  }

void item(Writer& out, const Vfs& files, const std::string& visual) {
  const auto source=upper(visual);
  require(source.ends_with(".3DS"),"expected a 3DS item visual");
  const auto name=source.substr(0,source.size()-4)+".MRM";
  MultiResolutionMesh mesh;
  mesh.load(open(files,name).get());
  require(!mesh.positions.empty() && !mesh.sub_meshes.empty(),"empty item mesh");
  out.StartObject();
  out.Key("source"); out.String(source.c_str());
  out.Key("mesh"); out.String(name.c_str());
  out.Key("materials"); out.StartArray();
  for(const auto& part:mesh.sub_meshes)
    material(out,files,part.mat);
  out.EndArray();
  out.Key("positions"); out.StartArray();
  for(auto p:mesh.positions)
    vector3(out,p);
  out.EndArray();
  out.Key("triangles"); out.StartArray();
  for(size_t i=0;i<mesh.sub_meshes.size();++i) {
    const auto& part=mesh.sub_meshes[i];
    require(!part.triangles.empty(),"empty item submesh");
    for(const auto& face:part.triangles) {
      out.StartObject();
      out.Key("material"); out.Uint64(i);
      out.Key("corners"); out.StartArray();
      for(auto index:face.wedges) {
        const auto& w=part.wedges.at(index);
        require(w.index<mesh.positions.size(),"item vertex out of range");
        corner(out,w.index,w.normal,w.texture);
        }
      out.EndArray(); out.EndObject();
      }
    }
  out.EndArray(); out.EndObject();
  }
}

std::array<float,3> geometry(zenkit::Vfs& vfs, const Resident& resident, Writer& out) {
  zenkit::World world;
  const auto version=world.load(open(vfs,"WORLD.ZEN").get());
  require(version==zenkit::GameVersion::GOTHIC_1 && world.way_net,"expected Gothic I world and waynet");
  const auto& net=*world.way_net;
  std::array<const zenkit::WayPoint*,2> camp{};
  require(resident.waypoints.size()==camp.size(),"expected two routine destinations");
  out.StartObject();
  out.Key("waypoints"); out.StartArray();
  for(size_t i=0;i<camp.size();++i) {
    const auto name=upper(resident.waypoints[i]);
    for(const auto& p:net.points)
      if(p && upper(p->name)==name) {
        require(!camp[i],"ambiguous routine destination");
        camp[i]=p.get();
        }
    require(camp[i],"missing routine destination");
    out.StartObject();
    out.Key("name"); out.String(name.c_str());
    out.Key("position"); vector3(out,camp[i]->position);
    out.EndObject();
    }
  out.EndArray();
  const zenkit::WayPoint* spawn=nullptr;
  for(const auto& p:net.points)
    if(p && upper(p->name)==upper(resident.spawn)) {
      require(!spawn,"ambiguous spawn waypoint");
      spawn=p.get();
      }
  require(spawn,"missing spawn waypoint");
  out.Key("spawn"); out.StartObject();
  out.Key("name"); out.String(upper(spawn->name).c_str());
  out.Key("position"); vector3(out,spawn->position);
  out.EndObject();
  const auto connected=std::any_of(net.edges.begin(),net.edges.end(),[&](const auto& edge) {
    auto a=edge.first.get(), b=edge.second.get();
    return (a==camp[0] && b==camp[1]) || (b==camp[0] && a==camp[1]);
    });
  require(camp[0]!=camp[1] && connected,"missing direct routine connection");
  out.Key("edge"); out.StartArray(); out.Uint(0); out.Uint(1); out.EndArray();

  // The #2903 sample uses a 5 m sphere at each destination, including vertical distance.
  const auto inCamp=[&](zenkit::Vec3 p) {
    for(const auto* point:camp) {
      const auto q=point->position;
      if(std::hypot(p.x-q.x,p.y-q.y,p.z-q.z)<=500)
        return true;
      }
    return false;
    };
  out.Key("vobs"); out.StartArray();
  auto nodes=world.world_vobs;
  for(size_t i=0;i<nodes.size();++i) {
    const auto node=nodes[i];
    require(node!=nullptr,"invalid world object");
    if(inCamp(node->position))
      vector3(out,node->position);
    nodes.insert(nodes.end(),node->children.begin(),node->children.end());
    }
  out.EndArray();

  const auto& mesh=world.world_mesh;
  const auto& faces=mesh.polygons;
  require(faces.vertex_indices.size()==3*faces.material_indices.size() &&
          faces.feature_indices.size()==faces.vertex_indices.size(),"invalid world triangle arrays");
  // Compact the selected vertices and materials in first-use order, retaining UV seams per corner.
  std::map<uint32_t,size_t> vertices, materials;
  std::vector<uint32_t> vertexIds, materialIds;
  out.Key("world"); out.StartObject();
  out.Key("triangles"); out.StartArray();
  for(size_t i=0;i<faces.material_indices.size();++i) {
    zenkit::Vec3 center{};
    for(size_t j=3*i;j<3*i+3;++j) {
      const auto v=mesh.vertices.at(faces.vertex_indices[j]);
      center.x+=v.x/3; center.y+=v.y/3; center.z+=v.z/3;
      }
    if(!inCamp(center))
      continue;
    const auto id=faces.material_indices[i];
    const auto [mat,added]=materials.emplace(id,materialIds.size());
    if(added)
      materialIds.push_back(id);
    out.StartObject();
    out.Key("material"); out.Uint64(mat->second);
    out.Key("corners"); out.StartArray();
    for(size_t j=3*i;j<3*i+3;++j) {
      const auto index=faces.vertex_indices[j];
      const auto [v,inserted]=vertices.emplace(index,vertexIds.size());
      if(inserted)
        vertexIds.push_back(index);
      const auto& feature=mesh.features.at(faces.feature_indices[j]);
      corner(out,v->second,feature.normal,feature.texture);
      }
    out.EndArray(); out.EndObject();
    }
  out.EndArray();
  require(!vertexIds.empty(),"no geometry near routine destinations");
  out.Key("positions"); out.StartArray();
  for(auto index:vertexIds)
    vector3(out,mesh.vertices[index]);
  out.EndArray();
  out.Key("materials"); out.StartArray();
  for(auto id:materialIds)
    material(out,vfs,mesh.materials.at(id));
  out.EndArray(); out.EndObject();
  out.Key("item"); item(out,vfs,resident.itemVisual);
  out.EndObject();
  return {-spawn->position.x,spawn->position.y,spawn->position.z};
  }
}
