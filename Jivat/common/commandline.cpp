#include "commandline.h"
#include "savearchive.h"

#include <charconv>
#include <stdexcept>

#include <Tempest/Log>
#include <cstdlib>
#include <cstring>
#include <cassert>
#include <filesystem>
#include <algorithm>

#include "utils/installdetect.h"
#include "utils/fileutil.h"
#include "utils/utf8path.h"
#include "utils/string_frm.h"

using namespace Tempest;
using namespace FileUtil;

static CommandLine* instance = nullptr;

static bool boolArg(std::string_view v) {
  return std::string_view(v)!="0" && std::string_view(v)!="false";
  }

static int intArg(std::string_view v) {
  if(v=="false")
    return 0;
  return (std::stoi(std::string(v)));
  }

bool CommandLine::renderPipelineEnabled() {
  static const bool enabled = [] {
    const char* env = std::getenv("JIVAT_RENDER_PIPELINE");
#if defined(__APPLE__)
    return env!=nullptr && env[0]=='1'; // Metal: not accepted yet
#else
    return env==nullptr || env[0]!='0';
#endif
    }();
  // DirectX 12 records on the main thread
  return enabled && (instance==nullptr || instance->graphicsApi()==GraphicBackend::Vulkan);
  }

CommandLine::CommandLine(int argc, const char** argv) {
  // JIVAT_VSM=0|1: the default of -vsm for benches and scripts that cannot pass flags; -vsm wins
  if(const char* vsm = std::getenv("JIVAT_VSM"))
    isVsm = boolArg(vsm);
  // hashed alpha of our glTF MASK (BK_HASHED_ALPHA); JIVAT_HASHED_ALPHA=0 (test benches) as -hashalpha 0
  if(const char* ha = std::getenv("JIVAT_HASHED_ALPHA"))
    isHashAlpha = boolArg(ha);
  // JIVAT_MS=0|1: the default of -ms (mesh shaders) for benches; -ms wins
  if(const char* ms = std::getenv("JIVAT_MS"))
    isMeshSh = boolArg(ms);
  // JIVAT_RT=0|1 and JIVAT_GI=0|1|2: the same for -rt and -gi (the GI clips of a bench); the flags win.
  // Empty means not given: ray tracing then follows Gothic.ini and the device rule (Shaders::setupOptions)
  if(const char* rt = std::getenv("JIVAT_RT"); rt!=nullptr && *rt!='\0')
    rtEnv = boolArg(rt) ? 1 : 0;
  if(const char* gi = std::getenv("JIVAT_GI"); gi!=nullptr && *gi!='\0') {
    isGi    = GiMethod(std::clamp(std::max(0, intArg(gi)), 0, GiMethod::Count-1));
    isGiSet = true;
    }
  // JIVAT_EYE=0|1: the eye's adaptation under GI (graphics/eyeadaptation.h) for benches; -eye wins
  if(const char* eye = std::getenv("JIVAT_EYE"); eye!=nullptr && *eye!='\0')
    isEye = boolArg(eye);
  // JIVAT_MODS=<dir>: mod directory for the Modkit runtime; --mods <dir> wins
  modsPath = pathToUtf8(envPath("JIVAT_MODS"));
  // JIVAT_GAME=<path_or_id>: standalone RPG game package; --game <path_or_id> wins
  gameSpec = pathToUtf8(envPath("JIVAT_GAME"));
  engineCore = pathToUtf8(envPath("JIVAT_ENGINE_CORE"));
  aiGamedataPath = pathToUtf8(envPath("GOTHIC_AI_GAMEDATA"));
  if(argc>=1) {
    std::string_view mod;
    for(int i=1;i<argc;++i) {
    std::string_view arg = argv[i];
    if(arg.find("-game:")==0) {
      if(!mod.empty())
        Log::e("-game specified twice");
      mod = arg.substr(6);
      }
    else if(arg=="-g") {
      ++i;
      if(i<argc)
        gpath = pathFromUtf8(argv[i]).u16string();
      }
    else if(arg=="-devmode") {
      // http://www.gothic-library.ru/publ/marvin/1-1-0-547
      devmode = true;
      }
    else if(arg=="-save") {
      ++i;
      if(i>=argc) throw std::invalid_argument("Missing save slot number");
      const std::string_view number=argv[i];
      uint32_t slot=0;
      if(number!="q") {
        const auto end=number.data()+number.size();
        const auto [pos,ec]=std::from_chars(number.data(),end,slot);
        if(ec!=std::errc{} || pos!=end) throw std::invalid_argument("Invalid save slot number");
        }
      saveDef=SaveArchive::slotPath(slot);
      }
    else if(arg=="-w") {
      ++i;
      if(i<argc)
        wrldDef = argv[i];
      }
    else if(arg=="-window") {
      isWindow = true;
      }
    else if(arg=="-nomenu") {
      noMenu = true;
      }
    else if(arg=="-nointro") {
      noIntro = true;
      }
    else if(arg=="--no-hero-head") {
      noHeroHead = true;
      }
    else if(arg=="--no-render-rig") {
      noRenderRig = true;
      }
    else if(arg=="--no-hand-motion") {
      noHandMotion = true;
      }
    else if(arg=="--mods") {
      ++i;
      if(i<argc)
        modsPath = argv[i];
      }
    else if(arg=="--game") {
      ++i;
      if(i<argc)
        gameSpec = argv[i];
      }
    else if(arg=="--engine-core") {
      ++i;
      if(i<argc)
        engineCore = argv[i];
      }
    else if(arg=="--ai-gamedata") {
      ++i;
      if(i<argc)
        aiGamedataPath = argv[i];
      }
    else if(arg=="-benchmark") {
      isBenchmark = Benchmark::Normal;
      if(i+1<argc && argv[i+1][0]!='-') {
        ++i;
        isBenchmark = std::string_view(argv[i])=="ci" ? Benchmark::CiTooling : isBenchmark;
        }
      }
    else if(arg=="-dx12") {
      graphics = GraphicBackend::DirectX12;
      }
    else if(arg=="-validation" || arg=="-v") {
      isDebug  = true;
      }
    else if(arg=="-rt") {
      ++i;
      if(i<argc)
        rtArg = boolArg(argv[i]) ? 1 : 0;
      }
    else if(arg=="-taa") {
      ++i;
      if(i<argc)
        isTaa = boolArg(argv[i]);
      }
    else if(arg=="-eye") {
      ++i;
      if(i<argc)
        isEye = boolArg(argv[i]);
      }
    else if(arg=="-hashalpha") {
      ++i;
      if(i<argc)
        isHashAlpha = boolArg(argv[i]);
      }
    else if(arg=="-mv") {
      ++i;
      if(i<argc)
        isMv = boolArg(argv[i]) ? 1 : 0;
      }
    else if(arg=="-aa") {
      ++i;
      if(i<argc) {
        try {
          const int arg = std::max(0, intArg(argv[i]));
          aaPresetId = std::clamp(uint32_t(arg), 0u, uint32_t(AaPreset::PRESETS_COUNT)-1u);
          }
        catch (const std::exception& e) {
          Log::i("failed to read cmaa2 preset: \"", std::string(argv[i]), "\"");
          }
        }
      }
    else if(arg=="-gi") {
      ++i;
      if(i<argc) {
        const int arg = std::max(0, intArg(argv[i]));
        isGi    = GiMethod(std::clamp(arg, 0, GiMethod::Count-1));
        isGiSet = true;
        }
      }
    else if(arg=="-ms") {
      ++i;
      if(i<argc)
        isMeshSh = boolArg(argv[i]);
      }
    else if(arg=="-bl") {
      // not to document - debug only
      ++i;
      if(i<argc)
        isBindlessSh = boolArg(argv[i]);
      }
    else if(arg=="-vsm") {
      // virtual shadow maps for the sun and the lamps: on by default, off on Metal (commandline.h); -vsm 0|1
      ++i;
      if(i<argc)
        isVsm = boolArg(argv[i]);
      }
    else {
      Log::i("unrecognized commandline option: \"", arg, "\"");
      }
    }

  if(!modsPath.empty()) {
    std::error_code ec;
    const auto mp = pathFromUtf8(modsPath);
    if(mp.is_relative()) {
      auto absPath = std::filesystem::absolute(mp, ec);
      if(!ec)
        modsPath = pathToUtf8(absPath.lexically_normal());
      }
    }

  if(gpath.empty() && gameSpec.empty()) {
    InstallDetect inst;
    gpath = inst.detectG2();
#if defined(__APPLE__)
    if(!gpath.empty() && gpath==inst.applicationSupportDirectory()) {
      std::filesystem::current_path(gpath);
      }
#endif
    }

    for(auto& i:gpath)
      if(i=='\\')
        i='/';

    if(gpath.size()>0 && gpath.back()!='/')
      gpath.push_back('/');

    gmod = pathFromUtf8(mod).u16string();
    if(!gmod.empty())
      gmod = nestedPath({u"system",gmod.c_str()},Dir::FT_File);
    }

  prevInstance = instance;
  if(prevInstance!=nullptr)
    prevInstance->nextInstance = this;
  instance = this;
  }

CommandLine::~CommandLine() {
  if(prevInstance!=nullptr)
    prevInstance->nextInstance = nextInstance;
  if(nextInstance!=nullptr)
    nextInstance->prevInstance = prevInstance;
  if(instance==this)
    instance = prevInstance;
  }

const CommandLine& CommandLine::inst() {
  assert(instance!=nullptr);
  return *instance;
  }

bool CommandLine::hasInstance() noexcept {
  return instance!=nullptr;
  }

CommandLine::GraphicBackend CommandLine::graphicsApi() const {
  return graphics;
  }

std::u16string_view CommandLine::rootPath() const {
  return gpath;
  }

std::u16string CommandLine::nestedPath(const std::initializer_list<const char16_t*>& name, Tempest::Dir::FileType type) const {
  return FileUtil::nestedPath(gpath,name,type==Tempest::Dir::FT_File ? FileUtil::Directory::FT_File : FileUtil::Directory::FT_Dir);
  }
