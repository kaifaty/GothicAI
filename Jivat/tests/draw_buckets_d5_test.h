#pragma once

// D5 contract: 32-bit DrawBuckets IDs (> 65535), O(1) lookup/dedup/invalidate/free-list reuse,
// and 32-bit bucket IDs through LandscapeBlend::packSeamGrid / nearestSeam.
#include "graphics/gputable.h"
#include "graphics/landscapeblend.h"
#include "graphics/skinwrinkle.h"

// Every sequence of edits leaves the GPU's table equal to the CPU's; a table that fits keeps its buffer.
inline void gpuTablePatches(Tempest::Device& device) {
  Resources resources(device);
  Shaders   shaders;
  shaders.waitCompiler();

  struct Record { uint32_t v[11]; };
  GpuTable            table;
  std::vector<Record> cpu(5);
  uint32_t            seed = 1, frame = 0;
  const auto random = [&](size_t n) { seed = seed*1664525u + 1013904223u; return size_t(seed>>8)%n; };
  const auto commit = [&](const char* what) {
    auto command = device.commandBuffer();
    { auto encoder = command.startEncoding(device); table.commit(encoder, uint8_t(frame++%Resources::MaxFramesInFlight), cpu); }
    device.submit(command).wait();
    std::vector<Record> gpu(cpu.size());
    device.readBytes(table.ssbo(), gpu.data(), gpu.size()*sizeof(Record));
    require(std::memcmp(gpu.data(), cpu.data(), cpu.size()*sizeof(Record))==0, what);
    };
  const auto fill = [&](size_t i) { for(auto& v:cpu[i].v) v = uint32_t(random(size_t(1)<<24)); };

  for(size_t i=0; i<cpu.size(); ++i)
    fill(i);
  commit("the first commit must upload the whole table");
  size_t grown = 0;
  for(int step=0; step<48; ++step) {
    const size_t before = table.ssbo().byteSize();
    if(step%8==7)
      cpu.resize(cpu.size()/2+1);
    else if(step%3==0)
      cpu.resize(cpu.size()+random(4000));
    for(size_t n=random(6); n>0; --n)
      fill(random(cpu.size()));
    commit("a patched table must match the records of the CPU");
    if(table.ssbo().byteSize()==before)
      continue;
    require(before<cpu.size()*sizeof(Record), "a table that fits must keep its buffer");
    ++grown;
    }
  require(grown>0 && grown<8, "a growing table must replace its buffer in geometric steps");
  }

// Buckets that come and go leave the GPU with the records and the texture slots a full rebuild would write, in the
// bank of every frame in flight, although each publication rewrites its own buckets only.
inline void drawBucketsIncremental(Tempest::Device& device) {
  Resources resources(device);
  Shaders   shaders;
  shaders.waitCompiler();

  std::vector<Tempest::Texture2d> colors;
  for(uint8_t i=0; i<6; ++i) {
    Tempest::Pixmap pm(1,1,Tempest::TextureFormat::RGBA8);
    const uint8_t px[4] = {uint8_t(40*i),uint8_t(255-40*i),i,255};
    std::memcpy(pm.data(),px,sizeof(px));
    colors.push_back(device.texture(pm,false));
    }
  const auto rgba = [](size_t i) { return uint32_t(40*i) | (uint32_t(255-40*i)<<8) | (uint32_t(i)<<16) | 0xff000000u; };

  Material base;
  base.alpha = Material::Solid;
  std::vector<std::unique_ptr<StaticMesh>> meshes;
  for(size_t i=0; i<24; ++i) {
    std::vector<Resources::Vertex> verts = {
      {{0,0,0},{0,0,1},{0,0},0xffffffffu}, {{float(i+1),0,0},{0,0,1},{1,0},0xffffffffu}, {{0,1,0},{0,0,1},{0,1},0xffffffffu}};
    meshes.push_back(std::make_unique<StaticMesh>(base,std::move(verts),std::vector<uint32_t>{0,1,2}));
    }

  DrawBuckets buckets;
  uint32_t    seed = 7;
  const auto  random = [&](size_t n) { seed = seed*1664525u + 1013904223u; return size_t(seed>>8)%n; };
  const auto  commit = [&](uint8_t frame) {
    auto command = device.commandBuffer();
    { auto encoder = command.startEncoding(device); buckets.commit(encoder,frame); }
    device.submit(command).wait();
    };
  const auto  records = [&] {
    std::vector<uint32_t> ret(buckets.buckets().size()*176/sizeof(uint32_t));
    device.readBytes(buckets.ssbo(),ret.data(),ret.size()*sizeof(uint32_t));
    return ret;
    };
  const auto  probe  = descriptorColorProbe(device);
  auto        output = device.ssbo(Tempest::Uninitialized,2*sizeof(uint32_t));

  for(int step=0; step<40; ++step) {
    for(size_t n=random(6); n>0; --n)
      buckets.invalidate(*meshes[random(meshes.size())]);
    for(size_t n=1+random(8); n>0; --n) {
      Material m = base;
      m.tex     = &colors[random(colors.size())];
      m.uvScale = 1.f+float(random(5));
      if(random(4)==0) {
        m.frames       = {&colors[random(colors.size())],&colors[random(colors.size())]};
        m.texAniFPSInv = 100;
        }
      buckets.alloc(m,*meshes[random(meshes.size())]);
      }
    const auto frame = uint8_t(step%Resources::MaxFramesInFlight);
    commit(frame);
    if(buckets.buckets().size()>=2 && Shaders::options().doBindless &&
       buckets.buckets()[0].mat.tex!=nullptr && buckets.buckets()[1].mat.tex!=nullptr) {
      auto command = device.commandBuffer();
      {
      auto encoder = command.startEncoding(device);
      encoder.setPipeline(probe);
      encoder.setBinding(0,buckets.textures());
      encoder.setBinding(1,output);
      encoder.dispatch(1);
      }
      device.submit(command).wait();
      std::array<uint32_t,2> seen{};
      device.readBytes(output,seen.data(),sizeof(seen));
      for(size_t i=0; i<seen.size(); ++i)
        require(seen[i]==rgba(size_t(buckets.buckets()[i].mat.tex-colors.data())),
                "each frame bank must sample the texture its bucket has now");
      }
    }

  // Every record but the places of the runs, which depend on the order of the edits
  const auto kept     = records();
  const bool wrinkles = SkinWrinkle::enabled();
  SkinWrinkle::setEnabled(!wrinkles);
  Material m = base;
  m.tex     = &colors[0];
  m.uvScale = 100.f;
  buckets.invalidate(*meshes[0]);
  buckets.alloc(m,*meshes[0]);
  const auto before = buckets.buckets().size();
  commit(0);
  const auto rebuilt = records();
  SkinWrinkle::setEnabled(wrinkles);
  size_t same = 0;
  constexpr size_t Words = 176/sizeof(uint32_t), DiffuseFrames = 17;
  for(size_t id=0; id<std::min(before,kept.size()/Words); ++id) {
    const auto& b = buckets.buckets()[id];
    if(b.staticMesh==meshes[0].get() || b.staticMesh==nullptr)
      continue;
    for(size_t w=0; w<Words; ++w)
      require(w==DiffuseFrames || kept[id*Words+w]==rebuilt[id*Words+w], "an incremental record must equal a rebuilt one");
    ++same;
    }
  require(same>4, "the comparison must cover live buckets");
  }

inline void drawBuckets32BitO1(Tempest::Device& device) {
  Resources resources(device);
  Shaders shaders;
  shaders.waitCompiler();

  Material baseMat;
  baseMat.tex   = &Resources::fallbackTexture();
  baseMat.alpha = Material::Solid;

  auto makeTriMesh = [&]() {
    std::vector<Resources::Vertex> verts = {
      {{0,0,0},{0,0,1},{0,0},0xffffffffu},
      {{1,0,0},{0,0,1},{1,0},0xffffffffu},
      {{0,1,0},{0,0,1},{0,1},0xffffffffu},
      };
    return StaticMesh(baseMat, std::move(verts), {0,1,2});
    };

  StaticMesh meshA = makeTriMesh();
  StaticMesh meshB = makeTriMesh();

  constexpr uint32_t Count = 70000u; // strictly above uint16_t max (65535)
  DrawBuckets buckets;

  // Allocate 1 bucket on meshB first (slot 0), then 70,000 distinct buckets on meshA (slots 1..70000).
  auto idB = buckets.alloc(baseMat, meshB);
  require(idB.toInt()==0u, "first bucket must take slot 0");

  std::vector<DrawBuckets::Id> idsA;
  idsA.reserve(Count);
  for(uint32_t i=0; i<Count; ++i) {
    Material m = baseMat;
    m.uvScale = 1.f + float(i);
    idsA.push_back(buckets.alloc(m, meshA));
    }
  require(buckets.buckets().size()==size_t(Count)+1u, "DrawBuckets must hold > 65535 live buckets");
  require(idsA.back().toInt()==Count, "32-bit bucket ID past 65535 must not truncate");

  // O(1) deduplication on repeated alloc.
  {
    Material m = baseMat;
    m.uvScale = 1.f + float(Count - 1u);
    auto dup = buckets.alloc(m, meshA);
    require(dup.toInt()==Count && buckets.buckets().size()==size_t(Count)+1u,
            "duplicate alloc past 65535 must return the exact same 32-bit bucket ID");
  }

  // O(1) invalidate(meshA) must clear all meshA slots while preserving meshB.
  buckets.invalidate(meshA);
  require(buckets.buckets()[0].staticMesh==&meshB, "invalidating meshA must preserve meshB");
  require(buckets.buckets()[Count].staticMesh==nullptr, "invalidated slot past 65535 must be cleared");

  // O(1) free-list reuse: allocating Count new buckets must reuse freed slots without growing the vector.
  idsA.clear();
  for(uint32_t i=0; i<Count; ++i) {
    Material m = baseMat;
    m.uvScale = 100000.f + float(i);
    idsA.push_back(buckets.alloc(m, meshA));
    }
  require(buckets.buckets().size()==size_t(Count)+1u,
          "re-allocating after invalidate must reuse freed slots in O(1) without growing bucketsCpu");

  // 32-bit bucket IDs through LandscapeBlend::packSeamGrid & nearestSeam.
  {
    LandscapeBlend::SeamSeg seg;
    seg.ax = 0.f; seg.ay = 0.f; seg.az = 0.f;
    seg.bx = 200.f; seg.by = 0.f; seg.bz = 0.f;
    seg.bucketA = 70001u;
    seg.bucketB = 80002u;
    seg.matKeyA = 1u;
    seg.matKeyB = 2u;
    seg.clsA    = LandscapeBlend::Class::Ground;
    seg.clsB    = LandscapeBlend::Class::Rock;
    const auto grid = LandscapeBlend::packSeamGrid(std::span(&seg, 1u));
    const auto hitA = LandscapeBlend::nearestSeam(grid, {100.f, 0.f, 10.f}, 1u, LandscapeBlend::Class::Ground);
    const auto hitB = LandscapeBlend::nearestSeam(grid, {100.f, 0.f, 10.f}, 2u, LandscapeBlend::Class::Rock);
    require(hitA.found && hitA.otherBucket==80002u, "packSeamGrid/nearestSeam must preserve 32-bit bucketB > 65535");
    require(hitB.found && hitB.otherBucket==70001u, "packSeamGrid/nearestSeam must preserve 32-bit bucketA > 65535");
  }

  std::cout << "draw buckets D5: 32-bit IDs (70000), O(1) dedup/invalidate/reuse and 32-bit seam grid OK\n";
  }
