#pragma once

// A part of material_texture_test.cpp (included via foliage_tree_test.h inside its unnamed namespace).
// Tests graphics/foliagebush.h, AnchorBush integration in foliagetree.h / crownlight.h / hizoccluders.h / rtscene.cpp,
// and materials.json undergrowth performance fields.
void foliageBushMaths() {
  using namespace FoliageBush;
  using FoliageWind::Both;
  using FoliageWind::Params;
  using FoliageWind::Scene;
  using Tempest::Vec3;

  // Packing and defaults of foliageOpt
  Params p;
  require(packOpt(p,true)==0u && rtAllowed(p) && castsShadow(p),
          "a material without foliage has zero bush opts, stays in RT and casts shadows");
  p.on = true;
  p.anchor = FoliageWind::AnchorBush;
  require(packOpt(p,true)==0u && rtAllowed(p) && castsShadow(p),
          "default bush foliage keeps opts off, RT on and shadows on");
  require(isBush(p) && isBush(FoliageWind::pack(p,Both)) && FoliageTree::isFading(p) &&
          !FoliageTree::isTree(p),
          "AnchorBush is recognised as bush and fading, not as tree");

  // Crown AO and HiZ occluders for bushes
  require(CrownLight::lit(p,Both,true) && !CrownLight::lit(p,Both,true,0.5f),
          "a bush gets crown openness AO in COLOR_0.a, unless emissive");
  require(HiZOccluders::canopy(p,true) && !HiZOccluders::canopy(p,false),
          "alpha-tested bush leaves skip HiZ occluders, while solid bush stems/cores stay occluders");

  // Undergrowth performance controls pack/unpack roundtrip
  p.rt            = false;
  p.castShadow    = false;
  p.shadowMaxDist = 2500.f;
  p.cullPx        = 16.f;
  p.thin          = 0.6f;
  p.cameraFade    = 120.f;
  p.tint          = 0.14f;
  const uint32_t opt = packOpt(p,true);
  require(opt!=0u && packOpt(p,false)==0u, "packOpt encodes non-zero undergrowth fields and respects the switch");
  require(unpackCullPx(opt)==16.f, "cull_px roundtrips cleanly");
  require(unpackShadowDistCm(opt)==2500.f, "shadow_max_dist roundtrips in metres");
  require(unpackCameraFadeCm(opt)==120.f, "camera_fade roundtrips in 2 cm steps");
  require(std::abs(unpackTint(opt)-0.14f)<1e-4f, "tint roundtrips in 0.02 steps");
  require(std::abs(unpackThin(opt)-0.6f)<1e-4f, "thin roundtrips in 1/15 steps");
  require(!p.rt && !p.castShadow, "rt and cast_shadow flags retain false");

  // Stochastic thinning varies effective cull threshold across world positions
  float minCull = 1e9f, maxCull = 0.f;
  for(int i=0; i<40; ++i) {
    const float c = effectiveCullPx(opt, Vec3(float(i)*317.f, 0.f, float(i)*521.f));
    minCull = std::min(minCull, c);
    maxCull = std::max(maxCull, c);
    require(c>=16.f && c<=16.f*(1.f + 2.f*unpackThin(opt)) + 1e-4f,
            "stochastic thinning keeps effective cullPx within [cullPx, cullPx*(1+2*thin)]");
    }
  require(maxCull - minCull > 10.f, "stochastic thinning spreads cull thresholds across instances");

  // Camera-proximity dither coverage
  require(cameraCoverage(0.f, 120.f)==0.f && cameraCoverage(40.f, 120.f)==0.f &&
          cameraCoverage(80.f, 120.f)>0.f && cameraCoverage(80.f, 120.f)<1.f &&
          cameraCoverage(120.f, 120.f)==1.f && cameraCoverage(500.f, 120.f)==1.f &&
          cameraCoverage(10.f, 0.f)==1.f,
          "camera-proximity coverage fades smoothly from CameraFadeInner*cameraFade to cameraFade");

  // Bush wind math: root pinned, length preserved for whole lean, early fade monotonic, travel conservatively bounds motion
  const uint32_t bits = FoliageWind::pack(p,Both);
  const Vec3 axis[3] = {Vec3(1,0,0), Vec3(0,1,0), Vec3(0,0,1)};
  const Vec3 place(1234.f, 0.f, 5678.f);
  const uint64_t period = 10000;
  const uint64_t peak   = uint64_t((double(period)/0.31)*0.25);
  const Scene    sc     = FoliageWind::scene(peak, period, true, 1.f, false);
  const auto     front  = FoliageFront::make(peak, period, true, 1.f, false);

  for(const float h : {45.f, 160.f, 400.f}) {
    const Vec3 root(12.f, 0.f, -8.f);
    require((bend(root, 0xFFFFFFFFu, bits, h, axis, place, sc, front) - root).length()==0.f,
            "vertices at y=0 stay pinned at the bush root");

    // Whole-bush lean alone (R=0, B=0) preserves distance from origin
    const Vec3 top(h*0.2f, h, -h*0.1f);
    const Vec3 leaned = bend(top, 0xFF000000u, bits, h, axis, place, sc, front);
    require((leaned - top).length()>0.5f && std::abs(leaned.length() - top.length())<1e-3f,
            "whole-bush lean bends the bush while preserving distance from the root");

    // Same tick gives identical position; FoliageTree::move dispatches AnchorBush identically
    const Vec3 full = bend(top, 0xFFFFFFFFu, bits, h, axis, place, sc, front);
    const Vec3 viaMove = FoliageTree::move(top, 0xFFFFFFFFu, bits, h, axis, place, sc, front);
    require((full - viaMove).length()<1e-5f, "FoliageTree::move dispatches AnchorBush to FoliageBush::bend");

    // Early pixel-based wind fade: monotonic leaf <= stem <= whole and reaches 0 at distance
    const float pxPerTan = FoliageTree::fadeScale(1.732f, 1080);
    const auto fNear = fade(bits, h, 1.f, 200.f, pxPerTan);
    const auto fMid  = fade(bits, h, 1.f, 3500.f, pxPerTan);
    const auto fFar  = fade(bits, h, 1.f, 30000.f, pxPerTan);
    require(fNear.whole==1.f && fNear.stem==1.f && fNear.leaf==1.f, "near bush has full wind");
    require(fMid.leaf<=fMid.stem && fMid.stem<=fMid.whole, "bush leaf flutter fades before stems and whole lean");
    require(fFar.none() && (bend(top, 0xFFFFFFFFu, bits, h, axis, place, sc, front, false, fFar) - top).length()==0.f,
            "far bush wind freezes completely to zero motion");

    // Conservative travel bound holds over wind ticks and fades
    for(const auto fd : {fNear, fMid, fFar}) {
      const float bound = travel(bits, h, fd);
      const float treeBound = FoliageTree::travel(bits, h, FoliageTree::Fade{fd.whole, fd.stem, fd.leaf});
      require(std::abs(bound - treeBound)<1e-5f, "FoliageTree::travel forwards AnchorBush to FoliageBush::travel");
      for(int t=0; t<8; ++t) {
        const uint64_t tick = peak + uint64_t(t)*370u;
        const Scene st = FoliageWind::scene(tick, period, true, 1.f, false);
        const auto  ft = FoliageFront::make(tick, period, true, 1.f, false);
        const Vec3 moved = bend(top, 0xFF80C0FFu, bits, h, axis, place, st, ft, false, fd);
        require((moved - top).length() <= bound + 1e-3f,
                "FoliageBush::travel conservatively bounds every bush vertex displacement");
        }
      }
    }

  // Interactive actor bending (graphics/foliageactors.h + FoliageBush::bendByActors)
  {
    const auto hero = FoliageActors::packCapsule(Vec3(100.f, 0.f, 200.f), 40.f, 180.f);
    require(std::abs(hero.x-100.f)<1e-4f && std::abs(hero.y-90.f)<1e-4f &&
            std::abs(hero.z-200.f)<1e-4f && std::abs(hero.w-65.f)<1e-4f,
            "packCapsule puts waist at feetY + 0.5*height and adds RadiusPadCm");
    require(FoliageActors::packCapsule(Vec3(0,0,0), 5.f, 20.f).w == FoliageActors::MinRadiusCm &&
            FoliageActors::packCapsule(Vec3(0,0,0), 300.f, 500.f).w == FoliageActors::MaxRadiusCm,
            "packCapsule clamps push radius to [MinRadiusCm, MaxRadiusCm]");

    // select keeps hero first and picks nearest MaxActors-1 others sorted by distance
    std::vector<FoliageActors::Candidate> cands;
    for(int i=0; i<20; ++i) {
      const float d = float(20 - i) * 50.f;
      cands.push_back({Tempest::Vec4(d, 90.f, 0.f, 65.f), d*d});
      }
    std::array<Tempest::Vec4,FoliageActors::MaxActors> picked = {};
    const uint32_t count = FoliageActors::select(&hero, cands.data(), cands.size(), picked);
    require(count == uint32_t(FoliageActors::MaxActors) && picked[0].x == hero.x &&
            picked[1].x == 50.f && picked[2].x == 100.f,
            "select pins hero at slot 0 and picks nearest others up to MaxActors");

    // Push physics on a 160 cm bush standing at origin
    const float bushH = 160.f;
    const Vec3 bushPos(0.f, 0.f, 0.f);
    const Vec3 tip(20.f, 120.f, 0.f);
    const Vec3 root(20.f, 0.f, 0.f);
    const Tempest::Vec4 nearHero(0.f, 90.f, 0.f, 65.f);
    const Tempest::Vec4 farHero(200.f, 90.f, 0.f, 65.f);
    const Tempest::Vec4 bridgeHero(0.f, 400.f, 0.f, 65.f);
    const Tempest::Vec4 deadCenter(20.f, 90.f, 0.f, 65.f);

    // Root pinned even when actor stands right on top
    require((bendByActors(root, root, bushH, axis, bushPos, &nearHero, 1u) - root).length() == 0.f,
            "bush root stays pinned under actor contact");
    // Out of horizontal range or on a bridge above: zero bend
    require((bendByActors(tip, tip, bushH, axis, bushPos, &farHero, 1u) - tip).length() == 0.f,
            "actor outside push radius does not bend the bush");
    require((bendByActors(tip, tip, bushH, axis, bushPos, &bridgeHero, 1u) - tip).length() == 0.f,
            "actor high above on a bridge does not bend a bush below");

    // Close actor pushes branch outward (+X), lowers Y along the arc, and preserves root distance
    const Vec3 pushed = bendByActors(tip, tip, bushH, axis, bushPos, &nearHero, 1u);
    require(pushed.x > tip.x + 5.f && pushed.y < tip.y && std::abs(pushed.length() - tip.length()) < 1e-3f,
            "actor bends bush branch radially outward along an arc preserving length from root");

    // Dead-center actor parts cleanly without NaN
    const Vec3 parted = bendByActors(tip, tip, bushH, axis, bushPos, &deadCenter, 1u);
    require(std::isfinite(parted.x) && std::isfinite(parted.y) && std::isfinite(parted.z) &&
            (parted - tip).length() > 5.f && std::abs(parted.length() - tip.length()) < 1e-3f,
            "actor directly on vertex center parts branch cleanly without division by zero");

    // Multiple actors are order-independent (critical for TAA prev-frame motion vectors)
    const Tempest::Vec4 pairA[2] = {Tempest::Vec4(0.f, 90.f, 0.f, 65.f), Tempest::Vec4(25.f, 80.f, -30.f, 65.f)};
    const Tempest::Vec4 pairB[2] = {pairA[1], pairA[0]};
    const Vec3 resA = bendByActors(tip, tip, bushH, axis, bushPos, pairA, 2u);
    const Vec3 resB = bendByActors(tip, tip, bushH, axis, bushPos, pairB, 2u);
    require((resA - resB).length() < 1e-4f,
            "multi-actor bush push is symmetric and independent of actor slot order");

    // Conservative travel bound holds even with zero wind/flutter under max-radius capsules and partial fade
    Params stillBush;
    stillBush.on = true;
    stillBush.anchor = FoliageWind::AnchorBush;
    stillBush.wind = 0.f;
    stillBush.flutter = 0.f;
    const uint32_t stillBits = FoliageWind::pack(stillBush, Both);
    const Tempest::Vec4 giantActor(0.f, 160.f, 0.f, FoliageActors::MaxRadiusCm);
    const Tempest::Vec4 sideActors[2] = {Tempest::Vec4(-100.f, 20.f, 0.f, FoliageActors::MaxRadiusCm),
                                         Tempest::Vec4(-90.f, 20.f, 0.f, FoliageActors::MaxRadiusCm)};
    for(const float fw : {1.f, 0.5f, 0.1f}) {
      const float bound = travel(stillBits, bushH, Fade{fw, fw, fw});
      const Vec3 topV(0.f, 160.f, 0.f);
      const Vec3 topMoved = bendByActors(topV, topV, bushH, axis, bushPos, &giantActor, 1u, fw);
      require((topMoved - topV).length() <= bound + 1e-3f,
              "travel bounds max-radius actor push on zero-wind bush at full and partial fade");
      const Vec3 oppV(-60.f, 20.f, 0.f);
      const Vec3 oppMoved = bendByActors(oppV, oppV, bushH, axis, bushPos, sideActors, 2u, fw);
      require((oppMoved - oppV).length() <= bound + 1e-3f,
              "travel bounds opposing-side multi-actor arc flip");
      }
    }
  }

void foliageBushRecords(Tempest::Device& device, const Fixture& fixture) {
  const auto record = [](std::string_view name, std::string_view foliage) {
    return "\"" + std::string(name) + R"(":{"albedo":"solid.dds","normal":"alpha.dds","orm":"alpha.dds","foliage":)" +
           std::string(foliage) + "}";
    };
  textFile(fixture.root/"materials/materials.json", "{" +
    record("BUSH_FERN.TGA",
           R"({"anchor":"bush","wind":1.2,"flutter":0.8,"translucency":0.5,"rt":false,"cast_shadow":false,"cull_px":14,"thin":0.6,"camera_fade":100,"tint":0.12})") + "," +
    record("BUSH_SHRUB.TGA",
           R"({"anchor":"bush","rt":false,"shadow_max_dist":2500,"cull_px":18,"camera_fade":120,"tint":0.1})") + "," +
    record("BUSH_BAD_RT.TGA", R"({"anchor":"bush","rt":"no"})") + "," +
    record("BUSH_BAD_SHADOW.TGA", R"({"anchor":"bush","cast_shadow":0})") + "," +
    record("BUSH_BAD_SDIST.TGA", R"({"anchor":"bush","shadow_max_dist":30000})") + "," +
    record("BUSH_BAD_CULL.TGA", R"({"anchor":"bush","cull_px":300})") + "," +
    record("BUSH_BAD_THIN.TGA", R"({"anchor":"bush","thin":1.5})") + "," +
    record("BUSH_BAD_CFADE.TGA", R"({"anchor":"bush","camera_fade":600})") + "," +
    record("BUSH_BAD_TINT.TGA", R"({"anchor":"bush","tint":0.5})") +
    "}");
  Resources resources(device);

  const auto fern = Resources::loadMaterialMaps("BUSH_FERN.TGA").foliage;
  require(fern.on && FoliageBush::isBush(fern) && !fern.rt && !fern.castShadow &&
          fern.cullPx==14.f && std::abs(fern.thin-0.6f)<1e-4f && fern.cameraFade==100.f &&
          std::abs(fern.tint-0.12f)<1e-4f,
          "materials.json parses bush anchor and undergrowth performance fields");

  const auto shrub = Resources::loadMaterialMaps("BUSH_SHRUB.TGA").foliage;
  require(shrub.on && FoliageBush::isBush(shrub) && !shrub.rt && shrub.castShadow &&
          shrub.shadowMaxDist==2500.f && shrub.cullPx==18.f && shrub.cameraFade==120.f,
          "materials.json parses shadow_max_dist while keeping cast_shadow true by default");

  Material fernMat(source("BUSH_FERN.TGA"), true);
  fernMat.alpha = Material::AlphaTest;
  require((!RtScene::isSupported(fernMat, RtScene::Static) &&
           !RtScene::isMergedLandscape(fernMat, RtScene::Landscape)) || FoliageBush::forceRtEnabled(),
          "material with foliage.rt=false is excluded from RtScene and merged landscape BLAS");

  Material defaultMat(source("BUSH_FERN.TGA"), true);
  defaultMat.alpha = Material::AlphaTest;
  defaultMat.foliage.rt = true;
  require(RtScene::isSupported(defaultMat, RtScene::Static) &&
          RtScene::isMergedLandscape(defaultMat, RtScene::Landscape),
          "material with foliage.rt=true stays in RtScene and merged landscape BLAS");

  for(const auto* bad : {"BUSH_BAD_RT.TGA","BUSH_BAD_SHADOW.TGA","BUSH_BAD_SDIST.TGA",
                         "BUSH_BAD_CULL.TGA","BUSH_BAD_THIN.TGA","BUSH_BAD_CFADE.TGA","BUSH_BAD_TINT.TGA"})
    require(!Resources::loadMaterialMaps(bad).present,
            (std::string("invalid undergrowth foliage field rejects the record whole: ")+bad).c_str());
  }
