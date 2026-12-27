// Stand-alone Vulkan bench for the trial shallow-water solver. See run.py.
// Every state is a plain float32 file, rows along Z, columns along X.
#include <vulkan/vulkan.h>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <map>
#include <string>
#include <vector>

#define VK(x) do { VkResult r_=(x); if(r_!=VK_SUCCESS){ std::printf("vk %d at %d\n",int(r_),__LINE__); std::exit(1);} } while(0)

struct Push { int32_t sx,sz,ox,oz; float dt,dx,hMax,vMax,manning2,srcRate,relax,pad; };
struct RiverPush { float dt,timeSec,ox,oz; int32_t shx,shz; float fox,foz,finv; uint32_t actors,reset,hasFlow; };
struct Img { VkImage i{}; VkImageView v{}; VkDeviceMemory m{}; uint32_t w=0,h=0; };
struct Buf { VkBuffer b{}; VkDeviceMemory m{}; void* p=nullptr; VkDeviceSize size=0; };
struct Pipe { VkPipeline p{}; VkPipelineLayout l{}; std::vector<VkDescriptorType> t; };
struct Bind { const Img* i=nullptr; const Buf* b=nullptr; };

static VkPhysicalDevice phys; static VkDevice dev; static VkQueue queue; static VkCommandPool pool;
static VkSampler lin; static PFN_vkCmdPushDescriptorSetKHR pushDs; static float tsPeriod;
static std::string dir;

static uint32_t memType(uint32_t bits, VkMemoryPropertyFlags f) {
  VkPhysicalDeviceMemoryProperties mp; vkGetPhysicalDeviceMemoryProperties(phys,&mp);
  for(uint32_t i=0;i<mp.memoryTypeCount;++i)
    if((bits>>i&1) && (mp.memoryTypes[i].propertyFlags&f)==f) return i;
  std::puts("no memory type"); std::exit(1);
  }
static Buf buffer(VkDeviceSize size, bool host) {
  Buf b; b.size=size;
  VkBufferCreateInfo c{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO}; c.size=size;
  c.usage=VK_BUFFER_USAGE_STORAGE_BUFFER_BIT|VK_BUFFER_USAGE_TRANSFER_SRC_BIT|VK_BUFFER_USAGE_TRANSFER_DST_BIT;
  VK(vkCreateBuffer(dev,&c,nullptr,&b.b));
  VkMemoryRequirements r; vkGetBufferMemoryRequirements(dev,b.b,&r);
  VkMemoryAllocateInfo a{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO}; a.allocationSize=r.size;
  a.memoryTypeIndex=memType(r.memoryTypeBits, host ? VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT|VK_MEMORY_PROPERTY_HOST_COHERENT_BIT|VK_MEMORY_PROPERTY_HOST_CACHED_BIT : VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
  VK(vkAllocateMemory(dev,&a,nullptr,&b.m)); VK(vkBindBufferMemory(dev,b.b,b.m,0));
  if(host) VK(vkMapMemory(dev,b.m,0,VK_WHOLE_SIZE,0,&b.p));
  return b;
  }
static Img image(uint32_t w, uint32_t h, VkFormat f) {
  Img o; o.w=w; o.h=h;
  VkImageCreateInfo c{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO}; c.imageType=VK_IMAGE_TYPE_2D; c.format=f; c.extent={w,h,1};
  c.mipLevels=c.arrayLayers=1; c.samples=VK_SAMPLE_COUNT_1_BIT;
  c.usage=VK_IMAGE_USAGE_STORAGE_BIT|VK_IMAGE_USAGE_SAMPLED_BIT|VK_IMAGE_USAGE_TRANSFER_SRC_BIT|VK_IMAGE_USAGE_TRANSFER_DST_BIT;
  if(f==VK_FORMAT_R8G8B8A8_UNORM) c.usage&=~VK_IMAGE_USAGE_STORAGE_BIT;
  VK(vkCreateImage(dev,&c,nullptr,&o.i));
  VkMemoryRequirements r; vkGetImageMemoryRequirements(dev,o.i,&r);
  VkMemoryAllocateInfo a{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO}; a.allocationSize=r.size;
  a.memoryTypeIndex=memType(r.memoryTypeBits,VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
  VK(vkAllocateMemory(dev,&a,nullptr,&o.m)); VK(vkBindImageMemory(dev,o.i,o.m,0));
  VkImageViewCreateInfo v{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO}; v.image=o.i; v.viewType=VK_IMAGE_VIEW_TYPE_2D; v.format=f;
  v.subresourceRange={VK_IMAGE_ASPECT_COLOR_BIT,0,1,0,1};
  VK(vkCreateImageView(dev,&v,nullptr,&o.v));
  return o;
  }
static VkCommandBuffer begin() {
  VkCommandBufferAllocateInfo a{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO}; a.commandPool=pool; a.commandBufferCount=1;
  VkCommandBuffer c; VK(vkAllocateCommandBuffers(dev,&a,&c));
  VkCommandBufferBeginInfo b{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO}; VK(vkBeginCommandBuffer(c,&b));
  return c;
  }
static VkFence submit(VkCommandBuffer c) {
  VK(vkEndCommandBuffer(c));
  VkFenceCreateInfo f{VK_STRUCTURE_TYPE_FENCE_CREATE_INFO}; VkFence fence; VK(vkCreateFence(dev,&f,nullptr,&fence));
  VkSubmitInfo s{VK_STRUCTURE_TYPE_SUBMIT_INFO}; s.commandBufferCount=1; s.pCommandBuffers=&c;
  VK(vkQueueSubmit(queue,1,&s,fence));
  return fence;
  }
static void wait(VkFence f) { VK(vkWaitForFences(dev,1,&f,VK_TRUE,UINT64_MAX)); vkDestroyFence(dev,f,nullptr); }
static void barrier(VkCommandBuffer c) {
  VkMemoryBarrier m{VK_STRUCTURE_TYPE_MEMORY_BARRIER};
  m.srcAccessMask=VK_ACCESS_SHADER_WRITE_BIT|VK_ACCESS_TRANSFER_WRITE_BIT;
  m.dstAccessMask=VK_ACCESS_SHADER_READ_BIT|VK_ACCESS_SHADER_WRITE_BIT|VK_ACCESS_TRANSFER_READ_BIT|VK_ACCESS_TRANSFER_WRITE_BIT|VK_ACCESS_HOST_READ_BIT;
  const VkPipelineStageFlags s=VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT|VK_PIPELINE_STAGE_TRANSFER_BIT;
  vkCmdPipelineBarrier(c,s,s|VK_PIPELINE_STAGE_HOST_BIT,0,1,&m,0,nullptr,0,nullptr);
  }
static void toGeneral(VkCommandBuffer c, const Img& i) {
  VkImageMemoryBarrier m{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER}; m.newLayout=VK_IMAGE_LAYOUT_GENERAL; m.image=i.i;
  m.srcQueueFamilyIndex=m.dstQueueFamilyIndex=VK_QUEUE_FAMILY_IGNORED; m.dstAccessMask=VK_ACCESS_TRANSFER_WRITE_BIT|VK_ACCESS_SHADER_READ_BIT|VK_ACCESS_SHADER_WRITE_BIT;
  m.subresourceRange={VK_IMAGE_ASPECT_COLOR_BIT,0,1,0,1};
  vkCmdPipelineBarrier(c,VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT,VK_PIPELINE_STAGE_ALL_COMMANDS_BIT,0,0,nullptr,0,nullptr,1,&m);
  VkClearColorValue z{}; vkCmdClearColorImage(c,i.i,VK_IMAGE_LAYOUT_GENERAL,&z,1,&m.subresourceRange); barrier(c);
  }
static void copy(VkCommandBuffer c, const Img& i, const Buf& b, bool read) {
  VkBufferImageCopy r{}; r.imageSubresource={VK_IMAGE_ASPECT_COLOR_BIT,0,0,1}; r.imageExtent={i.w,i.h,1};
  if(read) vkCmdCopyImageToBuffer(c,i.i,VK_IMAGE_LAYOUT_GENERAL,b.b,1,&r);
  else     vkCmdCopyBufferToImage(c,b.b,i.i,VK_IMAGE_LAYOUT_GENERAL,1,&r);
  barrier(c);
  }
static void upload(const Img& i, const void* d, size_t bytes) {
  Buf b=buffer(bytes,true); std::memcpy(b.p,d,bytes);
  auto c=begin(); toGeneral(c,i); copy(c,i,b,false); wait(submit(c));
  }
static Pipe pipe(const std::string& name, std::vector<VkDescriptorType> t, uint32_t pushSize) {
  Pipe o; o.t=t;
  std::ifstream f(dir+"/"+name+".spv",std::ios::binary); std::vector<char> code((std::istreambuf_iterator<char>(f)),{});
  if(code.empty()) { std::printf("no shader %s\n",name.c_str()); std::exit(1); }
  std::vector<VkDescriptorSetLayoutBinding> b;
  for(uint32_t i=0;i<t.size();++i) b.push_back({i,t[i],1,VK_SHADER_STAGE_COMPUTE_BIT,nullptr});
  VkDescriptorSetLayoutCreateInfo d{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};
  d.flags=VK_DESCRIPTOR_SET_LAYOUT_CREATE_PUSH_DESCRIPTOR_BIT_KHR; d.bindingCount=uint32_t(b.size()); d.pBindings=b.data();
  VkDescriptorSetLayout dl; VK(vkCreateDescriptorSetLayout(dev,&d,nullptr,&dl));
  VkPushConstantRange r{VK_SHADER_STAGE_COMPUTE_BIT,0,pushSize};
  VkPipelineLayoutCreateInfo l{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO}; l.setLayoutCount=1; l.pSetLayouts=&dl;
  l.pushConstantRangeCount=pushSize?1:0; l.pPushConstantRanges=&r;
  VK(vkCreatePipelineLayout(dev,&l,nullptr,&o.l));
  VkShaderModuleCreateInfo m{VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO}; m.codeSize=code.size(); m.pCode=reinterpret_cast<uint32_t*>(code.data());
  VkComputePipelineCreateInfo c{VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO}; c.layout=o.l;
  c.stage={VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO}; c.stage.stage=VK_SHADER_STAGE_COMPUTE_BIT; c.stage.pName="main";
  VK(vkCreateShaderModule(dev,&m,nullptr,&c.stage.module));
  VK(vkCreateComputePipelines(dev,VK_NULL_HANDLE,1,&c,nullptr,&o.p));
  return o;
  }
static void run(VkCommandBuffer c, const Pipe& p, const std::vector<Bind>& in, const void* push, uint32_t ps, uint32_t gx, uint32_t gy) {
  std::vector<VkDescriptorImageInfo> ii(in.size()); std::vector<VkDescriptorBufferInfo> bi(in.size()); std::vector<VkWriteDescriptorSet> w;
  for(uint32_t i=0;i<in.size();++i) {
    VkWriteDescriptorSet s{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET}; s.dstBinding=i; s.descriptorCount=1; s.descriptorType=p.t[i];
    if(in[i].i) { ii[i]={p.t[i]==VK_DESCRIPTOR_TYPE_STORAGE_IMAGE?VK_NULL_HANDLE:lin,in[i].i->v,VK_IMAGE_LAYOUT_GENERAL}; s.pImageInfo=&ii[i]; }
    else        { bi[i]={in[i].b->b,0,VK_WHOLE_SIZE}; s.pBufferInfo=&bi[i]; }
    w.push_back(s);
    }
  vkCmdBindPipeline(c,VK_PIPELINE_BIND_POINT_COMPUTE,p.p);
  pushDs(c,VK_PIPELINE_BIND_POINT_COMPUTE,p.l,0,uint32_t(w.size()),w.data());
  if(ps) vkCmdPushConstants(c,p.l,VK_SHADER_STAGE_COMPUTE_BIT,0,ps,push);
  vkCmdDispatch(c,gx,gy,1); barrier(c);
  }
static void init() {
  VkApplicationInfo a{VK_STRUCTURE_TYPE_APPLICATION_INFO}; a.apiVersion=VK_API_VERSION_1_2;
  VkInstanceCreateInfo c{VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO}; c.pApplicationInfo=&a;
  const char* layer="VK_LAYER_KHRONOS_validation";
  if(std::getenv("PROBE_VALIDATE")) { c.enabledLayerCount=1; c.ppEnabledLayerNames=&layer; }
  VkInstance inst; VK(vkCreateInstance(&c,nullptr,&inst));
  uint32_t n=0; vkEnumeratePhysicalDevices(inst,&n,nullptr); std::vector<VkPhysicalDevice> d(n); vkEnumeratePhysicalDevices(inst,&n,d.data());
  VkPhysicalDeviceProperties pr{};
  for(auto i:d) { vkGetPhysicalDeviceProperties(i,&pr); phys=i; if(pr.deviceType==VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU) break; }
  tsPeriod=pr.limits.timestampPeriod;
  std::printf("{\"gpu\":\"%s\",\"driver\":%u,\"tsPeriodNs\":%g}\n",pr.deviceName,pr.driverVersion,tsPeriod);
  float prio=1; VkDeviceQueueCreateInfo q{VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO}; q.queueCount=1; q.pQueuePriorities=&prio; // family 0 is graphics+compute on NVIDIA, as in the game
  const char* ext=VK_KHR_PUSH_DESCRIPTOR_EXTENSION_NAME;
  VkPhysicalDeviceFeatures f{}; f.shaderStorageImageExtendedFormats=VK_TRUE;
  VkDeviceCreateInfo dc{VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO}; dc.queueCreateInfoCount=1; dc.pQueueCreateInfos=&q; dc.enabledExtensionCount=1; dc.ppEnabledExtensionNames=&ext; dc.pEnabledFeatures=&f;
  VK(vkCreateDevice(phys,&dc,nullptr,&dev)); vkGetDeviceQueue(dev,0,0,&queue);
  VkCommandPoolCreateInfo p{VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO}; VK(vkCreateCommandPool(dev,&p,nullptr,&pool));
  VkSamplerCreateInfo s{VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO}; s.magFilter=s.minFilter=VK_FILTER_LINEAR; VK(vkCreateSampler(dev,&s,nullptr,&lin));
  pushDs=PFN_vkCmdPushDescriptorSetKHR(vkGetDeviceProcAddr(dev,"vkCmdPushDescriptorSetKHR"));
  }

int main(int argc, char** argv) {
  std::map<std::string,std::string> a;
  for(int i=1;i+1<argc;i+=2) a[argv[i]]=argv[i+1];
  auto num=[&](const char* k,double d){ return a.count(k)?std::atof(a[k].c_str()):d; };
  dir=a["dir"]; init();
  const uint32_t nx=uint32_t(num("nx",512)), nz=uint32_t(num("nz",512)), cells=nx*nz;
  auto load=[&](const char* n){ std::vector<float> v(cells); std::ifstream f(a["in"]+"_"+n+".f32",std::ios::binary); f.read(reinterpret_cast<char*>(v.data()),cells*4); if(!f){std::printf("no input %s\n",n);std::exit(1);} return v; };
  const std::string var=a.count("var")?a["var"]:"win16";
  const bool f32=var.find("32")!=std::string::npos;
  const auto S=VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, O=VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, B=VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
  const std::vector<VkDescriptorType> lay={S,S,S,S,S,S,O};
  Pipe vel=pipe("VEL_"+var,lay,sizeof(Push)), lim=pipe("LIM_"+var,lay,sizeof(Push)), dep=pipe("DEPTH_"+var,lay,sizeof(Push)), srf=pipe("SURF_"+var,lay,sizeof(Push));
  Pipe trash=pipe("trash",{B},0), river=pipe("river_sim",{S,O,S,B},sizeof(RiverPush));

  auto bed=load("bed"), h0=load("h"), src=load("src");
  const VkFormat R=VK_FORMAT_R32_SFLOAT, V=f32?VK_FORMAT_R32G32_SFLOAT:VK_FORMAT_R16G16_SFLOAT, F=VK_FORMAT_R16G16B16A16_SFLOAT;
  Img H[2]={image(nx,nz,R),image(nx,nz,R)}, U[2]={image(nx,nz,V),image(nx,nz,V)}, SF[2]={image(nx,nz,F),image(nx,nz,F)};
  Img bedI=image(nx,nz,R), rest=image(nx,nz,VK_FORMAT_R32G32B32A32_SFLOAT), K=image(nx,nz,VK_FORMAT_R16_SFLOAT);
  { auto c=begin(); for(auto* i:{&H[1],&U[0],&U[1],&SF[0],&SF[1],&K}) toGeneral(c,*i); wait(submit(c)); }
  upload(H[0],h0.data(),cells*4); upload(bedI,bed.data(),cells*4);
  { std::vector<float> r(cells*4); for(uint32_t i=0;i<cells;++i) { r[i*4]=h0[i]; r[i*4+3]=src[i]; } upload(rest,r.data(),r.size()*4); }

  Push p{}; p.sx=int(nx); p.sz=int(nz); p.dt=float(num("dt",1./60)); p.dx=float(num("dx",.25)); p.ox=int(num("ox",0)); p.oz=int(num("oz",0));
  p.hMax=float(num("hmax",1e9)); p.vMax=.5f*p.dx/p.dt; p.manning2=float(num("manning",.045)); p.manning2*=p.manning2; p.srcRate=float(num("src",0)); p.relax=float(num("relax",.1));
  int h=0,u=0,s=0; const uint32_t gx=(nx+7)/8, gz=(nz+7)/8;
  auto binds=[&](const Img& o){ return std::vector<Bind>{{&H[h]},{&U[u]},{&bedI},{&rest},{&K},{&SF[s]},{&o}}; };
  auto doVel=[&](VkCommandBuffer c){ run(c,vel,binds(U[1-u]),&p,sizeof p,gx,gz); u=1-u; };
  auto doLim=[&](VkCommandBuffer c){ run(c,lim,binds(K),&p,sizeof p,gx,gz); };
  auto doDep=[&](VkCommandBuffer c){ run(c,dep,binds(H[1-h]),&p,sizeof p,gx,gz); h=1-h; };
  auto doSrf=[&](VkCommandBuffer c){ run(c,srf,binds(SF[1-s]),&p,sizeof p,gx,gz); s=1-s; };

  // Plain simulation: warm-up for the timing, or the whole job when validating
  for(int left=int(num("steps",0)); left>0;) {
    const int n=std::min(left,200); left-=n; auto c=begin();
    for(int i=0;i<n;++i) { doVel(c); doLim(c); doDep(c); }
    wait(submit(c)); vkResetCommandPool(dev,pool,0);
    }

  if(const int frames=int(num("frames",0))) {
    const int sub=int(num("sub",1)), bat=25, T=3*sub+4; // 0 start, 3 per substep, surface, copy, ripple solver
    const bool useTrash=num("trash",0)!=0;
    Buf big=buffer(VkDeviceSize(64)<<20,false), host=buffer(cells*16,true), act=buffer(20*32,true);
    Img rv[2]={image(256,256,F),image(256,256,F)}, flow=image(128,128,VK_FORMAT_R8G8B8A8_UNORM);
    { auto c=begin(); toGeneral(c,rv[0]); toGeneral(c,rv[1]); wait(submit(c)); }
    { std::vector<uint8_t> f(128*128*4); for(size_t i=0;i<f.size();i+=4){f[i]=160;f[i+1]=140;f[i+2]=80;f[i+3]=double(i/4%128)<128*num("rwet",1)?255:0;} upload(flow,f.data(),f.size()); }
    float* ac=static_cast<float*>(act.p); for(int i=0;i<20;++i){ float v[8]={200.f+i*140.f,300.f+i*130.f,45,0,120,60,130,i<num("rfalls",4)?2.f:1.f}; std::memcpy(ac+i*8,v,32); }
    VkQueryPoolCreateInfo q{VK_STRUCTURE_TYPE_QUERY_POOL_CREATE_INFO}; q.queryType=VK_QUERY_TYPE_TIMESTAMP; q.queryCount=uint32_t(bat*T);
    VkQueryPool qp[2]; for(auto& i:qp) VK(vkCreateQueryPool(dev,&q,nullptr,&i));
    std::vector<std::vector<double>> t(T); // T-1 passes and the solver total
    VkFence fence[2]{}; int r=0;
    auto collect=[&](int b){ if(!fence[b]) return; wait(fence[b]); fence[b]=VK_NULL_HANDLE; std::vector<uint64_t> v(bat*T);
      VK(vkGetQueryPoolResults(dev,qp[b],0,bat*T,v.size()*8,v.data(),8,VK_QUERY_RESULT_64_BIT|VK_QUERY_RESULT_WAIT_BIT));
      for(int f=0;f<bat;++f) { auto* x=&v[f*T]; for(int i=1;i<T;++i) t[i-1].push_back((x[i]-x[i-1])*tsPeriod*1e-6); t[T-1].push_back((x[3*sub+1]-x[0])*tsPeriod*1e-6); } };
    for(int done=0,b=0;done<frames;done+=bat,b=1-b) {
      collect(b); auto c=begin(); vkCmdResetQueryPool(c,qp[b],0,bat*T);
      for(int f=0;f<bat;++f) {
        uint32_t k=uint32_t(f*T); auto ts=[&]{ vkCmdWriteTimestamp(c,VK_PIPELINE_STAGE_ALL_COMMANDS_BIT,qp[b],k++); };
        if(useTrash) run(c,trash,{{nullptr,&big}},nullptr,0,uint32_t(big.size/16/64),1);
        ts();
        for(int i=0;i<sub;++i) { doVel(c); ts(); doLim(c); ts(); doDep(c); ts(); }
        doSrf(c); ts(); copy(c,H[h],host,true); ts();
        RiverPush rp{}; rp.dt=1.f/60; rp.timeSec=(done+f)/60.f; rp.finv=1.f/9600; rp.actors=uint32_t(num("ractors",20)); rp.hasFlow=1;
        run(c,river,{{&rv[r]},{&rv[1-r]},{&flow},{nullptr,&act}},&rp,sizeof rp,16,16); r=1-r; ts();
        }
      fence[b]=submit(c);
      }
    collect(0); collect(1);
    auto pr=[&](const char* n, std::vector<double> v, bool last=false){ std::sort(v.begin(),v.end()); std::printf("\"%s\":[%.4f,%.4f]%s",n,v[v.size()/2],v[size_t(v.size()*.95)],last?"":","); };
    std::printf("{\"time_ms_p50_p95\":{");
    pr("vel",t[0]); pr("lim",t[1]); pr("depth",t[2]); pr("surf",t[3*sub]); pr("copy",t[3*sub+1]); pr("river_sim",t[3*sub+2]); pr("total",t[T-1],true);
    std::printf("},\"frames\":%zu}\n",t[0].size());
    }

  if(a.count("out")) {
    Buf b=buffer(cells*16,true);
    auto dump=[&](const Img& i,const char* n,size_t bytes){ auto c=begin(); copy(c,i,b,true); wait(submit(c)); std::ofstream(a["out"]+"_"+n,std::ios::binary).write(static_cast<char*>(b.p),std::streamsize(bytes)); };
    dump(H[h],"h.f32",cells*4); dump(U[u],f32?"uv.f32":"uv.f16",cells*(f32?8:4)); dump(SF[s],"surf.f16",cells*8);
    }
  std::puts("done");
  return 0;
  }
