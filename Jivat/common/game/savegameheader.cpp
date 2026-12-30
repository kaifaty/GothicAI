#include "savegameheader.h"
#include "serialize.h"
#include "stocklanguage.h"
#include "worldstatestorage.h"
#include "utils/utf8.h"

#include <Tempest/File>
#include <array>
#include <filesystem>
#include <cstring>
#include <stdexcept>

// Stable on-disk signature including the terminating NUL.
const char SaveGameHeader::tag[]="OpenGothic/Save";

struct tm36 {
  int32_t tm_sec;
  int32_t tm_min;
  int32_t tm_hour;
  int32_t tm_mday;
  int32_t tm_mon;
  int32_t tm_year;
  int32_t tm_wday;
  int32_t tm_yday;
  int32_t tm_isdst;
  };

static void readTm(Serialize& fin, std::tm& i) {
  tm36 tx = {};
  fin.readBytes(&tx,sizeof(tx));

  i.tm_sec   = tx.tm_sec;
  i.tm_min   = tx.tm_min;
  i.tm_hour  = tx.tm_hour;
  i.tm_mday  = tx.tm_mday;
  i.tm_mon   = tx.tm_mon;
  i.tm_year  = tx.tm_year;
  i.tm_wday  = tx.tm_wday;
  i.tm_yday  = tx.tm_yday;
  i.tm_isdst = tx.tm_isdst;
  }

static void writeTm(Serialize& fout, const std::tm& i) {
  tm36 tx = {};
  tx.tm_sec   = i.tm_sec;
  tx.tm_min   = i.tm_min;
  tx.tm_hour  = i.tm_hour;
  tx.tm_mday  = i.tm_mday;
  tx.tm_mon   = i.tm_mon;
  tx.tm_year  = i.tm_year;
  tx.tm_wday  = i.tm_wday;
  tx.tm_yday  = i.tm_yday;
  tx.tm_isdst = i.tm_isdst;

  fout.writeBytes(&tx,sizeof(tx));
  }

SaveGameHeader::SaveGameHeader(Serialize &fin) {
  char     buf[sizeof(tag)]={};
  fin.readBytes(buf,sizeof(buf));
  if(std::memcmp(tag,buf,sizeof(buf))!=0)
    throw std::runtime_error("invalid file format");
  fin.read(version);
  if(!isCompatible())
    return;
  fin.read(name,world);
  readTm(fin,pcTime);
  fin.read(wrldTime,playTime,isGothic2);
  }

static constexpr std::string_view differentEdition = "Save belongs to a different Gothic II edition";

static bool matchesStockProgram(Serialize& fin,const NativeBaseCatalog::Profile& active) {
  const auto size=fin.entrySize(SaveGameHeader::StockProgramEntry);
  std::array<char,64> sha{};
  if(size!=sha.size() || !fin.setEntry(SaveGameHeader::StockProgramEntry))
    return false;
  fin.readBytes(sha.data(),sha.size());
  return std::string_view(sha.data(),sha.size())==active.gameSha256;
  }

void SaveGameHeader::requireWritable(std::string_view slot,const NativeBaseCatalog::Profile* active) {
  const std::filesystem::path path(std::u8string(slot.begin(),slot.end()));
  if(!std::filesystem::exists(path)) {
    if(path.has_parent_path()) std::filesystem::create_directories(path.parent_path());
    return;
    }
  Tempest::RFile file(slot);
  Serialize archive(file,slot);
  load(archive,active).requireCompatible();
  }

SaveGameHeader SaveGameHeader::load(Serialize& fin,const NativeBaseCatalog::Profile* active) {
  const bool matches=active ? matchesStockProgram(fin,*active) : !fin.entrySize(StockProgramEntry).has_value();
  RegionalSave region;
  std::string error;
  if(matches) {
    try {
      if(!fin.sourceSlot.empty()) RegionalSave::checkBlocks(fin,false);
      if(active) region=RegionalSave::checkSlot(fin);
      }
    catch(const std::runtime_error& e) {
      error=e.what();
      }
    }
  // Leave the reader at the visited-world list following the header.
  if(!fin.setEntry("header")) throw std::runtime_error("Missing save header");
  SaveGameHeader header(fin);
  header.stockProgramMatches=matches;
  header.regionError=std::move(error);
  if(region.frame) {
    header.addon=region.addon;
    header.ocean=region.ocean;
    header.world=region.inAddon ? WorldRegions::addon().world :
                 region.other ? WorldRegions::neighbour(*region.frame).world : region.frame->world;
    }
  return header;
  }

bool SaveGameHeader::isCompatible() const {
  return version==Serialize::Current && stockProgramMatches && regionError.empty();
  }

std::string SaveGameHeader::incompatibility() const {
  if(version!=Serialize::Current)
    return "Unsupported save version "+std::to_string(version)+
           " (expected "+std::to_string(Serialize::Current)+")";
  return stockProgramMatches ? regionError : std::string(differentEdition);
  }

void SaveGameHeader::requireCompatible() const {
  if(!isCompatible())
    throw std::runtime_error(incompatibility());
  }

void SaveGameHeader::save(Serialize &fout) const {
  fout.writeBytes(tag,sizeof(tag));
  fout.write(version,name,world);
  writeTm(fout,pcTime);
  fout.write(wrldTime,playTime,isGothic2);
  }
