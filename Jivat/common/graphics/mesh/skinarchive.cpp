#include "skinarchive.h"

#include "engineconstants.h"
#include "sha256.h"
#include "worldbinary.h"

#include <array>
#include <stdexcept>

namespace {
void check(bool valid) {
  if(!valid) throw std::runtime_error("invalid skin archive");
  }
}

SkinArchive::SkinArchive(const std::filesystem::path& file,std::string_view fingerprint)
  :stream(file,std::ios::binary|std::ios::ate) {
  // Payloads in index order, then index and a fixed footer (SHA-256, size, magic).
  std::array<char,72> footer{};
  const auto end=std::streamoff(stream.tellg())-std::streamoff(footer.size());
  check(end>=0 && fingerprint.size()==64);
  stream.seekg(end);
  stream.read(footer.data(),footer.size());
  const auto size=wcb::le32(reinterpret_cast<const uint8_t*>(footer.data()+64));
  check(stream && std::string_view(footer.data()+68,4)==Magic && size>=64 && size<=MaxIndex && size<=end);
  stream.seekg(end-size);
  std::string table(size,'\0');
  stream.read(table.data(),size);
  check(stream && table.starts_with(fingerprint) && Sha256::hash(table)==std::string_view(footer.data(),64));
  std::string_view data(table);
  data.remove_prefix(64);
  uint64_t offset=0;
  while(!data.empty()) {
    check(data.size()>=72);
    const auto* p=reinterpret_cast<const uint8_t*>(data.data());
    const auto len=wcb::le32(p), bytes=wcb::le32(p+4);
    check(len>0 && len<=data.size()-72 && bytes>0 && bytes<=MaxBlock);
    std::string id(data.substr(72,len));
    check(index.emplace(id,Entry{offset,bytes,std::string(data.substr(8,64))}).second);
    offset+=bytes;
    data.remove_prefix(72+len);
    }
  check(offset==uint64_t(end-size));
  }

std::string SkinArchive::binding(const std::string& id) {
  if(id.ends_with(".MDL")) return id+".rig";
  if(id.ends_with(".MDM")) return id.substr(0,id.size()-4)+".MDH";
  throw std::runtime_error("unknown skin resource: "+id);
  }

std::vector<uint8_t> SkinArchive::read(const std::string& id) {
  const auto& e=index.at(id);
  std::vector<uint8_t> buffer(e.size);
  stream.clear();
  stream.seekg(std::streamoff(e.offset));
  stream.read(reinterpret_cast<char*>(buffer.data()),e.size);
  check(stream && Sha256::hash({reinterpret_cast<const char*>(buffer.data()),e.size})==e.digest);
  return buffer;
  }

std::shared_ptr<const SkinRig::Rig> SkinArchive::rig(const std::string& id) try {
  std::lock_guard lock(sync);
  if(auto it=rigs.find(id);it!=rigs.end()) return it->second;
  auto value=std::make_shared<SkinRig::Rig>(SkinRig::decode(read(id)));
  rigs.emplace(id,value);
  return value;
  }
catch(const std::exception& e) {
  throw std::runtime_error(id+": "+e.what());
  }

SkinBlock::Mesh SkinArchive::mesh(const std::string& id,const SkinRig::Rig* target) try {
  const auto key=binding(id);
  const auto paired=contains(key) ? rig(key) : nullptr;
  if(!target) target=paired.get();
  check(!id.ends_with(".MDL") || paired);
  std::lock_guard lock(sync);
  auto result=SkinBlock::decode(read(id),target ? target->fingerprint : std::string_view{},
                                target ? target->bind.size() : MaxSkeletalNodes);
  check(paired ? result.rig==paired->fingerprint : result.rig.empty());
  return result;
  }
catch(const std::exception& e) {
  throw std::runtime_error(id+": "+e.what());
  }

MorphBlock::Data SkinArchive::morph(const std::string& id) {
  const auto request=generation.load();
  const auto checkRequest=[&] {
    if(request!=generation.load()) throw Cancelled{};
    };
  try {
    std::vector<uint8_t> bytes;
    {
      std::lock_guard lock(sync);
      checkRequest();
      bytes=read(id);
    }
    checkRequest();
    auto result=MorphBlock::decode(bytes,id);
    checkRequest();
    return result;
    }
  catch(const std::exception& e) {
    checkRequest(); // Cancellation takes precedence over fallback to the source.
    throw std::runtime_error(id+": "+e.what());
    }
  }

void SkinArchive::verify() {
  for(const auto& [id,entry]:index) {
    if(id.ends_with(".MDH") || id.ends_with(".MDL.rig")) rig(id);
    else if(id.ends_with(".MMB")) morph(id);
    else mesh(id,nullptr);
    }
  }

void SkinArchive::reset() {
  ++generation; // Invalidate in-flight reads before waiting for the stream.
  std::lock_guard lock(sync);
  rigs.clear();
  }
