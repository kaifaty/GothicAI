#include "resourcecook.h"

#include "../../common/basestore.h"
#include "sha256.h"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <fstream>
#include <iostream>
#include <set>
#include <stdexcept>
#include <string_view>

namespace ResourceCook {
namespace fs=std::filesystem;
namespace {
constexpr size_t maxManifest=64*1024*1024, maxBlock=256*1024*1024;
constexpr size_t maxText=4096, maxItems=100000;
using Clock=std::chrono::steady_clock;

void check(bool valid) {
  if(!valid) throw std::runtime_error("invalid resource manifest or block");
  }

void rejectLink(const fs::path& path) {
  if(fs::is_symlink(path)) throw std::runtime_error("linked resource output: "+path.string());
  }

Bytes readFile(const fs::path& path,size_t limit,bool exact=false) {
  std::ifstream in(path,std::ios::binary|std::ios::ate);
  if(!in) throw std::runtime_error("cannot open "+path.string());
  const auto n=in.tellg();
  check(n>=0 && uint64_t(n)<=limit && (!exact || uint64_t(n)==limit));
  Bytes bytes(static_cast<size_t>(n));
  in.seekg(0);
  if(n>0 && !in.read(reinterpret_cast<char*>(bytes.data()),n))
    throw std::runtime_error("cannot read "+path.string());
  return bytes;
  }

std::string hash(std::span<const uint8_t> bytes) {
  Sha256 sha;
  if(!bytes.empty()) sha.update(bytes.data(),bytes.size());
  return sha.finish();
  }

// The build lock serializes writers. Never reopen a pre-existing staging file.
void publish(const fs::path& path,std::span<const uint8_t> bytes) {
  auto temp=path;
  temp+=".next-"+std::to_string(Clock::now().time_since_epoch().count());
#ifdef _WIN32
  auto* out=::_wfopen(temp.c_str(),L"wbx");
#else
  auto* out=std::fopen(temp.c_str(),"wbx");
#endif
  if(!out) throw std::runtime_error("cannot create resource staging file: "+temp.string());
  const bool written=bytes.empty() || std::fwrite(bytes.data(),1,bytes.size(),out)==bytes.size();
  const bool closed=std::fclose(out)==0;
  try {
    if(!written || !closed) throw std::runtime_error("cannot write resource: "+path.string());
    fs::rename(temp,path);
    }
  catch(...) {
    std::error_code ignored;
    fs::remove(temp,ignored);
    throw;
    }
  }

struct Writer {
  Bytes data;
  void number(size_t n) {
    check(n<=UINT32_MAX && data.size()<=maxManifest-4);
    for(unsigned i=0;i<32;i+=8) data.push_back(uint8_t(n>>i));
    }
  void text(std::string_view s) {
    check(s.size()<=maxText);
    number(s.size());
    check(data.size()<=maxManifest-s.size());
    data.insert(data.end(),s.begin(),s.end());
    }
  void list(const std::vector<std::string>& values) {
    check(values.size()<=maxItems);
    number(values.size());
    for(const auto& v:values) text(v);
    }
  };

struct Reader {
  std::span<const uint8_t> data;
  uint32_t number() {
    check(data.size()>=4);
    uint32_t n=0;
    for(unsigned i=0;i<4;++i) n|=uint32_t(data[i])<<(8*i);
    data=data.subspan(4);
    return n;
    }
  std::string text() {
    const auto n=number();
    check(n<=maxText && n<=data.size());
    std::string s(reinterpret_cast<const char*>(data.data()),n);
    data=data.subspan(n);
    return s;
    }
  std::string digest() {
    auto s=text();
    check(s.size()==64 && s.find_first_not_of("0123456789abcdef")==std::string::npos);
    return s;
    }
  std::vector<std::string> list() {
    const auto n=number();
    check(n<=maxItems && n<=data.size()/4);
    std::vector<std::string> ids;
    for(uint32_t i=0;i<n;++i) {
      auto id=text();
      check(!id.empty() && (ids.empty() || ids.back()<id));
      ids.push_back(std::move(id));
      }
    return ids;
    }
  };

Bytes encode(const Snapshot& snapshot) {
  Writer out;
  out.text("resource-cook-1");
  out.text(snapshot.profile);
  out.number(snapshot.records.size());
  for(const auto& [id,r]:snapshot.records) {
    out.text(id);
    out.text(r.type);
    out.text(r.tool);
    out.text(r.schema);
    out.text(r.options);
    out.text(r.sourceHash);
    out.text(r.key);
    out.text(r.digest);
    out.number(r.size);
    out.list(r.dependencies);
    out.list(r.references);
    }
  const auto checksum=hash(out.data);
  check(out.data.size()<=maxManifest-checksum.size());
  out.data.insert(out.data.end(),checksum.begin(),checksum.end());
  return std::move(out.data);
  }

Snapshot decode(const fs::path& root,std::span<const uint8_t> bytes) {
  check(bytes.size()>=64 && bytes.size()<=maxManifest);
  Reader in{bytes.first(bytes.size()-64)};
  const auto checksum=hash(in.data);
  check(std::equal(checksum.begin(),checksum.end(),bytes.end()-64));
  check(in.text()=="resource-cook-1");
  Snapshot result{root,in.text(),{}};
  const auto n=in.number();
  check(!result.profile.empty() && n<=maxItems);
  for(uint32_t i=0;i<n;++i) {
    Record r;
    r.id=in.text();
    r.type=in.text();
    r.tool=in.text();
    r.schema=in.text();
    r.options=in.text();
    r.sourceHash=in.digest();
    r.key=in.digest();
    r.digest=in.digest();
    r.size=in.number();
    r.dependencies=in.list();
    r.references=in.list();
    check(!r.id.empty() && !r.type.empty() && !r.tool.empty() && !r.schema.empty() && r.size<=maxBlock);
    check(result.records.emplace(r.id,std::move(r)).second);
    }
  check(in.data.empty());
  return result;
  }

std::string key(const Input& input,const std::string& sourceHash,const Snapshot& partial) {
  Writer out;
  out.text(input.type);
  out.text(input.tool);
  out.text(input.schema);
  out.text(input.options);
  out.text(partial.profile);
  out.text(sourceHash);
  for(const auto& id:input.dependencies) {
    out.text(id);
    out.text(partial.records.at(id).digest);
    }
  return hash(out.data);
  }

std::vector<Input> ordered(const std::vector<Input>& inputs) {
  std::map<std::string,Input> nodes;
  std::map<std::pair<std::string,int>,const Input*> seen;
  std::map<std::string,std::string> conflicts;
  for(const auto& in:inputs) {
    if(in.id.empty() || in.type.empty() || in.tool.empty() || in.schema.empty())
      throw std::runtime_error("incomplete resource definition: "+in.id);
    auto [first,unique]=seen.emplace(std::make_pair(in.id,in.priority),&in);
    if(!unique)
      conflicts[in.id]=first->second->source.string()+" and "+in.source.string();
    auto [it,inserted]=nodes.emplace(in.id,in);
    if(!inserted && it->second.priority<in.priority) it->second=in;
    }
  check(nodes.size()<=maxItems);
  std::set<std::string> dependencies;
  for(const auto& [id,input]:nodes)
    dependencies.insert(input.dependencies.begin(),input.dependencies.end());
  std::set<std::string> stack,done;
  std::vector<Input> result;
  auto visit=[&](auto& self,const std::string& id,const std::string& chain) -> void {
    if(done.contains(id)) return;
    if(!nodes.contains(id)) throw std::runtime_error("missing dependency: "+chain+id);
    if(auto it=conflicts.find(id);it!=conflicts.end())
      throw std::runtime_error("conflicting resource: "+chain+id+" ("+it->second+")");
    if(!stack.insert(id).second) throw std::runtime_error("resource cycle: "+chain+id);
    if(stack.size()>128) throw std::runtime_error("resource graph too deep: "+chain+id);
    auto& in=nodes.at(id);
    for(auto list:{&in.dependencies,&in.references}) {
      std::sort(list->begin(),list->end());
      list->erase(std::unique(list->begin(),list->end()),list->end());
      }
    if(!fs::is_regular_file(in.source))
      throw std::runtime_error("missing source: "+chain+id+" ("+in.source.string()+")");
    for(const auto& dep:in.dependencies) self(self,dep,chain+id+" -> ");
    stack.erase(id);
    done.insert(id);
    result.push_back(std::move(in));
    };
  // Start at consumers so even a lexically earlier missing input has a useful trace.
  for(const auto& [id,input]:nodes)
    if(!dependencies.contains(id)) visit(visit,id,"");
  // An isolated cycle has no root.
  for(const auto& [id,input]:nodes) visit(visit,id,"");
  return result;
  }

std::string reason(const Snapshot& old,const Record& r,const std::string& profile) {
  const auto it=old.records.find(r.id);
  if(it==old.records.end()) return "new";
  const auto& prev=it->second;
  if(profile!=old.profile) return "profile";
  if(prev.type!=r.type || prev.tool!=r.tool || prev.schema!=r.schema) return "version";
  if(prev.options!=r.options) return "options";
  if(prev.sourceHash!=r.sourceHash) return "source";
  return "dependencies";
  }
}

Snapshot open(const fs::path& root) {
  return decode(root,readFile(root/"manifest.bin",maxManifest));
  }

Bytes Snapshot::read(const std::string& id) const {
  const auto& r=records.at(id);
  check(r.size<=maxBlock);
  rejectLink(root/"blocks"/r.digest);
  auto bytes=readFile(root/"blocks"/r.digest,size_t(r.size),true);
  if(hash(bytes)!=r.digest)
    throw std::runtime_error("damaged resource block: "+id);
  return bytes;
  }

Report build(const fs::path& root,const std::string& profile,const std::vector<Input>& inputs,
             const Convert& convert,const Verify& verify,const References& references) {
  check(!profile.empty());
  const auto order=ordered(inputs);
  rejectLink(root);
  rejectLink(root/"blocks");
  rejectLink(root/".lock");
  fs::create_directories(root/"blocks");
  auto lock=BaseStore::exclusiveLock(root/".lock");
  Snapshot previous;
  const auto manifest=root/"manifest.bin";
  rejectLink(manifest);
  if(fs::exists(manifest)) {
    try {
      previous=open(root);
      }
    catch(const std::runtime_error& e) {
      std::cerr << "resource_cook rebuilding invalid manifest: " << e.what() << '\n';
      }
    }
  std::map<std::string,const Record*> reusable;
  for(const auto& [id,r]:previous.records) reusable.emplace(r.key,&r);

  Report result{{root,profile,{}},{}};
  auto& next=result.snapshot;
  struct Stats {
    size_t converted=0,hits=0,shared=0,bytes=0;
    std::map<std::string,size_t> misses;
    Clock::duration elapsed{};
    };
  std::map<std::string,Stats> stats;
  std::map<std::string,const Record*> built;
  for(const auto& input:order) {
    auto& totals=stats[input.type];
    const auto start=Clock::now();
    auto source=readFile(input.source,maxBlock);
    Record r{input.id,input.type,input.tool,input.schema,input.options,hash(source),{},{},0,
             input.dependencies,input.references};
    r.key=key(input,r.sourceHash,next);
    auto& why=result.reasons[input.id];
    // A reference extractor owns the complete list for its block. Aliases
    // share the block, but explicit references may be different per input.
    if(references) check(input.references.empty());
    const Record* match=nullptr;
    Bytes bytes;
    const auto shared=built.find(r.key);
    if(shared!=built.end()) {
      match=shared->second;
      why="shared";
      ++totals.shared;
      }
    else if(auto old=reusable.find(r.key);old!=reusable.end()) {
      try {
        bytes=previous.read(old->second->id);
        match=old->second;
        why="hit";
        ++totals.hits;
        }
      catch(const std::runtime_error&) {
        why="damaged";
        }
      }
    if(match) {
      r.digest=match->digest;
      r.size=match->size;
      } else {
      if(why.empty()) why=reason(previous,r,profile);
      bytes=convert(input,source,next);
      check(bytes.size()<=maxBlock);
      r.size=bytes.size();
      r.digest=hash(bytes);
      const auto block=root/"blocks"/r.digest;
      rejectLink(block);
      bool same=false;
      if(fs::is_regular_file(block) && fs::file_size(block)==bytes.size())
        same=hash(readFile(block,maxBlock))==r.digest;
      if(!same) publish(block,bytes);
      ++totals.converted;
      ++totals.misses[why];
      }
    if(references) {
      auto& links=r.references;
      if(shared!=built.end()) {
        links=shared->second->references;
        } else {
        links=references(r.sourceHash,bytes);
        std::sort(links.begin(),links.end());
        links.erase(std::unique(links.begin(),links.end()),links.end());
        }
      }
    totals.bytes+=size_t(r.size);
    totals.elapsed+=Clock::now()-start;
    const auto& stored=next.records.emplace(input.id,std::move(r)).first->second;
    built.emplace(stored.key,&stored);
    }
  const auto bytes=encode(next);
  // Validate exactly the generation readers will observe before replacing the index.
  auto candidate=decode(root,bytes);
  if(verify) verify(candidate);
  publish(manifest,bytes);
  for(const auto& [type,s]:stats) {
    std::cerr << "resource_cook type=" << type << " converted=" << s.converted << " hits=" << s.hits
              << " shared=" << s.shared << " logical_bytes=" << s.bytes
              << " ms=" << std::chrono::duration<double,std::milli>(s.elapsed).count();
    for(const auto& [why,count]:s.misses) std::cerr << " miss_" << why << '=' << count;
    std::cerr << '\n';
    }
  return result;
  }
}
