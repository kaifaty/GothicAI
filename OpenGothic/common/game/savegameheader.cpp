#include "savegameheader.h"
#include "serialize.h"
#include "stocklanguage.h"
#include "utils/utf8.h"

#include <Tempest/File>
#include <array>
#include <filesystem>
#include <cstring>
#include <stdexcept>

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
  // Older slot labels could also be supplied directly by a standalone game.
  if(version<SaveArchive::Utf8Text && !GothicText::valid(name))
    name = GothicText::fromWindows1251(name,true);
  readTm(fin,pcTime);
  fin.read(wrldTime,playTime,isGothic2);
  }

static constexpr std::string_view differentEdition = "Save belongs to a different Gothic II edition";

static bool matchesStockProgram(Serialize& fin,const NativeBaseCatalog::Profile& active) {
  const auto size=fin.entrySize(SaveGameHeader::StockProgramEntry);
  if(!size) {
    // Only the Russian stock program shipped before saves recorded their program identity.
    return active.gameSha256==NativeBaseCatalog::russian.gameSha256;
    }
  std::array<char,64> sha{};
  if(*size!=sha.size() || !fin.setEntry(SaveGameHeader::StockProgramEntry))
    return false;
  fin.readBytes(sha.data(),sha.size());
  return std::string_view(sha.data(),sha.size())==active.gameSha256;
  }

void SaveGameHeader::requireWritable(std::string_view slot,const NativeBaseCatalog::Profile* active) {
  if(active==nullptr || !std::filesystem::exists(std::u8string(slot.begin(),slot.end())))
    return;
  Tempest::RFile file(slot);
  Serialize archive(file);
  if(!matchesStockProgram(archive,*active))
    throw std::runtime_error(std::string(differentEdition));
  }

SaveGameHeader SaveGameHeader::load(Serialize& fin,const NativeBaseCatalog::Profile* active) {
  const bool matches=active==nullptr || matchesStockProgram(fin,*active);
  fin.setEntry("header");
  SaveGameHeader header(fin);
  header.stockProgramMatches=matches;
  return header;
  }

bool SaveGameHeader::isCompatible() const {
  return version>=Serialize::MinVersion && version<=Serialize::Current && stockProgramMatches;
  }

std::string SaveGameHeader::incompatibility() const {
  if(version<Serialize::MinVersion || version>Serialize::Current)
    return "Unsupported save version "+std::to_string(version)+
           " (expected "+std::to_string(Serialize::MinVersion)+"-"+std::to_string(Serialize::Current)+")";
  return stockProgramMatches ? std::string{} : std::string(differentEdition);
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
