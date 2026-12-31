// Offline experiment, compiled only by the reproduction recipe.
#include "quality.h"
#include "aclprobe.h"
#include "graphics/mesh/animation.h"
#include "modeldata.h"

#include <array>
#include <ctime>
#include <cstring>
#include <fstream>
#include <random>
#include <tuple>

namespace {
uint64_t cpu() {
  timespec t{};
  if(clock_gettime(CLOCK_THREAD_CPUTIME_ID,&t)!=0)
    throw std::runtime_error("Thread CPU clock unavailable");
  return uint64_t(t.tv_sec)*1000000000+t.tv_nsec;
  }

// Same scalar operations as ModelData::samplePosition / sampleRotation.
// The control below comes independently from the verified JCA1 block.
Sample unpack(const Clip& c,size_t i) {
  const auto& p=c.packed[i];
  constexpr float unit=(1.f/65535.f)*2.1f;
  Sample s;
  for(unsigned j=0;j<3;++j)
    s.position[j]=float(p.position[j])*c.scale+c.minimum;
  auto& q=s.rotation;
  q.x=(float(p.rotation[0])-32767)*unit;
  q.y=(float(p.rotation[1])-32767)*unit;
  q.z=(float(p.rotation[2])-32767)*unit;
  const float len=q.x*q.x+q.y*q.y+q.z*q.z;
  if(len>1.f) {
    const float inv=1.f/std::sqrt(len);
    q={0,q.x*inv,q.y*inv,q.z*inv};
    } else q.w=std::sqrt(1.f-len);
  return s;
  }

// Project skin from gltf_skin_test.cpp, centimetres. Keep its socket and
// static bones. Sample an authored cubic translation at a sparse 10 Hz.
Clip projectSkin() {
  Clip c;
  c.name="SKINNED_HERO";
  c.bones={"root","pelvis","spine_01","head","ZS_RIGHTHAND"};
  c.parent={-1,0,1,2,2};
  c.frames=c.period=11;
  c.fps=10;
  for(size_t f=0;f<c.frames;++f) {
    const float t=float(f)/10.f;
    const float a=0.4f*std::sin(6.2831853f*t);
    const asset::Quat rest{1,0,0,0};
    c.samples.push_back({{0,0,200*t*t*(3-2*t)},rest});
    c.samples.push_back({{0,90,0},rest});
    c.samples.push_back({{0,30,0},{std::cos(a),0,0,std::sin(a)}});
    c.samples.push_back({{0,40,0},rest});
    c.samples.push_back({{30,10,5},rest});
    }
  return c;
  }

// Both pose candidates retain the uncompressed JCA1 clock and root track.
// Compare that shared path once against a native preloaded animation.
void checkLogic(const Animation::Sequence& control,const Animation::Sequence& indexed,Clip& c) {
  std::vector<Animation::LogicEvent> a,b;
  control.logicEvents(a);
  indexed.logicEvents(b);
  auto fields=[](const auto& e) {
    return std::tie(e.kind,e.def,e.index,e.time,e.frame,e.item,e.slot[0],e.slot[1],e.delivered);
    };
  if(control.animCls!=indexed.animCls || a.size()!=b.size())
    throw std::runtime_error("Different sequence metadata in "+c.name);
  for(size_t i=0;i<a.size();++i)
    if(fields(a[i])!=fields(b[i])) throw std::runtime_error("Event mismatch in "+c.name);
  c.loop=indexed.animCls==Animation::Loop;
  c.period=c.loop ? indexed.data->loopFrames() : c.frames;
  const auto duration=uint64_t(std::ceil(1000.*c.period/c.fps));
  const uint64_t end=duration*(c.loop ? 100 : 1);
  for(uint64_t ms=0;ms<=end;++ms) {
    auto x=control.translateXZ(ms),y=indexed.translateXZ(ms);
    if(x.x!=y.x || x.y!=y.y || x.z!=y.z)
      throw std::runtime_error("Root displacement mismatch in "+c.name);
    }
  std::printf("logic %s events=%zu loop=%d period=%zu root_ms=%lu\n",
              c.name.c_str(),a.size(),int(c.loop),c.period,end);
  }

std::vector<Clip> load(const std::filesystem::path& models,const std::filesystem::path& file) {
  auto archive=ClipArchive::open(file,file.stem().string());
  const auto rig=ModelData::readHierarchy(models/"HUMANS.MDH.json");
  std::vector<Clip> clips;
  for(std::string name:{"HUMANS-S_WALKL","HUMANS-S_RUNL","HUMANS-T_RUNTURNL",
                        "HUMANS_1HST1-S_1HATTACK","HUMANS_1HST1-T_1HATTACKL",
                        "HUMANS_1HST1-T_1HPARADE_0","HUMANS-S_1HRUN","HUMANS-S_SIT","HUMANS-T_DANCE_01"}) {
    auto& c=clips.emplace_back();
    c.name=name;
    const auto* entry=archive->find(name+".MAN");
    auto native=ModelData::readAnimation(models/(name+".MAN.json"));
    if(!entry || entry->nodeIndex.empty() || native.node_indices!=entry->nodeIndex ||
       native.frame_count!=entry->frameCount || native.fps!=entry->fps ||
       entry->roots.size()!=entry->frameCount || entry->frameCount<2)
      throw std::runtime_error("Mismatched archive for "+name);
    c.samples=archive->read(*entry);
    if(c.samples!=native.samples) throw std::runtime_error("Stale archive for "+name);
    c.fps=entry->fps;
    c.frames=entry->frameCount;
    c.scale=native.sample_position_scale;
    c.minimum=native.sample_position_min;
    for(size_t frame=0;frame<c.frames;++frame)
      if(entry->roots[frame]!=c.samples[frame*entry->nodeIndex.size()].position)
        throw std::runtime_error("Mismatched root track in "+name);
    std::vector<int> tracks(rig.nodes.size(),-1);
    for(auto node:entry->nodeIndex) {
      const auto& bone=rig.nodes.at(node);
      const int parent=bone.parent_index<0 ? -1 : tracks.at(size_t(bone.parent_index));
      if((parent<0 && !c.bones.empty()) || tracks[node]!=-1)
        throw std::runtime_error("Unexpected hierarchy in "+name);
      tracks[node]=int(c.bones.size());
      c.bones.push_back(bone.name);
      c.parent.push_back(parent);
      }
    // Native v1 places six u16 codes per key before the u32 node indices.
    static_assert(sizeof(Packed)==12);
    c.packed.resize(c.samples.size());
    const auto size=c.packed.size()*sizeof(Packed);
    const auto bin=models/(name+".MAN.bin");
    if(std::filesystem::file_size(bin)!=size+c.count()*4 ||
       !std::ifstream(bin,std::ios::binary).read(reinterpret_cast<char*>(c.packed.data()),std::streamsize(size)))
      throw std::runtime_error("Expected a complete quantized16 block for "+name);
    for(size_t i=0;i<c.samples.size();++i)
      if(unpack(c,i)!=c.samples[i]) throw std::runtime_error("Compact key mismatch in "+name);

    const auto library=name.substr(0,name.find('-'));
    auto script=ModelData::readScript(models/(library+".MSB.json"));
    script.aliases.clear();
    auto other=script;
    Animation direct(script,library,std::vector{native});
    native.samples.clear();
    native.frame_count=entry->frameCount;
    native.fps=entry->fps;
    native.node_indices=entry->nodeIndex;
    Animation streamed(other,library,std::vector{native});
    const auto* control=direct.sequence(native.name);
    const auto* indexed=streamed.sequence(native.name);
    if(!control || !indexed) throw std::runtime_error("Sequence lookup failed for "+name);
    indexed->data->clip=entry;
    indexed->data->setupMoveTr();
    checkLogic(*control,*indexed,c);
    }
  clips.push_back(projectSkin());
  return clips;
  }

enum Mode { Raw, Compact, Acl };
constexpr const char* names[]={"float","compact","acl"};
struct Block {
  const Clip& c;
  std::unique_ptr<AclBlock> acl;
  float travelX,travelZ;
  explicit Block(const Clip& clip):c(clip),acl(std::make_unique<AclBlock>(c)) {
    const auto& start=c.samples[0].position;
    const auto& end=c.samples[(c.frames-1)*c.count()].position;
    travelX=end.x-start.x;
    travelZ=end.z-start.z;
    }
  };

struct Player {
  AclBlock::Context context;
  std::vector<Sample> scratch,pose,second;
  void init(size_t n) { scratch.resize(4*n); pose.resize(n); second.resize(n); }

  template<Mode mode>
  void sample(const Block& block,uint64_t ms,Sample* out,bool reverse=false,bool single=false) {
    const auto& c=block.c;
    const auto k=AnimSample::keys(ms,c.fps,c.period,c.loop,reverse);
    const bool smooth=AnimSample::sparse(c.fps,uint32_t(c.frames));
    const auto w=smooth ? AnimSample::Weights::make(k.t) : AnimSample::Weights{};
    const auto n=c.count(), first=single ? n/2 : 0, count=single ? 1 : n;
    // Remove logical XZ and keep the sparse visual offset, as in Pose.
    auto root=[&](const Sample* prev,const Sample& a,const Sample& b,const Sample* next) {
      auto& p=out[0].position;
      p.x=p.z=0;
      if(!smooth) return;
      auto shift=[&](asset::Vec3 v,int cycles) {
        v.x+=block.travelX*float(cycles);
        v.z+=block.travelZ*float(cycles);
        return v;
        };
      const auto p0=shift(prev ? prev->position : a.position,k.cycBefore);
      const auto p3=shift(next ? next->position : b.position,k.cycAfter);
      const auto offset=AnimSample::offLine(prev ? &p0 : nullptr,a.position,shift(b.position,k.cycB),
                                            next ? &p3 : nullptr,k.t);
      p.x=offset.x;
      p.z=offset.z;
      };
    if constexpr(mode==Compact) {
      if(!c.packed.empty()) {
        // Decode only the current bone's neighbours.
        for(size_t i=0;i<count;++i) {
          auto key=[&](size_t f) { return unpack(c,f*n+first+i); };
          const auto a=key(k.a),b=key(k.b);
          if(!smooth) {
            out[i]=mix(a,b,k.t);
            if(!single && i==0) root(nullptr,a,b,nullptr);
            }
          else {
            const auto before=k.hasBefore ? key(k.before) : a;
            const auto after=k.hasAfter ? key(k.after) : b;
            auto* p0=k.hasBefore ? &before : nullptr;
            auto* p3=k.hasAfter ? &after : nullptr;
            out[i]=AnimSample::mixWeighted(p0,a,b,p3,w);
            if(!single && i==0) root(p0,a,b,p3);
            }
          }
        return;
        }
      }
    auto read=[&](size_t frame,size_t slot) -> const Sample* {
      const auto offset=frame*n+first;
      if constexpr(mode!=Acl)
        return c.samples.data()+offset;
      auto* dest=scratch.data()+slot*count;
      if(single) block.acl->readOne(context,frame,first,*dest);
      else block.acl->read(context,frame,dest);
      return dest;
      };
    const auto* a=read(k.a,0);
    const auto* b=read(k.b,1);
    const auto* before=smooth && k.hasBefore ? read(k.before,2) : nullptr;
    const auto* after=smooth && k.hasAfter ? read(k.after,3) : nullptr;
    for(size_t i=0;i<count;++i)
      out[i]=smooth ? AnimSample::mixWeighted(before ? before+i : nullptr,a[i],b[i],after ? after+i : nullptr,w)
                    : mix(a[i],b[i],k.t);
    if(!single) root(before,*a,*b,after);
    }
  };

// Private comparison frames. Do not include extracted transforms in a package.
void capture(const std::vector<Block>& blocks,size_t maxBones) {
  Player p;
  p.init(maxBones);
  std::ofstream out;
  out.exceptions(std::ios::failbit|std::ios::badbit);
  out.open("frames.tsv");
  out.precision(9);
  for(size_t id:{0,4}) {
    const auto& b=blocks[id];
    for(unsigned ms=0;ms<960;ms+=40) {
      for(auto variant:{Raw,Compact,Acl}) {
        switch(variant) {
          case Raw: p.sample<Raw>(b,ms,p.pose.data()); break;
          case Compact: p.sample<Compact>(b,ms,p.pose.data()); break;
          case Acl: p.sample<Acl>(b,ms,p.pose.data()); break;
          }
        const auto model=Quality::hierarchy(b.c,p.pose.data());
        for(size_t i=0;i<model.size();++i) {
          out<<b.c.name<<'\t'<<ms<<'\t'<<names[variant]<<'\t'<<b.c.bones[i]<<'\t'<<b.c.parent[i];
          for(size_t axis=0;axis<3;++axis) out<<'\t'<<model[i][3][axis];
          out<<'\n';
          }
        }
      }
    }
  }

template<Mode mode>
void verify(const std::vector<Block>& blocks,size_t maxBones) {
  Quality quality;
  Player reference,candidate;
  reference.init(maxBones);
  candidate.init(maxBones);
  for(auto& block:blocks) {
    auto& c=block.c;
    if(c.fps!=block.acl->fps()) throw std::runtime_error("ACL key rate mismatch");
    for(bool reverse:{false,true}) {
      const auto end=uint64_t(std::ceil(c.frames*1000./c.fps));
      for(uint64_t ms=0;ms<=end+10;ms+=5) {
        reference.sample<Raw>(block,ms,reference.pose.data(),reverse);
        candidate.sample<mode>(block,ms,candidate.pose.data(),reverse);
        const auto k=AnimSample::keys(ms,c.fps,c.period,c.loop,reverse);
        quality.add(c,reference.pose.data(),candidate.pose.data(),k.cycB!=0);
        // Cross-check the selected-track decode against the full-pose path.
        candidate.sample<mode>(block,ms,candidate.second.data(),reverse,true);
        const auto i=c.count()/2;
        if(candidate.second[0]!=candidate.pose[i]) {
          const auto& a=candidate.second[0];
          const auto& b=candidate.pose[i];
          if(a.position!=b.position || std::abs(a.rotation.w*b.rotation.w+a.rotation.x*b.rotation.x+
               a.rotation.y*b.rotation.y+a.rotation.z*b.rotation.z)<0.999999f)
            throw std::runtime_error("Single-track decode differs in "+c.name);
          }
        }
      }
    }
  for(uint64_t ms=0;ms<1000;ms+=5) {
    reference.sample<Raw>(blocks[0],ms,reference.pose.data());
    candidate.sample<mode>(blocks[0],ms,candidate.pose.data());
    reference.sample<Raw>(blocks[1],ms+125,reference.second.data());
    candidate.sample<mode>(blocks[1],ms+125,candidate.second.data());
    for(auto* p:{&reference,&candidate})
      for(size_t j=0;j<blocks[0].c.count();++j)
        p->pose[j]=mix(p->pose[j],p->second[j],0.4f);
    quality.add(blocks[0].c,reference.pose.data(),candidate.pose.data(),false);
    }
  quality.report(names[mode]);
  }

enum Work { Sequential, Seek, Blend, One };
constexpr const char* workNames[]={"sequential","random","blend","single-bone"};
struct Query {
  size_t index;
  uint64_t ms;
  };

template<Mode mode>
uint64_t measure(const std::vector<Block>& blocks,Player* players,const Query* queries,size_t actors,Work work) {
  const auto start=cpu();
  for(size_t i=0;i<actors;++i) {
    auto& p=players[i];
    auto [index,ms]=queries[i];
    p.sample<mode>(blocks[index],ms,p.pose.data(),false,work==One);
    if(work==Blend) {
      // Walk and run have the same skeleton and track order.
      p.sample<mode>(blocks[1-index],ms+125,p.second.data());
      for(size_t j=0;j<blocks[index].c.count();++j)
        p.pose[j]=mix(p.pose[j],p.second[j],0.4f);
      }
    // Make the complete output visible to the compiler without timing a hash.
    asm volatile("" : : "r"(p.pose.data()) : "memory");
    }
  return cpu()-start;
  }

void bench(const std::vector<Block>& blocks,size_t maxBones,size_t actors,Work work) {
  constexpr size_t iterations=6000;
  std::vector<Player> players(actors);
  for(auto& player:players) player.init(maxBones);
  std::vector<Query> queries(actors);
  std::array<std::vector<uint64_t>,3> times;
  std::mt19937 random(3302);
  for(size_t step=0;step<iterations+300;++step) {
    for(size_t i=0;i<actors;++i) {
      auto index=(step/60+i)%blocks.size();
      if(work==Blend) index=(step/60+i)%2;
      if(work==Seek || work==One) index=random()%blocks.size();
      auto& b=blocks[index];
      const auto duration=uint64_t(b.c.period*1000./b.c.fps);
      queries[i]={index,((work==Seek || work==One) ? random() : step*16+i*23)%duration};
      }
    using Fn=decltype(&measure<Raw>);
    constexpr Fn dispatch[]={measure<Raw>,measure<Compact>,measure<Acl>};
    for(size_t j=0;j<3;++j) {
      const auto variant=(j+step)%3;
      auto elapsed=dispatch[variant](blocks,players.data(),queries.data(),actors,work);
      if(step>=300) times[variant].push_back(elapsed);
      }
    }
  for(size_t i=0;i<times.size();++i) {
    auto& t=times[i];
    std::sort(t.begin(),t.end());
    std::printf("cpu_ns %zu %s %s %lu %lu %lu\n",actors,workNames[work],names[i],
                t[iterations/2-1],t[iterations*95/100-1],t[iterations*99/100-1]);
    }
  }
}

int main(int argc,char** argv) {
  if(argc!=3) throw std::runtime_error("Pass the native model directory and JCA1 archive");
  auto clips=load(argv[1],argv[2]);
  size_t maxBones=0,raw=0,compact=0,acl=0,high=0;
  uint64_t buildNs=0,expandNs=0,copyNs=0;
  std::vector<Block> blocks;
  blocks.reserve(clips.size());
  for(auto& clip:clips) {
    maxBones=std::max(maxBones,clip.count());
    const size_t decoded=clip.samples.size()*sizeof(Sample);
    const size_t packed=clip.packed.empty() ? decoded : clip.packed.size()*sizeof(Packed)+2*sizeof(float);
    if(!clip.packed.empty()) {
      auto start=cpu();
      auto keys=clip.packed;
      copyNs+=cpu()-start;
      start=cpu();
      std::vector<Sample> samples(keys.size());
      for(size_t i=0;i<keys.size();++i) samples[i]=unpack(clip,i);
      expandNs+=cpu()-start;
      if(std::memcmp(keys.data(),clip.packed.data(),keys.size()*sizeof(Packed))!=0 || samples!=clip.samples) throw std::runtime_error("Preparation mismatch");
      }
    auto start=cpu();
    auto& b=blocks.emplace_back(clip);
    buildNs+=cpu()-start;
    raw+=decoded;
    compact+=packed;
    high=std::max(high,acl+b.acl->peak());
    acl+=b.acl->bytes();
    std::printf("bytes %s %zu %zu %zu acl_build_peak=%zu\n",clip.name.c_str(),decoded,packed,b.acl->bytes(),b.acl->peak());
    }
  std::printf("payload %zu %zu %zu acl_build_peak=%zu context=%zu scratch=%zu\n",
              raw,compact,acl,high,sizeof(AclBlock::Context),4*maxBones*sizeof(Sample));
  std::printf("prepare_ns expand=%lu copy=%lu acl=%lu\n",expandNs,copyNs,buildNs);
  if(blocks[0].c.bones!=blocks[1].c.bones || blocks[0].c.parent!=blocks[1].c.parent)
    throw std::runtime_error("Transition skeletons differ");
  capture(blocks,maxBones);
  verify<Compact>(blocks,maxBones);
  verify<Acl>(blocks,maxBones);
  for(size_t actors:{1,32})
    for(auto work:{Sequential,Seek,Blend,One})
      bench(blocks,maxBones,actors,work);
  }
