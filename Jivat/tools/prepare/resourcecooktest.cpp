#include "resourcecook.h"

#include "gothicglb.h"

#include <algorithm>
#include <chrono>
#include <future>
#include <set>
#include <stdexcept>
#include <string_view>

namespace ResourceCook {
namespace fs = std::filesystem;

namespace {
void require(bool ok,const std::string& message) {
  if(!ok) throw std::runtime_error("resource cook: "+message);
  }

void reject(const std::function<void()>& operation,std::initializer_list<std::string_view> expected = {}) {
  try {
    operation();
    }
  catch(const std::runtime_error& error) {
    for(auto id:expected)
      require(std::string_view(error.what()).find(id)!=std::string_view::npos,
              "incomplete diagnostic: "+std::string(error.what()));
    return;
    }
  throw std::runtime_error("resource cook: invalid input accepted");
  }

std::vector<Input> fixture(const fs::path& dir) {
  fs::create_directories(dir);
  std::vector<Input> inputs;
  for(auto id:{"shared","left","right","standalone"}) {
    Input input{id,"fixture","tool1","schema1","",dir/id,{},{}};
    gothicglb::writeFile(input.source,id,input.id.size());
    inputs.push_back(input);
    }
  inputs[1].dependencies={"shared"};
  inputs[2].dependencies={"shared"};
  inputs[3].references={"left"};
  return inputs;
  }

Bytes assemble(const Input& input,std::span<const uint8_t> bytes,const Snapshot& partial) {
  Bytes result(bytes.begin(),bytes.end());
  for(const auto& id:input.dependencies) {
    const auto data=partial.read(id);
    result.insert(result.end(),data.begin(),data.end());
    }
  return result;
  }
}

void selfTest(const fs::path& temporary) {
  const auto dir=temporary/"resource-cook";
  const auto root=dir/"cache";
  auto inputs=fixture(dir/"sources");
  using Ids=std::set<std::string>;
  auto check=[&](const Ids& expected,const std::string& profile="desktop") {
    Ids converted,reported;
    const auto report=build(root,profile,inputs,[&](const Input& input,auto bytes,const Snapshot& partial) {
      require(converted.insert(input.id).second,"converted twice: "+input.id);
      return assemble(input,bytes,partial);
      });
    for(const auto& [id,reason]:report.reasons)
      if(reason!="hit" && reason!="shared") reported.insert(id);
    require(converted==expected && reported==expected && report.reasons.size()==report.snapshot.records.size(),
            "unexpected conversions or report for "+profile);
    return report.snapshot;
    };
  const Ids all={"shared","left","right","standalone"};
  const auto original=check(all);
#ifndef _WIN32
  // An existing workspace may contain links left by another build.
  const auto marker=dir/"marker";
  gothicglb::writeFile(marker,"unchanged",9);
  const auto saved=gothicglb::readFile(marker);
  fs::create_symlink(fs::absolute(marker),root/"manifest.bin.next");
  check({});
  require(gothicglb::readFile(marker)==saved,"overwrote a previous staging link");
  const auto linked=dir/"linked";
  fs::create_directory(linked);
  fs::create_directory_symlink(fs::absolute(root/"blocks"),linked/"blocks");
  reject([&] { build(linked,"desktop",inputs,assemble); },{"linked resource output"});
#endif
  auto relocated=fixture(dir/"relocated");
  std::reverse(relocated.begin(),relocated.end());
  const auto copy=build(dir/"copy","desktop",relocated,assemble).snapshot;
  require(gothicglb::readFile(root/"manifest.bin")==gothicglb::readFile(copy.root/"manifest.bin"),
          "manifest depends on path or discovery order");
  for(const auto& id:all)
    require(original.read(id)==copy.read(id),"relocated bytes differ: "+id);
  check({});
  fs::last_write_time(inputs[0].source,fs::last_write_time(inputs[0].source)+std::chrono::seconds(5));
  check({});
  inputs[3].references={"right"};
  check({});
  require(open(root).records.at("standalone").references==inputs[3].references,"stale runtime reference");

  gothicglb::writeFile(inputs[0].source,"new",3);
  check({"shared","left","right"});
  require(original.read("left")==copy.read("left") && open(root).read("left")!=original.read("left"),
          "old reader lost its generation");
  inputs[1].dependencies.clear();
  check({"left"});
  inputs[1].options="fast";
  check({"left"});
  inputs[1].tool="tool2";
  check({"left"});
  inputs[1].schema="schema2";
  check({"left"});
  auto replacement=inputs[0];
  replacement.priority=1;
  replacement.source=dir/"override";
  gothicglb::writeFile(replacement.source,"mod",3);
  inputs.push_back(replacement);
  require(check({"shared","right"}).read("shared")==Bytes{'m','o','d'},"wrong override selected");
  inputs.pop_back();
  const auto active=check(all,"portable");
  require(active.read("shared")==Bytes{'n','e','w'},"base not restored");
  const auto before=gothicglb::readFile(root/"manifest.bin");
  const auto attempt=[&] { build(root,"portable",inputs,assemble); };
  inputs[0].dependencies={"right"};
  reject(attempt,{"right","shared"});
  inputs[0].dependencies.clear();
  inputs[2].dependencies={"absent"};
  reject(attempt,{"right","absent"});
  inputs[2].dependencies={"shared"};
  inputs[2].id="z-consumer";
  const auto source=inputs[0].source;
  inputs[0].source=dir/"missing-source";
  reject(attempt,{"z-consumer -> shared","missing-source"});
  inputs[0].source=source;
  inputs.push_back(replacement);
  inputs.back().priority=0;
  reject(attempt,{"z-consumer -> shared","override","sources"});
  inputs.pop_back();
  inputs[2].id="right";
  reject([&] {
    build(root,"candidate",inputs,assemble,[](const Snapshot& candidate) {
      candidate.read("right");
      throw std::runtime_error("interrupted publication");
      });
    },{"interrupted publication"});
  require(gothicglb::readFile(root/"manifest.bin")==before && open(root).read("right")==active.read("right"),
          "failed publication changed current generation");

  const auto concurrent=dir/"concurrent";
  std::promise<void> start;
  auto compile=[&,ready=start.get_future().share()] {
    ready.wait();
    return build(concurrent,"portable",inputs,assemble).snapshot;
    };
  auto first=std::async(std::launch::async,compile);
  auto second=std::async(std::launch::async,compile);
  start.set_value();
  for(const auto& reader:{first.get(),second.get(),open(concurrent)})
    for(const auto& id:all)
      require(reader.read(id)==active.read(id),"incomplete concurrent publication");

  auto alias=inputs[0];
  alias.id="alias";
  const auto shared=build(dir/"dedup","portable",{inputs[0],alias},assemble);
  require(shared.snapshot.records.size()==2 &&
          shared.snapshot.records.at("alias").digest==shared.snapshot.records.at("shared").digest &&
          (shared.reasons.at("alias")=="shared" || shared.reasons.at("shared")=="shared"),
          "identical inputs must share one conversion and retain both names");

  const auto block=copy.root/"blocks"/copy.records.at("left").digest;
  auto bytes=copy.read("left");
  bytes.back()^=1;
  gothicglb::writeFile(block,bytes.data(),bytes.size());
  reject([&] { copy.read("left"); });
  fs::resize_file(block,1);
  reject([&] { copy.read("left"); });
  const auto repaired=build(copy.root,"desktop",relocated,assemble);
  require(repaired.reasons.at("left")=="damaged" && repaired.reasons.at("right")=="hit" &&
          copy.read("left")==original.read("left"),"repair must be confined to the damaged block");
  fs::resize_file(copy.root/"manifest.bin",1);
  reject([&] { open(copy.root); });
  fs::resize_file(copy.root/"manifest.bin",64*1024*1024+1);
  reject([&] { open(copy.root); });
  }
}
