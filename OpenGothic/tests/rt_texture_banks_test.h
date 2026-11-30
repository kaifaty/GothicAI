#pragma once

// Contract for RtScene banked bindless texture descriptor updates (#1281):
// - texture level/payload changes patch only affected bucket slots in place per frame bank (no full array rebuild);
// - changes to textures not referenced by RtScene do zero descriptor work;
// - adding a new bucket marks all banks for rebuild and updates each bank once on its next frame.
inline void rtTextureBanksTest(Tempest::Device& device, ChunkResidency& residency,
                               const Material& tracked, const Material& unrelated) {
  static_assert(Resources::MaxFramesInFlight>=2,"bank isolation test needs at least two frame banks");
  require(tracked.tex!=nullptr && unrelated.tex!=nullptr && tracked.tex!=unrelated.tex,
          "RT bank test must use distinct tracked and unrelated texture identities");
  setenv("OPENGOTHIC_TEXTURE_STREAMING","1",1);
  setenv("OPENGOTHIC_TEXTURE_BUDGET_MB","0",1);
  Resources::configureTextures();

  std::vector<Resources::Vertex> verts={
    {{0,0,0},{0,0,1},{0,0},0xffffffffu},
    {{1,0,0},{0,0,1},{1,0},0xffffffffu},
    {{0,1,0},{0,0,1},{0,1},0xffffffffu}};
  StaticMesh meshA(tracked,verts,{0,1,2});
  StaticMesh meshB(tracked,verts,{0,1,2});
  StaticMesh meshC(unrelated,verts,{0,1,2});
  auto blasA=Resources::blas(meshA.vbo,meshA.ibo,0,3);
  if(blasA.isEmpty())
    return; // GPU without ray-query acceleration structures
  auto blasB=Resources::blas(meshB.vbo,meshB.ibo,0,3);
  auto blasC=Resources::blas(meshC.vbo,meshC.ibo,0,3);
  require(!blasB.isEmpty() && !blasC.isEmpty(),"RT bank test meshes must build BLAS");

  // Reload both textures to full 4x4 before testing selective eviction.
  Resources::textureDemand(tracked,Resources::TextureCategory::Dynamic,true);
  Resources::textureDemand(unrelated,Resources::TextureCategory::Dynamic,true);
  residency.update({0,0,0},{0,0,0},1000);
  {
  const auto deadline=std::chrono::steady_clock::now()+std::chrono::seconds(5);
  while((tracked.tex->w()!=4 || unrelated.tex->w()!=4) && std::chrono::steady_clock::now()<deadline) {
    Resources::updateTextures(&residency);
    std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
  require(tracked.tex->w()==4 && unrelated.tex->w()==4,"demanded RT bank test textures must reach full size");
  }

  RtScene rt;
  rt.setSlot(rt.allocSlot(),Tempest::Matrix4x4::mkIdentity(),blasA,tracked,meshA,0,3,true);
  rt.setSlot(rt.allocSlot(),Tempest::Matrix4x4::mkIdentity(),blasB,tracked,meshB,0,3,true);
  const auto commitFrame=[&](uint8_t fId) {
    auto cmd=device.commandBuffer();
    {
    auto enc=cmd.startEncoding(device);
    rt.commit(enc,fId);
    }
    device.submit(cmd).wait();
    };
  commitFrame(0);
  require(!rt.textures().isEmpty() && !rt.refreshTextures(0),
          "initial RT commit must populate bank 0 and stay clean");
  require(rt.stats().textureRebuilds==1 && rt.stats().texturePatchedSlots==0,
          "initial RT commit must rebuild only bank 0");

  require(rt.refreshTextures(1) && !rt.textures().isEmpty() && !rt.refreshTextures(1),
          "first visit to bank 1 must populate bank 1 once");
  require(rt.stats().textureRebuilds==2 && rt.stats().texturePatchedSlots==0,
          "populating bank 1 must count as the second bank rebuild with zero slot patches");

  const auto evictUntil=[&](const Tempest::Texture2d* tex) {
    const auto deadline=std::chrono::steady_clock::now()+std::chrono::seconds(5);
    while(tex->w()!=1 && std::chrono::steady_clock::now()<deadline)
      Resources::updateTextures(&residency);
    require(tex->w()==1,"released texture must evict to placeholder under zero budget");
    };

  // 1. Unrelated texture changes must do zero RT descriptor work on all banks.
  Resources::textureDemand(unrelated,Resources::TextureCategory::Dynamic,false);
  const auto genBeforeUnrelated=Resources::textureGeneration();
  evictUntil(unrelated.tex);
  require(Resources::textureGeneration()>genBeforeUnrelated,"unrelated eviction must advance texture generation");
  require(!rt.refreshTextures(0) && !rt.refreshTextures(1),
          "unrelated texture changes must not touch any RT texture bank");
  require(rt.stats().textureRebuilds==2 && rt.stats().texturePatchedSlots==0,
          "unrelated texture changes must cause zero RT rebuilds and zero slot patches");

  // 2. Tracked texture (shared across two buckets) must patch both slots in place per bank, with no rebuild.
  Resources::textureDemand(tracked,Resources::TextureCategory::Dynamic,false);
  const auto genBeforeTracked=Resources::textureGeneration();
  evictUntil(tracked.tex);
  require(Resources::textureGeneration()>genBeforeTracked,"tracked eviction must advance texture generation");
  require(rt.refreshTextures(0) && !rt.refreshTextures(0),
          "tracked texture change must patch bank 0 once");
  require(rt.stats().textureRebuilds==2 && rt.stats().texturePatchedSlots==2,
          "patching bank 0 must update both affected bucket slots in place without rebuilding");
  require(rt.refreshTextures(1) && !rt.refreshTextures(1),
          "pending tracked texture change must also patch bank 1 once on its next frame");
  require(rt.stats().textureRebuilds==2 && rt.stats().texturePatchedSlots==4,
          "patching bank 1 must update both affected bucket slots in place without rebuilding");

  // 3. Adding a new bucket must trigger a rebuild on each bank once (bank 0 in commit, bank 1 on next refresh).
  rt.setSlot(rt.allocSlot(),Tempest::Matrix4x4::mkIdentity(),blasC,unrelated,meshC,0,3,true);
  commitFrame(0);
  require(!rt.refreshTextures(0) && rt.stats().textureRebuilds==3 && rt.stats().texturePatchedSlots==4,
          "adding a bucket must rebuild bank 0 during commit");
  require(rt.refreshTextures(1) && !rt.refreshTextures(1),
          "adding a bucket must rebuild bank 1 once on its next frame");
  require(rt.stats().textureRebuilds==4 && rt.stats().texturePatchedSlots==4,
          "rebuilding bank 1 for a new bucket must increment rebuilds without extra patches");

  device.waitIdle();
  Resources::resetRecycled(0);
  Resources::resetRecycled(1);
  }
