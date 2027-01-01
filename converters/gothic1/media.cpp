#include "catalog.h"
#include "audiodata.h"
#include "baseimport.h"
#include "fontdata.h"
#include "musicdata.h"
#include "outputunits.h"
#include "videodata.h"

#include <set>
#include <regex>
#include <charconv>
#include <zenkit/Stream.hh>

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

// OUINFO records point back to source scripts. Only index locations and
// block identifiers. The localized message comes from the selected library.
void outputLocations(Catalog& catalog) {
  const auto* node=catalog.files.find("OUINFO.INF");
  if(!node) return;
  auto input=node->open_read();
  if(input->eof()) catalog.loss("outputLocation","OUINFO.INF","empty output location index");
  const auto field=[](const std::string& line, std::string_view tag) {
    require(line.starts_with(tag) && line.ends_with(" }") && line.size()>tag.size()+2,
            "invalid output location field "+std::string(tag));
    return line.substr(tag.size(),line.size()-tag.size()-2);
    };
  const auto integer=[](const std::string& text) {
    uint32_t n=0;
    const auto end=text.data()+text.size();
    auto result=std::from_chars(text.data(),end,n);
    require(result.ec==std::errc{} && result.ptr==end,"invalid output location number");
    return n;
    };
  while(!input->eof()) {
    const auto offset=std::to_string(input->tell());
    const auto file=input->read_line(true);
    const auto symbol=input->read_line(true);
    const auto line=input->read_line(true);
    const auto position=input->read_line(true);
    const auto source="OUINFO.INF#"+offset;
    try {
      const auto script=field(file,"FILE   { ");
      const auto call=field(symbol,"SYMBOL { ");
      // Source formatting survives compilation. Match the call before its
      // optional trailing comment, which can contain unrelated quoted text.
      static const std::regex output(
          R"ou(^\s*AI_Output\s*\(\s*\w+\s*,\s*\w+\s*,\s*"([^"]+)"\s*\))ou",
          std::regex_constants::icase);
      std::smatch match;
      require(std::regex_search(call,match,output),"expected literal output call");
      const auto target=upper(match[1].str());
      rapidjson::StringBuffer buf;
      Writer out(buf);
      out.StartObject();
      out.Key("script"); out.String(script.c_str());
      const auto number=integer(field(line,"LINE   { "));
      require(number>0,"invalid output location line");
      out.Key("line"); out.Uint(number);
      out.Key("offset"); out.Uint(integer(field(position,"FILEPOS{ ")));
      out.EndObject();
      catalog.add("outputLocation","location:"+offset,source,{},{"ou:"+target},buf.GetString());
      }
    catch(const std::exception& e) { catalog.loss("outputLocation",source,e.what()); }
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
    if(name=="DEFAULT.SGT")
      catalog.defaultSegment="music:"+name;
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
  outputLocations(catalog);
  convert("font",requests.fonts,fonts);
  convert("music",requests.tracks,music);
  convert("video",requests.videos,videos);
  }
}
