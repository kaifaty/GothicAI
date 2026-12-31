// Included by material_texture_test.cpp.
// Issue #1362: opaque `foliage` materials carry GBufFoliageBit (bit 6) without GBufWindowBit (bit 7),
// while grass blades (grass.frag) carry GBufGrassBits (bits 6 and 7). Verifies on GPU that:
//   - opaque `foliage` is never mistaken for grass by grass_contact_mask.comp or VSM isGrassBlade;
//   - real grass blades (grass.vert + grass.frag) write GBufGrassBits, populate grass_contact_mask,
//     and take the normal-plane VSM receiver override (isGrassBlade);
//   - lit windows (GBufWindowBit without GBufFoliageBit) keep their evening glow, while GBufGrassBits
//     is never classified as a window by isGBufWindow.
void grassHintPixels(Tempest::Device& device, const Fixture& fixture) {
  using namespace Tempest;
  textFile(fixture.root/"materials/materials.json",R"({
    "OPAQUE_LEAF.TGA":{"albedo":"solid.dds","foliage":{"wind":0,"flutter":0,"translucency":0.6}},
    "PLAIN_SOLID.TGA":{"albedo":"solid.dds"}
  })");
  Resources resources(device,Resources::Audio::Off);
  Settings settings;
  const auto ini = (fixture.root/"Gothic.ini").u16string();
  textFile(ini,"[INTERNAL]\nfoliage=1\n");
  settings.load(ini,ini);
  Shaders shaders;
  shaders.waitCompiler();
  const Material opaqueLeaf(source("OPAQUE_LEAF.TGA"),true);
  const Material plainSolid(source("PLAIN_SOLID.TGA"),true);
  require(opaqueLeaf.alpha==Material::Solid && opaqueLeaf.foliage.on && opaqueLeaf.foliage.translucency>0.f,
          "OPAQUE_LEAF.TGA must be an opaque Solid foliage material with nonzero translucency");

  constexpr uint32_t side = 16;
  constexpr uint8_t  GBufFoliageBit = 1u << 6;
  constexpr uint8_t  GBufWindowBit  = 1u << 7;
  constexpr uint8_t  GBufGrassBits  = GBufFoliageBit | GBufWindowBit;
  constexpr uint32_t VsmStudySunPixel = 1u;
  constexpr uint32_t VsmStudyClass    = 4u;

  Matrix4x4 vp(0.1f,0,0,0,  0,0.1f,0,0,  0,0,0.005f,0,  0,0,0.5f,1.f);
  Matrix4x4 vpInv(10.f,0,0,0,  0,10.f,0,0,  0,0,200.f,0,  0,0,-100.f,1.f);
  SceneGlobals::UboGlobal globals{};
  globals.viewProject = vp;
  globals.viewProjectInv = vpInv;
  globals.viewProjectLwcInv = vpInv;
  globals.viewVirtualShadow = vp;
  globals.viewVirtualShadowLwc = vp;
  globals.view = Matrix4x4::mkIdentity();
  globals.project = vp;
  globals.projectInv = vpInv;
  globals.vsmDdx = {0.01f,0,0,0};
  globals.vsmDdy = {0,0.01f,0,0};
  globals.sunDir = {0.f,0.5f,-0.8660254f};
  globals.lightCl = {4.f,4.f,4.f};
  globals.lightAmb = {0.f,0.f,0.f};
  globals.exposure = 1.f;
  globals.GSunIntensity = 1.f;
  globals.camPos = {0.f,0.f,-200.f};
  globals.screenRes = {int(side),int(side)};
  globals.screenResInv = {1.f/float(side),1.f/float(side)};
  globals.clipInfo = {0.1f,0.f,1.f};
  globals.mipGradScale = 1.f;
  globals.vsmStudy = VsmStudyClass | VsmStudySunPixel;
  globals.grassRing = {10000.f,20000.f,25000.f,1.f};

  const auto scene = device.ssbo(&globals,sizeof(globals));
  const float identity[16] = {1,0,0, 0,1,0, 0,0,1};
  const auto instance = device.ssbo(identity,sizeof(identity));
  const uint32_t emptySurfels[4] = {};
  const auto surfels = device.ssbo(emptySurfels,sizeof(emptySurfels));

  Pixmap whitePx(1,1,TextureFormat::RGBA8);
  std::memset(whitePx.data(),255,whitePx.dataSize());
  const auto white = device.texture(whitePx,false);
  Pixmap blackPx(1,1,TextureFormat::RGBA8);
  std::memset(blackPx.data(),0,blackPx.dataSize());
  const auto black = device.texture(blackPx,false);
  const auto nearest = Sampler::nearest(ClampMode::ClampToEdge);

  auto diffuse = device.attachment(TextureFormat::RGBA8,side,side);
  auto normal  = device.attachment(TextureFormat::R32U,side,side);
  auto orm     = device.attachment(TextureFormat::RGBA8,side,side);
  auto motion  = device.attachment(TextureFormat::RG16F,side,side);
  auto zbuf    = device.zbuffer(TextureFormat::Depth32F,side,side);
  auto direct  = device.attachment(TextureFormat::RGBA32F,side,side);
  auto ambient = device.attachment(TextureFormat::RGBA32F,side,side);
  auto mask    = device.image2d(TextureFormat::R32U,1,1);
  auto pageTbl = device.image3d(TextureFormat::R32U,32,32,16);
  auto pageHiZ = device.image3d(TextureFormat::R32U,32,32,16);
  auto pageList = device.ssbo(Tempest::Uninitialized,shaders.vsmClear.sizeofBuffer(0,16));
  {
    auto cmd = device.commandBuffer();
    {
      auto enc = cmd.startEncoding(device);
      enc.setFramebuffer({});
      enc.setBinding(0,pageList);
      enc.setBinding(1,pageTbl);
      enc.setBinding(2,pageHiZ);
      enc.setPipeline(shaders.vsmClear);
      enc.dispatchThreads(32,32,16);
    }
    device.submit(cmd).wait();
  }

  RenderState gbufState;
  gbufState.setCullFaceMode(RenderState::CullMode::NoCull);
  gbufState.setZTestMode(RenderState::ZTestMode::Always);
  gbufState.setZWriteEnabled(true);

  RenderState lightState;
  lightState.setCullFaceMode(RenderState::CullMode::NoCull);
  lightState.setZWriteEnabled(false);

  const auto makePso = [&](const RenderState& st, const GothicShader& vert, const GothicShader& frag) {
    return device.pipeline(Topology::Triangles,st,device.shader(vert.data,vert.len),device.shader(frag.data,frag.len));
    };
  const auto psoObj     = makePso(gbufState,GothicShader::main_obj_g_orm_slot_vert_sprv,GothicShader::main_obj_g_orm_slot_frag_sprv);
  const auto psoGrass   = makePso(gbufState,GothicShader::grass_vert_sprv,GothicShader::grass_frag_sprv);
  const auto psoDirect  = makePso(lightState,GothicShader::triangle_vert_sprv,GothicShader::direct_light_vsm_orm_frag_sprv);
  const auto psoAmbient = makePso(lightState,GothicShader::triangle_vert_sprv,GothicShader::ambient_light_surf_orm_frag_sprv);
  const auto psoMask    = device.pipeline(device.shader(GothicShader::grass_contact_mask_comp_sprv.data,
                                                        GothicShader::grass_contact_mask_comp_sprv.len));

  struct DirectPush {
    Vec3     originLwc;
    float    vsmMipBias = 0.f;
    uint32_t grassContactStudy = 0;
    uint32_t useGrassContactMask = 0;
    };
  const DirectPush directPush{};

  struct PassResult {
    uint8_t  hint = 0;
    uint32_t maskWord = 0;
    Vec3     studyRgb = {};
    };

  const auto evalDirectAndMask = [&](const Texture2d& diffTex) {
    PassResult out;
    auto cmd = device.commandBuffer();
    {
      auto enc = cmd.startEncoding(device);
      enc.setFramebuffer({});
      enc.setPipeline(psoMask);
      enc.setBinding(0,diffTex,nearest);
      enc.setBinding(1,mask);
      enc.dispatch(1,1,1);

      enc.setFramebuffer({{direct,Vec4(),Preserve}});
      enc.setPipeline(psoDirect);
      enc.setBinding(0,scene);
      enc.setBinding(1,diffTex,nearest);
      enc.setBinding(2,normal,nearest);
      enc.setBinding(3,zbuf,nearest);
      enc.setBinding(4,pageTbl);
      enc.setBinding(6,white);
      enc.setBinding(12,orm,nearest);
      enc.setBinding(13,mask,nearest);
      enc.setBinding(14,black,nearest); // cloud weather
      enc.setPushData(&directPush,sizeof(directPush));
      enc.draw(nullptr,0,3);
    }
    device.submit(cmd).wait();
    constexpr size_t center = (side/2)*side + side/2;
    const auto maskPx = device.readPixels(mask);
    out.maskWord = static_cast<const uint32_t*>(maskPx.data())[0];
    const auto studyPx = device.readPixels(direct);
    const auto* f = static_cast<const float*>(studyPx.data()) + 4*center;
    out.studyRgb = {f[0],f[1],f[2]};
    return out;
    };

  const auto renderMaterial = [&](const Material& mat) {
    // World-space plane z = 0 (geomNormal = (0, 0, -1)) with vertex normal tilted ~53 deg (dot = 0.6 < 0.8).
    StaticMesh mesh(mat,{{{-20.f,-20.f,0.f},{0.f,0.8f,-0.6f},{0,0},0xffffffffu},
                         {{ 60.f,-20.f,0.f},{0.f,0.8f,-0.6f},{1,0},0xffffffffu},
                         {{-20.f, 60.f,0.f},{0.f,0.8f,-0.6f},{0,1},0xffffffffu}},{0,1,2});
    DrawBuckets buckets;
    auto bucket = buckets.alloc(mat,mesh);
    const uint32_t task[4] = {0,0,bucket.toInt(),0};
    const auto payload = device.ssbo(task,sizeof(task));
    auto cmd = device.commandBuffer();
    {
      auto enc = cmd.startEncoding(device);
      buckets.commit(enc,0);
      enc.setFramebuffer({{diffuse,Vec4(),Preserve},{normal,Vec4(),Preserve},
                          {orm,Vec4(),Preserve},{motion,Vec4(),Discard}},
                         {zbuf,1.f,Preserve});
      enc.setBinding(0,scene);
      enc.setBinding(1,payload);
      enc.setBinding(2,instance);
      enc.setBinding(3,buckets.ssbo());
      enc.setBinding(4,bucket->iboBuffer());
      enc.setBinding(5,bucket->vboBuffer());
      enc.setBinding(6,white);
      enc.setBinding(7,nearest);
      enc.setBinding(15,white);
      enc.setBinding(16,white);
      enc.setBinding(21,instance);
      for(auto slot : {23u,24u,25u,28u,29u})
        enc.setBinding(slot,white);
      enc.setPipeline(psoObj);
      const uint32_t push[] = {0,1};
      enc.setPushData(push);
      enc.draw(nullptr,0,3);
    }
    device.submit(cmd).wait();
    constexpr size_t center = (side/2)*side + side/2;
    const auto diffPx = device.readPixels(diffuse);
    auto res = evalDirectAndMask(textureCast<const Texture2d&>(diffuse));
    res.hint = static_cast<const uint8_t*>(diffPx.data())[4*center+3];
    return res;
    };

  // 1. Opaque foliage vs plain solid material: identical VSM receiver plane and zero grass contact mask.
  const auto leafRes  = renderMaterial(opaqueLeaf);
  const auto plainRes = renderMaterial(plainSolid);
  require(leafRes.hint==GBufFoliageBit,
          "opaque foliage must write GBufFoliageBit alone, without GBufWindowBit");
  require(plainRes.hint==0u,"plain solid material must write zero hint bits");
  require(leafRes.maskWord==0u && plainRes.maskWord==0u,
          "opaque foliage must not populate grass_contact_mask");
  require(leafRes.studyRgb.z > leafRes.studyRgb.x*1.5f && leafRes.studyRgb.x > 0.f,
          "opaque foliage must keep its geometric VSM receiver plane (blue-grey VSM_STUDY_CLASS, not white)");
  require(std::abs(leafRes.studyRgb.x-plainRes.studyRgb.x)<1e-5f &&
          std::abs(leafRes.studyRgb.y-plainRes.studyRgb.y)<1e-5f &&
          std::abs(leafRes.studyRgb.z-plainRes.studyRgb.z)<1e-5f,
          "opaque foliage must get the exact same VSM receiver-plane classification as a plain solid material");

  // 2. Real grass blade (grass.vert + grass.frag): writes GBufGrassBits, populates mask, triggers isGrassBlade.
  struct GrassPush {
    Vec4     origin;
    float    wind;
    float    translucency;
    uint32_t table;
    uint32_t segments;
    Vec4     shape;
    float    swardK;
    uint32_t pack;
    uint32_t kind;
    };
  // Use a tall blade with a tilted ground normal (gxz = 0, -0.30). Sample near its
  // broad base so rosette displacement and tip bending leave the centre covered.
  const uint32_t blade[4] = {0u, (2u << 24) | (200u << 16), (90u << 24) | (128u << 16) | 64u, 0u};
  std::array<uint32_t,32> spans{};
  for(size_t i=0;i<16;++i) {
    spans[2*i+0] = 1u;
    spans[2*i+1] = 0u;
    }
  const auto bladeBuf = device.ssbo(blade,sizeof(blade));
  const auto spanBuf  = device.ssbo(spans.data(),spans.size()*sizeof(uint32_t));
  const GrassPush grassPush{{0.f,-8.f,0.f,0.f},0.f,0.6f,0u,1u,{80.f,0.f,10000.f,20000.f},0.f,1u,0u};
  {
    auto cmd = device.commandBuffer();
    {
      auto enc = cmd.startEncoding(device);
      enc.setFramebuffer({{diffuse,Vec4(),Preserve},{normal,Vec4(),Preserve},
                          {orm,Vec4(),Preserve},{motion,Vec4(),Discard}},
                         {zbuf,1.f,Preserve});
      enc.setPipeline(psoGrass);
      enc.setBinding(0,scene);
      enc.setBinding(1,bladeBuf);
      enc.setBinding(2,white,nearest);
      enc.setBinding(3,white,nearest);
      enc.setBinding(4,spanBuf);
      // The blade has no environmental field, bending history or blade atlas.
      for(auto slot : {6u,7u,8u})
        enc.setBinding(slot,black,nearest);
      for(auto slot : {9u,10u,11u})
        enc.setBinding(slot,white,nearest);
      enc.setPushData(&grassPush,sizeof(grassPush));
      enc.draw(nullptr,0,3,0,1);
    }
    device.submit(cmd).wait();
  }
  constexpr size_t center = (side/2)*side + side/2;
  const auto bladeDiff = device.readPixels(diffuse);
  const uint8_t bladeHint = static_cast<const uint8_t*>(bladeDiff.data())[4*center+3];
  const auto bladeRes = evalDirectAndMask(textureCast<const Texture2d&>(diffuse));
  require(bladeHint==GBufGrassBits,
          ("grass.frag must write GBufGrassBits (0xC0), got "+std::to_string(bladeHint)).c_str());
  require(bladeRes.maskWord!=0u,
          "grass blade pixels must populate grass_contact_mask");
  require(bladeRes.studyRgb.x > 0.f &&
          std::abs(bladeRes.studyRgb.x-bladeRes.studyRgb.y)<1e-4f &&
          std::abs(bladeRes.studyRgb.y-bladeRes.studyRgb.z)<1e-4f,
          ("grass blade must take the normal-plane VSM receiver override (white VSM_STUDY_CLASS), got ("+
           std::to_string(bladeRes.studyRgb.x)+","+std::to_string(bladeRes.studyRgb.y)+","+
           std::to_string(bladeRes.studyRgb.z)+")").c_str());

  // 3. Window glow isolation: GBufWindowBit alone emits warm WindowColour and leaves grass mask empty;
  //    GBufGrassBits is not a window even if orm.a < 0.999.
  const auto evalWindowGlow = [&](uint8_t hintByte, uint8_t ormAlpha, uint32_t& outMask) {
    Pixmap dPx(side,side,TextureFormat::RGBA8);
    Pixmap oPx(side,side,TextureFormat::RGBA8);
    auto* dd = static_cast<uint8_t*>(dPx.data());
    auto* oo = static_cast<uint8_t*>(oPx.data());
    for(size_t i=0;i<side*side;++i) {
      dd[4*i+0] = 0; dd[4*i+1] = 0; dd[4*i+2] = 0; dd[4*i+3] = hintByte;
      oo[4*i+0] = 255; oo[4*i+1] = 255; oo[4*i+2] = 0; oo[4*i+3] = ormAlpha;
      }
    const auto dTex = device.texture(dPx,false);
    const auto oTex = device.texture(oPx,false);
    auto cmd = device.commandBuffer();
    {
      auto enc = cmd.startEncoding(device);
      enc.setFramebuffer({});
      enc.setPipeline(psoMask);
      enc.setBinding(0,dTex,nearest);
      enc.setBinding(1,mask);
      enc.dispatch(1,1,1);

      enc.setFramebuffer({{ambient,Vec4(),Preserve}});
      enc.setPipeline(psoAmbient);
      enc.setBinding(0,scene);
      enc.setBinding(1,dTex);
      enc.setBinding(2,normal);
      enc.setBinding(3,black,nearest);
      enc.setBinding(4,white,nearest);
      enc.setBinding(5,surfels);
      enc.setBinding(12,oTex);
      enc.draw(nullptr,0,3);
    }
    device.submit(cmd).wait();
    outMask = static_cast<const uint32_t*>(device.readPixels(mask).data())[0];
    const auto ambPx = device.readPixels(ambient);
    const auto* f = static_cast<const float*>(ambPx.data()) + 4*center;
    return Vec3{f[0],f[1],f[2]};
    };
  uint32_t winMask = 1u, grassGlowMask = 0u, grassSolidMask = 0u;
  const Vec3 winGlow   = evalWindowGlow(GBufWindowBit, 192, winMask);
  const Vec3 emberGlow = evalWindowGlow(GBufGrassBits, 192, grassGlowMask);
  const Vec3 bladeGlow = evalWindowGlow(GBufGrassBits, 255, grassSolidMask);
  require(winMask==0u,"lit window (GBufWindowBit alone) must not populate grass_contact_mask");
  require(grassGlowMask!=0u && grassSolidMask!=0u,"GBufGrassBits must populate grass_contact_mask");
  require(winGlow.x>0.f && winGlow.y>0.f && winGlow.z>0.f &&
          std::abs(winGlow.y/winGlow.x - 0.45f)<0.02f &&
          std::abs(winGlow.z/winGlow.x - 0.10f)<0.02f,
          "GBufWindowBit alone must emit WindowColour (1.0, 0.45, 0.10)");
  require(std::abs(emberGlow.y/std::max(emberGlow.x,1e-6f) - 0.45f)>0.15f,
          "GBufGrassBits must not be classified as a window by isGBufWindow");
  require(bladeGlow.x==0.f && bladeGlow.y==0.f && bladeGlow.z==0.f,
          "grass blade with orm.a == 1.0 must emit zero glow");
  }
