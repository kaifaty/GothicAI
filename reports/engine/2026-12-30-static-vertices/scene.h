#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

struct Scene {
  std::vector<uint8_t> v, local, bounds;
  std::vector<uint32_t> indices;

  explicit Scene(uint32_t stride) {
    if (stride != 36 && stride != 28)
      throw std::runtime_error("invalid VP01 stride");
    std::ifstream list("data/models.tsv");
    std::string line;
    if (!std::getline(list, line) || line != "file\tvertices\tindices\tmeshlets\ttriangles\tdigest")
      throw std::runtime_error("invalid data/models.tsv header");

    struct Row {
      std::string file;
      uint32_t nv, ni, nm;
    };
    std::array<Row, 16> rows;
    size_t slots = 0;
    for (auto &row : rows) {
      if (!std::getline(list, line))
        throw std::runtime_error("expected 16 VP01 files");
      std::istringstream input(line);
      uint32_t triangles;
      std::string digest;
      if (!(input >> row.file >> row.nv >> row.ni >> row.nm >> triangles >> digest) || digest.size() != 64 ||
          digest.find_first_not_of("0123456789abcdefABCDEF") != std::string::npos || row.file != digest + ".bin" ||
          row.nm == 0 || row.nm > 65536 || row.nv != 64 * row.nm || row.ni != 192 * row.nm || triangles > 64 * row.nm)
        throw std::runtime_error("invalid data/models.tsv row");
      slots += row.nv;
    }
    v.reserve(slots * stride);
    indices.reserve(slots * 3);
    local.reserve(slots * 4);
    bounds.reserve(slots / 4);

    for (size_t j = 0; j < rows.size(); ++j) {
      const auto &row = rows[j];
      std::ifstream in("data/" + row.file, std::ios::binary | std::ios::ate);
      auto check = [&](bool ok) {
        if (!ok)
          throw std::runtime_error("invalid VP01: " + row.file);
      };
      check(in && in.tellg() == std::streamoff(40 + 64ull * row.nv + 4ull * row.ni + 272ull * row.nm));
      in.exceptions(std::ios::failbit | std::ios::badbit);
      in.seekg(0);
      struct Header {
        char magic[4];
        uint32_t nv, ni, nm;
        float lo[3], hi[3];
      } h;
      static_assert(sizeof(Header) == 40);
      in.read(reinterpret_cast<char *>(&h), sizeof(h));
      check(!std::memcmp(h.magic, "VP01", 4) && h.nv == row.nv && h.ni == row.ni && h.nm == row.nm);
      float center[3], extent = 0;
      for (int k = 0; k < 3; ++k) {
        check(std::isfinite(h.lo[k]) && std::isfinite(h.hi[k]) && h.lo[k] <= h.hi[k]);
        center[k] = (h.lo[k] + h.hi[k]) * 0.5f;
        extent = std::max(extent, h.hi[k] - h.lo[k]);
      }
      check(extent > 0 && std::isfinite(extent));
      const float scale = 1.65f / extent;
      const float target[] = {2.f * float(j % 4) - 3.f, 2.f * float(j / 4) - 3.f, 0.f};
      auto transform = [&](uint8_t *src, bool sphere) {
        float p[4];
        size_t size = sphere ? 16 : 12;
        std::memcpy(p, src, size);
        for (int k = 0; k < 3; ++k) {
          p[k] = (p[k] - center[k]) * scale + target[k];
          check(std::isfinite(p[k]));
        }
        if (sphere) {
          p[3] *= scale;
          check(std::isfinite(p[3]) && p[3] >= 0);
        }
        std::memcpy(src, p, size);
      };
      auto append = [&](auto &dst, size_t count) {
        auto offset = dst.size();
        dst.resize(offset + count);
        in.read(reinterpret_cast<char *>(dst.data() + offset), count * sizeof(dst[0]));
        return dst.data() + offset;
      };
      const uint32_t base = uint32_t(v.size() / stride);
      in.seekg(40ull + (stride == 28 ? 36ull * h.nv : 0));
      auto verts = append(v, size_t(stride) * h.nv);
      for (uint32_t k = 0; k < h.nv; ++k)
        transform(verts + k * stride, false);
      in.seekg(40ull + 64ull * h.nv);
      auto ib = append(indices, h.ni);
      for (uint32_t k = 0; k < h.ni; ++k) {
        check(ib[k] / 64 == k / 192);
        ib[k] += base;
      }
      append(local, h.nm * 256);
      auto spheres = append(bounds, h.nm * 16);
      for (uint32_t k = 0; k < h.nm; ++k)
        transform(spheres + k * 16, true);
    }
  }
};
