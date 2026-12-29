#include "import.h"

#include <zenkit/ModelAnimation.hh>
#include <zenkit/ModelHierarchy.hh>

#include <cmath>
#include <set>

namespace Gothic1 {
void animation(zenkit::Vfs& vfs, const Resident& resident, Writer& out) {
  const auto visual=upper(resident.visual);
  require(visual=="HUMANS.MDS","unsupported Gothic I resident rig");
  const auto* mdh=vfs.find("HUMANS.MDH");
  const auto* man=vfs.find("HUMANS-S_RUN.MAN");
  require(mdh && man && mdh->type()==zenkit::VfsNodeType::FILE && man->type()==zenkit::VfsNodeType::FILE,
          "missing Gothic I human hierarchy or run clip");

  zenkit::ModelHierarchy rig;
  rig.load(mdh->open_read().get());
  size_t roots=0;
  for(const auto& node:rig.nodes) {
    require(!node.name.empty(),"unnamed Gothic I skeleton node");
    if(node.parent_index==-1)
      ++roots;
    int parent=node.parent_index;
    for(size_t depth=1;parent!=-1;++depth) {
      require(parent>=0 && size_t(parent)<rig.nodes.size() && depth<rig.nodes.size(),
              "invalid Gothic I skeleton parent chain");
      parent=rig.nodes[size_t(parent)].parent_index;
      }
    }
  require(roots==1,"expected one Gothic I skeleton root");

  zenkit::ModelAnimation clip;
  clip.load(man->open_read().get());
  require(clip.checksum==rig.checksum && clip.node_count>0 && clip.node_count==clip.node_indices.size() &&
          clip.frame_count>0 && clip.fps>0 && clip.samples.size()==size_t(clip.node_count)*clip.frame_count,
          "incompatible Gothic I run clip");
  std::set<uint32_t> tracks;
  for(auto index:clip.node_indices)
    require(index<rig.nodes.size() && tracks.insert(index).second,"invalid Gothic I run track");

  auto number=[&](float value) {
    require(std::isfinite(value),"nonfinite Gothic I animation component");
    out.Double(value);
    };
  auto position=[&](const zenkit::Vec3& p) {
    number(-p.x);
    number(p.y);
    number(p.z);
    };

  out.StartObject();
  out.Key("visual"); out.String(visual.c_str());
  out.Key("checksum"); out.Uint(rig.checksum);
  out.Key("root_translation");
  out.StartArray();
  position(rig.root_translation);
  out.EndArray();
  out.Key("nodes");
  out.StartArray();
  for(const auto& node:rig.nodes) {
    out.StartObject();
    out.Key("name"); out.String(node.name.c_str());
    out.Key("parent"); out.Int(node.parent_index);
    out.Key("transform");
    out.StartArray();
    // Reflect both the local and parent bases, keeping column-major layout.
    for(unsigned col=0;col<4;++col)
      for(unsigned row=0;row<4;++row) {
        const float value=node.transform[col][row];
        number((col==0)!=(row==0) ? -value : value);
        }
    out.EndArray();
    out.EndObject();
    }
  out.EndArray();
  out.Key("clip"); out.String("S_RUN");
  out.Key("fps"); number(clip.fps);
  out.Key("frames"); out.Uint(clip.frame_count);
  out.Key("tracks");
  out.StartArray();
  for(auto index:clip.node_indices)
    out.Uint(index);
  out.EndArray();
  out.Key("samples");
  out.StartArray();
  for(const auto& sample:clip.samples) {
    out.StartArray();
    position(sample.position);
    // MAN uses conjugated rotations. Conjugation plus the X reflection negates only qx.
    number(-sample.rotation.x);
    number(sample.rotation.y);
    number(sample.rotation.z);
    number(sample.rotation.w);
    out.EndArray();
    }
  out.EndArray();
  out.EndObject();
  }
}
