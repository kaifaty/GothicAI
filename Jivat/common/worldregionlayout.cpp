#include "worldregionlayout.h"

#include "gothicglb.h"
#include "utils/ascii.h"
#include "worldchunkcook.h"
#include "worldchunkmanifest.h"

#include <rapidjson/document.h>
#include <algorithm>
#include <cstdlib>
#include <initializer_list>
#include <stdexcept>

namespace WorldRegionLayout {
namespace {
using rapidjson::Value;
constexpr auto sizeCm = ChunkId::Size;

int32_t checked(int64_t cm) {
  if(cm<INT32_MIN || cm>INT32_MAX)
    throw std::out_of_range("coordinate outside signed 32-bit centimetres");
  return int32_t(cm);
  }

// Floor division without rounding centimetres through float or negating INT32_MIN.
int32_t cellOf(int32_t cm) {
  return cm/sizeCm - int32_t(cm%sizeCm<0);
  }

void fields(const Value& object,std::initializer_list<std::string_view> names,const std::string& path) {
  if(!object.IsObject())
    throw std::runtime_error(path+" expected an object");
  std::set<std::string_view> seen;
  for(const auto& field:object.GetObject()) {
    const std::string_view key(field.name.GetString(),field.name.GetStringLength());
    if(std::find(names.begin(),names.end(),key)==names.end())
      throw std::runtime_error(path+" unknown field "+std::string(key));
    if(!seen.insert(key).second)
      throw std::runtime_error(path+" duplicate field "+std::string(key));
    }
  for(auto name:names)
    if(!seen.contains(name))
      throw std::runtime_error(path+" missing field "+std::string(name));
  }

std::string text(const Value& object,const char* key,const std::string& path) {
  const auto& value=object[key];
  if(!value.IsString() || value.GetStringLength()==0)
    throw std::runtime_error(path+" invalid "+key);
  return {value.GetString(),value.GetStringLength()};
  }

Point point(const Value& value,const std::string& path) {
  if(!value.IsArray() || value.Size()!=3 || !value[0].IsInt() || !value[1].IsInt() || !value[2].IsInt())
    throw std::runtime_error(path+" expected three signed 32-bit centimetres");
  return {value[0].GetInt(),value[1].GetInt(),value[2].GetInt()};
  }

bool validPart(std::string_view name) {
  return !name.empty() && name.front()>='a' && name.front()<='z' &&
         name.find_first_not_of("abcdefghijklmnopqrstuvwxyz0123456789_")==std::string_view::npos;
  }
}

Point Point::operator+(Point other) const {
  return {checked(int64_t(x)+other.x),checked(int64_t(y)+other.y),checked(int64_t(z)+other.z)};
  }

Point Point::operator-(Point other) const {
  return {checked(int64_t(x)-other.x),checked(int64_t(y)-other.y),checked(int64_t(z)-other.z)};
  }

const Region* Layout::find(std::string_view id) const {
  for(const auto& region:regions)
    if(region.id==id)
      return &region;
  return nullptr;
  }

Layout parse(std::string_view json,std::string_view source) {
  const std::string file(source);
  rapidjson::Document doc;
  if(json.empty() || json.find('\0')!=std::string_view::npos ||
     doc.Parse<rapidjson::kParseValidateEncodingFlag>(json.data(),json.size()).HasParseError())
    throw std::runtime_error(file+" invalid JSON at byte "+std::to_string(doc.GetErrorOffset()));
  fields(doc,{"version","regions","links"},file);
  if(!doc["version"].IsInt() || doc["version"].GetInt()!=1)
    throw std::runtime_error(file+" unsupported region layout version");
  if(!doc["regions"].IsArray() || doc["regions"].Empty())
    throw std::runtime_error(file+" expected a nonempty regions array");
  if(!doc["links"].IsArray())
    throw std::runtime_error(file+" expected a links array");

  Layout layout;
  std::set<std::string> ids,worlds;
  auto identifier=[&](const Value& object,const std::string& path) {
    auto id=text(object,"id",path);
    auto separator=id.find(':');
    if(separator==std::string::npos || !validPart(id.substr(0,separator)) || !validPart(id.substr(separator+1)))
      throw std::runtime_error(path+" invalid id "+id);
    if(!ids.insert(id).second)
      throw std::runtime_error(path+" duplicate id "+id);
    return id;
    };
  for(const auto& item:doc["regions"].GetArray()) {
    auto path=file+" regions["+std::to_string(layout.regions.size())+"]";
    fields(item,{"id","world","origin"},path);
    auto id=identifier(item,path);
    path+=" "+id;
    auto world=text(item,"world",path);
    auto key=world;
    std::transform(key.begin(),key.end(),key.begin(),GothicText::asciiLower);
    if(key.find_first_not_of("abcdefghijklmnopqrstuvwxyz0123456789_-")!=std::string::npos)
      throw std::runtime_error(path+" invalid world directory "+world);
    if(!worlds.insert(key).second)
      throw std::runtime_error(path+" duplicate world directory "+world);
    auto origin=point(item["origin"],path+" origin");
    if(origin.x%sizeCm!=0 || origin.z%sizeCm!=0)
      throw std::runtime_error(path+" origin must align to the XZ cell grid");
    layout.regions.push_back({{world,origin},id});
    }
  for(const auto& item:doc["links"].GetArray()) {
    auto path=file+" links["+std::to_string(layout.links.size())+"]";
    fields(item,{"id","kind","from","to"},path);
    auto id=identifier(item,path);
    path+=" "+id;
    auto kind=text(item,"kind",path);
    if(kind!="seam" && kind!="portal")
      throw std::runtime_error(path+" unknown kind "+kind);
    auto endpoint=[&](const char* key,Point& global) {
      const auto& value=item[key];
      const auto at=path+" "+key;
      fields(value,{"region","position"},at);
      auto region=text(value,"region",at);
      auto frame=layout.find(region);
      if(!frame)
        throw std::runtime_error(at+" unknown region "+region);
      auto position=point(value["position"],at+" position");
      try {
        global=frame->toGlobal(position);
        }
      catch(const std::out_of_range& error) {
        throw std::runtime_error(at+" "+error.what());
        }
      return Endpoint{region,position};
      };
    Point a,b;
    auto from=endpoint("from",a);
    auto to=endpoint("to",b);
    if(from.region==to.region)
      throw std::runtime_error(path+" requires two different regions");
    if(cellOf(a.x)==cellOf(b.x) && cellOf(a.z)==cellOf(b.z))
      throw std::runtime_error(path+" endpoints occupy the same global cell");
    if(kind=="seam" && (a.y!=b.y || std::abs(int64_t(a.x)-b.x)+std::abs(int64_t(a.z)-b.z)!=1))
      throw std::runtime_error(path+" seam endpoints must be one centimetre apart across a cell boundary");
    layout.links.push_back({id,kind,from,to});
    }
  return layout;
  }

std::unique_ptr<const Layout> open(const std::filesystem::path& entryDir) {
  namespace fs=std::filesystem;
  if(entryDir.empty())
    return {};
  const auto root=entryDir.parent_path();
  const auto path=root/"regions.json";
  if(!fs::exists(path))
    return {};

  const auto bytes=gothicglb::readFile(path);
  auto layout=std::make_unique<Layout>(parse({reinterpret_cast<const char*>(bytes.data()),bytes.size()},path.string()));
  Cells cells;
  bool found=false;
  for(const auto& region:layout->regions) {
    const auto dir=root/region.world;
    try {
      const auto manifest=readWorldChunkManifest(dir);
      if(manifest.chunkSize!=ChunkId::Size)
        throw std::runtime_error("expected a 6400 cm grid");
      const auto index=CookedIndex::read(cookedIndexPath(dir,{}));
      checkCookedIndex(index,manifest);
      auto& local=cells[region.id];
      for(const auto& cell:index.cells())
        local.emplace(cell.x,cell.z);
      found |= fs::equivalent(dir,entryDir);
      }
    catch(const std::exception& e) {
      throw std::runtime_error(path.string()+": "+region.id+": "+e.what());
      }
    }
  if(!found)
    throw std::runtime_error(path.string()+": missing entry region for "+entryDir.string());
  validateCells(*layout,cells,path.string());
  return layout;
  }

void validateCells(const Layout& layout,const Cells& cells,std::string_view source) {
  std::map<Cell,std::string_view> owners;
  for(const auto& region:layout.regions) {
    const auto found=cells.find(region.id);
    const auto path=std::string(source)+" "+region.id;
    if(found==cells.end() || found->second.empty())
      throw std::runtime_error(path+" missing catalogue cells");
    for(auto [x,z]:found->second) {
      auto axis=[&](int32_t index,int32_t offset) {
        const auto start=int64_t(index)*sizeCm;
        if(start<INT32_MIN || start+sizeCm-1>INT32_MAX ||
           start+offset<INT32_MIN || start+offset+sizeCm-1>INT32_MAX)
          throw std::runtime_error(path+" cell outside signed 32-bit centimetres");
        return index+offset/sizeCm;
        };
      Cell global{axis(x,region.origin.x),axis(z,region.origin.z)};
      auto [it,inserted]=owners.emplace(global,region.id);
      if(!inserted)
        throw std::runtime_error(path+" overlaps "+std::string(it->second)+" at global cell "+
                                 std::to_string(global.first)+","+std::to_string(global.second));
      }
    }
  for(const auto& link:layout.links)
    for(const auto* end:{&link.from,&link.to})
      if(!cells.at(end->region).contains({cellOf(end->position.x),cellOf(end->position.z)}))
        throw std::runtime_error(std::string(source)+" "+link.id+" missing endpoint cell in "+end->region);
  }

}
