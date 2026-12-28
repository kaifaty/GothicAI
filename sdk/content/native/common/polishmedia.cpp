#include "basestore.h"
#include "audiodata.h"
#include "definitionjson.h"

namespace fs = std::filesystem;

void BaseStore::verifyPolishMedia(const fs::path& base) {
  const auto content=base/"content";
  // The engine uses the file selected in each family index, including any winning override.
  const auto selected=[&](const char* family,const char* request,const char* file) {
    const auto index=DefinitionJson::read(content/family/(std::string(family)+".json"));
    const auto& table=DefinitionJson::at(index,family);
    if(!table.IsObject() || !table.HasMember(request) || table[request]!=file)
      throw std::runtime_error("Polish game base requires the stock "+std::string(request)+" selection");
    };
  const auto check=[&](const char* file,std::string_view expected) {
    if(BaseImport::sha256File(base/file)!=expected)
      throw std::runtime_error("Polish game base has incompatible media: "+std::string(file));
    };
  selected("fonts","FONT_OLD_10_WHITE.FNT","FONT_OLD_10_WHITE.FNT.json");
  check("content/fonts/FONT_OLD_10_WHITE.FNT.json","bd9823bbe7ef019fa96b5d2825f9a7db914a9f44afb5b3733caf9f329bff82c0");
  check("content/fonts/FONT_OLD_10_WHITE.FNT.bin","458bf561e851fc226f94b64cf9d8631a7df84c51a7af99eca58bca3984aebca4");
  selected("textures","FONT_OLD_10_WHITE","FONT_OLD_10_WHITE.dds");
  check("content/textures/FONT_OLD_10_WHITE.dds","998a829bb938099d57b667829e64a618230f40631c689aa5bfeb5ca8640722a0");
  constexpr auto speech="DIA_LOBART_MOREWORK_05_01.WAV";
  constexpr auto expected="7f007fd3a74f8b179bbddda88b91a68a4360c8a72d358a3aef79fc61db6cccce";
  const auto audio=AudioData::readIndex(content/"audio");
  const auto* sound=audio.find(speech);
  if(!sound || sound->payload!=expected || sound->sourceSha256!=expected)
    throw std::runtime_error("Polish game base requires the stock "+std::string(speech)+" selection");
  std::vector<uint8_t> bytes;
  AudioData::readPayload(audio,*sound,speech,bytes);
  }
