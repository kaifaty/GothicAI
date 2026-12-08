#pragma once

// D5 contract: 32-bit DrawBuckets IDs (> 65535), O(1) lookup/dedup/invalidate/free-list reuse,
// and 32-bit bucket IDs through LandscapeBlend::packSeamGrid / nearestSeam.
#include "graphics/landscapeblend.h"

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
