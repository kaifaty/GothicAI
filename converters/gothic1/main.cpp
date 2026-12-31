#include "catalog.h"
#include "profile.h"
#include "sha256.h"

#include <array>
#include <fstream>
#include <iostream>
#include <stdexcept>

namespace fs = std::filesystem;
namespace Gothic1 {
void require(bool ok, const std::string& reason) {
  if(!ok)
    throw std::runtime_error(reason);
  }

std::string upper(std::string value) {
  for(auto& c:value)
    if(c>='a' && c<='z')
      c=char(c-'a'+'A');
  return value;
  }

fs::path pick(fs::path root, const fs::path& relative) {
  for(const auto& part:relative) {
    fs::path match;
    for(const auto& file:fs::directory_iterator(root))
      if(upper(file.path().filename().string())==upper(part.string())) {
        require(match.empty(),"ambiguous Gothic I input: "+part.string());
        match=file.path();
        }
    require(!match.empty(),"missing Gothic I input: "+part.string());
    root=match;
    }
  return root;
  }

namespace {
// Use only the selected installation's stock archives. A shared file name
// (HUMANS.MDH, for example) does not identify a game or an edition.
void mount(zenkit::Vfs& files, const fs::path& game) {
  static constexpr struct { const char* name; const char* hash; } archives[]={
    {"ANIMS.VDF","55accdfa2b89673a26323953adaca24d81df7060909cd446146980a3fc481ca9"},
    {"MESHES.VDF","737c2bb274884b049339e747f6b521446ff258e7be4af7709ffa3290c05600c3"},
    {"TEXTURES.VDF","2be2c8f6b9260a4b7fe5498097609cc4786bb61a69d0b21f7a7ef27bbde01b00"},
    {"TEXTURES_APOSTROPH_PATCH_NEU.VDF","9db7f87d7114bf8254b7d3532146fdced20f8ed26976469c470e7859cfd3b3d2"},
    {"TEXTURES_BIKINI.VDF","d4e3487086955d7f1160d1e1dfed64d4f577a4b54b314a304deebc8dd73d3e48"},
    {"TEXTURES_CHOICEBOX_32PIXEL_MODIALPHA.VDF","81cf3b5f82b13d3fec64c5728e6de6871c43062ec33a2881e65e98de00c052e5"},
    {"TEXTURES_PATCH.VDF","2f4e3a216746eeb645bb6e10cb1cfc55569c93f4f33454fb7a1ae0d9e12a9da3"},
    {"TEXTURES_RUSSIAN.VDF","088a229b468c773b7e05e0a31b613f5c204670588b75402b719e954a674855fa"},
    {"TEXTURES_STARTSCREEN_OHNE_LOGO.VDF","7c1115b0929c483a4a7fdf4a42da570eb6651b0d7689c041ba483e4e3b61073a"},
    {"WORLDS.VDF","e28f16ef2f45441c5da6e0157a7c63d45f0bb9617420e75a2df2a64e66ee6c21"},
    };
  const auto data=pick(game,"Data");
  for(auto [name,expected]:archives) {
    const auto path=pick(data,name);
    std::ifstream input(path,std::ios::binary);
    Sha256 hash;
    std::array<char,65536> buffer;
    while(input) {
      input.read(buffer.data(),buffer.size());
      hash.update(buffer.data(),size_t(input.gcount()));
      }
    require(input.eof() && hash.finish()==expected,std::string("unsupported Gothic I archive: ")+name);
    files.mount_disk(path,zenkit::VfsOverwriteBehavior::OLDER);
    }
  }

void write(const fs::path& path, std::string_view bytes) {
  std::ofstream file;
  file.exceptions(std::ios::badbit|std::ios::failbit);
  file.open(path,std::ios::binary);
  file.write(bytes.data(),std::streamsize(bytes.size()));
  file.close();
  }

constexpr auto report=R"({"schema":1,"game":"gothic1","kind":"package","status":"complete"})";

void package(const fs::path& game, const fs::path& dest) {
  require(fs::is_directory(fs::symlink_status(dest)) && fs::is_empty(dest),"expected empty staging directory");
  require(ZenGin::detect(game)==zenkit::GameVersion::GOTHIC_1,"expected Gothic I installation");
  rapidjson::StringBuffer dialogue,scene,rig;
  Writer quest(dialogue),mesh(scene),clip(rig);
  const auto resident=story(game,quest);
  zenkit::Vfs files;
  mount(files,game);
  const auto spawn=geometry(files,resident,mesh);
  animation(files,resident,clip);

  rapidjson::StringBuffer manifest;
  Writer out(manifest);
  out.StartObject();
  out.Key("schema"); out.Int(1);
  out.Key("coordinates"); out.String("right-handed-y-up-cm");
  out.Key("locales"); out.StartArray(); out.String("ru"); out.EndArray();
  out.Key("resources"); out.StartArray();
  auto resource=[&](const std::string& name, std::string_view bytes, bool localized=false) {
    write(dest/(name+".json"),bytes);
    out.StartObject();
    out.Key("id"); out.String(("gothic1:"+name).c_str());
    out.Key("path"); out.String((name+".json").c_str());
    out.Key("codec"); out.String(("gothic1-"+name+"-v1").c_str());
    out.Key("sha256"); out.String(Sha256::hash(bytes).c_str());
    if(localized) {
      out.Key("locale"); out.String("ru");
      }
    out.EndObject();
    };
  resource("scene",scene.GetString());
  resource("animation",rig.GetString());
  resource("story_ru",dialogue.GetString(),true);
  resource("report",report);
  resource("scope",R"({"profile":"classic-ru","sample":"old-camp","losses":[
    "local geometry and object positions only","no texture pixels or speech audio",
    "one clip without events","selected dialogue conditions and direct effects only"]})");
  out.EndArray();

  auto records=[&](const char* key, std::string_view json) {
    out.Key(key);
    out.RawValue(json.data(),json.size(),rapidjson::kArrayType);
    };
  records("templates",R"([
    {"id":"gothic1:camp","resources":["gothic1:scene"]},
    {"id":"gothic1:resident","resources":["gothic1:animation","gothic1:story_ru"]}
  ])");
  out.Key("instances"); out.StartArray();
  auto instance=[&](const char* id, const char* type, std::array<float,3> position) {
    out.StartObject();
    out.Key("id"); out.String(id);
    out.Key("template"); out.String(type);
    out.Key("transform"); out.StartArray();
    for(int i=0;i<12;++i)
      out.Int(i%5==0 ? 1 : 0);
    for(auto coordinate:position)
      out.Double(coordinate);
    out.Int(1);
    out.EndArray();
    out.EndObject();
    };
  instance("gothic1:old_camp","gothic1:camp",{});
  instance("gothic1:old_camp/resident","gothic1:resident",spawn);
  out.EndArray();
  records("extensions",R"([
    {"id":"gothic1:sample","version":1,"required":false,"resources":["gothic1:report","gothic1:scope"]}
  ])");
  out.EndObject();
  write(dest/"manifest.json",manifest.GetString());
  }
}
}

#ifdef _WIN32
int wmain(int argc, wchar_t** argv) {
#else
int main(int argc, char** argv) {
#endif
  try {
    if(argc==3 && fs::path(argv[1])=="sound-usage") {
      Gothic1::soundUsage(argv[2]);
      return 0;
      }
    if(argc==4 && fs::path(argv[1])=="scan") {
      Gothic1::scan(argv[2],argv[3]);
      return 0;
      }
    if(argc!=4 || fs::path(argv[1])!="package")
      throw std::runtime_error("usage: gothic1-import package|scan INSTALL EMPTY_DIRECTORY or sound-usage BASE");
    Gothic1::package(argv[2],argv[3]);
    std::cout << Gothic1::report << '\n';
    return 0;
    }
  catch(const std::exception& e) {
    std::cerr << "gothic1-import: " << e.what() << '\n';
    return 1;
    }
  }
