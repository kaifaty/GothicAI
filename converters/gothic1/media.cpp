#include "catalog.h"
#include "audiodata.h"
#include "baseimport.h"
#include "fontdata.h"
#include "musicdata.h"
#include "outputunits.h"
#include "videodata.h"

#include <set>

namespace Gothic1 {
namespace {
// Media indexes follow Vfs::find, one winner per folded request name.
// Enumerate those requests independently of the records the SDK emits.
using Names = std::set<std::string>;
struct Requests {
  Names sounds, fonts, tracks, videos;

  void collect(const zenkit::VfsNode& dir) {
    for(const auto& child:dir.children()) {
      if(child.type()==zenkit::VfsNodeType::DIRECTORY) {
        collect(child);
        continue;
        }
      const auto name=upper(child.name());
      if(name.ends_with(".WAV") || name.ends_with(".OGG")) sounds.insert(name);
      else if(name.ends_with(".FNT")) fonts.insert(name);
      else if(name.ends_with(".SGT")) tracks.insert(name);
      else if(name.ends_with(".BIK")) videos.insert(name);
      }
    }
  };

void audio(Catalog& catalog, const Names& requests) {
  const auto dir=catalog.root/"audio";
  BaseImport::convertAudio(catalog.game,dir,false);
  const auto index=AudioData::readIndex(dir);
  std::vector<uint8_t> bytes;
  for(const auto& name:requests) {
    auto sound=index.find(name);
    if(!sound) {
      catalog.loss("sound",name,"selected WAV/OGG missing from audio index");
      continue;
      }
    try {
      AudioData::readPayload(index,*sound,name,bytes);
      }
    catch(const std::exception& e) {
      catalog.loss(sound->cls,sound->path,e.what());
      continue;
      }
    const auto source=sound->archive.empty() ? sound->path : sound->archive+"/"+sound->path;
    catalog.add(sound->cls,"sound:"+name,source,"audio/"+sound->file);
    }
  }

void voices(Catalog& catalog, const Names& sounds) {
  const auto index=OutputUnits::readIndex(catalog.root/"outputunits");
  const auto* selected=index.selected(-1);
  if(!selected)
    selected=index.serverOuPy();
  if(!selected || selected->record.empty()) {
    catalog.loss("ou","OU.BIN","no selected output library");
    return;
    }
  std::string digest;
  const auto library=OutputUnits::readLibrary(index.path(*selected),&digest);
  require(digest==selected->recordSha256,"output library differs from index");
  const auto sorted=OutputUnits::sortedBlocks(library);
  const auto names=OutputUnits::indexNames(sorted);
  Names used;
  for(size_t i=0;i<library.blocks.size();++i) {
    const auto& block=*library.blocks[i];
    const auto source=selected->path+"#"+std::to_string(i);
    const auto message=OutputUnits::message(block);
    if(!message) {
      catalog.loss("ou",source,"output block has no message");
      continue;
      }
    // Preserve every occurrence. Give the engine's exact/folded lookup winner the
    // unqualified key consumed by the script reader, including aliases.
    const auto name=upper(block.name);
    std::string key="ou:"+name;
    if(OutputUnits::originalBlock(sorted,names,name)!=&block || !used.insert(name).second)
      key+="#"+std::to_string(i);

    std::vector<std::string> links;
    rapidjson::StringBuffer buf;
    Writer out(buf);
    out.StartObject();
    out.Key("library"); out.String(selected->sha256.c_str());
    out.Key("block"); out.Uint64(i);
    out.Key("name"); out.String(block.name.c_str());
    out.Key("text"); out.String(message->text.data(),rapidjson::SizeType(message->text.size()));
    out.Key("audio"); out.String(message->name.c_str());
    auto voice=upper(message->name);
    if(!voice.empty() && !voice.ends_with(".WAV") && !voice.ends_with(".OGG"))
      voice+=".WAV";
    if(sounds.count(voice))
      links.push_back("sound:"+voice);
    else {
      out.Key("missingAudio");
      out.String(voice.empty() ? "no voice requested" : "no matching sound in source installation");
      }
    out.EndObject();
    catalog.add("ou",key,source,fs::path("outputunits")/(selected->record+".json"),links,buf.GetString());
    }
  }

void fonts(Catalog& catalog, const Names& requests) {
  BaseImport::convertFonts(catalog.game,catalog.root/"fonts",false);
  for(const auto& name:requests) {
    const auto file=fs::path("fonts")/(name+".json");
    std::string atlas;
    try {
      const auto font=FontData::readFont(catalog.root/file,&atlas);
      require(!font.glyphs.empty() && atlas==FontData::atlasName(name),"invalid font atlas: "+name);
      }
    catch(const std::exception& e) {
      catalog.loss("font",name,e.what());
      continue;
      }
    const auto compiled=fs::path(atlas).stem().string()+"-C.TEX";
    catalog.add("font","font:"+name,name,file,{"texture:"+(catalog.files.find(compiled) ? compiled : atlas)});
    }
  }

void music(Catalog& catalog, const Names& requests) {
  const auto dir=catalog.root/"music";
  BaseImport::convertMusic(catalog.game,dir,false);
  const auto index=MusicData::readIndex(dir);
  for(const auto& name:requests) {
    const auto* track=index.find(name);
    if(!track) {
      catalog.loss("music",name,"selected SGT missing from music index");
      continue;
      }
    if(track->failure) {
      catalog.loss("music",track->path,*track->failure);
      continue;
      }
    try {
      MusicData::verifyPayloadFile(index,*track,name);
      }
    catch(const std::exception& e) {
      catalog.loss("music",track->path,e.what());
      continue;
      }
    catalog.add("music","music:"+name,track->path,"music/"+track->file);
    }
  }

void videos(Catalog& catalog, const Names& requests) {
  const auto dir=catalog.root/"videos";
  VideoData::build(catalog.game,dir,{},nullptr,1);
  // Compare every decoded plane and PCM sample with the installation.
  require(VideoData::convert(catalog.game,dir,true)==0,"video readback failed");
  const auto entries=VideoData::readIndex(dir);
  Names names;
  for(const auto& video:entries)
    names.insert(video.source.name);
  require(names==requests,"unexpected video selection");
  for(const auto& video:entries)
    catalog.add("video","video:"+video.source.name,video.source.path.generic_string(),"videos/"+video.file);
  }
}

void media(Catalog& catalog) {
  Requests requests;
  requests.collect(catalog.files.root());
  auto convert=[&](const char* kind, const Names& names, auto run) {
    if(names.empty()) {
      catalog.loss("category",kind,"no matching source files in Data and _work");
      return;
      }
    try {
      run(catalog,names);
      }
    catch(const std::exception& e) {
      // The SDK validates each family as a whole before its catalog rows can be published.
      for(const auto& name:names)
        catalog.loss(kind,name,e.what());
      }
    };
  convert("sound",requests.sounds,audio);
  try {
    voices(catalog,requests.sounds);
    }
  catch(const std::exception& e) {
    catalog.loss("ou","outputunits/outputunits.json",e.what());
    }
  convert("font",requests.fonts,fonts);
  convert("music",requests.tracks,music);
  convert("video",requests.videos,videos);
  }
}
