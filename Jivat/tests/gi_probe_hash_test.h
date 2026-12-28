#pragma once

// A part of material_texture_test.cpp, included inside its unnamed namespace after `require`.
// GI probe hash-table lookup across long chains (issue #1719): the engine's own probe_clear_hash.comp,
// probe_make_hash.comp, probe_vote.comp and probe_ambient.frag on nine distinct cells that all collide
// in bucket 0 of the 2,097,152-entry hash table (under probeGridPosHash Murmur3 mix), plus an ordinary
// 1-element chain at (1, 0, 0).
// Forward and reverse insertion orders must yield the exact same probe hit (ambient radiance and reuse mark)
// for every cell, on both the subgroup gather path (4x4) and the scalar path (1x1).
void giProbeHashRecords(Tempest::Device& device) {
  using namespace Tempest;
  Resources resources(device, Resources::Audio::Off);

  const auto makeCompute = [&](const char* name) {
    const auto sh = GothicShader::get(name);
    require(sh.data!=nullptr && sh.len>0, name);
    return device.pipeline(device.shader(sh.data, sh.len));
    };

  const auto clearHash = makeCompute("probe_clear_hash.comp.sprv");
  const auto makeHash  = makeCompute("probe_make_hash.comp.sprv");
  const auto vote      = makeCompute("probe_vote.comp.sprv");

  RenderState state;
  state.setCullFaceMode(RenderState::CullMode::NoCull);
  state.setZWriteEnabled(false);
  const auto vs = GothicShader::get("probe_ambient.vert.sprv");
  const auto fs = GothicShader::get("probe_ambient.frag.sprv");
  require(vs.data!=nullptr && fs.data!=nullptr, "probe_ambient shaders must be embedded");
  const auto ambient = device.pipeline(Topology::Triangles, state,
                                       device.shader(vs.data, vs.len),
                                       device.shader(fs.data, fs.len));

  constexpr uint32_t HashLen   = 2'097'152u;
  constexpr uint32_t EmptySlot = 0xFFFFFFFFu;
  constexpr uint32_t TracedBit = 0x2u;
  constexpr uint32_t ReuseBit  = 0x4u;
  constexpr uint32_t NewBit    = 0x10u;
  constexpr uint32_t SeenBit   = 0x20u;
  constexpr float    GridStep  = 25.f;
  constexpr uint32_t FrameId   = 7u;

  struct ProbesHeader { // probe_common.glsl: 64 bytes
    uint32_t count, iterator, iterator2, tracedCount;
    uint32_t watch, newCount, iterator3, frame;
    uint32_t evictAge, reqCount, hitCount, freedCount;
    uint32_t expireAge, lightReset, padd1[2];
    };
  struct Probe { // probe_common.glsl: 32 bytes
    float    pos[3];
    uint32_t pNext;
    uint32_t normal;
    uint32_t lastUse;
    uint32_t turn;
    uint32_t bits;
    };
  static_assert(sizeof(ProbesHeader)==64 && sizeof(Probe)==32);
  require(makeHash.sizeofBuffer(2, 1)==sizeof(ProbesHeader)+sizeof(Probe),
          "gi probe hash test: ProbesHeader + Probe layout must match probe_common.glsl");

  struct Cell {
    int32_t gx, gy, gz;
    float   r, g, b;
    };
  const auto hashOf = [](int32_t x, int32_t y, int32_t z) -> uint32_t {
    uint32_t h = uint32_t(x) * 374761393u
               + uint32_t(y) * 668265263u
               + uint32_t(z) * 2147483647u;
    h ^= h >> 15u;
    h *= 0x85EBCA6Bu;
    h ^= h >> 13u;
    h *= 0xC2B2AE35u;
    h ^= h >> 16u;
    return h % HashLen;
    };

  // Nine colliding cells in bucket 0 + one ordinary single-element chain in its own bucket.
  static constexpr int32_t kBucket0Coords[10][3] = {
    { 590,  5,  69},
    {1419,  9, -80},
    {1601,  9, -52},
    {1249, 10,  16},
    {1050, 15, -87},
    {1549, 16, -93},
    {1729, 38,  83},
    {1476, 40, -12},
    { 919, 51, -31},
    {1648, 55,  92},
    };
  std::vector<Cell> cells;
  for(int32_t k=1; k<=9; ++k) {
    const auto& pt = kBucket0Coords[k-1];
    const Cell c{pt[0], pt[1], pt[2], 0.1f*float(k), 1.0f - 0.08f*float(k), 0.15f + 0.05f*float(k)};
    require(hashOf(c.gx, c.gy, c.gz)==0u, "gi probe hash test: all 9 colliding cells must land in bucket 0");
    cells.push_back(c);
    }
  const Cell single{1, 0, 0, 0.35f, 0.85f, 0.55f};
  const uint32_t singleBucket = hashOf(single.gx, single.gy, single.gz);
  require(singleBucket!=0u, "gi probe hash test: single-element chain cell must not collide with bucket 0");
  cells.push_back(single);

  const Cell missing{kBucket0Coords[9][0], kBucket0Coords[9][1], kBucket0Coords[9][2], 0.f, 0.f, 0.f};
  require(hashOf(missing.gx, missing.gy, missing.gz)==0u,
          "gi probe hash test: missing probe cell must also hash to bucket 0");

  const uint32_t probeCount = 1u + uint32_t(cells.size()); // probe 0 is sky, 1..10 are cells

  // Build shared constant textures (diffuse=white, normal=0 -> (0,0,1), depth=0.5, ao=white).
  const auto makeInputs = [&](uint32_t side) {
    Pixmap diffPm(side, side, TextureFormat::RGBA8);
    std::memset(diffPm.data(), 255, diffPm.dataSize());
    Pixmap normPm(side, side, TextureFormat::R32U);
    std::memset(normPm.data(), 0, normPm.dataSize()); // decodeNormal(0u) == (0, 0, 1)
    Pixmap depthPm(side, side, TextureFormat::R32F);
    auto* z = reinterpret_cast<float*>(depthPm.data());
    std::fill(z, z+side*side, 0.5f);
    Pixmap aoPm(side, side, TextureFormat::RGBA8);
    std::memset(aoPm.data(), 255, aoPm.dataSize());
    struct Bundle { Texture2d diff, norm, depth, ao; Attachment out; };
    return Bundle{
      device.texture(diffPm, false),
      device.texture(normPm, false),
      device.texture(depthPm, false),
      device.texture(aoPm, false),
      device.attachment(TextureFormat::RGBA32F, side, side),
      };
    };
  auto inputs4 = makeInputs(4); // subgroup gather path (sameCage == true when gl_SubgroupSize >= 8)
  auto inputs1 = makeInputs(1); // scalar path (sameCage == false)

  auto hashTable = device.ssbo(Uninitialized, size_t(HashLen)*sizeof(uint32_t));
  auto voteTable = device.ssbo(Uninitialized, size_t(HashLen)*sizeof(uint32_t));
  const std::vector<uint32_t> dummyWords(64, 0u);
  auto freeList  = device.ssbo(dummyWords);
  auto newList   = device.ssbo(dummyWords);
  auto voteTiles = device.ssbo(dummyWords);

  struct Rgb { float r, g, b; };
  const auto closeRgb = [](Rgb a, Rgb b, float tol) {
    return std::fabs(a.r - b.r)<=tol && std::fabs(a.g - b.g)<=tol && std::fabs(a.b - b.b)<=tol;
    };

  struct RunResult {
    std::vector<Rgb> ambient4;
    std::vector<Rgb> ambient1;
    Rgb              skyFallback;
    };

  const auto runOrder = [&](bool reverse, bool gpuBuild) -> RunResult {
    // Build probe array (probe 0 = sky, probes 1..9 = colliding cells in forward or reverse order, probe 10 = single).
    std::vector<uint8_t> probeBytes(sizeof(ProbesHeader) + size_t(probeCount)*sizeof(Probe), 0);
    ProbesHeader hdr = {};
    hdr.count = probeCount;
    hdr.frame = FrameId;
    std::memcpy(probeBytes.data(), &hdr, sizeof(hdr));
    auto* probes = reinterpret_cast<Probe*>(probeBytes.data() + sizeof(ProbesHeader));
    probes[0].pNext = EmptySlot;
    probes[0].bits  = TracedBit | NewBit;

    std::vector<uint32_t> slotOfCell(cells.size(), 0);
    for(size_t ci=0; ci<cells.size(); ++ci) {
      uint32_t slot = 1u + uint32_t(ci);
      if(ci<9 && reverse)
        slot = 1u + uint32_t(8 - ci);
      slotOfCell[ci] = slot;
      const auto& c = cells[ci];
      probes[slot].pos[0]  = float(c.gx)*GridStep;
      probes[slot].pos[1]  = float(c.gy)*GridStep;
      probes[slot].pos[2]  = float(c.gz)*GridStep;
      probes[slot].pNext   = EmptySlot;
      probes[slot].lastUse = 0;
      probes[slot].bits    = TracedBit | SeenBit;
      }

    // Populate L0 SH color for each probe slot (sky = (1, 1, 1) * baseScale; each cell = unique RGB * baseScale).
    constexpr float BaseSh = 0.01f;
    Pixmap irrPm(64, 2, TextureFormat::RGBA32F);
    std::memset(irrPm.data(), 0, irrPm.dataSize());
    auto* irr = reinterpret_cast<float*>(irrPm.data());
    auto setSh0 = [&](uint32_t slot, float r, float g, float b) {
      const size_t px = size_t(slot)*4u; // probeIrrTexel(slot, 0) = (slot*4, 0) for slot < 256
      irr[px*4 + 0] = r*BaseSh;
      irr[px*4 + 1] = g*BaseSh;
      irr[px*4 + 2] = b*BaseSh;
      irr[px*4 + 3] = 0.f;
      };
    setSh0(0, 1.f, 1.f, 1.f);
    for(size_t ci=0; ci<cells.size(); ++ci)
      setSh0(slotOfCell[ci], cells[ci].r, cells[ci].g, cells[ci].b);
    auto probesLighting = device.texture(irrPm, false);

    if(!gpuBuild) {
      // Deterministic CPU-linked chains: forward inserts 1..9 (head=9 -> 8 -> ... -> 1),
      // reverse inserts 9..1 (head=1 -> 2 -> ... -> 9) — directly reproducing #1719.
      std::vector<uint32_t> ht(HashLen, EmptySlot);
      uint32_t head = EmptySlot;
      for(int step=0; step<9; ++step) {
        const size_t ci   = reverse ? size_t(8 - step) : size_t(step);
        const uint32_t id = slotOfCell[ci];
        probes[id].pNext  = head;
        head              = id;
        }
      ht[0]            = head;
      ht[singleBucket] = slotOfCell[9];
      hashTable.update(ht.data(), 0, ht.size()*sizeof(uint32_t));
      }

    auto probeBuf = device.ssbo(probeBytes.data(), probeBytes.size());

    if(gpuBuild) {
      std::vector<uint32_t> activeInit(12u + 2u * probeCount, 0u);
      activeInit[1] = 1u;  activeInit[2] = 1u;
      activeInit[5] = 1u;  activeInit[6] = 1u;
      activeInit[9] = 1u;  activeInit[10] = 1u;
      auto activeProbes = device.ssbo(activeInit);

      auto command = device.commandBuffer();
      {
        auto enc = command.startEncoding(device);
        enc.setFramebuffer({});
        enc.setBinding(0, voteTable);
        enc.setBinding(1, hashTable);
        enc.setBinding(2, probeBuf);
        enc.setBinding(3, freeList);
        enc.setBinding(5, newList);
        enc.setBinding(6, voteTiles);
        enc.setPipeline(clearHash);
        enc.dispatchThreads(HashLen);
        enc.setBinding(8, activeProbes);
        struct PushHash {
          uint32_t frameId;
          uint32_t offPeriod;
          uint32_t perProbe;
          uint32_t maxProbes;
          } pushHash = {FrameId, 2u, 32u, probeCount};
        enc.setPushData(pushHash);
        enc.setPipeline(makeHash);
        enc.dispatchThreads(probeCount);
      }
      device.submit(command).wait();

      std::vector<uint32_t> activeOut(12u + 2u * probeCount, 0u);
      device.readBytes(activeProbes, activeOut.data(), activeOut.size()*sizeof(uint32_t));
      require(activeOut[0]==5u && activeOut[1]==1u && activeOut[2]==1u && activeOut[3]==10u,
              "probe_make_hash must populate activeProbes.relightCmd for active seen probes");
      require(activeOut[4]==0u && activeOut[5]==1u && activeOut[6]==1u && activeOut[7]==0u,
              "probe_make_hash must keep activeProbes.relightNewCmd at {0,1,1,0} when newCount==0");
      require(activeOut[8]==11u && activeOut[9]==1u && activeOut[10]==1u && activeOut[11]==11u,
              "probe_make_hash must populate activeProbes.lightingCmd for sky + all active probes");

      // Verify probe_make_hash built a complete 9-element acyclic chain in bucket 0 and 1-element chain in singleBucket.
      std::vector<uint32_t> htPrefix(size_t(singleBucket) + 1u, EmptySlot);
      device.readBytes(hashTable, htPrefix.data(), htPrefix.size()*sizeof(uint32_t));
      const uint32_t b0      = htPrefix[0];
      const uint32_t bSingle = htPrefix[singleBucket];
      std::vector<uint8_t> readBack(probeBytes.size());
      device.readBytes(probeBuf, readBack.data(), readBack.size());
      const auto* gpuProbes = reinterpret_cast<const Probe*>(readBack.data() + sizeof(ProbesHeader));
      uint32_t seenMask = 0;
      uint32_t cur = b0;
      uint32_t len = 0;
      while(cur<probeCount && len<=probeCount) {
        require((seenMask & (1u << cur))==0u, "probe_make_hash bucket 0 chain must be acyclic");
        seenMask |= (1u << cur);
        cur = gpuProbes[cur].pNext;
        ++len;
        }
      require(len==9u && cur==EmptySlot, "probe_make_hash must link all 9 colliding probes into bucket 0");
      require(bSingle==slotOfCell[9] && gpuProbes[bSingle].pNext==EmptySlot,
              "probe_make_hash must link the single-element chain cleanly");
      }

    const auto makeSceneUbo = [&](const Cell& target) {
      SceneGlobals::UboGlobal ubo{};
      ubo.exposure      = 1.f;
      ubo.probeLodScale = 0.f; // force lod = 0 (step = 25 cm)
      ubo.viewFlags     = 0u;  // disable VF_CONTACT_AO
      // Place pixel at targetWpos - (0, 0, 10) with normal (0, 0, 1):
      // only pHigh = targetCell is in front of the pixel (dot = +10 > 0); pLow is behind (dot = -15 <= 0).
      float inv[16] = {};
      inv[12] = float(target.gx)*GridStep;
      inv[13] = float(target.gy)*GridStep;
      inv[14] = float(target.gz)*GridStep - 10.f;
      inv[15] = 1.f;
      std::memcpy(&ubo.viewProjectInv, inv, sizeof(inv));
      return device.ssbo(&ubo, sizeof(ubo));
      };

    const auto queryAmbient = [&](auto& bundle, const Cell& target) -> Rgb {
      auto sceneUbo = makeSceneUbo(target);
      auto command  = device.commandBuffer();
      {
        auto enc = command.startEncoding(device);
        enc.setFramebuffer({{bundle.out, Vec4(0), Preserve}});
        enc.setBinding(0, sceneUbo);
        enc.setBinding(1, bundle.diff, Sampler::nearest());
        enc.setBinding(2, bundle.norm, Sampler::nearest());
        enc.setBinding(3, bundle.ao,   Sampler::nearest());
        enc.setBinding(4, bundle.depth,Sampler::nearest());
        enc.setBinding(5, hashTable);
        enc.setBinding(6, probeBuf);
        enc.setBinding(7, probesLighting, Sampler::nearest());
        enc.setPipeline(ambient);
        enc.draw(nullptr, 0, 3);
      }
      device.submit(command).wait();
      const auto pm = device.readPixels(bundle.out);
      const auto* px = reinterpret_cast<const float*>(pm.data());
      return Rgb{px[0], px[1], px[2]};
      };

    const auto checkVoteReuse = [&](size_t ci) {
      auto sceneUbo = makeSceneUbo(cells[ci]);
      const uint32_t bucket = hashOf(cells[ci].gx, cells[ci].gy, cells[ci].gz);
      // Reset voteTable[bucket] to EmptySlot before running probe_vote.
      voteTable.update(&EmptySlot, size_t(bucket)*sizeof(uint32_t), sizeof(uint32_t));
      auto command = device.commandBuffer();
      {
        auto enc = command.startEncoding(device);
        enc.setFramebuffer({});
        enc.setBinding(0, sceneUbo);
        enc.setBinding(1, inputs1.diff, Sampler::nearest());
        enc.setBinding(2, inputs1.norm, Sampler::nearest());
        enc.setBinding(3, inputs1.depth,Sampler::nearest());
        enc.setBinding(4, voteTable);
        enc.setBinding(5, hashTable);
        enc.setBinding(6, probeBuf);
        enc.setBinding(7, freeList);
        enc.setBinding(8, newList);
        enc.setBinding(9, voteTiles);
        struct PushAlloc {
          uint32_t stride;
          uint32_t jitterX;
          uint32_t jitterY;
          uint32_t pad;
          } pushAlloc = {1u, 0u, 0u, 0u};
        enc.setPushData(pushAlloc);
        enc.setPipeline(vote);
        enc.dispatchThreads(1, 1);
      }
      device.submit(command).wait();

      std::vector<uint32_t> vtPrefix(size_t(bucket) + 1u, 0u);
      device.readBytes(voteTable, vtPrefix.data(), vtPrefix.size()*sizeof(uint32_t));
      const uint32_t voteVal = vtPrefix[bucket];
      std::vector<uint8_t> readBack(probeBytes.size());
      device.readBytes(probeBuf, readBack.data(), readBack.size());
      const uint32_t slot = slotOfCell[ci];
      const auto& updated = reinterpret_cast<const Probe*>(readBack.data() + sizeof(ProbesHeader))[slot];
      require(voteVal==EmptySlot,
              "probe_vote reuseProbe must find every existing probe in a 9-element chain without re-voting");
      require((updated.bits & ReuseBit)!=0u && updated.lastUse==FrameId,
              "probe_vote reuseProbe must stamp REUSE_BIT and frame on every probe in the chain");
      };

    RunResult res;
    res.skyFallback = queryAmbient(inputs4, missing);
    require(res.skyFallback.r>0.01f && std::fabs(res.skyFallback.r - res.skyFallback.g)<1e-3f &&
            std::fabs(res.skyFallback.r - res.skyFallback.b)<1e-3f,
            "missing cell in colliding bucket 0 must fall back cleanly to sky probe 0");

    for(size_t ci=0; ci<cells.size(); ++ci) {
      const Rgb got4 = queryAmbient(inputs4, cells[ci]);
      const Rgb got1 = queryAmbient(inputs1, cells[ci]);
      const Rgb expected{res.skyFallback.r*cells[ci].r, res.skyFallback.g*cells[ci].g, res.skyFallback.b*cells[ci].b};
      require(closeRgb(got4, expected, 1e-2f),
              "probe_ambient (subgroup gather) must find every cell in the 9-element bucket and 1-element chain");
      require(closeRgb(got1, expected, 1e-2f),
              "probe_ambient (scalar path) must find every cell in the 9-element bucket and 1-element chain");
      checkVoteReuse(ci);
      res.ambient4.push_back(got4);
      res.ambient1.push_back(got1);
      }
    return res;
    };

  // 1. Explicit forward (1..9) vs reverse (9..1) chain order in bucket 0.
  const auto fwdExplicit = runOrder(false, false);
  const auto revExplicit = runOrder(true,  false);
  // 2. GPU probe_clear_hash + probe_make_hash on forward vs reverse probe slot arrays.
  const auto fwdGpu = runOrder(false, true);
  const auto revGpu = runOrder(true,  true);

  for(size_t ci=0; ci<cells.size(); ++ci) {
    require(closeRgb(fwdExplicit.ambient4[ci], revExplicit.ambient4[ci], 1e-4f) &&
            closeRgb(fwdExplicit.ambient1[ci], revExplicit.ambient1[ci], 1e-4f),
            "forward and reverse hash-chain order must produce identical probe_ambient output for all cells");
    require(closeRgb(fwdGpu.ambient4[ci], revGpu.ambient4[ci], 1e-4f) &&
            closeRgb(fwdGpu.ambient4[ci], fwdExplicit.ambient4[ci], 1e-4f),
            "GPU probe_make_hash forward and reverse arrays must match deterministic lookup for all cells");
    }

  std::cout << "gi probe hash chain: 9 colliding cells + 1 single cell verified in forward and reverse orders\n";
  }
