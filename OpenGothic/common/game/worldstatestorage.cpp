#include "worldstatestorage.h"
#include "utils/ascii.h"

#include <Tempest/MemWriter>
#include <Tempest/MemReader>

#include "world/world.h"
#include "serialize.h"

WorldStateStorage::WorldStateStorage(World &w)
  :name(w.name()){
  Tempest::MemWriter wr{storage};
  Serialize          sr{wr};
  w.save(sr);
  }

void WorldStateStorage::save(Serialize &fout) const {
  fout.setEntry("worlds/",name,".zip");
  fout.write(storage);
  }

void WorldStateStorage::load(Serialize& fin) {
  fin.setEntry("worlds/",name,".zip");
  fin.read(storage);
  }

bool WorldStateStorage::compareName(std::string_view n) const {
  if(n.size()!=name.size())
    return false;
  for(size_t i=0; i<n.size(); ++i) {
    auto a = GothicText::asciiLower(n[i]);
    auto b = GothicText::asciiLower(name[i]);
    if(a!=b)
      return false;
    }
  return true;
  }
