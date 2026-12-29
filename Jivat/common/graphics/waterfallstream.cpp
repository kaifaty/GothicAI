#include "waterfallstream.h"

#include <rapidjson/document.h>
#include <fstream>
#include <thread>
#include <algorithm>
#include <bit>
#include <cmath>
#include <cstdlib>
#include <exception>

#include "frameprofile.h"
#include "graphics/watermaterialswitch.h"
#include "physics/dynamicworld.h"
#include "resources.h"
#include "utils/workers.h"

namespace {
constexpr float dt = 1.f/120.f;
constexpr int spacing = 3;
constexpr size_t surfaceBudget=192u*1024u*1024u;
constexpr float foamLife = 3.2f;

Tempest::Vec3 ballistic(Tempest::Vec3 pos,Tempest::Vec3 velocity,float seconds) {
  pos+=velocity*seconds;
  pos.y-=.5f*981.f*seconds*seconds;
  return pos;
  }

void expand(Tempest::Vec3& lo,Tempest::Vec3& hi,Tempest::Vec3 p) {
  lo={std::min(lo.x,p.x),std::min(lo.y,p.y),std::min(lo.z,p.z)};
  hi={std::max(hi.x,p.x),std::max(hi.y,p.y),std::max(hi.z,p.z)};
  }

Tempest::Vec4 projectBounds(const Tempest::Matrix4x4& m,Tempest::Vec3 lo,Tempest::Vec3 hi) {
  Tempest::Vec4 box(1,1,-1,-1);
  int behind=0;
  unsigned outside=15;
  for(int i=0;i<8;++i) {
    Tempest::Vec4 c(i&1 ? hi.x : lo.x,i&2 ? hi.y : lo.y,i&4 ? hi.z : lo.z,1);
    m.project(c);
    outside&=(c.x < -c.w ? 1u : 0u) | (c.x > c.w ? 2u : 0u) |
             (c.y < -c.w ? 4u : 0u) | (c.y > c.w ? 8u : 0u);
    if(c.w<=0) {
      ++behind;
      continue;
      }
    box.x=std::min(box.x,c.x/c.w);
    box.y=std::min(box.y,c.y/c.w);
    box.z=std::max(box.z,c.x/c.w);
    box.w=std::max(box.w,c.y/c.w);
    }
  if(outside || behind==8)
    return {1,1,-1,-1};
  if(behind>0)
    return {-1,-1,1,1};
  return box;
  }

float noise(uint32_t n) {
  n ^= n>>16;
  n *= 0x7feb352du;
  n ^= n>>15;
  n *= 0x846ca68bu;
  return float(n>>8)*(1.f/16777216.f);
  }
}

struct WaterfallStream::Site {
  std::filesystem::path path;
  rapidjson::Document data;
  std::string order;
  uint32_t seed=0;
  };

void WaterfallStream::load(const std::filesystem::path& dir) {
  if(!WaterMaterial::enabled() || dir.empty())
    return;
  std::vector<Site> sites;
  auto read=[&](const std::filesystem::path& path,bool primary) {
    auto& site=sites.emplace_back();
    site.path=path;
    std::ifstream in(path,std::ios::binary);
    std::string text((std::istreambuf_iterator<char>(in)),{});
    auto& d=site.data;
    d.Parse(text.data(),text.size());
    if(!d.IsObject())
      throw std::runtime_error("Invalid waterfall stream data: "+path.string());
    if(d.HasMember("site_order") || d.HasMember("seed_base")) {
      if(!d.HasMember("site_order") || !d["site_order"].IsString() ||
         !d.HasMember("seed_base") || !d["seed_base"].IsUint())
        throw std::runtime_error("Invalid waterfall identity: "+path.string());
      site.order=d["site_order"].GetString();
      site.seed=d["seed_base"].GetUint();
      }
    else if(!primary) {
      // Unannotated secondary sites have no persistent ID. Use the descriptor.
      uint32_t id=2166136261u;
      for(char c:text)
        id=(id^static_cast<unsigned char>(c))*16777619u;
      site.order="legacy:"+std::to_string(id);
      site.seed=id%1000000u;
      }
    };
  const auto legacy=dir/"waterfall-streams.json";
  if(std::filesystem::exists(legacy))
    read(legacy,true);
  const auto extra=dir/"waterfall-streams.d";
  if(std::filesystem::is_directory(extra))
    for(const auto& f:std::filesystem::directory_iterator(extra))
      if(f.path().extension()==".json")
        read(f.path(),false);
  std::sort(sites.begin(),sites.end(),[](auto& a,auto& b){return a.order<b.order;});
  for(const auto& site:sites)
    loadSite(site);

  const char* preload=std::getenv("JIVAT_WATER_PRELOAD");
  streamOnly=preload && std::string_view(preload)=="0";
  if(Resources::isHeadless())
    return;
  if(Resources::hasGraphicsDevice() && !pools.empty() &&
     std::all_of(pools.begin(),pools.end(),[](auto& p){return !p.branches.empty();})) {
    const auto* mode=std::getenv("JIVAT_WATER_GPU");
    if(!mode || std::string_view(mode)!="0")
      uploadProfiles();
    }
  // One sparse loop per site. Key frames also serve the full-rate path.
  size_t remaining=surfaceBudget;
  retainSurfaces=!streamOnly;
  for(auto& pool:pools) {
    if(pool.mesh.empty())
      continue;
    // Keep lazy loading. A return trip need not upload the same loop twice
    // when every site fits within the existing shared budget.
    for(const auto& frame:pool.mesh) {
      if(frame.bytes()>remaining) {
        retainSurfaces=false;
        break;
        }
      remaining-=frame.bytes();
      }
    pool.previewStride=std::min<size_t>(5,std::max<size_t>(1,pool.frames/2));
    pool.resident.resize(pool.frames);
    for(size_t i=0;i<pool.frames;i+=pool.previewStride) {
      const auto bytes=pool.mesh[i].bytes();
      if(bytes>surfaceBudget-residentBytes)
        throw std::runtime_error("Waterfall previews exceed geometry budget");
      pool.request(i,1,true);
      if(Resources::hasGraphicsDevice()) {
        pool.upload(i,pool.ready.frames.front(),true);
        residentBytes+=bytes;
        }
      }
    pool.ready={};
    }
  Tempest::Log::i("waterfall preview bytes: ",residentBytes);
  }

void WaterfallStream::loadSite(const Site& site) {
  const auto& path=site.path;
  const auto& d=site.data;
  auto require = [&](bool ok) {
    if(!ok)
      throw std::runtime_error("Invalid waterfall stream data: "+path.string());
    };
  auto number = [&](const rapidjson::Value& n) {
    require(n.IsNumber() && std::isfinite(n.GetFloat()));
    return n.GetFloat();
    };
  require(d.IsObject() && d.HasMember("format") && d["format"].IsInt() && (d["format"].GetInt()==1 || d["format"].GetInt()==2) &&
          d.HasMember("fps") && d.HasMember("streams") && d["streams"].IsArray() && !d["streams"].Empty());
  const bool branched=d["format"].GetInt()==2;
  require(!branched || d.HasMember("frames"));
  auto& pool=pools.emplace_back();
  pool.seedBase=site.seed;
  pool.firstLane=lanes.size();
  pool.fps=number(d["fps"]);
  require(pool.fps>0 && pool.fps<=240);
  const auto firstLane=lanes.size();
  size_t offset=0;
  if(d.HasMember("pool")) {
    const auto& b=d["pool"];
    require(b.IsArray() && b.Size()==4);
    pool.center={number(b[0]),number(b[1]),number(b[2])};
    pool.cell=number(b[3]);
    require(pool.cell>=10 && pool.cell<=150 && d.HasMember("mask") && d["mask"].IsString() &&
            d["mask"].GetStringLength()==pool.mask.size());
    for(int j=0;j<Pool::N;++j)
      for(int k=0;k<Pool::N;++k) {
        const int i=j*Pool::N+k;
        const char wet=d["mask"].GetString()[i];
        require(wet=='0' || wet=='1');
        const int edge=std::min({j,k,Pool::N-1-j,Pool::N-1-k});
        pool.mask[size_t(i)]=wet=='1' ? std::min(1.f,float(edge)/4.f) : 0.f;
        }
    }
  for(auto& source:d["streams"].GetArray()) {
    require(source.IsObject() && source.HasMember("lanes") && source["lanes"].IsArray() && !source["lanes"].Empty() &&
            source.HasMember("hits") && source["hits"].IsArray() && !source["hits"].Empty());
    require(!branched || source["lanes"].Size()<=24);
    hits.emplace_back();
    for(auto& h:source["hits"].GetArray()) {
      require(h.IsArray() && h.Size()==3 && (branched ? number(h[2])>=0 : number(h[2])>0));
      hits.back().emplace_back(number(h[0]),number(h[1]),number(h[2]));
      }
    for(auto& lane:source["lanes"].GetArray()) {
      require(lane.IsArray() && lane.Size()>=2);
      lanes.push_back({{},hits.size()-1,pools.size()-1,offset});
      offset+=lane.Size();
      auto& curve = lanes.back().path;
      for(auto& s:lane.GetArray()) {
        require(s.IsArray() && s.Size()==6);
        Section row{number(s[0]),{number(s[1]),number(s[2]),number(s[3])},number(s[4]),number(s[5])};
        require(row.speed>0 && row.radius>0 && row.t<30 &&
                (curve.empty() ? row.t==0 : row.t>curve.back().t && row.p.y<curve.back().p.y));
        curve.push_back(row);
        }
      duration = std::max(duration,curve.back().t);
      for(const auto& section:curve)
        pool.reach=std::max(pool.reach,(section.p-pool.center).length()+section.radius);
      }
    }
  if(d.HasMember("frames")) {
    require(d["frames"].IsUint() && d["frames"].GetUint()>=2 && pool.cell>0);
    pool.frames=d["frames"].GetUint();
    auto bin=path;
    bin.replace_extension(".flow");
    const size_t size=pool.frames*offset;
    auto read = [&](auto& values) {
      const size_t bytes = size*sizeof(values.front());
      require(size<=16000000 && std::filesystem::exists(bin) && std::filesystem::file_size(bin)==bytes);
      values.resize(size);
      std::ifstream data(bin,std::ios::binary);
      require(bool(data.read(reinterpret_cast<char*>(values.data()),std::streamsize(bytes))));
      };
    if(branched) {
      static_assert(sizeof(Branch)==10*sizeof(float));
      read(pool.branches);
      for(const auto& v:pool.branches)
        require(std::isfinite(v.dx+v.dz+v.angle+v.vx+v.vy+v.vz) && v.flux>=0 && v.flux<=100 &&
                v.air>=0 && v.air<=1 && v.major<=200 && v.minor<=v.major &&
                (v.flux==0 || (v.minor>0 && v.vy<0)));
      } else {
      read(pool.profiles);
      for(const auto& v:pool.profiles)
        require(std::isfinite(v.dx) && std::isfinite(v.dz) && v.radius>0 && v.radius<=200 && v.air>=0 && v.air<=1);
      }
    }
  if(d.HasMember("surface")) {
    static_assert(sizeof(SurfaceVertex)==12);
    const auto& frames=d["surface"];
    require(branched && pool.cell>0 && frames.IsArray() && frames.Size()==pool.frames);
    auto bin=path;
    bin.replace_extension(".surface");
    require(std::filesystem::is_regular_file(bin) && std::filesystem::file_size(bin)<=512u*1024u*1024u);
    pool.surfacePath=bin;
    size_t cursor=0;
    pool.firstLane=firstLane;
    pool.laneCount=lanes.size()-firstLane;
    if(d.HasMember("spill_velocity")) {
      const auto& v=d["spill_velocity"];
      require(v.IsArray() && v.Size()==2);
      const Vec velocity(number(v[0]),0.f,number(v[1]));
      const float speed2=velocity.quadLength();
      require(speed2>0.f && std::isfinite(speed2));
      pool.spillTime=velocity*(1.f/speed2);
      } else {
      // Older bakes clamp all upstream vertices to zero flight time.
      // Recover a common horizontal travel rate from the recorded paths.
      Vec displacement = {};
      float durationSum=0;
      for(size_t i=firstLane;i<lanes.size();++i) {
        const auto& path=lanes[i].path;
        displacement+=path.back().p-path.front().p;
        durationSum+=path.back().t;
        }
      displacement.y=0;
      const auto velocity=displacement*(1.f/durationSum);
      if(velocity.quadLength()>1.f)
        pool.spillTime=velocity*(1.f/velocity.quadLength());
      }
    for(auto& record:frames.GetArray()) {
      require(record.IsArray() && record.Size()==2 && record[0].IsUint() && record[1].IsUint());
      const size_t nv=record[0].GetUint(), nt=record[1].GetUint();
      require(nv>=3 && nv<=65535 && nt>0 && nt<=150000);
      pool.mesh.push_back({cursor,nv,3*nt});
      cursor+=nv*sizeof(SurfaceVertex)+3*nt*sizeof(uint16_t);
      require(cursor<=512u*1024u*1024u);
      }
    require(cursor==std::filesystem::file_size(bin));
    }
  if(d.HasMember("spray")) {
    require(pool.frames>0 && d["spray"].IsUint() && d["spray"].GetUint()>0);
    const size_t size=pool.frames*d["spray"].GetUint();
    auto bin=path;
    bin.replace_extension(".spray");
    require(size<=4000000 && std::filesystem::exists(bin) &&
            std::filesystem::file_size(bin)==size*sizeof(Pool::Spray));
    pool.spray.resize(size);
    std::ifstream data(bin,std::ios::binary);
    require(bool(data.read(reinterpret_cast<char*>(pool.spray.data()),std::streamsize(size*sizeof(Pool::Spray)))));
    for(const auto& v:pool.spray)
      require(std::isfinite(v.x+v.y+v.z+v.life+v.vx+v.vy+v.vz+v.kind) && v.life>=0);
    }
  for(size_t i=firstLane;i<lanes.size();++i)
    buildFlight(i);
  Tempest::Log::i("waterfall streams: ",path.filename().string(),", ",lanes.size()-firstLane," lanes, ",pool.frames," frames");
  }

void WaterfallStream::Pool::request(size_t index,size_t amount,bool immediate) {
  auto reader=[&](size_t start,size_t count) {
    auto begin=mesh.data()+start;
    std::vector<SurfaceRecord> records(begin,begin+std::min(count,mesh.size()-start));
    return [start,immediate,records=std::move(records),path=surfacePath,origin=center,lanes=laneCount]() {
      using Clock=std::chrono::steady_clock;
      const bool timed=FrameProfile::enabled();
      auto startRead=timed ? Clock::now() : Clock::time_point{};
      if(!immediate && timed && std::getenv("JIVAT_WATER_DELAY_READ"))
        std::this_thread::sleep_for(std::chrono::milliseconds(250));
      std::ifstream file(path,std::ios::binary);
      size_t phase=start;
      auto check=[&](bool ok) {
        if(!ok)
          throw std::runtime_error("Invalid waterfall surface: "+path.string()+" at phase "+std::to_string(phase));
        };
      file.seekg(std::streamoff(records.front().offset));
      Page page;
      page.first=start;
      page.frames.reserve(records.size());
      for(auto& record:records) {
        auto& frame=page.frames.emplace_back();
        auto read=[&](auto& dst,size_t count) {
          dst.resize(count);
          check(bool(file.read(reinterpret_cast<char*>(dst.data()),std::streamsize(count*sizeof(dst.front())))));
          };
        read(frame.vertices,record.vertices);
        read(frame.indices,record.indices);
        auto checked=timed ? Clock::now() : Clock::time_point{};
        if(timed)
          page.readNs+=uint64_t(std::chrono::duration_cast<std::chrono::nanoseconds>(checked-startRead).count());
        const auto& v0=frame.vertices.front();
        frame.lo=frame.hi=origin+Vec(v0.x,v0.y,v0.z);
        for(const auto& v:frame.vertices) {
          check(v.lane<lanes);
          expand(frame.lo,frame.hi,origin+Vec(v.x,v.y,v.z));
          }
        for(auto i:frame.indices)
          check(i<record.vertices);
        ++phase;
        if(timed) {
          startRead=Clock::now();
          page.checkNs+=uint64_t(std::chrono::duration_cast<std::chrono::nanoseconds>(startRead-checked).count());
          }
        }
      return page;
      };
    };
  if(immediate)
    ready=reader(index,amount)();
  else
    pending=std::async(std::launch::async,reader(index,amount));
  }

void WaterfallStream::Pool::upload(size_t index,const SurfaceFrame& src,bool deviceLocal) {
  auto& g=resident[index];
  if(deviceLocal) {
    g.vertices=Resources::device().vbo(src.vertices);
    g.indices=Resources::device().ibo(src.indices);
    } else {
    constexpr auto heap=Tempest::BufferHeap::Upload;
    g.vertices=Resources::device().vbo<SurfaceVertex>(heap,src.vertices.data(),src.vertices.size());
    g.indices=Resources::device().ibo<uint16_t>(heap,src.indices.data(),src.indices.size());
    }
  g.index=index;
  g.count=src.indices.size();
  g.lo=src.lo;
  g.hi=src.hi;
  }

// Damped shallow waves in centimetres. Each cell carries displacement and
// vertical velocity. Shore cells have zero normal flux, the outer rim absorbs.
float WaterfallStream::Pool::sample(Vec p,const std::array<float,N*N>& data) const {
  if(cell<=0)
    return 0;
  const float x=(p.x-center.x)/cell+N/2, z=(p.z-center.z)/cell+N/2;
  if(!(x>=0 && z>=0 && x<N-1 && z<N-1))
    return 0;
  const int i=int(z)*N+int(x);
  const float u=x-std::floor(x), v=z-std::floor(z);
  return ((1-u)*data[size_t(i)]+u*data[size_t(i+1)])*(1-v)+((1-u)*data[size_t(i+N)]+u*data[size_t(i+N+1)])*v;
  }

void WaterfallStream::Pool::excite(Vec p,float impulse) {
  if(cell<=0)
    return;
  const float x=(p.x-center.x)/cell+N/2, z=(p.z-center.z)/cell+N/2;
  if(!(x>=2 && z>=2 && x<N-3 && z<N-3))
    return;
  // Displace the centre and return its volume to the neighbours.
  for(int j=int(z);j<=int(z)+1;++j)
    for(int k=int(x);k<=int(x)+1;++k) {
      const int i=j*N+k;
      const float push=impulse*(1-std::abs(x-float(k)))*(1-std::abs(z-float(j)))*mask[size_t(i)];
      for(int d:{-N,N,-1,1}) {
        const float part=.25f*push*mask[size_t(i+d)];
        speed[size_t(i)]-=part;
        speed[size_t(i+d)]+=part;
        }
      }
  }

void WaterfallStream::Pool::propagate(float seconds) {
  if(cell<=0)
    return;
  const float c=360.f/cell;
  const float k=c*c*seconds;
  for(size_t j=1;j<N-1;++j)
    for(size_t i=j*N+1;i<(j+1)*N-1;++i) {
      // Keep the summation order, with independent cells for SIMD.
      float lap=0;
      lap+=mask[i-N]*(surface[i-N]-surface[i]);
      lap+=mask[i+N]*(surface[i+N]-surface[i]);
      lap+=mask[i-1]*(surface[i-1]-surface[i]);
      lap+=mask[i+1]*(surface[i+1]-surface[i]);
      const float v=(speed[i]+k*lap)*(.992f*mask[i]);
      speed[i]=mask[i]==0 ? speed[i] : std::clamp(v,-240.f,240.f);
      }
  for(int i=N;i<N*(N-1);++i)
    surface[size_t(i)]=std::clamp((surface[size_t(i)]+seconds*speed[size_t(i)])*mask[size_t(i)],-30.f,30.f);
  }

bool WaterfallStream::nearPool(Vec p) const {
  for(const auto& b:pools)
    if(std::abs(p.y-b.center.y)<180.f && b.sample(p,b.mask)>.01f)
      return true;
  return false;
  }

float WaterfallStream::height(Vec p) const {
  for(const auto& b:pools)
    if(std::abs(p.y-b.center.y)<15.f && b.sample(p,b.mask)>0)
      return b.sample(p,b.surface);
  return 0;
  }

WaterfallStream::Vec WaterfallStream::velocity(Vec p) const {
  for(const auto& b:pools) {
    const float dy=p.y-b.center.y;
    if(dy>130.f || dy< -300.f || b.sample(p,b.mask)<=0)
      continue;
    const Vec x(b.cell,0,0), z(0,0,b.cell);
    const float k=1.8f/b.cell;
    const float fade=std::clamp(1.f+dy/300.f,0.f,1.f);
    return Vec((b.sample(p-x,b.surface)-b.sample(p+x,b.surface))*k,
               b.sample(p,b.speed)*.01f,
               (b.sample(p-z,b.surface)-b.sample(p+z,b.surface))*k)*fade;
    }
  return {};
  }

void WaterfallStream::beginContacts() {
  bodies.swap(previous);
  bodies.clear();
  }

void WaterfallStream::obstacle(uint64_t id, Vec center, Vec halfSize, Vec velocity, bool actor) {
  for(const auto& l:lanes) {
    if((center-l.path.back().p).quadLength()<4000.f*4000.f) {
      bodies.push_back({center,halfSize,velocity,id,actor});
      break;
      }
    }
  }

void WaterfallStream::buildFlight(size_t i) {
  auto& f=flights.emplace_back();
  const auto& lane=lanes[i];
  const auto& pool=pools[lane.pool];
  if(pool.branches.empty())
    return;

  f.lo=f.hi=lane.path.front().p;
  float offset=0;
  for(size_t j=0;j<lane.path.size();++j) {
    expand(f.lo,f.hi,lane.path[j].p);
    for(size_t k=0;k<pool.frames;++k) {
      const auto& b=pool.branches[(lane.offset+j)*pool.frames+k];
      f.continuous &= b.major>0;
      offset=std::max({offset,std::abs(b.dx),std::abs(b.dz)});
      f.radius=std::max(f.radius,b.major);
      f.motion=std::max({f.motion,std::abs(b.vx),std::abs(b.vy),std::abs(b.vz)});
      }
    }
  // Both interpolations stay inside the endpoint extrema. Allow a full
  // radius for the lateral displacement and a centimetre for rounding.
  const Vec pad(offset+f.radius+1.f,1.f,offset+f.radius+1.f);
  f.lo-=pad;
  f.hi+=pad;
  f.radius+=1.f;
  f.motion=f.motion*dt+1.f;

  const auto key=pool.seedBase+uint32_t(i-pool.firstLane);
  const auto& end=lane.path.back();
  size_t section=1;
  // Use the same float additions as a continuously stepped packet.
  for(float age=dt*noise(key*317u);age<end.t;age+=dt) {
    while(section+1<lane.path.size() && lane.path[section].t<age)
      ++section;
    const auto& a=lane.path[section-1];
    const auto& b=lane.path[section];
    const float u=std::clamp((age-a.t)/(b.t-a.t),0.f,1.f);
    const float y=a.p.y+(b.p.y-a.p.y)*u;
    if(y<=end.p.y+32.f)
      break;
    f.clock.push_back({age,y,section});
    }
  if(f.clock.size()>1)
    f.ring.resize(1+(f.clock.size()-1)/spacing);
  }

void WaterfallStream::locate(Packet& p,const Flight& f,int64_t now) const {
  const auto& at=f.clock[size_t(now-p.born+1)];
  p.age=at.age;
  p.section=at.section;
  follow(p);
  }

void WaterfallStream::enqueue(Packet p,int64_t born,int64_t now) {
  p.order=++nextOrder;
  p.born=born;
  auto& f=flights[p.lane];
  if(f.ring.empty() || size_t(now-born+1)>=f.clock.size()) {
    follow(p);
    packets.push_back(p);
    return;
    }
  p.deferred=true;
  f.ring[(f.first+f.count)%f.ring.size()]=p;
  ++f.count;
  }

void WaterfallStream::activate() {
  const size_t existing=packets.size();
  for(auto& f:flights) {
    if(f.count==0)
      continue;
    // The oldest slot reaches the possible wave surface first. Earlier
    // contacts leave empty slots until their ordinary arrival time.
    auto& head=f.ring[f.first];
    if(size_t(stepId-head.born+1)>=f.clock.size()) {
      if(head.order!=0) {
        locate(head,f,stepId-1);
        head.deferred=false;
        packets.push_back(head);
        }
      f.first=(f.first+1)%f.ring.size();
      --f.count;
      }
    for(const auto& b:bodies) {
      if(f.count==0 || b.p.x+b.size.x+f.radius<f.lo.x || b.p.x-b.size.x-f.radius>f.hi.x ||
         b.p.z+b.size.z+f.radius<f.lo.z || b.p.z-b.size.z-f.radius>f.hi.z ||
         b.p.y+b.size.y+f.radius<f.lo.y || b.p.y-b.size.y-f.radius>f.hi.y)
        continue;
      for(size_t n=0;n<f.count;++n) {
        auto& p=f.ring[(f.first+n)%f.ring.size()];
        const auto& at=f.clock[size_t(stepId-p.born+1)];
        if(p.order==0 || std::abs(at.y-b.p.y)>b.size.y+f.radius)
          continue;
        // A possible hit joins the original body loop before this step.
        // Keep the exact old position for the final partial crossing.
        locate(p,f,stepId-1);
        p.deferred=false;
        packets.push_back(p);
        p.order=0;
        }
      }
    }
  if(existing!=packets.size()) {
    auto byOrder=[](const Packet& a,const Packet& b){return a.order<b.order;};
    std::sort(packets.begin()+std::ptrdiff_t(existing),packets.end(),byOrder);
    std::inplace_merge(packets.begin(),packets.begin()+std::ptrdiff_t(existing),packets.end(),byOrder);
    }
  }

void WaterfallStream::collectVisible(Vec camera,const Tempest::Matrix4x4* view) {
  visible.clear();
  uint64_t first=nextOrder;
  for(auto& f:flights) {
    if(f.count==0)
      continue;
    const auto& pool=pools[lanes[f.ring[f.first].lane].pool];
    const float range=(pool.mesh.empty() || !f.continuous ? 18000.f : 6000.f)+f.motion;
    if(camera.x<f.lo.x-range || camera.x>f.hi.x+range || camera.z<f.lo.z-range ||
       camera.z>f.hi.z+range || camera.y<f.lo.y-range || camera.y>f.hi.y+range)
      continue;
    if(view && f.continuous) {
      // The widest detached drop travels 1.65*(1.1+2.6) radii.
      // Stretch lasts at most .025*1.31 seconds. Account for all three
      // velocity components and one more tick of interpolation.
      const float margin=7.f*f.radius+9.f*f.motion+32.f;
      const Vec pad(margin,margin,margin);
      const auto box=projectBounds(*view,f.lo-pad,f.hi+pad);
      if(box.x>=box.z || box.y>=box.w)
        continue;
      }
    size_t cursor=f.first;
    for(size_t n=0;n<f.count;++n) {
      auto& p=f.ring[cursor];
      if(++cursor==f.ring.size())
        cursor=0;
      if(p.order==0)
        continue;
      if(!view)
        locate(p,f,stepId);
      first=std::min(first,p.order);
      visible.push_back(&p);
      }
    }
  // Scatter the recent releases in linear time. Long-lived deflections can
  // predate that window by any amount and are already in release order.
  if(!visible.empty() && nextOrder-first<std::max<size_t>(8*visible.size(),16384)) {
    byRelease.assign(size_t(nextOrder-first+1),nullptr);
    for(auto* p:visible)
      byRelease[size_t(p->order-first)]=p;
    visible.clear();
    auto it=packets.begin();
    for(auto* p:byRelease) {
      if(!p)
        continue;
      while(it!=packets.end() && it->order<p->order)
        visible.push_back(&*it++);
      visible.push_back(p);
      }
    for(;it!=packets.end();++it)
      visible.push_back(&*it);
    return;
    }
  const bool sparse=!visible.empty();
  for(const auto& p:packets)
    visible.push_back(&p);
  if(sparse)
    std::sort(visible.begin(),visible.end(),[](auto* a,auto* b){return a->order<b->order;});
  }

void WaterfallStream::follow(Packet& p) const {
  const auto& l = lanes[p.lane];
  const auto& path = l.path;
  while(p.section+1<path.size() && path[p.section].t<p.age)
    ++p.section;
  const auto& a = path[p.section-1];
  const auto& b = path[p.section];
  const float u = std::clamp((p.age-a.t)/(b.t-a.t),0.f,1.f);
  const float fall = p.age/path.back().t;
  p.p = a.p+(b.p-a.p)*u;
  p.v = (b.p-a.p)*(1.f/(b.t-a.t));
  p.v.y = -(a.speed+(b.speed-a.speed)*u);
  const auto& pool=pools[l.pool];
  if(!pool.branches.empty()) {
    auto mix = [](const Branch& m,const Branch& q,float t) {
      // Ellipse orientations repeat every half turn.
      constexpr float pi=3.14159265f;
      const float delta=q.angle-m.angle;
      const float angle=m.angle+(delta-pi*std::nearbyint(delta/pi))*t;
      return Branch{m.dx+t*(q.dx-m.dx),m.dz+t*(q.dz-m.dz),m.major+t*(q.major-m.major),
                    m.air+t*(q.air-m.air),m.minor+t*(q.minor-m.minor),angle,
                    m.vx+t*(q.vx-m.vx),m.vy+t*(q.vy-m.vy),m.vz+t*(q.vz-m.vz),m.flux+t*(q.flux-m.flux)};
      };
    auto profile = [&](size_t section) {
      const auto* v=pool.branches.data()+(l.offset+section)*pool.frames;
      const auto& m=v[p.release];
      const auto& q=v[(p.release+1)%pool.frames];
      if(m.flux==0 || q.flux==0)
        return p.phase<.5f ? m : q;
      return mix(m,q,p.phase);
      };
    const auto v=mix(profile(p.section-1),profile(p.section),u);
    p.air=v.air;
    p.angle=v.angle;
    p.major=v.major;
    p.minor=v.minor;
    p.radius=std::sqrt(v.major*v.minor);
    // Adjacent releases sample a coherent part of the cross section.
    // The same displacement participates in body contact and impact.
    p.p+=Vec(v.dx,0,v.dz)+p.radial*(v.minor*(.18f+.45f*v.air));
    p.v=Vec(v.vx,v.vy,v.vz);
    return;
    }
  if(pool.frames>0) {
    // A packet samples each section at its own time of arrival, keeping
    // lateral motion continuous through the loop and independent of view.
    auto profile=[&](const Section& s) {
      const double t=(double(stepId)/120.0-p.age+s.t+60.0)*pool.fps;
      const size_t n=size_t(t)%pool.frames;
      const float blend=float(t-std::floor(t));
      const auto* v=pool.profiles.data()+(l.offset+size_t(&s-path.data()))*pool.frames;
      const auto& m=v[n];
      const auto& q=v[(n+1)%pool.frames];
      return Profile{m.dx+(q.dx-m.dx)*blend,m.dz+(q.dz-m.dz)*blend,
                     m.radius+(q.radius-m.radius)*blend,m.air+(q.air-m.air)*blend};
      };
    const auto m=profile(a), q=profile(b);
    const Vec da(m.dx,0,m.dz), db(q.dx,0,q.dz);
    p.p+=da+(db-da)*u;
    p.v+=(db-da)*(1.f/(b.t-a.t));
    p.air=m.air+(q.air-m.air)*u;
    // A section describes a distribution. Centreing every packet on its
    // median produces a comb of parallel lines. Keep the same sample of
    // the cross-section for the whole flight, including contact tests.
    const float spread=m.radius+(q.radius-m.radius)*u;
    p.p+=p.radial*(spread*(.66f+p.air));
    p.radius=spread*(1.07f+.72f*(1.f-p.seed))*(1.f+.28f*p.air);
    return;
    }
  p.radius = (a.radius+(b.radius-a.radius)*u)*(.36f+.33f*p.seed);
  const float angle = p.seed*47.f;
  const float r = (3.f+fall*fall*24.f)*(.4f+p.seed);
  p.p.x += std::cos(angle)*r+p.arrival.x*fall;
  p.p.z += std::sin(angle)*r+p.arrival.y*fall;
  }

bool WaterfallStream::Pool::near(Vec p,float margin) const {
  const float distance=margin+reach;
  return (p-center).quadLength()<=distance*distance;
  }

void WaterfallStream::wake(size_t site) {
  FrameProfile::Scope timing(FrameProfile::Zone::FallsWake);
  auto& pool=pools[site];
  pool.active=true;
  // Replay only this site's flight and wake history at the global phase.
  // Never apply present-day obstacles retrospectively.
  replayFlat(stepId-int64_t((duration+1.2f)/dt)+1,stepId,site);
  }

void WaterfallStream::updateActivity() {
  if(std::all_of(pools.begin(),pools.end(),[&](const Pool& pool) {
       return pool.active && (pool.cell==0 || pool.near(eye,23000.f));
       }))
    return;
  for(auto& pool:pools)
    pool.diverted=false;
  for(const auto& p:packets)
    if(p.free)
      pools[lanes[p.lane].pool].diverted=true;
  for(const auto& h:impacts)
    if(h.diverted)
      pools[h.site].diverted=true;
  bool slept=false;
  for(size_t i=0;i<pools.size();++i) {
    auto& pool=pools[i];
    // Keep a margin beyond the 180 m render range and hysteresis on exit.
    if(pool.cell==0 || pool.near(eye,pool.active ? 23000.f : 20000.f) || pool.diverted ||
       std::any_of(bodies.begin(),bodies.end(),[&](const Body& b){return pool.near(b.p,4000.f);})) {
      if(!pool.active)
        wake(i);
      continue;
      }
    if(!pool.active)
      continue;
    pool.active=false;
    pool.surface.fill(0);
    pool.speed.fill(0);
    slept=true;
    }
  if(slept) {
    for(size_t i=0;i<flights.size();++i)
      if(!pools[lanes[i].pool].active)
        flights[i].clear();
    std::erase_if(packets,[&](const Packet& p){return !pools[lanes[p.lane].pool].active;});
    std::erase_if(impacts,[&](const Impact& h){return !pools[h.site].active;});
    }
  }

WaterfallStream::Packet WaterfallStream::emitPacket(size_t i) const {
  const auto key=pools[lanes[i].pool].seedBase+uint32_t(i-pools[lanes[i].pool].firstLane);
  Packet p{i,dt*noise(key*317u),noise(uint32_t(stepId)*113u+key),{},{},0,0};
  // Fix each parcel's flow share and lateral position at emission.
  // Free flight must retain that share even when the arrival time changes.
  const auto& l=lanes[i];
  const auto& pool=pools[l.pool];
  if(!pool.branches.empty()) {
    const double frame=(double(stepId)/120.-p.age)*pool.fps;
    const double wrapped=frame-std::floor(frame/double(pool.frames))*double(pool.frames);
    p.release=size_t(wrapped)%pool.frames;
    p.phase=float(wrapped-std::floor(wrapped));
    const auto* releases=pool.branches.data()+l.offset*pool.frames;
    const float left=releases[p.release].flux, right=releases[(p.release+1)%pool.frames].flux;
    p.strength=(left==0 || right==0) ? (p.phase<.5f ? left : right) : left+(right-left)*p.phase;
    const uint32_t group=uint32_t(stepId+int64_t(key)) / 15u;
    const float u=float(uint32_t(stepId+int64_t(key))%15u)/15.f;
    auto direction = [&](uint32_t k) {
      const float angle=noise(k+key*317u)*6.2831853f;
      return Vec(std::cos(angle),0,std::sin(angle));
      };
    p.radial=direction(group)*(1.f-u)+direction(group+1)*u;
    } else {
    const auto& h=hits[l.source];
    const double f=std::fmod((double(stepId)/120.+l.path.back().t-p.age+60.)*pool.fps,double(h.size()));
    const size_t k=size_t(f);
    p.arrival=h[k]+(h[(k+1)%h.size()]-h[k])*float(f-double(k));
    p.strength=p.arrival.z;
    const float theta=p.seed*83.f;
    p.radial=Vec(std::cos(theta),0,std::sin(theta))*(.3f+.94f*std::sqrt(p.seed));
    }
  return p;
  }

void WaterfallStream::arrive(Packet& p,Vec old,float seconds) {
  const auto& end=lanes[p.lane].path.back();
  auto& basin=pools[lanes[p.lane].pool];
  if(p.p.y>end.p.y+31.f)
    return;
  const float level=end.p.y+basin.sample(p.p,basin.surface);
  if(p.p.y<=level) {
    const float t = std::clamp((old.y-level)/std::max(.001f,old.y-p.p.y),0.f,1.f);
    Vec hit = old+(p.p-old)*t;
    hit.y = level;
    // Only the actual arrival supplies an impulse. The foam copy below
    // is purely visual. No second splash at the original landing point.
    const float impulse=p.strength*std::clamp(-p.v.y/end.speed,.1f,1.8f);
    basin.excite(hit,impulse*24.f);
    // Sample secondary splash volumes by discharge, not by branch
    // count. Preserve every redirected splash and all wave impulses.
    const float chance=p.free || basin.branches.empty() ? 1.f : std::min(1.f,impulse);
    if(noise(uint32_t(p.seed*16777216.f))<chance)
      impacts.push_back({hit,p.v,0,p.seed,impulse/chance,p.free,false,!basin.mesh.empty(),lanes[p.lane].pool});
    if(p.free)
      counts.landedFlux+=p.strength;
    if(p.free && counts.landed++==0) {
      counts.firstFlight = p.age-p.contactAge-(1.f-t)*seconds;
      counts.firstContact = p.contact;
      counts.firstImpact = hit;
      }
    p.age = -1;
    }
  }

void WaterfallStream::addFoam(size_t oldImpacts) {
  // Airborne droplets keep their original launch point. Only the foam
  // left on the surface drifts in the 3D velocity field.
  const size_t stop = impacts.size();
  for(size_t i=oldImpacts;i<stop;++i) {
    auto foam = impacts[i];
    if(foam.seed<.1f || foam.diverted) {
      foam.foam = true;
      foam.v = {};
      impacts.push_back(foam);
      }
    }
  }

void WaterfallStream::replayFlat(int64_t first,int64_t last,size_t site) {
  // With no past collisions and a flat surface the descending centreline
  // fixes the arrival step. Lateral motion never affects the flight time.
  // Keep the 120 Hz float increments, packet order and impulse order.
  std::vector<std::vector<Packet>> arrivals(size_t(last-first+1));
  for(int64_t release=first;release<=last;++release) {
    stepId=release;
    for(size_t i=0;i<lanes.size();++i) {
      const auto& lane=lanes[i];
      const auto key=pools[lane.pool].seedBase+i-pools[lane.pool].firstLane;
      if((release+int64_t(key))%spacing!=0 || !pools[lane.pool].active || (site!=size_t(-1) && lane.pool!=site))
        continue;
      auto p=emitPacket(i);
      if(p.strength<=0)
        continue;
      const auto& f=flights[i];
      if(size_t(last-release+1)<f.clock.size()) {
        enqueue(p,release,last);
        continue;
        }
      auto tick=release;
      if(!f.clock.empty()) {
        const auto& at=f.clock.back();
        p.age=at.age;
        p.section=at.section;
        tick+=int64_t(f.clock.size()-1);
        }
      while(tick<=last && p.age+dt<lane.path.back().t) {
        p.age+=dt;
        ++tick;
        }
      if(tick<=last) {
        arrivals[size_t(tick-first)].push_back(p);
        } else {
        stepId=last;
        enqueue(p,release,last);
        stepId=release;
        }
      }
    }

  const size_t initial=impacts.size();
  for(size_t i=0;i<arrivals.size();++i) {
    const auto start=impacts.size();
    stepId=first+int64_t(i);
    for(auto& p:arrivals[i]) {
      --stepId;
      follow(p);
      const Vec old=p.p;
      ++stepId;
      p.age+=dt;
      follow(p);
      const float extra=p.age-lanes[p.lane].path.back().t;
      if(extra>0)
        p.p+=p.v*extra;
      arrive(p,old,dt);
      if(p.age>=0) {
        if(i+1<arrivals.size())
          arrivals[i+1].push_back(p);
        else {
          p.order=++nextOrder;
          packets.push_back(p);
          }
        }
      }
    addFoam(start);
    float age=0;
    for(size_t j=i+1;j<arrivals.size() && age<=1.15f;++j)
      age+=dt;
    for(size_t j=start;j<impacts.size();++j)
      impacts[j].age=age;
    }
  impacts.erase(std::remove_if(impacts.begin()+std::ptrdiff_t(initial),impacts.end(),[](const Impact& h){return h.age>1.15f;}),impacts.end());
  stepId=last;
  }

void WaterfallStream::drift(size_t begin,size_t end,const DynamicWorld* physics,float seconds) {
  for(size_t i=begin;i<end;++i) {
    auto& h=impacts[i];
    h.age += seconds;
    if(physics && h.foam) {
      const auto& pool=pools[h.site];
      // On a warm start the landing history has ages but no transport.
      // Backfill only the optical copies. Never excite the water twice.
      float travel=h.plume && !h.transported ? h.age : seconds;
      // Stagger the velocity lookups across four 120 Hz physics ticks.
      const bool refresh=(stepId+int64_t(h.seed*1024.f))%4==0;
      while(travel>0.f) {
        const float delta=std::min(travel,1.f/15.f);
        if(!h.plume || !h.transported || refresh) {
          h.v=physics->waterVelocityAt(h.p,h.p.y).velocityMs;
          }
        h.p.x+=h.v.x*(100.f*delta);
        h.p.z+=h.v.z*(100.f*delta);
        travel-=delta;
        if(h.plume && pool.sample(h.p,pool.mask)<=0.f) {
          h.age=foamLife+1.f;
          break;
          }
        }
      h.transported=true;
      if(pool.cell>0)
        h.p.y=pool.center.y+pool.sample(h.p,pool.surface);
      }
    }
  }

void WaterfallStream::advanceImpacts(const DynamicWorld* physics,float seconds) {
  if(!physics) {
    drift(0,impacts.size(),nullptr,seconds);
    return;
    }
  // Activation can only insert guided packets. Existing free packets keep
  // their relative order, so their rays are already known before activation.
  rockRays.clear();
  for(const auto& p:packets) {
    if(!p.free)
      continue;
    const float level=lanes[p.lane].path.back().p.y;
    if(p.p.y<=level)
      continue;
    // Clip the last ray at the lake, just as in the serial collision loop.
    auto to=ballistic(p.p,p.v,seconds);
    if(to.y<level)
      to=p.p+(to-p.p)*((p.p.y-level)/(p.p.y-to.y));
    rockRays.push_back({p.p,to});
    }
  // Both jobs read the pre-impact grid. They write disjoint ranges of
  // events and ray results. Join before applying impulses in release order.
  constexpr size_t limit=4;
  const size_t rays=std::min(limit,(rockRays.size()+31)/32);
  const size_t ranges=std::min(limit,(impacts.size()+1279)/1280);
  std::array<std::exception_ptr,2*limit> errors={};
  std::array<uint64_t,2*limit> work={};
  const bool timed=FrameProfile::enabled();
  FrameProfile::Scope jobs(FrameProfile::Zone::WaterImpactJobs);
  Workers::parallelTasks(rays+ranges,[&](size_t task) {
    using Clock=std::chrono::steady_clock;
    const auto start=timed ? Clock::now() : Clock::time_point{};
    try {
      if(task<rays) {
        const auto end=rockRays.size()*(task+1)/rays;
        for(size_t i=rockRays.size()*task/rays;i<end;++i) {
          auto& ray=rockRays[i];
          const auto hit=physics->rayStatic(ray.from,ray.to);
          if(hit.hasCol) {
            ray.hasCol=true;
            ray.v=hit.v;
            ray.n=hit.n;
            }
          }
        } else {
        const size_t i=task-rays;
        drift(impacts.size()*i/ranges,impacts.size()*(i+1)/ranges,physics,seconds);
        }
      } catch(...) {
      errors[task]=std::current_exception();
      }
    if(timed)
      work[task]=uint64_t(std::chrono::duration_cast<std::chrono::nanoseconds>(Clock::now()-start).count());
    });
  jobs.finish();
  for(size_t i=0;i<rays+ranges;++i) {
    if(errors[i])
      std::rethrow_exception(errors[i]);
    if(timed)
      FrameProfile::add(FrameProfile::Amount::WaterTaskNs,work[i]);
    }
  }

void WaterfallStream::step(const DynamicWorld* physics, float seconds) {
  advanceImpacts(physics,seconds);
  std::erase_if(impacts,[](const Impact& h){return h.age>(h.foam && h.plume ? foamLife : 1.15f);});
  for(size_t i=0;i<lanes.size();++i) {
    const auto key=pools[lanes[i].pool].seedBase+i-pools[lanes[i].pool].firstLane;
    if((stepId+int64_t(key))%spacing!=0 || !pools[lanes[i].pool].active)
      continue;
    auto p=emitPacket(i);
    if(p.strength>0)
      enqueue(p,stepId,stepId-1);
    }
  const size_t oldImpacts = impacts.size();
  size_t hitsThisStep=0, flying=0;
  activate();
  size_t nextRay=0;
  for(auto& p:packets) {
    const auto& end = lanes[p.lane].path.back();
    auto& basin = pools[lanes[p.lane].pool];
    const Vec old = p.p;
    p.age += seconds;
    if(!p.free) {
      follow(p);
      if(p.age>end.t)
        p.p+=p.v*(p.age-end.t);
      } else {
      ++flying;
      p.p=ballistic(old,p.v,seconds);
      p.v.y -= 981.f*seconds;
      if(physics && old.y>end.p.y) {
        const auto& hit=rockRays[nextRay++];
        if(hit.hasCol) {
          ++counts.rockHits;
          p.v -= hit.n*(1.22f*Vec::dotProduct(p.v,hit.n));
          p.p = hit.v+hit.n*2.f;
          if(p.age-p.contactAge>6.f && p.v.quadLength()<100.f*100.f) {
            // Water trapped in a rock pocket never reaches the lake.
            ++counts.settled;
            counts.settledFlux+=p.strength;
            p.age = -1;
            continue;
            }
          }
        }
      }
    for(const auto& b:bodies) {
      if(p.lastBody==b.id)
        continue;
      // Check the centre against the expanded obstacle bounds. At the
      // foot of the fall a packet moves about 16 cm per physics step.
      const Vec d = p.p-b.p;
      if(std::abs(d.y)>b.size.y+p.radius || std::abs(d.x)>b.size.x+p.radius || std::abs(d.z)>b.size.z+p.radius)
        continue;
      if(p.p.y<=end.p.y+30.f && p.p.y<=end.p.y+basin.sample(p.p,basin.surface))
        continue;
      Vec side(d.x,0,d.z);
      if(b.actor && side.quadLength()>(b.size.x+p.radius)*(b.size.x+p.radius))
        continue;
      if(side.quadLength()<1.f)
        side = Vec(std::cos(p.seed*32.f),0,std::sin(p.seed*32.f));
      side *= 1.f/side.length();
      if(p.free && Vec::dotProduct(p.v-b.v,side)>=0)
        continue;
      ++hitsThisStep;
      const float speed = (p.v-b.v).length();
      p.v = b.v*.6f+p.v*.28f+side*(.36f*speed);
      if(!p.free) {
        ++counts.diverted;
        counts.divertedFlux+=p.strength;
        counts.onActors += b.actor ? 1u : 0u;
        p.contact = p.p;
        p.contactAge = p.age;
        }
      p.free = true;
      p.lastBody = b.id;
      break;
      }
    arrive(p,old,seconds);
    }
  if(physics && FrameProfile::enabled()) {
    FrameProfile::add(FrameProfile::Amount::WaterSteps,1);
    FrameProfile::add(FrameProfile::Amount::WaterHits,hitsThisStep);
    FrameProfile::add(FrameProfile::Amount::WaterFlying,flying);
    }
  addFoam(oldImpacts);
  if(physics)
    for(auto& pool:pools)
      if(pool.active)
        pool.propagate(seconds);
  std::erase_if(packets,[](const Packet& p){return p.age<0;});
  }

void WaterfallStream::render(Vec camera,float fraction) {
  auto add = [&](Vec pos,Vec velocity,float radius,float seed,float kind,float opacity,float age,float stretch) {
    draw.push_back({{pos.x,pos.y,pos.z,age},{velocity.x,velocity.y,velocity.z,1.f},
                    {radius,seed,kind,0},{(camera-pos).quadLength(),opacity,stretch,0}});
    };
  collectVisible(camera);
  for(const auto* item:visible) {
    const auto& p=*item;
    const float fall = std::min(1.f,p.age/lanes[p.lane].path.back().t);
    const auto pos = p.p+p.v*fraction;
    if((camera-pos).quadLength()>18000.f*18000.f)
      continue;
    const bool branch=p.major>0 && !p.free;
    const float radius = branch ? p.major*.91f : (p.free ? p.radius*.64f : p.radius);
    const float minor = branch ? p.minor*.88f : radius;
    const float air=p.free ? std::max(.7f,p.air) : p.air;
    // Each kernel spans adjacent releases. Collision uses the equivalent
    // cross-sectional area and is independent of visual overlap.
    const float length=branch ? std::max(5.f,p.v.length()*dt*spacing*(1.07f+.24f*p.seed)) :
                                 std::max(1.45f*radius,std::abs(p.v.y)*(.037f+.015f*p.seed));
    constexpr float referenceVolume=20.f*20.f*48.f;
    const float density=std::min(branch ? 6.f : 2.f,referenceVolume/(radius*minor*length));
    // Part of the aerated edge peels into finer streamers. Split optical
    // weight only. The physical carrier remains the sole source of impulse.
    const bool skin = branch && !pools[lanes[p.lane].pool].mesh.empty();
    const float wisp = branch && p.seed>.52f ? (skin ? .05f : .14f)*air : 0.f;
    // The continuous skin carries the bulk of the visible water. Retain
    // aerated cores and fully render all parcels redirected by contacts.
    // Retain every diverted packet. The skin already describes the distant
    // unbroken core, including folds and aeration.
    const float distanceFade = std::clamp((6000.f-(camera-pos).length())/2500.f,0.f,1.f);
    if(skin && distanceFade==0.f)
      continue;
    const float core = skin ? .06f*distanceFade : 1.f;
    add(pos,p.v,radius,p.seed,0,p.strength*density*(1.f-wisp)*core,fall,length);
    if(branch) {
      draw.back().extra[0]=p.angle;
      draw.back().extra[3]=minor;
      }
    draw.back().params[3]=air;
    // Shared material coordinate: time of release, modulo one second.
    draw.back().velLife[3]=p.age-float(stepId%120)*dt;
    if(wisp>.035f) {
      const float r=std::clamp(minor*.43f,3.f,10.f);
      const Vec offset=p.radial*(radius*1.2f);
      const float opacity=std::min(4.f,referenceVolume/(r*r*length))*p.strength*wisp*(skin ? distanceFade : 1.f);
      add(pos+offset,p.v,r,p.seed,0,opacity,fall,length);
      draw.back().params[3]=std::min(1.f,air+.16f);
      draw.back().velLife[3]=p.age-float(stepId%120)*dt;
      }
    const float detail = std::clamp((4000.f-(camera-pos).length())/1000.f,0.f,1.f);
    if((p.free || p.seed>.89f-.58f*air) && detail>0.f) {
      const Vec delta(std::cos(p.seed*83.f),0,std::sin(p.seed*83.f));
      const float spread=(1.1f+air*2.6f)*radius;
      add(pos+delta*spread,p.v+delta*(45.f+air*80.f),1.f+fall*2.5f,p.seed,1,.48f*detail,fall,9.f);
      if(air>.48f && p.seed>.72f)
        add(pos+delta*(spread*1.65f),p.v*.72f,7.f+fall*13.f,p.seed,1,.075f*detail,fall,29.f);
      }
    }
  // Cross-fade nearby samples, extrapolating each with its own velocity.
  // Particle indices are not stable across ST-FLIP frames.
  for(const auto& pool:pools) {
    if(pool.spray.empty() || (pool.center-camera).quadLength()>6500.f*6500.f)
      continue;
    const double clock=(double(stepId)/120.+fraction)*pool.fps;
    const double time=clock-std::floor(clock/double(pool.frames))*double(pool.frames);
    const size_t stride=pool.spray.size()/pool.frames;
    for(size_t j=0;j<2;++j) {
      const size_t frame=(size_t(time)+j)%pool.frames;
      const float phase=float(time-std::floor(time))-float(j);
      const float offset=phase/pool.fps;
      for(size_t i=0;i<stride;++i) {
        const auto& s=pool.spray[frame*stride+i];
        if(s.life<=std::max(offset,0.f))
          continue;
        const Vec v(s.vx,s.vy,s.vz);
        const Vec p=Vec(s.x,s.y,s.z)+v*offset;
        if(s.kind==1 && !pool.branches.empty())
          continue; // Submerged bubbles contribute to aeration at bake time.
        const float seed=noise(uint32_t(i));
        const float fade=(1.f-std::abs(phase))*std::min(1.f,(s.life-offset)*6.f);
        if(p.y<pool.center.y+12 && s.kind==0) {
          add({p.x,pool.center.y+pool.sample(p,pool.surface),p.z},{0,1,0},11.f,seed,2,fade*.25f,.3f,1);
          } else if(p.y>pool.center.y && v.quadLength()>1) {
          const bool mist=pool.branches.empty() ? seed>.75f : s.kind==2 && seed>.6f;
          add(p,v,mist ? 19.f : 2.8f,seed,mist ? 3 : 1,fade*(mist ? .09f : .74f),0,mist ? 23.f : 10.f);
          }
        }
      }
    }
  for(const auto& h:impacts) {
    const float distance=(camera-h.p).length();
    if(distance>18000.f)
      continue;
    const float t = h.age+fraction;
    const float amp = h.strength*(h.diverted ? 1.4f : 1.f);
    if(h.plume) {
      if(h.foam)
        continue;
      // Sample direction independently of the discharge and foam lotteries.
      // All three scales start at the actual hit, including diverted water.
      const auto key=uint32_t(h.seed*16777216.f);
      const float angle=noise(key+1)*6.2831853f;
      const Vec dir(std::cos(angle),0,std::sin(angle));
      const float speed=std::clamp(-h.v.y/1900.f,.2f,1.1f);
      const float fade=std::max(0.f,1.f-t/1.15f);
      const float lift=noise(key+2);
      auto whitewater = [&](Vec p,Vec v,float r,float kind,float weight,float stretch) {
        add(p,v,r,h.seed,kind,amp*weight,t,stretch);
        draw.back().params[3]=1.f; // Aerated impact, independent of the falling skin.
        };
      const Vec drift(h.v.x*.22f,0,h.v.z*.22f);
      // A low breaking crown and faster drops share a launch direction.
      const Vec outward=dir*((220.f+260.f*noise(key+3))*speed)+drift;
      const float up=(245.f+310.f*lift)*speed;
      const Vec spray=h.p+outward*t+Vec(0,t*(up-490.5f*t),0);
      if(spray.y>h.p.y && distance<5500.f) {
        const Vec velocity=outward+Vec(0,up-981.f*t,0);
        whitewater(spray,velocity,1.f+1.9f*h.seed,1,2.1f*fade*std::clamp((5500.f-distance)/1500.f,0.f,1.f),3.f+velocity.length()*.008f);
        }
      // Pick whole short-lived plumes at launch, never per frame. The
      // retained ones represent the same expected optical thickness.
      if(h.seed<.19f && t<.62f && (h.diverted || noise(key+4)<.5f)) {
        const Vec jet=outward*.76f+Vec(0,up*.83f,0);
        const Vec p=h.p+jet*t-Vec(0,490.5f*t*t,0);
        if(p.y>h.p.y-25.f)
          whitewater(p,jet,25.f+64.f*t,3,(h.diverted ? 1.42f : 2.84f)*(1.f-t/.62f),46.f+70.f*t);
        }
      // Fine spray rapidly loses horizontal momentum and hangs above the foam.
      if(h.seed>.95f && (h.diverted || noise(key+5)<1.f/3.f)) {
        const Vec mist=h.p+outward*(t*(1.f-.4f*t))+Vec(0,t*(65.f+145.f*lift),0);
        whitewater(mist,dir,72.f+98.f*t,4,(h.diverted ? .94f : 2.82f)*t*fade,105.f+85.f*t);
        }
      continue;
      }
    const Vec dir(std::sin(81*h.seed),0,std::cos(81*h.seed));
    Vec velocity = dir*(80.f+220.f*h.seed)+Vec(h.v.x*.15f,160.f+260.f*h.seed,h.v.z*.15f);
    const Vec spray = h.p+velocity*t-Vec(0,490.5f*t*t,0);
    if(!h.foam && h.seed<.08f && t<1.12f) {
      const float lift=t*(340.f-110.f*t);
      const Vec haze=h.p+dir*(t*340.f)+Vec(0,lift,0);
      add(haze,dir,65.f+140.f*t,h.seed,3,amp*.095f*t*(1.12f-t),t,105.f+80.f*t);
      }
    if(!h.foam && spray.y>h.p.y) {
      velocity.y -= 981.f*t;
      add(spray,velocity,5.f+12.f*(1.f-h.seed),h.seed,1,amp*.68f,t,17.f);
      }
    if(h.foam)
      add(h.p,dir,36.f+t*150.f,h.seed,2,amp*std::max(0.f,1.15f-t)*.35f,t,1.f);
    }
  }

// A single world-space box spanning two pools can enclose the camera.
// Test each phase separately, including during a cross-fade.
Tempest::Vec4 WaterfallStream::Geometry::screenBounds(const Tempest::Matrix4x4& m) const {
  return projectBounds(m,lo,hi);
  }

// Project conservative bounding spheres. Keep the same near-plane convention
// as the vertex shader, including views from within a packet.
Tempest::Vec4 WaterfallStream::screenBounds(const Tempest::Matrix4x4& m) const {
  if(indirect())
    return {-1,-1,1,1};
  Tempest::Vec4 bounds(1,1,-1,-1);
  auto scale = [&](int i) {return Vec(m[0][i],m[1][i],m[2][i]).length();};
  const float sx=scale(0), sy=scale(1), sw=scale(3);
  // The simulated crest and lateral spray can extend beyond every packet.
  for(const auto& skin:skins()) for(const auto& frame:skin.frames) {
    if(!frame.geometry)
      continue;
    const auto box=frame.geometry->screenBounds(m);
    if(box.x>=box.z || box.y>=box.w)
      continue;
    bounds.x=std::min(bounds.x,box.x);
    bounds.y=std::min(bounds.y,box.y);
    bounds.z=std::max(bounds.z,box.z);
    bounds.w=std::max(bounds.w,box.w);
    }
  for(const auto& p:draw) {
    const float r=std::max(p.params[0],p.extra[2]);
    Tempest::Vec4 c(p.posAge[0],p.posAge[1],p.posAge[2],1);
    m.project(c);
    const float farW=c.w+r*sw;
    if(farW<=0 || std::abs(c.x)>farW+r*sx || std::abs(c.y)>farW+r*sy)
      continue;
    const float nearW=std::max(.001f,c.w-r*sw);
    const float x0=c.x-r*sx, x1=c.x+r*sx, y0=c.y-r*sy, y1=c.y+r*sy;
    bounds.x=std::min(bounds.x,x0/(x0<0 ? nearW : farW));
    bounds.y=std::min(bounds.y,y0/(y0<0 ? nearW : farW));
    bounds.z=std::max(bounds.z,x1/(x1>0 ? nearW : farW));
    bounds.w=std::max(bounds.w,y1/(y1>0 ? nearW : farW));
    if(bounds.x<=-1 && bounds.y<=-1 && bounds.z>=1 && bounds.w>=1)
      break;
    }
  return bounds;
  }

void WaterfallStream::advance(const DynamicWorld* physics,uint64_t tick) {
  if(empty() || !WaterMaterial::enabled())
    return;
  FrameProfile::Scope timing(FrameProfile::Zone::Water);
  const double clock=double(tick)*.12;
  const auto now=int64_t(clock);
  fraction=float(clock-double(now))*dt;
  if(stepId<0 || now<stepId || now-stepId>120) {
    FrameProfile::Scope timing(FrameProfile::Zone::FallsWake);
    counts={};
    packets.clear();
    nextOrder=0;
    for(auto& f:flights)
      f.clear();
    impacts.clear();
    // Warm start without replaying current contacts into the past.
    stepId = now-int64_t((duration+1.2f)/dt);
    std::vector<Body> current;
    current.swap(bodies);
    const bool flat=std::all_of(pools.begin(),pools.end(),[](const Pool& pool) {
      return !pool.active || std::all_of(pool.surface.begin(),pool.surface.end(),[](float h){return h==0;});
      });
    if(flat) {
      replayFlat(stepId+1,now-1);
      } else {
      while(stepId<now-1) {
        ++stepId;
        step(nullptr,dt);
        }
      }
    bodies.swap(current);
    }
  if(haveEye)
    updateActivity();
  for(auto& b:bodies) {
    const auto old = std::find_if(previous.begin(),previous.end(),[&](auto& a){return a.id==b.id;});
    if(old==previous.end())
      continue;
    // Interpolate a moving collider over the fixed steps of this frame.
    // A teleport must not cut a trail through the water.
    if((b.p-old->p).quadLength()>150.f*150.f)
      continue;
    b.travel = b.p-old->p;
    if(b.actor && now>stepId)
      b.v = b.travel*(1.f/(float(now-stepId)*dt));
    const auto nearest = std::min_element(lanes.begin(),lanes.end(),[&](auto& a,auto& c) {
      return (a.path.back().p-b.p).quadLength()<(c.path.back().p-b.p).quadLength();
      });
    auto& basin=pools[nearest->pool];
    const auto pool = nearest->path.back().p.y+basin.sample(b.p,basin.surface);
    if((b.p-nearest->path.back().p).quadLength()<900.f*900.f &&
       old->p.y-old->size.y>pool && b.p.y-b.size.y<=pool) {
      basin.excite(b.p,std::clamp(-b.v.y*.45f,0.f,260.f));
      impacts.push_back({Vec(b.p.x,pool,b.p.z),b.v,0,.65f,2.f,true,false,false,nearest->pool});
      impacts.push_back({Vec(b.p.x,pool,b.p.z),{},0,.65f,2.f,true,true,false,nearest->pool});
      }
    }
  const auto steps = now-stepId;
  for(auto& b:bodies) {
    if(steps>1) {
      b.travel *= 1.f/float(steps);
      b.p -= b.travel*float(steps-1);
      }
    }
  while(stepId<now) {
    ++stepId;
    step(physics,dt);
    if(stepId<now)
      for(auto& b:bodies)
        b.p += b.travel;
    }
  counts.flyingFlux=0;
  for(const auto& p:packets)
    if(p.free)
      counts.flyingFlux+=p.strength;
  timing.finish();
  }

void WaterfallStream::updateSurfaces(Vec camera,double seconds) {
  // Reserve the upcoming phases before evicting any frames. Only this slot's
  // fence has signalled. A retiring frame can still be in use by another slot.
  size_t available=surfaceBudget;
  std::vector<Pool*> order;
  for(auto& p:pools) {
    if(p.mesh.empty())
      continue;
    for(size_t i=0;i<p.frames;i+=p.previewStride)
      available-=p.mesh[i].bytes();
    const float distance=(camera-p.center).length();
    p.nearDetail=distance<(p.nearDetail ? 9600.f : 8500.f);
    order.push_back(&p);
    }
  std::sort(order.begin(),order.end(),[&](const Pool* a,const Pool* b) {
    return (a->center-camera).quadLength()<(b->center-camera).quadLength();
    });
  size_t transfer=3u*1024u*1024u;
  for(auto* site:order) {
    auto& p=*site;
    const double clock=seconds*p.fps;
    const auto index=size_t(clock-std::floor(clock/double(p.frames))*double(p.frames))%p.frames;
    size_t window=0;
    const auto limit=streamOnly ? std::min<size_t>(24,p.frames) : p.frames;
    while(p.nearDetail && window<limit) {
      const auto k=(index+window)%p.frames;
      const auto bytes=(k%p.previewStride)==0 ? 0u : p.mesh[k].bytes();
      if(bytes>available)
        break;
      available-=bytes;
      ++window;
      }
    for(size_t k=0;k<p.frames;++k) {
      auto& g=p.resident[k];
      g.users&=~(1u<<slot);
      if(!retainSurfaces && !g.users && g.count && k%p.previewStride && (k+p.frames-index)%p.frames>=window) {
        residentBytes-=p.mesh[k].bytes();
        g={};
        }
      }
    if(p.pending.valid() && p.pending.wait_for(std::chrono::seconds(0))==std::future_status::ready) {
      p.ready=p.pending.get();
      FrameProfile::add(FrameProfile::Amount::FallsReadNs,p.ready.readNs);
      FrameProfile::add(FrameProfile::Amount::FallsCheckNs,p.ready.checkNs);
      }
    if(!window)
      p.ready={};
    // Keep at most one page per site. Never wait for a late page on a cut.
    if(!p.ready.frames.empty()) {
      bool consumed=true;
      for(size_t j=0;j<p.ready.frames.size();++j) {
        const auto k=p.ready.first+j;
        if(p.resident[k].count || (k+p.frames-index)%p.frames>=window)
          continue;
        const auto bytes=p.mesh[k].bytes();
        if(bytes>surfaceBudget-residentBytes || bytes>transfer) {
          consumed=false;
          break;
          }
        FrameProfile::Scope timing(FrameProfile::Zone::FallsUpload);
        p.upload(k,p.ready.frames[j],window==p.frames);
        transfer-=bytes;
        residentBytes+=bytes;
        FrameProfile::add(FrameProfile::Amount::FallsBytes,bytes);
        }
      if(consumed)
        p.ready={};
      }
    size_t ahead=0;
    while(ahead<window && p.resident[(index+ahead)%p.frames].count)
      ++ahead;
    if(ahead<window && !p.pending.valid() && p.ready.frames.empty())
      p.request((index+ahead)%p.frames,std::min<size_t>(16,window-ahead),false);

    // Fade while there is still enough lookahead to finish the transition.
    const float elapsed=p.lastTime<0 ? 0.f : float(std::clamp(seconds-p.lastTime,0.,.05));
    p.lastTime=seconds;
    const float target=std::clamp((8500.f-(p.center-camera).length())/3000.f,0.f,1.f);
    const float safe=ahead==p.frames ? 1.f : std::clamp((float(ahead)-2.f)/(p.fps*.24f),0.f,1.f);
    p.detail=std::min(safe,p.detail+std::clamp(target-p.detail,-elapsed*5.f,elapsed*5.f));
    }
  FrameProfile::add(FrameProfile::Amount::FallsResidentBytes,residentBytes);
  }

void WaterfallStream::prepareSkin(Vec camera) {
  auto& batches=skinGpu[slot];
  const unsigned bit=1u<<slot;
  const double seconds=double(stepId)/120.+fraction;
  updateSurfaces(camera,seconds);
  size_t active=0;
  for(auto& pool:pools) {
    if(pool.mesh.empty() || (pool.center-camera).quadLength()>18000.f*18000.f)
      continue;
    // Index by flight time along a lane, not by the redirected packet's
    // current position. This lets a hole travel all the way to the pool.
    // std430: centre/phase, spill projection, then lip + 256 samples per lane.
    constexpr size_t header=8, stride=4+256;
    if(active==batches.size())
      batches.emplace_back();
    auto& skin=batches[active++];
    const auto site=size_t(&pool-pools.data());
    const bool clear=skin.cleanSite==site;
    bool disturbed=false;
    coverage.assign(clear ? header : header+pool.laneCount*stride,1.f);
    auto put = [&](size_t i,Vec v,float w) {
      coverage[i]=v.x;
      coverage[i+1]=v.y;
      coverage[i+2]=v.z;
      coverage[i+3]=w;
      };
    // Independent whole-turn clocks keep the sheet and its texture from
    // returning to the same phase together on short loops.
    put(0,pool.center,float(seconds-64.*std::floor(seconds/64.)));
    put(4,pool.spillTime,float(seconds-67.*std::floor(seconds/67.)));
    for(const auto& p:packets) {
      if(!p.free || &pools[lanes[p.lane].pool]!=&pool)
        continue;
      if(!disturbed && clear)
        coverage.resize(header+pool.laneCount*stride,1.f);
      disturbed=true;
      const float age=(p.age+fraction)*100.f;
      for(int k=std::max(0,int(age)-2);k<=std::min(255,int(age)+2);++k) {
        auto& value=coverage[header+(p.lane-pool.firstLane)*stride+4+size_t(k)];
        value=std::min(value,std::clamp(std::abs(float(k)-age)-1.f,0.f,1.f));
        }
      }
    // A clean frame slot only needs a new clock. Restore every sample
    // after a contact or when the slot is reassigned to another site.
    if(!clear || disturbed)
      for(size_t i=0;i<pool.laneCount;++i)
        put(header+i*stride,lanes[pool.firstLane+i].path.front().p,0);
    skin.cleanSite=disturbed ? size_t(-1) : site;
    const size_t bytes=coverage.size()*sizeof(float);
    constexpr auto heap=Tempest::BufferHeap::Upload;
    if(skin.lanes.byteSize()<bytes) {
      Resources::recycle(std::move(skin.lanes));
      skin.lanes=Resources::device().ssbo(heap,Tempest::Uninitialized,bytes);
      }
    skin.lanes.update(coverage.data(),0,bytes);
    const double clock=seconds*pool.fps;
    const double time=clock-std::floor(clock/double(pool.frames))*double(pool.frames);
    const auto index=size_t(time)%pool.frames;
    const auto next=(index+1)%pool.frames;
    const auto base=index-index%pool.previewStride;
    const auto end=std::min(base+pool.previewStride,pool.frames);
    if(FrameProfile::enabled()) {
      if(site<64) {
        FrameProfile::add(FrameProfile::Amount::FallsSiteMask,uint64_t(1)<<site);
        if(pool.detail>=.999f)
          FrameProfile::add(FrameProfile::Amount::FallsDetailMask,uint64_t(1)<<site);
        }
      if(site<4)
        FrameProfile::add(site<2 ? FrameProfile::Amount::FallsPhase : FrameProfile::Amount::FallsPhaseExtra,
                          uint64_t(index)<<((site%2)*32));
      }
    // Merge shared key frames so their optical depth is applied just once.
    for(auto& f:skin.frames)
      f={};
    auto blend=[&](size_t k,float weight) {
      if(weight<=.0001f)
        return;
      auto& g=pool.resident[k];
      for(auto& f:skin.frames)
        if(!f.geometry || f.geometry==&g) {
          g.users|=bit;
          f.geometry=&g;
          f.weight+=weight;
          return;
          }
      };
    const float t=float(time-double(index));
    const float low=float((time-double(base))/double(end-base));
    blend(index,pool.detail*(1.f-t));
    blend(next,pool.detail*t);
    blend(base,(1.f-pool.detail)*(1.f-low));
    blend(end%pool.frames,(1.f-pool.detail)*low);
    }
  batches.resize(active);
  }

void WaterfallStream::prepareWaves(Vec camera,const Tempest::Matrix4x4& viewProject) {
  // PlungeGrid in water_boil.glsl: height, optical density and the
  // density-weighted horizontal velocity of the advected foam copies.
  constexpr int n=Pool::N;
  constexpr size_t stride=4+4*n*n;
  surfaceData.clear();
  surfaceData.reserve(1+pools.size()*stride);
  surfaceData.push_back(0);
  size_t visible=0;
  for(auto& pool:pools) {
    pool.waveIndex=size_t(-1);
    pool.foamVisible=false;
    if(!pool.active || !pool.near(camera,18000.f))
      continue;
    // plungeCell accepts foam only inside the grid and within 85 cm of
    // the water level. Keep the wave grid and all drifting events alive.
    const float extent=float(n/2+1)*pool.cell;
    const Vec pad(extent,86.f,extent);
    auto box=projectBounds(viewProject,pool.center-pad,pool.center+pad);
    pool.foamVisible=box.x<box.z && box.y<box.w;
    pool.waveIndex=visible++;
    surfaceData[0]=float(visible);
    surfaceData.insert(surfaceData.end(),{pool.center.x,pool.center.y,pool.center.z,pool.cell});
    surfaceData.insert(surfaceData.end(),pool.surface.begin(),pool.surface.end());
    surfaceData.resize(surfaceData.size()+3*n*n,0.f);
    }
  for(const auto& h:impacts) {
    if(!h.plume || !h.foam || !pools[h.site].foamVisible || (camera-h.p).quadLength()>18000.f*18000.f)
      continue;
    const auto& pool=pools[h.site];
    const float age=h.age+fraction;
    const float core=std::max(0.f,1.f-age/1.15f);
    const float trail=std::max(0.f,1.f-age/foamLife);
    const float rise=std::min(1.f,age/.09f);
    const float depth=h.strength*(h.diverted ? 1.4f : 1.f)*
                      (1.05f*core*core+.21f*trail*trail)*rise*rise*(3-2*rise);
    const float x=(h.p.x-pool.center.x)/pool.cell+n/2;
    const float z=(h.p.z-pool.center.z)/pool.cell+n/2;
    const float r=(48.f+std::min(age,.65f)*105.f)/pool.cell;
    const float inv=1.f/(r*r);
    auto* foam=surfaceData.data()+1+pool.waveIndex*stride+4+n*n;
    for(int j=std::max(0,int(z-r));j<=std::min(n-1,int(z+r));++j)
      for(int k=std::max(0,int(x-r));k<=std::min(n-1,int(x+r));++k) {
        const auto i=size_t(j*n+k);
        const float dx=float(k)-x, dz=float(j)-z;
        const float q2=(dx*dx+dz*dz)*inv;
        if(q2>=1.f)
          continue;
        const float w=depth*(1.f-q2)*pool.mask[i];
        foam[i]+=w;
        foam[n*n+2*i]+=w*h.v.x;
        foam[n*n+2*i+1]+=w*h.v.z;
        }
    }
  // One projected patch per pool. Only wet pixels contribute, and only
  // inside the area covered by live trails (including bilinear support).
  for(size_t site=0;site<pools.size();++site) {
    const auto& pool=pools[site];
    if(!pool.foamVisible)
      continue;
    const auto* foam=surfaceData.data()+1+pool.waveIndex*stride+4+n*n;
    int x0=n,z0=n,x1=-1,z1=-1;
    for(int j=0;j<n;++j)
      for(int k=0;k<n;++k)
        if(foam[j*n+k]>.001f) {
          x0=std::min(x0,k);
          x1=std::max(x1,k);
          z0=std::min(z0,j);
          z1=std::max(z1,j);
          }
    if(x1<x0)
      continue;
    const Vec p=pool.center+Vec(float(x0+x1-(n-1)),0,float(z0+z1-(n-1)))*(.5f*pool.cell);
    const float r=std::max(85.f,.5f*pool.cell*float(std::max(x1-x0,z1-z0)+2));
    draw.push_back({{p.x,p.y,p.z,0},{0,1,0,1},{r,0,2,float(pool.waveIndex+1)},{0,1,85,0}});
    }
  auto& waves=waveGpu[slot];
  const size_t sz=surfaceData.size()*sizeof(float);
  if(waves.byteSize()<sz)
    waves=Resources::device().ssbo(Tempest::BufferHeap::Upload,Tempest::Uninitialized,sz);
  waves.update(surfaceData.data(),0,sz);
  }

void WaterfallStream::uploadProfiles() {
  using V = Tempest::Vec4;
  // Keep float offsets exact and cap the atlas at 64 MiB before allocating.
  // Larger custom sites use the CPU renderer.
  constexpr size_t limit=1u<<22;
  size_t size=0;
  for(const auto& pool:pools) {
    size+=3*pool.branches.size()+2*pool.spray.size();
    if(size>limit)
      return;
    }
  for(const auto& flight:flights) {
    size+=2*flight.clock.size();
    if(size>limit)
      return;
    }
  std::vector<V> data;
  data.reserve(size);
  for(auto& pool:pools) {
    pool.branchOffset=data.size();
    for(const auto& b:pool.branches) {
      data.emplace_back(b.dx,b.dz,b.major,b.air);
      data.emplace_back(b.minor,b.angle,b.flux,0.f);
      data.emplace_back(b.vx,b.vy,b.vz,0.f);
      }
    pool.sprayOffset=data.size();
    for(const auto& s:pool.spray) {
      data.emplace_back(s.x,s.y,s.z,s.life);
      data.emplace_back(s.vx,s.vy,s.vz,s.kind);
      }
    }
  for(size_t i=0;i<lanes.size();++i) {
    auto& flight=flights[i];
    const auto& lane=lanes[i];
    const auto& pool=pools[lane.pool];
    flight.table=data.size();
    for(const auto& at:flight.clock) {
      const auto& a=lane.path[at.section-1];
      const auto& b=lane.path[at.section];
      const float u=std::clamp((at.age-a.t)/(b.t-a.t),0.f,1.f);
      const auto p=a.p+(b.p-a.p)*u;
      data.emplace_back(p.x,p.y,p.z,u);
      const size_t start=pool.branchOffset+3*(lane.offset+at.section-1)*pool.frames;
      data.emplace_back(float(start),float(pool.frames),at.age,lane.path.back().t);
      }
    }
  if(!data.empty())
    atlas=Resources::device().ssbo(data);
  }

bool WaterfallStream::prepareVisual(Vec camera,const Tempest::Matrix4x4& view) {
  auto& frame=visualGpu[slot];
  auto& pc=frame.push;
  collectVisible(camera,&view);
  pc.eye[0]=camera.x;
  pc.eye[1]=camera.y;
  pc.eye[2]=camera.z;
  pc.fraction=fraction;
  pc.phase=float(stepId%120)*dt;
  pc.patches=uint32_t(draw.size());
  pc.parcels=uint32_t(visible.size());
  sources.clear();
  for(auto& p:draw) {
    sources.emplace_back(p.posAge[0],p.posAge[1],p.posAge[2],p.params[0]);
    sources.emplace_back(p.params[3],0,0,0);
    }
  const size_t base=sources.size();
  sources.resize(base+2*visible.size());
  size_t at=base;
  for(auto* item:visible) {
    const auto& p=*item;
    const auto& lane=lanes[p.lane];
    const auto& pool=pools[lane.pool];
    const float skin=pool.mesh.empty() ? 0.f : 1.f;
    float index;
    if(p.deferred) {
      index=float(flights[p.lane].table+2*size_t(stepId-p.born+1));
      } else {
      // Negative addresses identify packets already resolved by physics.
      index=-float(sources.size()+1);
      sources.emplace_back(p.p.x,p.p.y,p.p.z,p.age);
      sources.emplace_back(p.v.x,p.v.y,p.v.z,lane.path.back().t);
      sources.emplace_back(p.major,p.minor,p.angle,p.air);
      sources.emplace_back(p.radius,p.free ? 1.f : 0.f,0,0);
      }
    sources[at++]={index,p.seed,p.radial.x,p.radial.z};
    sources[at++]={float(p.release),p.phase,p.strength,skin};
    }
  pc.sprayOffset=uint32_t(sources.size());
  for(const auto& pool:pools) {
    if(pool.spray.empty() || (pool.center-camera).quadLength()>6500.f*6500.f)
      continue;
    if(pool.waveIndex==size_t(-1)) {
      pc={};
      return false;
      }
    const double clock=(double(stepId)/120.+fraction)*pool.fps;
    const double time=clock-std::floor(clock/double(pool.frames))*double(pool.frames);
    const auto stride=pool.spray.size()/pool.frames;
    for(size_t j=0;j<2;++j) {
      const auto k=(size_t(time)+j)%pool.frames;
      const float phase=float(time-std::floor(time))-float(j);
      sources.emplace_back(float(pool.sprayOffset+2*k*stride),float(stride),phase,phase/pool.fps);
      sources.emplace_back(pool.center.y,float(pool.waveIndex),0,0);
      pc.sprays+=uint32_t(stride);
      ++pc.ranges;
      }
    }
  for(const auto& h:impacts) {
    if((h.foam && h.plume) || (h.p-camera).quadLength()>18000.f*18000.f)
      continue;
    sources.emplace_back(h.p.x,h.p.y,h.p.z,h.age+fraction);
    sources.emplace_back(h.v.x,h.v.y,h.v.z,h.seed);
    sources.emplace_back(h.strength,h.diverted ? 1.f : 0.f,h.foam ? 1.f : 0.f,h.plume ? 1.f : 0.f);
    ++pc.impacts;
    }
  const size_t count=visible.size()+draw.size()+pc.impacts+pc.sprays;
  if(count==0 || count>262144) {
    pc={};
    return false;
    }
  pc.count=uint32_t(count);
  pc.groups=(pc.count+63)/64;
  auto reserve=[](Tempest::StorageBuffer& buf,size_t bytes,bool host=false) {
    if(buf.byteSize()>=bytes)
      return;
    Resources::recycle(std::move(buf));
    auto heap=host ? Tempest::BufferHeap::Upload : Tempest::BufferHeap::Device;
    buf=Resources::device().ssbo(heap,Tempest::Uninitialized,std::bit_ceil(bytes));
    };
  reserve(frame.input,sources.size()*sizeof(sources[0]),true);
  frame.input.update(sources.data(),0,sources.size()*sizeof(sources[0]));
  reserve(frame.scan,(count+pc.groups+1)*16);
  reserve(frame.commands,3*16);
  // Match scratchIndex in waterfall_expand.comp. Patches and baked spray
  // emit one particle, parcels up to four, impacts a drop and a plume.
  const size_t lobes=count+3*pc.parcels+pc.impacts;
  reserve(frame.scratch,lobes*sizeof(Waterfalls::Particle));
  // Prefix writes the three layer starts in the last scan entry.
  // Scatter copies each emitted particle exactly once.
  reserve(gpu[slot],lobes*sizeof(Waterfalls::Particle));
  if(FrameProfile::enabled()) {
    FrameProfile::add(FrameProfile::Amount::FallsSources,count);
    FrameProfile::add(FrameProfile::Amount::FallsScratchBytes,frame.scratch.byteSize());
    FrameProfile::add(FrameProfile::Amount::FallsOutputBytes,gpu[slot].byteSize());
    }
  return true;
  }

void WaterfallStream::prepare(Vec camera,uint8_t frame,bool compute,const Tempest::Matrix4x4& viewProject) {
  FrameProfile::Scope waterPrepare(FrameProfile::Zone::WaterPrepare);
  draw.clear();
  softCount=0;
  fineCount=0;
  if(empty())
    return;
  eye=camera;
  haveEye=true;
  // A camera cut may arrive after the last physics step.
  for(size_t i=0;i<pools.size();++i)
    if(!pools[i].active && pools[i].near(camera,20000.f))
      wake(i);
  slot=frame%gpu.size();
  FrameProfile::add(FrameProfile::Amount::FallsSlot,slot);
  { FrameProfile::Scope timing(FrameProfile::Zone::WaterFoam); prepareWaves(camera,viewProject); }
  visualGpu[slot].push={};
  {
    FrameProfile::Scope timing(FrameProfile::Zone::WaterVisual);
    if(!compute || atlas.isEmpty() || !prepareVisual(camera,viewProject))
      render(camera,fraction);
    }
  { FrameProfile::Scope timing(FrameProfile::Zone::FallsSkin); prepareSkin(camera); }
  if(indirect() || draw.empty())
    return;
  // One buffer, three disjoint draws. Only broad cores and mist tolerate
  // the coarsest grid. Keep refracting volumes together with the skin.
  auto sharp=std::partition(draw.begin(),draw.end(),[](const Waterfalls::Particle& p) {
    return p.params[2]>=3.f || (p.params[2]==0.f && p.extra[3]>=6.f);
    });
  softCount=uint32_t(sharp-draw.begin());
  // Small drops peeled from the curtain and ballistic spray have radii
  // up to 3.5 cm. Larger wisps are diffuse. Use physical size so a camera
  // move never switches an individual drop between sampling grids.
  auto fine=std::partition(sharp,draw.end(),[](const Waterfalls::Particle& p) {
    return !(p.params[2]==2.f || (p.params[2]==1.f && p.params[0]<=3.5f));
    });
  fineCount=uint32_t(draw.end()-fine);
  auto& buffer = gpu[slot];
  const auto bytes = draw.size()*sizeof(draw[0]);
  if(buffer.byteSize()<bytes) {
    Resources::recycle(std::move(buffer));
    buffer = Resources::device().ssbo(Tempest::Uninitialized,bytes*2);
    }
  buffer.update(draw.data(),0,bytes);
  }
