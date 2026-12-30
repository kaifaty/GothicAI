// Standalone GPA1 comparison. GPAX is a scratch archive, never installed as an engine cache.
#include "vertex.h"
#include "resourcetypes.h"
#include <meshoptimizer.h>
#include <rapidjson/document.h>
#include <zlib.h>

#include <algorithm>
#include <array>
#include <bit>
#include <cctype>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <map>
#include <set>
#include <span>
#include <stdexcept>
#include <string>
#include <vector>

namespace fs = std::filesystem;
using Bytes = std::span<const uint8_t>;
using Buffer = std::vector<uint8_t>;
using Digest = std::array<char, 64>;
using Pilot::Vertex28;

using Vertex36 = ResourceTypes::Vertex;
struct Header {
  uint32_t magic;
  Digest source;
  uint32_t codec, meshlets, materials;
  float bounds[6];
};
struct Entry {
  Digest source;
  uint32_t size;
};
struct Footer {
  uint32_t magic, count, crc;
};
constexpr uint32_t GPA1 = 0x31415047, GPAX = 0x58415047, GPM1 = 0x314d5047, GPMX = 0x584d5047, DDT1 = 0x31544444;
static_assert(std::endian::native == std::endian::little && sizeof(Header) == 104 && sizeof(Entry) == 68 &&
              sizeof(Footer) == 12);
static_assert(sizeof(Vertex36) == 36 && offsetof(Vertex36, norm) == 12 && offsetof(Vertex36, uv) == 24 &&
              offsetof(Vertex36, color) == 32);
static_assert(sizeof(Vertex28) == 28 && offsetof(Vertex28, normal) == 12 && offsetof(Vertex28, uv) == 16 &&
              offsetof(Vertex28, color) == 24);

#define CHECK(expr)                                                                                                    \
  do {                                                                                                                 \
    if (!(expr))                                                                                                       \
      throw std::runtime_error(#expr);                                                                                 \
  } while (false)
uint64_t cpu() {
  timespec t{};
  CHECK(clock_gettime(CLOCK_THREAD_CPUTIME_ID, &t) == 0);
  return t.tv_sec * 1000000000ull + t.tv_nsec;
}
template <class T> Bytes bytes(const std::vector<T> &v) {
  return {reinterpret_cast<const uint8_t *>(v.data()), sizeof(T) * v.size()};
}
uint32_t crc(Bytes b) {
  return uint32_t(crc32(0, b.data(), b.size()));
}
void write(std::ostream &out, Bytes b) {
  out.write(reinterpret_cast<const char *>(b.data()), b.size());
}
template <class T> void put(std::ostream &out, const T &a) {
  out.write(reinterpret_cast<const char *>(&a), sizeof(T));
}
struct Reader {
  Bytes data;
  Bytes take(size_t n) {
    CHECK(n <= data.size());
    auto b = data.first(n);
    data = data.subspan(n);
    return b;
  }
  template <class T> T get() {
    T x;
    std::memcpy(&x, take(sizeof(T)).data(), sizeof(T));
    return x;
  }
  Bytes block() { return take(get<uint32_t>()); }
};

struct Archive {
  std::ifstream in;
  std::vector<Entry> entries;
  std::vector<uint64_t> offsets;
  uint64_t size, metadata;
  Archive(const fs::path &path, uint32_t magic) {
    in.exceptions(std::ios::failbit | std::ios::badbit);
    in.open(path, std::ios::binary | std::ios::ate);
    size = uint64_t(in.tellg());
    Footer f;
    CHECK(size >= sizeof(f));
    in.seekg(size - sizeof(f));
    in.read(reinterpret_cast<char *>(&f), sizeof(f));
    CHECK(f.magic == magic && f.count > 0 && f.count <= 1000000);
    metadata = f.count * sizeof(Entry) + sizeof(f);
    CHECK(metadata <= size);
    in.seekg(size - metadata);
    entries.resize(f.count);
    in.read(reinterpret_cast<char *>(entries.data()), f.count * sizeof(Entry));
    CHECK(f.crc == crc(bytes(entries)));
    uint64_t offset = 0;
    std::set<Digest> seen;
    for (const auto &e : entries) {
      CHECK(e.size >= 108 && e.size <= 256 * 1024 * 1024 && e.size <= size - metadata - offset);
      CHECK(seen.insert(e.source).second &&
            std::ranges::all_of(e.source, [](unsigned char c) { return std::isxdigit(c); }));
      offsets.push_back(offset);
      offset += e.size;
    }
    CHECK(offset == size - metadata);
  }
  Buffer read(size_t i) {
    Buffer b(entries[i].size);
    in.seekg(offsets[i]);
    in.read(reinterpret_cast<char *>(b.data()), b.size());
    Reader r{b};
    const auto sum = r.get<uint32_t>();
    CHECK(sum == crc(r.data));
    r.take(4);
    CHECK(r.get<Digest>() == entries[i].source);
    return b;
  }
};

// Conservative classification of the original base data, before any runtime overrides.
struct Materials {
  fs::path textures;
  std::map<std::string, bool> cache;
  bool solid(const rapidjson::Document &m) {
    for (auto field : {"alpha_func", "group", "wave_mode", "texture_anim_map_mode"})
      CHECK(m.HasMember(field) && m[field].IsUint());
    CHECK(m.HasMember("texture") && m["texture"].IsString());
    CHECK(m.HasMember("texture_anim_fps") && m["texture_anim_fps"].IsNumber());
    CHECK(m.HasMember("color") && m["color"].IsArray() && m["color"].Size() == 4 && m["color"][3].IsUint());
    if (m["alpha_func"].GetUint() > 1 || m["color"][3].GetUint() != 255 || m["group"].GetUint() == 5 ||
        m["wave_mode"].GetUint() || m["texture_anim_map_mode"].GetUint() || m["texture_anim_fps"].GetDouble() != 0)
      return false;
    std::string name = m["texture"].GetString();
    if (name.empty())
      return true;
    for (char &c : name)
      c = char(std::toupper(static_cast<unsigned char>(c)));
    if (!name.ends_with(".TGA") || name.find_first_of("/\\") != std::string::npos)
      return false;
    auto [it, inserted] = cache.emplace(name, false);
    if (inserted) {
      std::ifstream in(textures / (name.substr(0, name.size() - 4) + ".dds"), std::ios::binary);
      char header[128];
      it->second =
          in.read(header, sizeof(header)) && !std::memcmp(header, "DDS ", 4) && !std::memcmp(header + 84, "DXT1", 4);
    }
    return it->second;
  }
};

template <class V> struct Mesh {
  Header h;
  std::vector<V> vertices;
  std::vector<uint32_t> indices;
  Buffer local, bounds;
  Bytes stream, rest;
  bool solid = true;
  Mesh(Bytes b, Materials *mats = nullptr) {
    Reader r{b.subspan(4)};
    h = r.get<Header>();
    CHECK(h.magic == (sizeof(V) == 36 ? GPM1 : GPMX) && h.codec <= 1 && h.meshlets <= 65536 && h.materials &&
          h.materials <= 65536);
    stream = r.block();
    rest = r.data;
    const auto ib = r.block(), lb = r.block(), bb = r.block();
    CHECK(lb.size() == h.meshlets * 256 && bb.size() == h.meshlets * 16);
    local.assign(lb.begin(), lb.end());
    bounds.assign(bb.begin(), bb.end());
    vertices.resize(h.meshlets * 64);
    indices.resize(h.meshlets * 192);
    if (h.codec) {
      CHECK(h.meshlets &&
            meshopt_decodeVertexBuffer(vertices.data(), vertices.size(), sizeof(V), stream.data(), stream.size()) == 0);
      CHECK(meshopt_decodeIndexSequence(indices.data(), indices.size(), 4, ib.data(), ib.size()) == 0);
    } else {
      CHECK(stream.size() == bytes(vertices).size() && ib.size() == bytes(indices).size());
      if (h.meshlets) {
        std::memcpy(vertices.data(), stream.data(), stream.size());
        std::memcpy(indices.data(), ib.data(), ib.size());
      }
    }
    for (size_t j = 0; j < indices.size(); ++j)
      CHECK(indices[j] / 64 == j / 192);
    for (size_t j = 0; j < local.size(); ++j)
      CHECK(local[j] < 64 || (j % 256 == 255 && local[j] == 64));
    size_t count = 0;
    for (uint32_t j = 0; j < h.materials; ++j) {
      auto length = r.get<uint32_t>();
      CHECK(length % 192 == 0);
      count += length;
      r.take(32);
      auto text = r.block();
      rapidjson::Document json;
      json.Parse<rapidjson::kParseFullPrecisionFlag>(reinterpret_cast<const char *>(text.data()), text.size());
      CHECK(!json.HasParseError() && json.IsObject());
      if (mats && !mats->solid(json))
        solid = false;
    }
    CHECK(count == indices.size() && r.data.empty());
  }
};

template <class V> Buffer encodeBuffer(const std::vector<V> &verts) {
  Buffer out(meshopt_encodeVertexBufferBound(verts.size(), sizeof(V)));
  out.resize(meshopt_encodeVertexBuffer(out.data(), out.size(), verts.data(), verts.size(), sizeof(V)));
  CHECK(!out.empty());
  return out;
}

struct Stats {
  uint64_t models = 0, vertices = 0, chosen = 0, slots = 0, opaque = 0, zeros = 0, padding = 0;
  uint64_t before = 0, after = 0, compatibleBytes = 0, compactBytes = 0, meshopt36 = 0, meshopt28 = 0, packNs = 0;
  double maxAngle = 0, maxLengthError = 0;
  void log(const char *name) const {
    std::cout << name << " models=" << models << " slots=" << vertices << " opaque=" << opaque
              << " compatible=" << chosen << " compatible_slots=" << slots << " zero_normals=" << zeros
              << " padding=" << padding << " record36=" << before << " record_mixed=" << after
              << " compatible_record36=" << compatibleBytes << " compatible_record28=" << compactBytes
              << " compatible_meshopt_vbo36=" << meshopt36 << " compatible_meshopt_vbo28=" << meshopt28
              << " pack_cpu_ms=" << packNs * 1e-6 << " max_angle_deg=" << maxAngle
              << " max_length_error=" << maxLengthError << "\n";
  }
};

bool compact(const Mesh<Vertex36> &m, Buffer &record, Stats &s) {
  ++s.models;
  s.vertices += m.vertices.size();
  s.before += record.size();
  s.after += record.size();
  if (!m.solid || m.vertices.empty())
    return false;
  ++s.opaque;
  for (const auto &v : m.vertices) {
    const auto &a = v.norm;
    double n = std::hypot(double(a[0]), double(a[1]), double(a[2]));
    if (!std::isfinite(n) || (n != 0 && std::abs(n - 1) > 1e-4))
      return false;
  }
  const auto start = cpu();
  std::vector<Vertex28> out(m.vertices.size());
  for (size_t i = 0; i < out.size(); ++i) {
    const auto &v = m.vertices[i];
    auto &p = out[i];
    std::memcpy(p.pos, v.pos, 12);
    std::memcpy(p.uv, v.uv, 8);
    p.color = v.color;
    p.normal = Pilot::encode(v.norm[0], v.norm[1], v.norm[2]);
  }
  s.packNs += cpu() - start;
  const auto v36 = encodeBuffer(m.vertices), v28 = encodeBuffer(out);
  s.meshopt36 += v36.size();
  s.meshopt28 += v28.size();
  if (m.h.codec)
    CHECK(std::ranges::equal(v36, m.stream));
  const auto vb = m.h.codec ? Bytes(v28) : bytes(out);
  const uint32_t size = uint32_t(vb.size());
  Header h = m.h;
  h.magic = GPMX;
  Buffer block(4 + sizeof(h) + 4 + size + m.rest.size());
  std::memcpy(block.data() + 4, &h, sizeof(h));
  std::memcpy(block.data() + 108, &size, 4);
  std::memcpy(block.data() + 112, vb.data(), size);
  std::memcpy(block.data() + 112 + size, m.rest.data(), m.rest.size());
  auto sum = crc(Bytes(block).subspan(4));
  std::memcpy(block.data(), &sum, 4);
  Mesh<Vertex28> decoded(block);
  CHECK(std::ranges::equal(bytes(decoded.vertices), bytes(out)));
  CHECK(!std::memcmp(m.h.bounds, decoded.h.bounds, 24) && std::ranges::equal(m.rest, decoded.rest));
  std::vector<bool> used(out.size());
  for (size_t k = 0; k < h.meshlets; ++k) {
    const size_t triangles = m.local[k * 256 + 255] ? m.local[k * 256 + 254] : 64;
    for (size_t i = 0; i < triangles * 3; ++i)
      used[m.indices[k * 192 + i]] = true;
  }
  for (size_t i = 0; i < out.size(); ++i) {
    const auto &v = m.vertices[i];
    const auto &p = decoded.vertices[i];
    CHECK(!std::memcmp(p.pos, v.pos, 12) && !std::memcmp(p.uv, v.uv, 8) && v.color == p.color);
    auto n = Pilot::decode(p.normal);
    const double x = v.norm[0], y = v.norm[1], z = v.norm[2];
    if (x == 0 && y == 0 && z == 0) {
      CHECK(p.normal == 0x80008000u && n[0] == 0 && n[1] == 0 && n[2] == 0);
      if (used[i])
        ++s.zeros;
      else
        ++s.padding;
      continue;
    }
    const double cross = std::hypot(y * n[2] - z * n[1], z * n[0] - x * n[2], x * n[1] - y * n[0]);
    const double dot = x * n[0] + y * n[1] + z * n[2];
    const double angle = std::atan2(cross, dot) * 180.0 / 3.141592653589793;
    CHECK(dot > 0 && angle <= 0.005 && std::abs(std::hypot(double(n[0]), double(n[1]), double(n[2])) - 1) <= 1e-4);
    s.maxAngle = std::max(s.maxAngle, angle);
    s.maxLengthError = std::max(s.maxLengthError,
                                std::abs(std::hypot(x, y, z) - std::hypot(double(n[0]), double(n[1]), double(n[2]))));
  }
  ++s.chosen;
  s.slots += out.size();
  s.after = s.after - record.size() + block.size();
  s.compatibleBytes += record.size();
  s.compactBytes += block.size();
  record.swap(block);
  return true;
}

struct Candidate {
  size_t index, slots;
  Digest source;
};
struct Run {
  uint64_t readBytes = 0, vbo = 0, ibo = 0, local = 0, bounds = 0, readNs = 0, decodeNs = 0;
  template <class V> Mesh<V> load(Archive &ar, size_t i, Buffer &buf) {
    auto t0 = cpu();
    buf = ar.read(i);
    auto t1 = cpu();
    Mesh<V> mesh(buf);
    auto t2 = cpu();
    readNs += t1 - t0;
    decodeNs += t2 - t1;
    readBytes += buf.size();
    vbo += bytes(mesh.vertices).size();
    ibo += bytes(mesh.indices).size();
    local += mesh.local.size();
    bounds += mesh.bounds.size();
    return mesh;
  }
  void log(size_t n, size_t stride) const {
    std::cout << "top=" << n << " stride=" << stride << " read=" << readBytes << " vbo=" << vbo << " ibo=" << ibo
              << " local=" << local << " bounds=" << bounds << " read_crc_cpu_ms=" << readNs * 1e-6
              << " decode_cpu_ms=" << decodeNs * 1e-6 << " total_cpu_ms=" << (readNs + decodeNs) * 1e-6 << "\n";
  }
};

int main(int argc, char **argv) try {
  if (argc != 4)
    throw std::runtime_error("usage: archive INPUT.gpa BASE/content OUTDIR");
  const fs::path dir = argv[3], pilot = dir / "pilot.gpax";
  fs::create_directories(dir);
  CHECK(!fs::exists(pilot) || !fs::equivalent(argv[1], pilot));
  constexpr size_t limit = 16;
  Archive original(argv[1], GPA1);
  Materials materials{fs::path(argv[2]) / "textures", {}};
  CHECK(fs::is_directory(materials.textures));
  auto entries = original.entries;
  std::ofstream out;
  out.exceptions(std::ios::badbit | std::ios::failbit);
  out.open(pilot, std::ios::binary);
  Stats groups[2];
  std::vector<Candidate> chosen;
  uint64_t ddt = 0, ddtBytes = 0;
  for (size_t i = 0; i < entries.size(); ++i) {
    auto data = original.read(i);
    Reader r{Bytes(data).subspan(4)};
    if (r.get<uint32_t>() == DDT1) {
      ++ddt;
      ddtBytes += data.size();
    } else {
      Mesh<Vertex36> m(data, &materials);
      if (compact(m, data, groups[m.h.codec]))
        chosen.push_back({i, m.vertices.size(), m.h.source});
    }
    write(out, data);
    entries[i].size = uint32_t(data.size());
  }
  write(out, bytes(entries));
  put(out, Footer{GPAX, uint32_t(entries.size()), crc(bytes(entries))});
  out.close();
  Archive packed(pilot, GPAX);
  CHECK(packed.size == packed.metadata + ddtBytes + groups[0].after + groups[1].after);
  std::cout << std::setprecision(10) << "archive36=" << original.size << " archive_mixed=" << packed.size
            << " metadata_each=" << original.metadata << " tails=" << ddt << " tail_bytes=" << ddtBytes << "\n";
  groups[0].log("raw");
  groups[1].log("meshopt");
  CHECK(chosen.size() >= limit);
  std::ranges::sort(chosen, [](const Candidate &a, const Candidate &b) {
    return a.slots == b.slots ? a.source < b.source : a.slots > b.slots;
  });
  std::ofstream table;
  table.exceptions(std::ios::badbit | std::ios::failbit);
  table.open(dir / "models.tsv");
  table << "file\tvertices\tindices\tmeshlets\ttriangles\tdigest\n";
  Run run36, run28;
  for (size_t j = 0; j < chosen.size(); ++j) {
    const auto &c = chosen[j];
    Buffer a, b;
    // Alternate read order. The CPU timings exclude validation across layouts and VP01 export.
    auto load36 = [&] { return run36.load<Vertex36>(original, c.index, a); };
    auto load28 = [&] { return run28.load<Vertex28>(packed, c.index, b); };
    auto consume = [&](const Mesh<Vertex36> &m, const Mesh<Vertex28> &p) {
      CHECK(p.h.source == c.source && m.h.source == c.source && m.h.meshlets == p.h.meshlets);
      CHECK(m.indices == p.indices && m.local == p.local && m.bounds == p.bounds &&
            !std::memcmp(m.h.bounds, p.h.bounds, 24));
      if (j >= limit)
        return;
      std::string digest(c.source.begin(), c.source.end()), name = digest + ".bin";
      uint64_t triangles = 0;
      for (size_t k = 0; k < m.h.meshlets; ++k)
        triangles += m.local[k * 256 + 255] ? m.local[k * 256 + 254] : 64;
      table << name << '\t' << c.slots << '\t' << m.indices.size() << '\t' << m.h.meshlets << '\t' << triangles << '\t'
            << digest << '\n';
      std::ofstream sample;
      sample.exceptions(std::ios::badbit | std::ios::failbit);
      sample.open(dir / name, std::ios::binary);
      sample.write("VP01", 4);
      put(sample, uint32_t(c.slots));
      put(sample, uint32_t(m.indices.size()));
      put(sample, m.h.meshlets);
      put(sample, m.h.bounds);
      write(sample, bytes(m.vertices));
      write(sample, bytes(p.vertices));
      write(sample, bytes(m.indices));
      write(sample, m.local);
      write(sample, m.bounds);
      sample.close();
    };
    if (j % 2 == 0) {
      auto m = load36();
      consume(m, load28());
    } else {
      auto p = load28();
      consume(load36(), p);
    }
    if (j + 1 == limit || j + 1 == chosen.size()) {
      run36.log(j + 1, 36);
      run28.log(j + 1, 28);
    }
  }
  table.close();
  return 0;
} catch (const std::exception &e) {
  std::cerr << "archive: " << e.what() << "\n";
  return 1;
}
