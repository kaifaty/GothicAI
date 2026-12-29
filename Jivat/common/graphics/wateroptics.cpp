#include "wateroptics.h"

#include "graphics/watermap.h"

#include <rapidjson/document.h>
#include <rapidjson/error/en.h>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstring>
#include <fstream>
#include <iterator>
#include <limits>
#include <utility>

namespace fs = std::filesystem;

namespace WaterOptics {

namespace {

constexpr int32_t Fine   = 4; // samples of the water map along a cell's side: rivers are narrower than a cell
constexpr float   FineCm = CellCm / float(Fine);
constexpr float   PointCm = 300.f; // a point may lie this far over or under its water

std::string upper(std::string s) {
  for(auto& c : s)
    c = char(std::toupper(uint8_t(c)));
  return s;
  }

int32_t cellOf(float v, float size) { return int32_t(std::floor(v / size)); }

template<class V>
bool triple(const V& v, float low, float high, std::array<float,3>& out) {
  if(!v.IsArray() || v.Size() != 3)
    return false;
  std::array<float,3> ret = {};
  for(rapidjson::SizeType i = 0; i < 3; ++i) {
    if(!v[i].IsNumber())
      return false;
    ret[i] = float(v[i].GetDouble());
    if(!std::isfinite(ret[i]) || ret[i] < low || ret[i] > high)
      return false;
    }
  out = ret;
  return true;
  }

template<class V>
std::string readWater(const V& v, Entry& e) {
  if(!v.IsObject())
    return "expected an object";
  constexpr float Far = 1e7f;
  for(const auto& m : v.GetObject()) {
    const std::string_view key(m.name.GetString(), m.name.GetStringLength());
    if(key == "at") {
      std::array<float,3> at = {};
      if(!triple(m.value, -Far, Far, at))
        return "at: expected [x, y, z] in cm";
      e.at = at;
      }
    else if(key == "texture") {
      if(!m.value.IsString() || m.value.GetStringLength() == 0)
        return "texture: expected a name";
      e.texture = upper(m.value.GetString());
      }
    else if(key == "absorption") {
      if(!triple(m.value, 0.f, 100.f, e.water.absorption))
        return "absorption: expected three numbers from 0 to 100, 1/m";
      }
    else if(key == "scattering") {
      if(!triple(m.value, 0.f, 100.f, e.water.scattering))
        return "scattering: expected three numbers from 0 to 100, 1/m";
      }
    else if(key == "foam") {
      if(!triple(m.value, 0.f, 1.f, e.water.foam))
        return "foam: expected three numbers from 0 to 1";
      }
    else if(key == "blend_m") {
      const double blend = m.value.IsNumber() ? m.value.GetDouble() : -1.0;
      if(!(blend >= 0.0 && blend <= double(MaxBlendM)))
        return "blend_m: expected a number from 0 to " + std::to_string(int(MaxBlendM));
      e.water.blendM = float(blend);
      }
    else if(key != "name")
      return std::string(key) + ": unknown field";
    }
  if(e.at.has_value() == !e.texture.empty())
    return "expected either \"at\" or \"texture\"";
  return {};
  }

// The body of the water at a point, -1 without one.
int32_t bodyAt(const WaterMap& map, const std::array<float,3>& at) {
  const auto g = map.ground(at[0], at[2], at[1]);
  if(!g || g->shoreCm <= 0.f || std::abs(g->level - at[1]) > PointCm)
    return -1;
  return int32_t(g->body);
  }

} // namespace

uint16_t half(float v) {
  if(!(v > 0.f))
    return 0;
  v = std::min(v, 65504.f);
  int         exponent = 0;
  const float mantissa = std::frexp(v, &exponent); // [0.5, 1)
  if(exponent < -13)
    return uint16_t(std::lround(std::ldexp(v, 24)));
  // a mantissa that rounds up to 2 carries into the exponent
  return uint16_t((uint32_t(exponent + 14) << 10u) + uint32_t(std::lround((mantissa * 2.f - 1.f) * 1024.f)));
  }

void parse(std::string_view json, const std::string& file, std::vector<Entry>& out, std::vector<std::string>& errors) {
  rapidjson::Document doc;
  doc.Parse(json.data(), json.size());
  if(doc.HasParseError()) {
    errors.push_back(file + ": " + rapidjson::GetParseError_En(doc.GetParseError()) + " at byte " + std::to_string(doc.GetErrorOffset()));
    return;
    }
  if(!doc.IsObject() || !doc.HasMember("format") || !doc["format"].IsInt() || doc["format"].GetInt() != 1) {
    errors.push_back(file + ": format: expected 1");
    return;
    }
  if(!doc.HasMember("waters") || !doc["waters"].IsArray()) {
    errors.push_back(file + ": waters: expected a list");
    return;
    }
  const auto& list = doc["waters"];
  for(rapidjson::SizeType i = 0; i < list.Size(); ++i) {
    Entry e;
    e.from = file + ": waters[" + std::to_string(i) + "]";
    if(const auto error = readWater(list[i], e); !error.empty())
      errors.push_back(e.from + "." + error);
    else
      out.push_back(std::move(e));
    }
  }

std::vector<Entry> load(const fs::path& worldContentDir, std::vector<std::string>& errors) {
  std::vector<Entry> out;
  std::error_code    ec;
  const auto         dir = worldContentDir / "water.d";
  if(worldContentDir.empty() || !fs::is_directory(dir, ec))
    return out;
  std::vector<fs::path> files;
  for(const auto& f : fs::directory_iterator(dir, ec))
    if(f.is_regular_file(ec) && f.path().extension() == ".json")
      files.push_back(f.path());
  std::sort(files.begin(), files.end());
  for(const auto& f : files) {
    std::ifstream in(f, std::ios::binary);
    const std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    if(in.bad() || !in.is_open())
      errors.push_back(f.string() + ": cannot be read");
    else
      parse(text, f.string(), out, errors);
    }
  return out;
  }

Baked bake(const WaterMap& map, std::span<const Entry> entries, std::vector<std::string>& errors) {
  Baked ret;
  ret.bytes.resize(sizeof(Header));

  // By body and by material the last entry that names it. 0 is the water without data.
  std::vector<Water>    waters(1);
  std::vector<uint32_t> ofBody(map.waterBodies().size(), 0u), ofLook(map.looks().size(), 0u);
  for(const auto& e : entries) {
    const auto id    = uint32_t(waters.size());
    bool       found = false;
    if(e.at) {
      const int32_t body = bodyAt(map, *e.at);
      if(body >= 0 && size_t(body) < ofBody.size()) {
        ofBody[size_t(body)] = id;
        found = true;
        }
      if(!found)
        errors.push_back(e.from + ".at: no water at this point");
      }
    else {
      for(size_t i = 0; i < ofLook.size(); ++i)
        if(upper(map.looks()[i].texture.data()) == e.texture) {
          ofLook[i] = id;
          found = true;
          }
      if(!found)
        errors.push_back(e.from + ".texture: this world has no water of " + e.texture);
      }
    if(found)
      waters.push_back(e.water);
    }
  ret.waters = waters.size() - 1u;
  if(ret.waters == 0)
    return ret;

  // The rectangle of all water with data, wider by the longest way over which it changes.
  float minX = std::numeric_limits<float>::infinity(), minZ = minX, maxX = -minX, maxZ = -minX;
  for(size_t i = 0; i < map.triangles().size(); ++i) {
    const auto& t = map.triangles()[i];
    minX = std::min(minX, t.minX); maxX = std::max(maxX, t.maxX);
    minZ = std::min(minZ, t.minZ); maxZ = std::max(maxZ, t.maxZ);
    }
  Header head;
  head.x = cellOf(minX, CellCm) - BankCells;
  head.z = cellOf(minZ, CellCm) - BankCells;
  const int32_t w = cellOf(maxX, CellCm) + BankCells - head.x + 1, h = cellOf(maxZ, CellCm) + BankCells - head.z + 1;

  std::vector<uint32_t>         of(size_t(w) * size_t(h), 0u); // the water of a cell, from 1; 0: dry
  std::vector<WaterMap::Column> row(size_t(w * Fine) * size_t(Fine));
  int32_t x0 = w, z0 = h, x1 = -1, z1 = -1;
  for(int32_t z = 0; z < h; ++z) {
    map.columns(head.x * Fine, (head.z + z) * Fine, w * Fine, Fine, FineCm, row.data());
    for(int32_t x = 0; x < w; ++x) {
      // the water that covers most of the cell
      std::array<std::pair<uint32_t,int>, size_t(Fine * Fine)> seen = {};
      for(int32_t i = 0; i < Fine * Fine; ++i) {
        const auto& c = row[size_t(i / Fine) * size_t(w * Fine) + size_t(x * Fine + i % Fine)];
        if(c.look < 0)
          continue;
        const uint32_t own = c.body >= 0 && ofBody[size_t(c.body)] != 0u ? ofBody[size_t(c.body)] : ofLook[size_t(c.look)];
        for(auto& s : seen)
          if(s.second == 0 || s.first == own) {
            s.first = own;
            ++s.second;
            break;
            }
        }
      const auto best = std::max_element(seen.begin(), seen.end(), [](const auto& a, const auto& b) { return a.second < b.second; });
      if(best->second == 0)
        continue;
      of[size_t(z) * size_t(w) + size_t(x)] = best->first + 1u;
      if(best->first != 0u) {
        x0 = std::min(x0, x); x1 = std::max(x1, x);
        z0 = std::min(z0, z); z1 = std::max(z1, z);
        }
      }
    }
  if(x1 < x0)
    return ret;
  const auto reach = int32_t(std::ceil(MaxBlendM * 100.f / CellCm)) + 1;
  x0 = std::max(x0 - reach, 0); x1 = std::min(x1 + reach, w - 1);
  z0 = std::max(z0 - reach, 0); z1 = std::min(z1 + reach, h - 1);

  // The mean of the water within half of blend_m along the water. Far from another water that is the water itself.
  constexpr std::array<std::pair<int32_t,int32_t>,4> Next = {{{-1,0},{1,0},{0,-1},{0,1}}};
  std::vector<std::pair<int32_t,int32_t>> front;
  std::vector<int32_t>                    steps(of.size(), -1);
  const auto mean = [&](int32_t x, int32_t z) {
    const auto idx   = [&](const std::pair<int32_t,int32_t>& c) { return size_t(c.second) * size_t(w) + size_t(c.first); };
    const auto wayOf = [&](size_t cell) { return waters[of[cell] - 1u].blendM * 50.f / CellCm; };
    float      way   = wayOf(size_t(z) * size_t(w) + size_t(x)); // both sides of a border take the longer one of the two
    front.assign(1, {x, z});
    steps[size_t(z) * size_t(w) + size_t(x)] = 0;
    for(size_t i = 0; i < front.size(); ++i) {
      const auto [cx, cz] = front[i];
      const size_t  at    = size_t(cz) * size_t(w) + size_t(cx);
      const int32_t step  = steps[at];
      if(float(step) <= wayOf(at))
        way = std::max(way, wayOf(at));
      if(float(step) + 1.f > MaxBlendM * 50.f / CellCm)
        continue;
      for(const auto& [dx, dz] : Next) {
        const int32_t nx = cx + dx, nz = cz + dz;
        if(nx < 0 || nz < 0 || nx >= w || nz >= h)
          continue;
        const size_t to = size_t(nz) * size_t(w) + size_t(nx);
        if(of[to] == 0u || steps[to] >= 0)
          continue;
        steps[to] = step + 1;
        front.emplace_back(nx, nz);
        }
      }
    std::array<double,9> sum = {};
    double count = 0.0;
    for(const auto& c : front) {
      if(float(steps[idx(c)]) <= way) {
        const Water& o = waters[of[idx(c)] - 1u];
        for(size_t k = 0; k < 3; ++k) {
          sum[k]      += double(o.absorption[k]);
          sum[k + 3u] += double(o.scattering[k]);
          sum[k + 6u] += double(o.foam[k]);
          }
        count += 1.0;
        }
      steps[idx(c)] = -1;
      }
    for(auto& s : sum)
      s /= count;
    return sum;
    };

  Header out;
  out.x = head.x + x0;
  out.z = head.z + z0;
  out.w = x1 - x0 + 1;
  out.h = z1 - z0 + 1;
  std::vector<Cell> cells(size_t(out.w) * size_t(out.h));
  for(int32_t z = z0; z <= z1; ++z)
    for(int32_t x = x0; x <= x1; ++x) {
      if(of[size_t(z) * size_t(w) + size_t(x)] == 0u)
        continue;
      const auto m = mean(x, z);
      Cell&      c = cells[size_t(z - z0) * size_t(out.w) + size_t(x - x0)];
      for(size_t k = 0; k < 6; ++k)
        c.medium[k] = half(float(m[k]));
      for(size_t k = 0; k < 3; ++k)
        c.foam[k] = uint8_t(std::lround(std::clamp(m[k + 6u], 0.0, 1.0) * 255.0));
      c.foam[3] = 255;
      }
  // The bank has the colour of the water beside it: a view from below or a wave may be over it.
  for(int32_t step = 0; step < BankCells; ++step) {
    const auto was = cells;
    for(int32_t z = 0; z < out.h; ++z)
      for(int32_t x = 0; x < out.w; ++x) {
        const size_t at = size_t(z) * size_t(out.w) + size_t(x);
        if(was[at].foam[3] != 0)
          continue;
        for(const auto& [dx, dz] : Next) {
          const int32_t nx = x + dx, nz = z + dz;
          if(nx < 0 || nz < 0 || nx >= out.w || nz >= out.h)
            continue;
          const Cell& from = was[size_t(nz) * size_t(out.w) + size_t(nx)];
          if(from.foam[3] == 0)
            continue;
          cells[at]         = from;
          cells[at].foam[3] = 1;
          break;
          }
        }
    }
  ret.bytes.resize(sizeof(Header) + cells.size() * sizeof(Cell));
  std::memcpy(ret.bytes.data(), &out, sizeof(out));
  std::memcpy(ret.bytes.data() + sizeof(Header), cells.data(), cells.size() * sizeof(Cell));
  return ret;
  }

}
