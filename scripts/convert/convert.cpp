// Converts Gothic resources into our own formats (docs/asset-migration.md).
//
//   content-convert world <gothic dir> <WORLD.ZEN> <out dir> [previous entities dir]
//       Write chunks/<x>_<z>.glb, world.json and non-mesh world data;
//       read everything back and compare with the source.
//   content-convert world-entities <standalone world dir> <provider> <new directory> [previous entities dir]
//       Build a catalogue and archive from world.json, optionally reusing verified records.
//   content-convert verify-world <gothic dir> <WORLD.ZEN> <world dir> [override dir]
//       Compare existing chunks and world data with the source .ZEN.
//   content-convert check-vob-layer <base world dir> <layer.json> [content dir]
//       Validate the layer schema, base ids, world keys and visual resources without a game.
//   content-convert check-vob-tree <base root> <tree.json> [content root]
//       Validate a slot-local add-only bundle using the same vob layer parser.
//   content-convert check-particles <base root> <content dir>
//       Validate all particles.d definitions using the game's particle loader.
//   content-convert zen|verify-zen <gothic dir> <dir>
//       Engine-consumed meshless .ZEN files, including loose _work files.
//   content-convert textures <gothic dir> <out dir>
//       Every compiled texture (*-C.TEX) as <NAME>.dds (DXT blocks and mips
//       copied as the engine builds them) or <NAME>.png (other formats, top
//       level, as the engine uploads them); raw .TGA files copied as they are;
//       textures.json lists them with the archives they came from.
//   content-convert verify-textures <gothic dir> <dir>
//   content-convert meshes|verify-meshes <gothic dir> <dir>
//       Every static mesh (*.MRM) as <NAME>.glb (common/basemesh.h);
//       meshes.json lists them with the source archives.
//   content-convert models|verify-models <gothic dir> <dir>
//       Model, hierarchy, script, skeletal and morph animation records as
//       lossless JSON + binary arrays, including loose _work sources.
//   content-convert fonts|verify-fonts <gothic dir> <dir>
//       Every selected FNT as a lossless JSON + binary record (common/fontdata.h),
//       chosen through the engine's runtime VFS; fonts.json indexes them.
//   content-convert programs|verify-programs <gothic dir> <dir>
//       Every Daedalus program the engine VFS, the _compiled directories or the
//       server can select, as field-by-field records (common/programdata.h);
//       programs.json maps the original choices to them.
//   content-convert outputunits|verify-outputunits <gothic dir> <dir>
//       The dialog line library (OU.BIN/OU.DAT) of every engine, server and storygraph choice as
//       WorldData ZenFile records of kind cutscene_library (common/outputunits.h); the import fails
//       when the server's native message view differs from its original scanner.
//   content-convert outputunits-file <OU.BIN|OU.DAT> <record.json> [windows-1250|windows-1251] [gothic1|gothic2]
//       One external library to a native record. Standalone files default to Gothic II.
//   content-convert audio|verify-audio <gothic dir> <dir>
//       Every .WAV/.OGG request of the runtime VFS copied byte for byte (common/audiodata.h);
//       audio.json maps the request names to payloads, provenance and header facts.
//   content-convert music|verify-music <gothic dir> <dir>
//       Every SGT/STY/DLS GothicKit (runtime VFS basenames) or Dx8 (its six search directories) can
//       select, as each provider's parsed records (common/musicdata.h); music.json maps the selections
//       to records or to the old parser's failure.
//   content-convert sources|verify-sources <gothic dir> <dir>
//       sources.json: selected FNT/audio/BIK/music/DAT/OU inputs of the engine
//       and server readers, their origin and SHA-256; no payload conversion.
//   content-convert prepare <combined base>  (engine build, no installation)
//   content-convert resolve-base|resolve <gothic dir>
//       Select or import the base through BaseStore; resolve also prepares videos.
//       Progress goes to stderr and the selected base path goes to stdout.
//   content-convert formats
//       Print the base format, import and video hashes and accepted script base profile as JSON.
//   content-convert no-programs-fixture <ready stock base> <new dir>
//       Copy a ready base for metadata tests, extracting stock game symbols and omitting executable programs.
//   content-convert native-base <ready stock base> <new dir>
//       Publish the native profile with runtime bindings and without full symbol tables.
//   content-convert native-base-v3 <ready stock base> <new dir>
//       Prepare the catalog and manifest for the next native profile. This output is for offline verification.
//   content-convert stress-base <ready base> <out dir> --subdivide 0..3 | verify-stress-base <base> <copy>
//       A copy of a ready base with every world triangle split in four N times (stressbase.h).
//   content-convert cook-world|verify-cooked-world <world dir> [--content <dir>] [--out <dir>]
//       Cooked binary chunks (.wcb) beside the GLBs, the set's index (chunks.wci) and world cloth bundle
//       (cloth.wcl), and their comparison with readWorldChunks and the island search (worldcook.h).
//   content-convert time-world <world dir> [--content <dir>] [--out <dir>]
//       Wall time of the stages (five runs) of the GLB and the cooked read, and of the world cloth.
//   content-convert cluster-lod-census <world dir> [--out <file>]
//       Cluster hierarchy totals for each draw GLB and the whole world, as TSV.
//   content-convert cook-tree-nanite <glb|firg> <materials.json> <out> [rig.json]
//       Build and verify an offline cluster DAG for the spruce pilot.
//   content-convert --self-test
//       Round trips of synthetic meshes, world data and presets; no game files.
//
// The output is Gothic content: it never goes into git.

#include "baseimport.h"
#include "utils/utf8path.h"
#include "baseformat.h"
#include "basestore.h"
#include "provider.h"
#include "videodata.h"
#include "sha256.h"
#include "asset/fromzenkit.h"
#include "profile.h"
#include "daedalus/script.h"
#include "definitionjson.h"
#include "basemesh.h"
#include "fontdata.h"
#include "programdata.h"
#include "outputunits.h"
#include "audiodata.h"
#include "musicdata.h"
#include "import/musicrender.h"
#include "worldchunksruntime.h"
#include "worldregionlayout.h"
#include "worlddata.h"
#include "worldentities.h"
#include "world/voblayer.h"
#include "game/definitions/cameradefinitiondata.h"
#include "game/definitions/effectdefinitiondata.h"
#include "game/definitions/fightdefinitiondata.h"
#include "game/definitions/menudefinitions.h"
#include "import/basegothic_ui.h"
#include "import/basegothic_ai.h"
#include "game/definitions/musicdefinitiondata.h"
#include "game/definitions/nativebasecatalog.h"
#include "game/definitions/nativeworldplacement.h"
#include "game/itemdefinitionruntime.h"
#include "import/npcdefinitionruntime_vm.h"
#include "import/routinedefinitionruntime_vm.h"
#include "import/particlecontent_vm.h"
#include "game/definitions/sfxdefinitiondata.h"
#include "game/definitions/stockstoryprograms.h"
#include "game/definitions/runtimebindings.h"
#include "gothicglb.h"
#include "stressbase.h"
#include "npcsnapshot.h"
#include "nativebasecatalogimport.h"
#include "nativeworldplacementimport.h"
#include "prepare/worldcook.h"
#include "prepare/prepare.h"
#include "treenanitecook.h"

#include <zenkit/Archive.hh>
#include <zenkit/CutsceneLibrary.hh>
#include <zenkit/Font.hh>
#include <zenkit/Logger.hh>
#include <zenkit/MultiResolutionMesh.hh>
#include <zenkit/Stream.hh>
#include <zenkit/Vfs.hh>
#include <zenkit/Texture.hh>
#include <zenkit/World.hh>
#include <zenkit/addon/texcvt.hh>

#include <rapidjson/document.h>
#include <rapidjson/stringbuffer.h>
#include <rapidjson/writer.h>

// miniz otherwise #defines crc32 and other zlib names.
#define MINIZ_NO_ZLIB_COMPATIBLE_NAMES
#include "miniz.h"

#include <algorithm>
#include <bit>
#include <cctype>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <filesystem>
#include <functional>
#include <iostream>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <stdexcept>
#include <string>
#include <vector>

#ifdef _WIN32
#include "utils/windowsargs.h"
// Win32 macros also expand scoped names used by ZenKit and Daedalus.
#undef CONST
#undef ERROR
#endif

namespace fs = std::filesystem;

void runClusterLodCensus(const fs::path& world, const fs::path& output);
void runOwnMeshClusterLod(const std::vector<fs::path>& roots, const fs::path& output, bool cook);
void stressOwnMeshContent(const fs::path& root, const fs::path& output, int level);

namespace {

constexpr char clusterLodCensusUsage[] =
  "content-convert cluster-lod-census <world dir> [--out <file>]\n"
  "       content-convert cluster-lod-census --meshes <content dir>... [--out <file>]\n"
  "       content-convert cook-mesh-lod <content dir>...\n"
  "       content-convert stress-base <content dir> <out dir> --meshes 0..3\n";
void require(bool ok, const std::string& what) {
  if(!ok) throw std::runtime_error(what);
  }

struct OutputUnitOptions {
  std::optional<GothicText::Codepage> encoding;
  zenkit::GameVersion version = zenkit::GameVersion::GOTHIC_2;
  };

OutputUnitOptions outputUnitOptions(const std::vector<std::string>& args) {
  OutputUnitOptions options;
  size_t end=args.size();
  if(end>3 && (args.back()=="gothic1" || args.back()=="gothic2")) {
    options.version=args.back()=="gothic1" ? zenkit::GameVersion::GOTHIC_1 : zenkit::GameVersion::GOTHIC_2;
    --end;
    }
  if(end==4 && args[3]=="windows-1250") options.encoding=GothicText::Codepage::Windows1250;
  else if(end==4 && args[3]=="windows-1251") options.encoding=GothicText::Codepage::Windows1251;
  else if(end!=3) throw std::runtime_error("outputunits-file expects [windows-1250|windows-1251] [gothic1|gothic2]");
  return options;
  }

rapidjson::Document fixtureJson(const fs::path& file, std::string* sha=nullptr) {
  const auto bytes=gothicglb::readFile(file);
  const std::string_view raw(reinterpret_cast<const char*>(bytes.data()),bytes.size());
  rapidjson::Document doc;
  doc.Parse(raw.data(),raw.size());
  require(!doc.HasParseError() && doc.IsObject(),"invalid JSON: "+FileUtil::pathToUtf8(file));
  if(sha!=nullptr)
    *sha=BaseImport::sha256(raw);
  return doc;
  }

enum class ProgramProjection { TestFixture, Native, NativeCatalogs };

void prepareProgramProjection(const fs::path& source, const fs::path& output, ProgramProjection profile,
                              bool temporary=false) {
  const bool v3=profile==ProgramProjection::NativeCatalogs;
  const bool native=profile!=ProgramProjection::TestFixture;
  const auto base=fs::canonical(source);
  const auto out=fs::weakly_canonical(output);
  const auto relative=out.lexically_relative(base);
  require(relative.empty() || *relative.begin()=="..","projection output must be outside the source base");
  if(temporary)
    require(fs::is_directory(out) && fs::is_empty(out),"projection needs an empty temporary output: "+FileUtil::pathToUtf8(out));
  else
    require(!fs::exists(out),"projection output already exists: "+FileUtil::pathToUtf8(out));

  auto identity=BaseImport::readIdentity(base);
  std::string rejection;
  if(!BaseImport::matches(base,identity,false,&rejection))
    throw std::runtime_error("projection source base failed verification: "+rejection);
  rapidjson::Document metadata;
  metadata.Parse(identity.json.c_str());
  require(!metadata.HasMember("no_programs_fixture") && !metadata.HasMember("native_script_base"),
          "projection source must contain the program records");
  const auto index=ProgramData::readIndex(base/"programs");
  const auto units=OutputUnits::readIndex(base/"outputunits");
  const auto stock=ProgramData::stockSelection(index,units);
  require(stock.has_value(),"projection requires a supported stock game, menu and dialogue set");
  const auto* game=stock->game;
  const auto* sourceProfile=stock->profile;
  if(native && sourceProfile==&NativeBaseCatalog::polish)
    BaseStore::verifyPolishMedia(base);

  std::string sourceManifest;
  const auto manifest=fixtureJson(base/"base-files.json",&sourceManifest);
  std::map<std::string,std::string> kept;
  std::set<std::string> programs;
  for(const auto& record:manifest["files"].GetArray()) {
    const std::string path=record["path"].GetString();
    if(path.starts_with("programs/") && (v3 || path!="programs/programs.json")) {
      programs.insert(path);
      continue;
      }
    if((native && BaseStore::isFullSymbolFile(path)) || (v3 && BaseStore::isLegacyScriptFile(path)))
      continue;
    kept.emplace(path,record["sha256"].GetString());
    }
  require((kept.contains("programs/programs.json") || programs.contains("programs/programs.json")) &&
          kept.contains("storygraph/story.json"),
          "projection source must bind the program index and the prepared story graph");

  const auto bound=[&](const fs::path& path) {
    const auto name=path.lexically_relative(base).generic_string();
    require(kept.contains(name),"projection source does not bind required definitions: "+name);
    };
  const auto verify=[&](const ProgramData::Source* source, std::string_view stock, const char* name,
                       auto section, auto read) {
    require(source && source->recordSha256==stock,"projection source requires stock "+std::string(name));
    bound(section(base,stock));
    (void)read(base,stock);
    };
  const auto* fight=ProgramData::fightProgram(index);
  require(fight && !fight->recordSha256.empty(),"projection source has no Fight.dat selection");
  bound(FightDefinitions::section(base,fight->recordSha256));
  require(!FightDefinitions::read(base,fight->recordSha256).empty(),"projection source has no fight tactics");
  verify(ProgramData::cameraProgram(index),CameraDefinitionData::stockProgram,"Camera.dat",
         CameraDefinitionData::section,CameraDefinitionData::read);
  verify(ProgramData::sfxProgram(index),SfxDefinitionData::stockProgram,"Sfx.dat",
         SfxDefinitionData::section,SfxDefinitionData::read);
  verify(ProgramData::musicProgram(index),MusicDefinitionData::stockProgram,"Music.dat",
         MusicDefinitionData::section,MusicDefinitionData::read);
  verify(ProgramData::particleFxProgram(index),EffectDefinitionData::stockParticleProgram,"ParticleFx.dat",
         EffectDefinitionData::particleSection,EffectDefinitionData::readParticles);
  verify(ProgramData::visualFxProgram(index),EffectDefinitionData::stockVisualProgram,"VisualFx.dat",
         EffectDefinitionData::visualSection,EffectDefinitionData::readVisuals);
  bound(MenuDefinitions::section(base,sourceProfile->menuSha256));
  const auto sourceMenus=MenuDefinitions::read(base,sourceProfile->menuSha256);
  require(sourceMenus.menus.contains("MENU_MAIN"),
          "projection source has no MENU_MAIN definition");
  if(fs::exists(base/"ui"))
    BaseGothicUi::verifyUi(base,&sourceMenus);

  for(const auto& [name, sha]:index.programs) {
    const auto path="programs/"+name;
    require(programs.contains(path+".json") && programs.contains(path+".bin"),
            "projection source does not bind both program record files: "+path);
    }

  auto program=NpcSnapshot::readProgram(index.path(*game),game->program,game->recordSha256);
  require(program.sha256==game->recordSha256,"projection requires the stock runtime program selection");
  std::optional<NativeBaseCatalog::Selection> catalogs;
  rapidjson::Document worldPlacement;
  if(v3) {
    bound(base/"outputunits"/"outputunits.json");
    bound(base/"definitions"/program.sha256/"routines.json");
    bound(base/"definitions"/program.sha256/"items.json");
    bound(base/"definitions"/program.sha256/"npcs.json");
    catalogs=NativeBaseCatalog::prepare(index,units);
    auto script=daedalus::DaedalusScript::from_program(std::move(program.data));
    catalogs->directorFirstId=NativeBaseCatalog::prepareDirectorFirstId(script);
    catalogs->states=NativeBaseCatalog::prepareStates(script);
    catalogs->initialState=NativeBaseCatalog::prepareInitialState(script,catalogs->profile->textEncoding);
    catalogs->constants=NativeBaseCatalog::prepareConstants(script,catalogs->profile->textEncoding);
    catalogs->identities=NativeBaseCatalog::prepareIdentities(script,base,*catalogs->profile);
    catalogs->routines=NativeBaseCatalog::prepareRoutines(script,base,*catalogs->profile);
    catalogs->itemCallbacks=NativeBaseCatalog::prepareItemCallbacks(script,base,*catalogs->profile);
    catalogs->npcCallbacks=NativeBaseCatalog::prepareNpcCallbacks(script);
    catalogs->npcConstructor=NativeBaseCatalog::prepareNpcConstructor(script,base,*catalogs->profile);
    bound(base/"definitions"/program.sha256/"placement.json");
    worldPlacement=NativeWorldPlacement::prepare(base,program.sha256,script);
    }

  const auto sourceSymbols=ProgramData::symbolMetadataPath(base,program.sha256);
  const auto sourcePayload=ProgramData::symbolMetadataPayloadPath(sourceSymbols);
  const auto hasSymbols=kept.contains(sourceSymbols.lexically_relative(base).generic_string());
  if(hasSymbols || kept.contains(sourcePayload.lexically_relative(base).generic_string())) {
    bound(sourceSymbols);
    bound(sourcePayload);
    }

  if(v3) {
    identity=BaseStore::nativeCatalogIdentity(identity,sourceManifest,NativeBaseCatalog::catalogVersion);
    }
  else if(native) {
    identity=BaseStore::nativeProjectionIdentity(identity,sourceManifest);
    }
  else {
    auto& allocator=metadata.GetAllocator();
    rapidjson::Value binding(rapidjson::kObjectType);
    binding.AddMember("version",2,allocator);
    binding.AddMember("source_fingerprint",rapidjson::Value(identity.fingerprint.c_str(),allocator),allocator);
    binding.AddMember("source_manifest_sha256",rapidjson::Value(sourceManifest.c_str(),allocator),allocator);
    metadata.AddMember("no_programs_fixture",binding,allocator);
    identity.fingerprint=BaseImport::sha256("no-programs-fixture-v2\n"+identity.fingerprint+"\n"+sourceManifest);
    metadata["fingerprint"].SetString(identity.fingerprint.c_str(),allocator);
    rapidjson::StringBuffer json;
    rapidjson::Writer<rapidjson::StringBuffer> writer(json);
    metadata.Accept(writer);
    identity.json.assign(json.GetString(),json.GetSize());
    }

  if(!temporary)
    require(fs::create_directories(out),"cannot create projection output: "+FileUtil::pathToUtf8(out));
  try {
    for(const auto& [path, sha]:kept) {
      const auto from=base/path;
      require(from==fs::canonical(from),"projection source contains a symbolic link: "+FileUtil::pathToUtf8(from));
      const auto target=out/path;
      fs::create_directories(target.parent_path());
      fs::copy_file(from,target);
      }
    if(catalogs) {
      NativeBaseCatalog::write(out,*catalogs);
      const auto file=NativeBaseCatalog::section(out);
      kept.emplace(file.lexically_relative(out).generic_string(),BaseImport::sha256File(file));
      NativeBaseCatalog::verify(out,*catalogs);
      const auto worldFile=NativeWorldPlacement::Definitions::section(out,program.sha256);
      DefinitionJson::write(worldFile,worldPlacement);
      kept.emplace(worldFile.lexically_relative(out).generic_string(),BaseImport::sha256File(worldFile));
      (void)NativeWorldPlacement::Definitions::load(out,program.sha256,*catalogs);
      const auto items=ItemDefinitionRuntime::loadNative(out,*catalogs,program.sha256);
      const auto npcs=NpcDefinitionRuntime::load(out,*catalogs,program.sha256);
      const auto routines=RoutineDefinitionRuntime::load(out,*catalogs,program.sha256);
      require(!items.items.empty() && !items.documents.empty() && !npcs.npcs.empty() && !routines.routines.empty(),
              "native base has missing gameplay definitions");
      } else if(native) {
      RuntimeBindings::write(out,program.sha256,program.data,RuntimeBindings::collect(out,program.sha256,program.data));
      const auto file=RuntimeBindings::path(out,program.sha256);
      kept.emplace(file.lexically_relative(out).generic_string(),BaseImport::sha256File(file));
      } else {
      program.data.bytecode.clear();
      const auto symbols=ProgramData::symbolMetadataPath(out,program.sha256);
      if(!hasSymbols) {
        fs::create_directories(symbols.parent_path());
        const auto payload=ProgramData::writeSymbolMetadata(symbols,program.sha256,program.data);
        for(const auto& file:{symbols,payload})
          kept.emplace(file.lexically_relative(out).generic_string(),BaseImport::sha256File(file));
        }
      const auto difference=ProgramData::compare(program.data,ProgramData::readSymbolMetadata(symbols,program.sha256));
      require(difference.empty(),"projection program symbol metadata round trip: "+difference);
      }
    BaseImport::writeBaseMetadata(out,identity);
    if(native && !v3)
      RuntimeBindings::validate(out,program.sha256);
    const auto outputManifest=fixtureJson(out/"base-files.json");
    require(outputManifest["files"].Size()==kept.size(),"projection manifest file count differs");
    for(const auto& record:outputManifest["files"].GetArray())
      require(kept.at(record["path"].GetString())==record["sha256"].GetString(),
              std::string("projection source file changed: ")+record["path"].GetString());
    if(fs::exists(out/"ui"))
      BaseGothicUi::verifyUi(out,&sourceMenus);
    }
  catch(...) {
    if(!temporary) {
      std::error_code error;
      fs::remove_all(out,error);
      }
    throw;
    }
  if(!temporary)
    std::cout << (v3 ? "Native game base v3: " : native ? "Native script base v2: " : "No-programs fixture: ")
              << FileUtil::pathToUtf8(out)
              << " (" << identity.fingerprint << ", " << programs.size() << " program files omitted).\n";
  }

BaseStore::Selection resolveCombined(const fs::path& input, const BaseImport::Files& archives,
                                     const BaseImport::Progress& progress) {
  return BaseStore::resolve(input,archives,progress,[&](const auto& out) {
    Provider::gothic2("base",input,out,BaseStore::previousBase(input));
    });
  }

BaseStore::Selection resolveNativeBase(const fs::path& gothic, const BaseImport::Files& archives,
                                      const BaseImport::Progress& progress, bool explicitBase) {
  const BaseStore::Profile profile{.projectedOnly=true,.catalogVersion=NativeBaseCatalog::catalogVersion,
                                   .oldestCatalogVersion=explicitBase ? NativeBaseCatalog::oldestCatalogVersion : NativeBaseCatalog::catalogVersion};
  if(explicitBase)
    return BaseStore::resolve(gothic,archives,progress,{},profile);

  // Reuse a catalog pinned by fingerprint or still matching the installation snapshot.
  try {
    return BaseStore::resolve(gothic,archives,progress,{},profile);
    }
  catch(const std::exception& error) {
    progress(error.what());
    }

  auto combined=resolveCombined(gothic,archives,progress);
  if(combined.publication.valid())
    combined.publication.get();
  const auto identity=BaseStore::nativeCatalogIdentity(combined.path,NativeBaseCatalog::catalogVersion);
  return BaseStore::resolve(gothic,archives,progress,[&](const auto& temporary) {
    prepareProgramProjection(combined.path,temporary,ProgramProjection::NativeCatalogs,true);
    },profile,&identity);
  }

asset::Material material(const std::string& name, const std::string& texture, asset::MaterialGroup group) {
  asset::Material m;
  m.name    = name;
  m.texture = texture;
  m.group   = group;
  m.color   = {200,180,160,255};
  m.texture_scale = {0.25f,0.125f};
  m.alpha_func = asset::AlphaFunction::NONE;
  return m;
  }

// Direct incremental commands have no BaseStore temporary generation.
template<class Build>
int publishConversion(const fs::path& output,const fs::path& previous,Build build) {
  const auto destination=WorldEntities::BuildInput{previous,{}}.newDestination(output);
  auto stage=destination;
  stage+=".tmp-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count());
  require(fs::create_directories(stage),"cannot reserve conversion staging directory");
  try {
    require(build(stage)==0,"conversion failed");
    fs::rename(stage,destination);
    return 0;
    }
  catch(...) {
    std::error_code ec;
    fs::remove_all(stage,ec);
    throw;
    }
  }

void testRegionCook(const fs::path& dir) {
  const auto worlds=dir/"worlds", mod=dir/"overlay", out=dir/"prepared";
  const std::string graph=R"({
    "version":1,
    "regions":[
      {"id":"demo:bay","world":"bay","origin":[-12800,0,0]},
      {"id":"demo:ridge","world":"ridge","origin":[0,0,0]},
      {"id":"demo:isle","world":"isle","origin":[64000,0,0]}],
    "links":[
      {"id":"demo:road","kind":"seam","from":{"region":"demo:bay","position":[12799,0,0]},
                                      "to":{"region":"demo:ridge","position":[0,0,0]}},
      {"id":"demo:gate","kind":"portal","from":{"region":"demo:ridge","position":[100,0,0]},
                                        "to":{"region":"demo:isle","position":[100,0,0]}}]})";
  const auto layout=WorldRegionLayout::parse(graph,"regions.json");
  const auto* bay=layout.find("demo:bay");
  using WorldRegionLayout::Point;
  require(bay && bay->toGlobal({12799,0,0})==Point{-1,0,0} && bay->toLocal({0,0,0})==Point{12800,0,0},
          "seam at the negative edge of the global grid");
  const Point local{-6401,-10,-1};
  require(bay->toLocal(bay->toGlobal(local))==local,"negative local region position");

  asset::WorldMesh ground;
  ground.materials.resize(1);
  ground.materials[0].name="GROUND";
  ground.vertices={{0,0,0},{0,0,500},{500,0,0},{6400,0,0},{6400,0,500},{12800,0,0}};
  for(uint32_t i=0;i<6;++i) {
    ground.features.push_back({{0,0},0xFFFFFFFFu,{0,1,0}});
    ground.polygons.vertex_indices.push_back(i);
    ground.polygons.feature_indices.push_back(i);
    }
  ground.polygons.material_indices.resize(2);
  ground.polygons.lightmap_indices.resize(2,-1);
  ground.polygons.flags.resize(2);
  for(const auto& region:layout.regions)
    writeWorldChunks(ground,{region.world,0,0},worlds/region.world);
  gothicglb::writeFile(worlds/"regions.json",graph.data(),graph.size());
  const std::vector<std::string> command={"cook-regions",FileUtil::pathToUtf8(worlds),"--out",FileUtil::pathToUtf8(out)};
  require(WorldCook::run(command)==0,"prepare three connected regions");
  const auto changed=out/"bay/chunks/0_0.wcb", stable=out/"bay/chunks/1_0.wcb", index=out/"ridge/chunks.wci";
  const auto before=gothicglb::readFile(changed);
  const auto collision=out/"bay/collision.wcol", otherCollision=out/"ridge/collision.wcol";
  const auto originalCollision=gothicglb::readFile(collision);
  const auto old=fs::file_time_type::clock::now()-std::chrono::hours(24);
  for(const auto& file:{changed,stable,index,otherCollision})
    fs::last_write_time(file,old);
  const auto stamp=fs::last_write_time(stable);
  require(WorldCook::run(command)==0 && gothicglb::readFile(changed)==before && fs::last_write_time(changed)==stamp,
          "repeat region preparation must preserve the cooked cell");

  ground.vertices[0].y=5;
  writeWorldChunks(ground,{"bay",0,0},dir/"edited");
  fs::create_directories(mod/"bay/chunks");
  fs::copy_file(dir/"edited/chunks/0_0.glb",mod/"bay/chunks/0_0.glb");
  auto withMod=command;
  withMod.insert(withMod.end(),{"--content",FileUtil::pathToUtf8(mod)});
  require(WorldCook::run(withMod)==0 && gothicglb::readFile(changed)!=before &&
          gothicglb::readFile(collision)!=originalCollision && fs::last_write_time(otherCollision)==stamp &&
          fs::last_write_time(stable)==stamp && fs::last_write_time(index)==stamp,
          "overlay must update only the affected cell and its derived data");

  auto pair=fixtureJson(worlds/"regions.json");
  pair["regions"].PopBack();
  pair["links"].PopBack();
  rapidjson::StringBuffer json;
  rapidjson::Writer<rapidjson::StringBuffer> writer(json);
  pair.Accept(writer);
  gothicglb::writeFile(mod/"regions.json",json.GetString(),json.GetSize());
  require(WorldCook::run(withMod)==0 && fixtureJson(out/"regions.json")["regions"].Size()==2,
          "two-region overlay must replace the base layout");

  auto reject=[&](const std::string& field,const std::string& replacement,std::string_view object) {
    auto invalid=graph;
    if(!field.empty())
      invalid.replace(invalid.find(field),field.size(),replacement);
    gothicglb::writeFile(mod/"regions.json",invalid.data(),invalid.size());
    try { WorldCook::run(withMod); }
    catch(const std::runtime_error& e) {
      const std::string_view why=e.what();
      require(why.find("regions.json")!=std::string_view::npos && why.find(object)!=std::string_view::npos,e.what());
      return;
      }
    throw std::runtime_error("accepted invalid region override: "+replacement);
    };
  reject("\"version\":1","\"version\":2","version");
  reject("demo:gate","demo:road","demo:road");
  reject("demo:bay","demo:unknown","demo:bay");
  reject("64000","6400","demo:isle");
  reject("12799","12798","demo:road");
  reject("\"isle\"","\"missing\"","demo:isle");
  fs::create_directories(worlds/"broken");
  gothicglb::writeFile(worlds/"broken/world.json","{}",2);
  reject("\"isle\"","\"broken\"","demo:isle");

  // An authored collision mesh must never silently fall back to draw geometry.
  const auto file=worlds/"isle/world.json";
  const auto bytes=gothicglb::readFile(file);
  std::string manifest(bytes.begin(),bytes.end());
  const std::string draw=R"("chunks/0_0.glb")";
  manifest.replace(manifest.find(draw),draw.size(),
                   R"({"cell":[0,0],"meshes":[{"file":"chunks/0_0.glb","role":"draw","level":0},)"
                   R"({"file":"custom.glb","role":"collision"}]})");
  fs::copy_file(worlds/"isle/chunks/0_0.glb",worlds/"isle/custom.glb");
  gothicglb::writeFile(file,manifest.data(),manifest.size());
  reject({},{},"unsupported mesh custom.glb");
  manifest.assign(bytes.begin(),bytes.end());
  manifest.replace(manifest.find("6400"),4,"4294973696");
  gothicglb::writeFile(file,manifest.data(),manifest.size());
  reject({},{},"chunk_size_cm outside positive 32-bit range");
  }

int selfTest() {
  // NIST SHA-256 vectors: empty, one block, two padding blocks and a long message.
  const std::pair<std::string,std::string_view> vectors[] = {
    {"", "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855"},
    {"abc", "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad"},
    {"abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq", "248d6a61d20638b8e5c026930c3e6039a33ce45964ff2167f6ecedd419db06c1"},
    {std::string(1000000,'a'), "cdc76e5c9914fb9281a1c7e284d73e67f1809a48a497200e046d39ccc7112cd0"}
    };
  for(const auto& [input,expected]:vectors) {
    require(BaseImport::sha256(input)==expected,"SHA-256 NIST vector");
    Sha256 streamed;
    // Exercise the small, unaligned updates used by the asset digest.
    for(size_t i=0;i<input.size();i+=7)
      streamed.update(input.data()+i,std::min(size_t(7),input.size()-i));
    require(streamed.finish()==expected,"SHA-256 streamed NIST vector");
    }

  asset::WorldMesh mesh;
  mesh.materials.push_back(material("UNUSED","UNUSED.TGA",asset::MaterialGroup::STONE));
  // Sector name with a byte above 0x7F: must survive byte for byte.
  mesh.materials.push_back(material("C:HAFEN_\xE4","NW_HARBOUR_STAIRS_01.TGA",asset::MaterialGroup::STONE));
  auto water = material("WATER","NW_WATER.TGA",asset::MaterialGroup::WATER);
  water.texture_anim_fps = 0.1f;
  water.wave_mode = asset::WaveMode::GROUND;
  water.wave_max_amplitude = 33.3f;
  water.disable_collision = true;
  water.color.a = 128;
  water.alpha_func = asset::AlphaFunction::BLEND;
  mesh.materials.push_back(water);

  // A strip crossing three 64 m chunks; vertex 2 and 3 are shared across chunks.
  const float xs[] = {-100.f, 6300.f, 6500.f, 12900.1f, 13000.f, -7000.3f};
  for(unsigned i=0; i<6; ++i) {
    mesh.vertices.push_back({xs[i],float(i)*10.f+0.1f,0.f});
    mesh.vertices.push_back({xs[i],float(i)*10.f,700.7f});
    }
  mesh.vertices.push_back({1.f,2.f,3.f}); // referenced by nothing, as is vertex 9
  for(unsigned i=0; i<14; ++i)
    mesh.features.push_back({{float(i)*0.5f,-float(i)},0xFF000000u|(i*0x010203u),{0.f,1.f,-0.0f}});

  auto& p = mesh.polygons;
  auto tri = [&](uint32_t m, std::array<uint32_t,3> v, std::array<uint32_t,3> f, int32_t lm, int16_t sector) {
    p.material_indices.push_back(m);
    p.lightmap_indices.push_back(lm);
    for(unsigned c=0; c<3; ++c) {
      p.vertex_indices.push_back(v[c]);
      p.feature_indices.push_back(f[c]);
      }
    asset::PolygonFlagSet flags {};
    flags.is_sector = 1;
    flags.normal_axis = 2;
    flags.sector_index = sector;
    p.flags.push_back(flags);
    };
  tri(1,{0,1,2},{0,1,2},-1,-1);
  tri(2,{2,1,3},{2,1,3},5,7);
  tri(1,{2,3,4},{4,5,6},-1,-1);   // same vertices, other features
  tri(1,{4,5,6},{6,5,7},12,300);
  tri(2,{6,7,8},{8,9,10},-1,-32768);
  tri(1,{10,11,0},{11,12,13},-1,0);

  const auto dir = fs::temp_directory_path()/("content-convert-self-test-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
  WorldChunkSource source {"TEST.ZEN",1234,0xDEADBEEFu};
  const auto manifest = writeWorldChunks(mesh,source,dir);
  require(manifest.chunks.size()==4,"expected 4 chunks, got "+std::to_string(manifest.chunks.size()));
  const auto back = readWorldChunkManifest(dir);
  require(back.source.world=="TEST.ZEN" && back.source.size==1234 && back.source.crc32==0xDEADBEEFu,"manifest source");
  require(back.triangles==6,"manifest triangles");

  const auto expected = canonicalWorldMesh(mesh);
  require(expected.materials.size()==3 && expected.vertices.size()==13,"canonical form keeps every source entry");
  require(back.vertices==13 && back.features==14 && back.materials.size()==3,"manifest counts");
  auto diff = compareWorldMeshes(expected,readWorldChunks(dir));
  require(diff.empty(),"round trip: "+diff);

  // A chunk in the override directory replaces the base one by name.
  const auto over = dir/"override";
  fs::create_directories(over/"chunks");
  fs::copy_file(dir/manifest.chunks[0],over/manifest.chunks[0]);
  diff = compareWorldMeshes(expected,readWorldChunks(dir,over));
  require(diff.empty(),"override round trip: "+diff);
  // The same world cooked into .wcb, with and without the override, assembles into readWorldChunks' result.
  WorldCook::roundTrip(dir,{},dir/"cooked");
  WorldCook::roundTrip(dir,over,dir/"cooked-override");
  WorldCook::clothRoundTrip(dir/"cloth");
  testRegionCook(dir/"regions");
  fs::remove(over/manifest.chunks[0]);
  fs::copy_file(dir/manifest.chunks[1],over/manifest.chunks[0]);
  bool rejected = false;
  try {
    readWorldChunks(dir,over);
    }
  catch(const std::exception&) {
    rejected = true; // the same source triangles twice
    }
  require(rejected,"duplicate triangle order must be rejected");

  // A static mesh: an unused position, an empty submesh, a sector-like name.
  asset::StaticMesh mrm;
  mrm.positions = {{0,0,0},{100.5f,0,0},{0,-20.25f,3},{7,7,7}};
  mrm.alpha_test = 1;
  mrm.bbox.min = {0,-20.25f,0};
  mrm.bbox.max = {100.5f,0,3};
  mrm.sub_meshes.resize(2);
  mrm.sub_meshes[0].mat = material("EMPTY","EMPTY.TGA",asset::MaterialGroup::WOOD);
  mrm.sub_meshes[1].mat = material("BARREL_\xE4","BARREL.TGA",asset::MaterialGroup::WOOD);
  mrm.sub_meshes[1].wedges = {{{0,1,0},{0,0},0},{{0,1,0},{1,0},1},{{0.6f,0.8f,-0.0f},{0.5f,1},2},{{0,1,0},{0,0},2}};
  mrm.sub_meshes[1].triangles = {{{0,1,2}},{{2,1,3}}};
  writeBaseMesh(mrm,"TEST_MESH",dir/"mesh.glb");
  diff = compareBaseMeshes(mrm,readBaseMesh(dir/"mesh.glb"));
  require(diff.empty(),"mesh round trip: "+diff);

  // A font through ZenKit's own writer and reader: latin-1 name, UV bits outside 0..1,
  // -0.0, infinity and a NaN payload must reach the record and come back unchanged.
  {
  const float nan = std::bit_cast<float>(0x7FC12345u);
  zenkit::Font fnt("FONT_\xE4_TEST",17,{});
  fnt.glyphs.push_back({0,{{0.f,0.f},{0.f,0.f}}});
  fnt.glyphs.push_back({9,{{-0.0f,1.5f},{-0.25f,nan}}});
  fnt.glyphs.push_back({255,{{std::bit_cast<float>(0x7F800000u),0.125f},{1.f,2.f}}});
  std::vector<std::byte> bytes;
  fnt.save(zenkit::Write::to(&bytes).get());
  zenkit::Font loaded;
  loaded.load(zenkit::Read::from(&bytes).get());
  const auto own = asset::fromZenKit(loaded);
  require(own.name=="FONT_\xE4_TEST" && own.height==17 && own.glyphs.size()==3,"font header");
  require(gothicglb::bits(own.glyphs[1].uv[1].y)==0x7FC12345u && gothicglb::bits(own.glyphs[1].uv[0].x)==0x80000000u,
          "font UV bits through ZenKit");
  require(FontData::atlasName("FONT_\xE4_TEST.fnt")=="FONT_\xE4_TEST.TGA","font atlas name");
  const auto file = dir/"FONT_TEST.FNT.json";
  FontData::writeFont(own,"FONT_TEST.TGA",file);
  std::string atlas;
  const auto read = FontData::readFont(file,&atlas);
  diff = FontData::compare(own,read);
  require(diff.empty(),"font round trip: "+diff);
  require(atlas=="FONT_TEST.TGA" && gothicglb::bits(read.glyphs[1].uv[1].y)==0x7FC12345u,"font record bits");
  auto changed = read;
  changed.glyphs[2].uv[0].x = std::bit_cast<float>(0x7F800001u);
  require(!FontData::compare(own,changed).empty(),"font compare must see float bits");
  // A short binary and an unknown version are rejected, not read as a partial font.
  const auto bin = dir/"FONT_TEST.FNT.bin";
  fs::resize_file(bin,fs::file_size(bin)-1);
  rejected = false;
  try { FontData::readFont(file); } catch(const std::exception&) { rejected = true; }
  require(rejected,"truncated font binary must be rejected");
  FontData::writeFont(own,"FONT_TEST.TGA",file);
  auto json = gothicglb::readFile(file);
  const std::string text(json.begin(),json.end());
  const auto at = text.find("\"version\":1");
  require(at!=std::string::npos,"font record version");
  json[at+10] = uint8_t('2');
  gothicglb::writeFile(file,json.data(),json.size());
  rejected = false;
  try { FontData::readFont(file); } catch(const std::exception&) { rejected = true; }
  require(rejected,"unsupported font record version must be rejected");

  const auto media=dir/"mixed-polish-media";
  fs::create_directories(media/"content/fonts");
  std::ofstream(media/"content/fonts/fonts.json") << R"({"fonts":{"FONT_OLD_10_WHITE.FNT":"FONT_OLD_10_WHITE.FNT.json"}})";
  asset::Font foreignFont;
  foreignFont.name="FONT_OLD_10_WHITE.TGA";
  foreignFont.height=18;
  foreignFont.glyphs.resize(256);
  FontData::writeFont(foreignFont,foreignFont.name,media/"content/fonts/FONT_OLD_10_WHITE.FNT.json");
  std::string reason;
  try { BaseStore::verifyPolishMedia(media); } catch(const std::runtime_error& e) { reason=e.what(); }
  require(reason.find("incompatible media: content/fonts/FONT_OLD_10_WHITE.FNT.bin")!=std::string::npos,
          "Polish font selection accepted another glyph table under the original name");
  }

  // A program record: generated name, raw string bytes with \0 and \xFF, float bits (NaN payload,
  // -0.0, infinity), a member and a FUNCTION without values; through the codec and the native factory.
  {
  using daedalus::DaedalusDataType;
  namespace Flag = daedalus::DaedalusSymbolFlag;
  asset::ProgramRecord program;
  program.version = 50;
  auto& gen = program.symbols.emplace_back();
  gen.name = "$INSTANCE_HELP"; gen.generated = true; gen.type = uint32_t(DaedalusDataType::INSTANCE); gen.address = 0;
  auto& ints = program.symbols.emplace_back();
  ints.name = "INTS"; ints.type = uint32_t(DaedalusDataType::INT); ints.count = 2; ints.flags = Flag::CONST;
  ints.int_values = {-1,0x7FFFFFFF}; ints.file_index = 3; ints.char_start = 0xFFFFFF;
  auto& floats = program.symbols.emplace_back();
  floats.name = "FLOATS"; floats.type = uint32_t(DaedalusDataType::FLOAT); floats.count = 3;
  floats.float_bits = {0x7FC12345u,0x80000000u,0x7F800000u};
  auto& strings = program.symbols.emplace_back();
  strings.name = "STRINGS"; strings.type = uint32_t(DaedalusDataType::STRING); strings.count = 2;
  strings.string_values = {std::string("a\xFF\0b",4),""};
  auto& cls = program.symbols.emplace_back();
  cls.name = "C_TEST"; cls.type = uint32_t(DaedalusDataType::CLASS); cls.count = 1; cls.class_size = 4;
  auto& member = program.symbols.emplace_back();
  member.name = "C_TEST.VALUE"; member.type = uint32_t(DaedalusDataType::INT); member.count = 1; member.flags = Flag::MEMBER;
  member.parent = 4; member.member_offset = 0;
  auto& fn = program.symbols.emplace_back();
  fn.name = "FN"; fn.type = uint32_t(DaedalusDataType::FUNCTION); fn.flags = Flag::RETURN; fn.address = 1;
  fn.return_type = uint32_t(DaedalusDataType::INT);
  program.bytecode = {std::byte{0x4B},std::byte{0x00},std::byte{0xFF}};

  const auto programs = dir/"programs";
  fs::create_directories(programs);
  std::string name;
  const auto sha = ProgramData::writeProgram(program,programs,&name);
  const auto file = programs/(name+".json");
  std::string actual;
  const auto read = ProgramData::readProgram(file,&actual);
  require(actual==sha && ProgramData::recordSha256(file)==sha,"program record identity");
  diff = ProgramData::compare(program,read);
  require(diff.empty(),"program round trip: "+diff);
  require(read.symbols[2].float_bits[0]==0x7FC12345u && read.symbols[3].string_values[0]==std::string("a\xFF\0b",4),
          "program record raw bits");
  diff = ProgramData::compare(program,daedalus::DaedalusScript::from_program(read).export_program());
  require(diff.empty(),"program through the native factory: "+diff);
  auto changed = read;
  changed.symbols[2].float_bits[1] ^= 1u;
  require(!ProgramData::compare(program,changed).empty(),"program compare must see float bits");
  auto shape = read;
  shape.symbols[1].int_values.pop_back();
  rejected = false;
  try { (void)daedalus::DaedalusScript::from_program(shape); } catch(const std::exception&) { rejected = true; }
  require(rejected,"program value shape mismatch must be rejected");
  const auto bin = programs/(name+".bin");
  fs::resize_file(bin,fs::file_size(bin)-1);
  rejected = false;
  try { ProgramData::readProgram(file); } catch(const std::exception&) { rejected = true; }
  require(rejected,"truncated program binary must be rejected");
  fs::remove(bin);

  const auto metadata=programs/"program-symbols.json";
  const auto payload=ProgramData::writeSymbolMetadata(metadata,sha,program);
  program.bytecode.clear();
  diff=ProgramData::compare(program,ProgramData::readSymbolMetadata(metadata,sha));
  require(diff.empty(),"program symbol metadata without bytecode: "+diff);
  auto corrupt=gothicglb::readFile(payload);
  corrupt[0]^=1;
  gothicglb::writeFile(payload,corrupt.data(),corrupt.size());
  rejected=false;
  try { (void)ProgramData::readSymbolMetadata(metadata,sha); } catch(const std::exception&) { rejected=true; }
  require(rejected,"same-size corrupt program symbol payload must be rejected");
  }

  // A dialog line library: archive order, duplicate names, a nested block shared by two roots, a null
  // message and raw bytes, through the import, the record and the three views.
  for(const auto version:{zenkit::GameVersion::GOTHIC_1,zenkit::GameVersion::GOTHIC_2}) {
  const bool classic = version==zenkit::GameVersion::GOTHIC_1;
  const auto profileDir = dir/(classic ? "gothic1" : "gothic2");
  const auto game = profileDir/"game";
  const auto loose = game/"_work/Data/Scripts/CONTENT/CUTSCENE/OU.BIN";
  fs::create_directories(loose.parent_path());
  fs::create_directories(game/"System");
  fs::create_directories(game/"Data");
  gothicglb::writeFile(game/"System"/(classic ? "Gothic.exe" : "Gothic2.exe"),"test",4);
  require(ZenGin::detect(game)==version,"installation marker must select the expected ZenGin profile");
  WorldData::selfTest(profileDir/"world-data",version);
  const auto msg = [](std::string text, std::string name) {
    auto m = std::make_shared<zenkit::ConversationMessageEvent>();
    m->text = std::move(text); m->name = std::move(name);
    return m;
    };
  const auto atomic = [](std::shared_ptr<zenkit::ConversationMessageEvent> m) {
    auto a = std::make_shared<zenkit::CutsceneAtomicBlock>();
    a->message = std::move(m);
    return a;
    };
  const auto block = [](std::string name, auto inner) {
    auto b = std::make_shared<zenkit::CutsceneBlock>();
    b->name = std::move(name); b->block = inner;
    return b;
    };
  const std::string nestedBytes = "\x98\xB9 nested\xA0";
  const std::string nestedText = "�№ nested\xC2\xA0";
  auto shared = block("DIA_B_NESTED",atomic(msg(nestedBytes,"DIA_B_NESTED_01_01.WAV")));
  auto library = std::make_shared<zenkit::CutsceneLibrary>();
  library->blocks = {block("DIA_C_02_01",atomic(msg(std::string("c\0d",3),"DIA_C_02_01.WAV"))),
                     block("DIA_A_01_01",atomic(msg("first","DIA_A_01_01.WAV"))),
                     block("DIA_A_01_01",atomic(msg("second","DIA_A_01_01.WAV"))),
                     block("DIA_B_OUTER",shared),
                     block("DIA_E",shared),
                     block("DIA_D_NULL",atomic(nullptr))};
  const auto serialize = [version](const auto& lib) {
    std::vector<std::byte> bytes;
    auto stream = zenkit::Write::to(&bytes);
    auto archive = zenkit::WriteArchive::to(stream.get(),zenkit::ArchiveFormat::BINSAFE);
    archive->write_object(lib,version);
    archive->write_header();
    return bytes;
    };
  const auto bytes = serialize(library);
  const auto ouFile = profileDir/"OU.BIN";
  gothicglb::writeFile(ouFile,bytes.data(),bytes.size());
  WorldData::ZenFile own;
  WorldData::loadCutsceneLibrary(bytes,{"OU.BIN",bytes.size(),worldChunkCrc32(bytes.data(),bytes.size())},own,GothicText::Codepage::Windows1251,version);
  const auto names = [](const std::vector<std::shared_ptr<asset::CutsceneBlock>>& blocks) {
    std::string out;
    for(const auto& b:blocks) out += b->name+";";
    return out;
    };
  require(own.kind=="cutscene_library" &&
          names(own.blocks)=="DIA_C_02_01;DIA_A_01_01;DIA_A_01_01;DIA_B_OUTER;DIA_E;DIA_D_NULL;",
          "cutscene library roots must keep archive order");
  const auto nestedOf = [](const asset::CutsceneBlock& b) { return std::get<std::shared_ptr<asset::CutsceneBlock>>(b.block); };
  require(nestedOf(*own.blocks[3])==nestedOf(*own.blocks[4]),"a shared nested block must stay one object");
  const auto record = profileDir/"ou.json";
  const auto identity = OutputUnits::writeLibrary(own,record);
  std::string actual;
  const auto read = OutputUnits::readLibrary(record,&actual);
  require(actual==identity,"cutscene library record identity");
  diff = WorldData::compareZen(own,read);
  require(diff.empty(),"cutscene library round trip: "+diff);
  require(nestedOf(*read.blocks[3])==nestedOf(*read.blocks[4]),"a shared nested block must stay one object in the record");
  const auto sorted = OutputUnits::sortedBlocks(read);
  require(names(sorted)=="DIA_A_01_01;DIA_A_01_01;DIA_B_OUTER;DIA_C_02_01;DIA_D_NULL;DIA_E;","engine view order");
  require(OutputUnits::blockByName(sorted,"A")->name=="DIA_A_01_01" &&
          OutputUnits::blockByName(sorted,"DIA_A_01_02")->name=="DIA_B_OUTER" &&
          OutputUnits::blockByName(sorted,"ZZZ")==nullptr,
          "block lookup must keep lower_bound successor behavior");
  require(OutputUnits::message(*OutputUnits::blockByName(sorted,"DIA_D_NULL"))==nullptr,"null message");
  require(OutputUnits::message(*OutputUnits::blockByName(sorted,"DIA_B_OUTER"))->text==nestedText,"nested message bytes");
  const auto messages = OutputUnits::messagesInArchiveOrder(read);
  require(messages.size()==4 && messages[0]->text==std::string("c\0d",3) && messages[1]->text=="first" &&
          messages[2]->text=="second" && messages[3]->text==nestedText,
          "server view: archive definition order, aliases once, raw bytes");
  std::vector<std::string> command = {"outputunits-file","OU.BIN","ou-file.json"};
  if(classic) command.push_back("gothic1");
  const auto options = outputUnitOptions(command);
  require(options.version==version && !options.encoding,"single-file profile without an explicit code page");
  require(BaseImport::convertOutputUnitsFile(ouFile,profileDir/"ou-file.json",options.encoding,options.version)==0 &&
          WorldData::compareZen(own,OutputUnits::readLibrary(profileDir/"ou-file.json")).empty(),
          "one-file conversion must give the same record");
  command.insert(command.begin()+3,"windows-1250");
  const auto polish = outputUnitOptions(command);
  require(polish.version==version && polish.encoding==GothicText::Codepage::Windows1250,"profile and code page are independent");
  require(BaseImport::convertOutputUnitsFile(ouFile,profileDir/"ou-file-pl.json",polish.encoding,polish.version)==0 &&
          OutputUnits::messagesInArchiveOrder(OutputUnits::readLibrary(profileDir/"ou-file-pl.json")).back()->text=="�ą nested\xC2\xA0",
          "Polish single-file OU conversion must decode Windows-1250 before serializing Unicode");

  // The game reads the archive winner while the physical server path selects the loose file.
  auto hostLibrary = std::make_shared<zenkit::CutsceneLibrary>();
  hostLibrary->blocks = {block("LOOSE",atomic(msg("loose","LOOSE.WAV")))};
  const auto hostBytes = serialize(hostLibrary);
  gothicglb::writeFile(loose,hostBytes.data(),hostBytes.size());
  {
  zenkit::Vfs vdf;
  vdf.mkdir("/_WORK/DATA/SCRIPTS/CONTENT/CUTSCENE");
  vdf.mount(zenkit::VfsNode::file("OU.BIN",zenkit::VfsFileDescriptor{bytes.data(),bytes.size(),false}),
            "/_WORK/DATA/SCRIPTS/CONTENT/CUTSCENE");
  auto archive = zenkit::Write::to(game/"Data/OU.VDF");
  vdf.save(archive.get(),version);
  }
  // Reduced exports can omit the executable. World payloads need not be opened.
  const auto dataOnly = profileDir/"data-only";
  fs::create_directories(dataOnly/"Data");
  {
  zenkit::Vfs vdf;
  vdf.mount(zenkit::VfsNode::file(classic ? "WORLD.ZEN" : "NEWWORLD.ZEN",
            zenkit::VfsFileDescriptor{bytes.data(),bytes.size(),false}),"/");
  auto archive = zenkit::Write::to(dataOnly/"Data/worlds.VDF");
  vdf.save(archive.get(),version);
  }
  require(ZenGin::detect(dataOnly)==version,"world archive must identify a data-only export");
  const auto output = profileDir/"outputunits";
  require(BaseImport::convertOutputUnits(game,output,false)==0 && BaseImport::convertOutputUnits(game,output,true)==0,
          "output unit index must reproduce for the selected profile");
  const auto units = OutputUnits::readIndex(output);
  const auto* vfs = units.findVfs("OU.BIN");
  const auto* host = units.serverOuPy();
  require(vfs && vfs->origin=="archive" && vfs->recordSha256==identity,"VDF must reproduce the imported record");
  require(host && host->origin=="host" && host->record!=vfs->record,"loose library must remain distinct");
  const auto hostRecord = OutputUnits::readLibrary(units.path(*host));
  const auto hostMessages = OutputUnits::messagesInArchiveOrder(hostRecord);
  require(hostMessages.size()==1 && hostMessages.front()->text=="loose","loose output unit text");
  if(classic) {
    gothicglb::writeFile(game/"System/Gothic2.exe","test",4);
    rejected=false;
    try { (void)ZenGin::detect(game); } catch(const std::exception&) { rejected=true; }
    require(rejected,"ambiguous ZenGin installation must be rejected");
    }
  fs::resize_file(record,fs::file_size(record)-2);
  rejected = false;
  try { OutputUnits::readLibrary(record); } catch(const std::exception&) { rejected = true; }
  require(rejected,"truncated cutscene library record must be rejected");
  }

  // Sounds: a toy installation with one archive and a _work tree. Selection by request name and the
  // engine's Vfs::find winner (archive over its _work shadow), speech class, one payload for equal bytes
  // across extensions, a tiny .WAV copied as is, no non-audio name selected, an empty installation.
  {
  const auto wav = [](uint16_t tag, uint16_t bits, std::vector<uint8_t> data) {
    std::vector<uint8_t> b;
    const auto u32 = [&b](uint32_t v) { for(int i=0;i<4;++i) b.push_back(uint8_t(v>>(8*i))); };
    const auto u16 = [&b](uint16_t v) { b.push_back(uint8_t(v)); b.push_back(uint8_t(v>>8)); };
    const auto tagged = [&b](const char* t) { b.insert(b.end(),t,t+4); };
    tagged("RIFF"); u32(uint32_t(36+data.size())); tagged("WAVE");
    tagged("fmt "); u32(16); u16(tag); u16(1); u32(44100); u32(44100u*bits/8); u16(uint16_t(bits/8 ? bits/8 : 1)); u16(bits);
    tagged("data"); u32(uint32_t(data.size())); b.insert(b.end(),data.begin(),data.end());
    return b;
    };
  const auto pcm      = wav(1,16,{0x00,0x00,0xff,0x7f,0x00,0x80,0x01,0x00});
  const auto ima      = wav(17,4,{0x00,0x00,0x10,0x00,0x12,0x34,0x56,0x78});
  const std::vector<uint8_t> tiny    = {'R','I','F'};
  const std::vector<uint8_t> shadow  = {'a','r','c','h','i','v','e',' ','c','o','p','y'};
  const std::vector<uint8_t> riffBin = pcm;
  const auto game = dir/"audio-game";
  fs::create_directories(game/"Data");
  fs::create_directories(game/"_work/Data/Sound/SFX");
  {
  zenkit::Vfs vdf;
  vdf.mkdir("/_WORK/DATA/SOUND/SFX");
  vdf.mkdir("/_WORK/DATA/SOUND/SPEECH");
  const auto add = [&vdf](const char* dirName, const char* name, const std::vector<uint8_t>& b) {
    vdf.mount(zenkit::VfsNode::file(name,zenkit::VfsFileDescriptor{reinterpret_cast<const std::byte*>(b.data()),b.size(),false}),dirName);
    };
  add("/_WORK/DATA/SOUND/SFX","A_PCM.WAV",pcm);
  add("/_WORK/DATA/SOUND/SFX","C_SAME.OGG",pcm);
  add("/_WORK/DATA/SOUND/SFX","TINY.WAV",tiny);
  add("/_WORK/DATA/SOUND/SFX","SHADOW.WAV",shadow);
  add("/_WORK/DATA/SOUND/SFX","RIFF.BIN",riffBin);
  add("/_WORK/DATA/SOUND/SPEECH","B_IMA.WAV",ima);
  auto archive = zenkit::Write::to(game/"Data/SOUND.VDF");
  vdf.save(archive.get(),zenkit::GameVersion::GOTHIC_2);
  }
  const std::string hostCopy = "host copy", hostOnly = "host only";
  gothicglb::writeFile(game/"_work/Data/Sound/SFX/SHADOW.WAV",hostCopy.data(),hostCopy.size());
  gothicglb::writeFile(game/"_work/Data/Sound/SFX/HOSTONLY.WAV",hostOnly.data(),hostOnly.size());

  const auto out = dir/"audio-out";
  require(BaseImport::convertAudio(game,out,false)==0 && BaseImport::convertAudio(game,out,true)==0,"audio import and verify");
  const auto index = AudioData::readIndex(out);
  std::string names;
  for(const auto& [name,s]:index.sounds) names += name+";";
  require(names=="A_PCM.WAV;B_IMA.WAV;C_SAME.OGG;HOSTONLY.WAV;SHADOW.WAV;TINY.WAV;","audio selection by request name");
  const auto& a = index.sounds.at("A_PCM.WAV");
  const auto& same = index.sounds.at("C_SAME.OGG");
  require(a.cls=="sound" && index.sounds.at("B_IMA.WAV").cls=="speech" && a.origin=="archive" && a.archive=="SOUND.VDF",
          "audio class and origin");
  require(same.payload==a.payload && same.file==a.file && a.file.size()>4 && a.file.substr(a.file.size()-4)==".wav",
          "equal bytes share the first request's payload file");
  require(index.sounds.at("HOSTONLY.WAV").origin=="host" &&
          index.sounds.at("HOSTONLY.WAV").path=="_work/Data/Sound/SFX/HOSTONLY.WAV","host-only sound");
  require(index.find("a_pcm.wav \t")==&a && index.find(" A_PCM.WAV")==nullptr && index.find("SFX/A_PCM.WAV")==nullptr,
          "audio lookup trims trailing whitespace only, without a basename fallback");
  std::vector<uint8_t> bytes;
  AudioData::readPayload(index,index.sounds.at("SHADOW.WAV"),"SHADOW.WAV",bytes);
  require(bytes==shadow,"the archive copy wins over its _work shadow");
  AudioData::readPayload(index,index.sounds.at("TINY.WAV"),"TINY.WAV",bytes);
  require(bytes==tiny,"tiny sounds are copied as they are");
  AudioData::readPayload(index,a,"A_PCM.WAV",bytes);
  require(bytes==pcm,"payload bytes");

  const auto payload = out/a.file;
  const auto rejectedRead = [&](const char* what) {
    bool failed = false;
    bytes = {1,2,3};
    try { AudioData::readPayload(index,a,"A_PCM.WAV",bytes); }
    catch(const std::exception& e) { failed = std::string(e.what()).find("A_PCM.WAV")!=std::string::npos; }
    require(failed && bytes.empty(),std::string("audio payload must be rejected: ")+what);
    };
  auto altered = pcm;
  altered.back() ^= 1;
  gothicglb::writeFile(payload,altered.data(),altered.size());
  rejectedRead("same size, different bytes");
  gothicglb::writeFile(payload,pcm.data(),pcm.size()-1);
  rejectedRead("resized");
  fs::remove(payload);
  rejectedRead("missing");

  const auto empty = dir/"audio-empty";
  fs::create_directories(empty/"Data");
  fs::create_directories(empty/"_work");
  {
  zenkit::Vfs vdf;
  const std::vector<uint8_t> marker = {1};
  vdf.mount(zenkit::VfsNode::file("FIXTURE.BIN",zenkit::VfsFileDescriptor{reinterpret_cast<const std::byte*>(marker.data()),marker.size(),false}),"/");
  auto archive = zenkit::Write::to(empty/"Data/EMPTY.VDF");
  vdf.save(archive.get(),zenkit::GameVersion::GOTHIC_2);
  }
  require(BaseImport::convertAudio(empty,dir/"audio-empty-out",false)==0 &&
          AudioData::readIndex(dir/"audio-empty-out").sounds.empty(),"an installation without sounds gives an empty index");
  }

  {
  // M1-B music: synthetic playable RIFF (DMSG + DMST + DLS), deterministic MusicRender WAV output,
  // MusicData v2 index/payload SHA-256 verification, failure recording, and empty installation.
  using Bytes = std::vector<uint8_t>;
  const auto put16 = [](Bytes& b, uint16_t v) { b.push_back(uint8_t(v)); b.push_back(uint8_t(v>>8)); };
  const auto put32 = [](Bytes& b, uint32_t v) { for(int i=0; i<4; ++i) b.push_back(uint8_t(v>>(8*i))); };
  const auto put64 = [&](Bytes& b, uint64_t v) { put32(b,uint32_t(v)); put32(b,uint32_t(v>>32)); };
  const auto chunk = [&](const char* id, const Bytes& body) {
    Bytes b(id,id+4);
    put32(b,uint32_t(body.size()));
    b.insert(b.end(),body.begin(),body.end());
    if(body.size()%2)
      b.push_back(0);
    return b;
    };
  const auto list = [&](const char* id, const char* type, std::initializer_list<Bytes> children) {
    Bytes body(type,type+4);
    for(const auto& c:children)
      body.insert(body.end(),c.begin(),c.end());
    return chunk(id,body);
    };
  const auto utf16 = [&](std::u16string_view s) {
    Bytes b;
    for(const auto c:s)
      put16(b,uint16_t(c));
    put16(b,0);
    return b;
    };
  Bytes guid(16,1), partGuid(16,2);

  // Synthetic DLS: 1 mono 44.1kHz PCM16 wave (non-zero triangle), 1 instrument covering all MIDI keys.
  Bytes fmt;
  put16(fmt,1); put16(fmt,1); put32(fmt,44100); put32(fmt,88200); put16(fmt,2); put16(fmt,16);
  Bytes pcmData;
  for(int i=0; i<4096; ++i) {
    const int16_t smp = int16_t((i % 64 < 32 ? 1 : -1) * 12000);
    put16(pcmData,uint16_t(smp));
    }
  Bytes wsmp;
  put32(wsmp,20); put16(wsmp,60); put16(wsmp,0); put32(wsmp,0); put32(wsmp,0); put32(wsmp,0);
  Bytes insh; put32(insh,1); put32(insh,0); put32(insh,0);
  Bytes rgnh;
  for(const uint16_t v:std::initializer_list<uint16_t>{0,127,0,127,0,0})
    put16(rgnh,v);
  Bytes wlnk;
  put16(wlnk,0); put16(wlnk,0); put32(wlnk,0); put32(wlnk,0);
  const auto dls = list("RIFF","DLS ",{
    chunk("dlid",guid),
    list("LIST","wvpl",{list("LIST","wave",{chunk("fmt ",fmt),chunk("data",pcmData)})}),
    list("LIST","lins",{list("LIST","ins ",{
      chunk("insh",insh),
      list("LIST","lrgn",{list("LIST","rgn ",{chunk("rgnh",rgnh),chunk("wlnk",wlnk),chunk("wsmp",wsmp)})})
      })})
    });

  // Synthetic Style: 120 BPM 4/4, 1 band -> BANK.DLS, 1 part with 1 fixed-pitch note, 1 normal pattern.
  Bytes styh = {4,4,4,0};
  {
  const double tempo = 120.0;
  uint64_t bits = 0;
  std::memcpy(&bits,&tempo,sizeof bits);
  put64(styh,bits);
  }
  Bytes dmbi;
  put32(dmbi,0); put32(dmbi,0);
  for(int i=0; i<4; ++i) put32(dmbi,0);
  put32(dmbi,0); put32(dmbi,0x0041u); dmbi.push_back(64); dmbi.push_back(127);
  Bytes refh; refh.insert(refh.end(),guid.begin(),guid.end());
  const auto bankRef = list("LIST","DMRF",{chunk("refh",refh),chunk("guid",guid),chunk("file",utf16(u"BANK.DLS"))});
  const auto band = list("RIFF","DMBD",{
    chunk("guid",guid),
    list("LIST","lbil",{list("LIST","lbin",{chunk("bins",dmbi),bankRef})})
    });
  Bytes prth = {4,4,4,0};
  for(int i=0; i<32; ++i) put32(prth,1);
  prth.insert(prth.end(),partGuid.begin(),partGuid.end());
  put16(prth,1); prth.push_back(0);
  Bytes note;
  put32(note,23);
  put32(note,0); put32(note,1); put32(note,400); put16(note,0); put16(note,60);
  note.push_back(127); note.push_back(0); note.push_back(0); note.push_back(0);
  note.push_back(0); note.push_back(0); note.push_back(1);
  Bytes ptnh = {4,4,4,0};
  ptnh.push_back(0); ptnh.push_back(100); put16(ptnh,0); put16(ptnh,1);
  Bytes prfc; prfc.insert(prfc.end(),partGuid.begin(),partGuid.end()); put16(prfc,0);
  const auto sty = list("RIFF","DMST",{
    chunk("guid",guid), chunk("styh",styh), band,
    list("LIST","part",{chunk("prth",prth),chunk("note",note)}),
    list("LIST","pttn",{chunk("ptnh",ptnh),list("LIST","pref",{chunk("prfc",prfc)})})
    });

  // Synthetic Segment: style track -> STY.STY.
  Bytes segh;
  for(const uint32_t v:std::initializer_list<uint32_t>{1,768,0,0,768,0})
    put32(segh,v);
  Bytes trkh(16,0);
  put32(trkh,0); put32(trkh,0);
  trkh.insert(trkh.end(),{'s','t','t','r',0,0,0,0});
  Bytes stmp; put32(stmp,0);
  const auto styRef = list("LIST","DMRF",{chunk("refh",refh),chunk("guid",guid),chunk("file",utf16(u"STY.STY"))});
  const auto styTrack = list("RIFF","DMTK",{
    chunk("trkh",trkh),
    list("LIST","sttr",{list("LIST","strf",{chunk("stmp",stmp),styRef})})
    });
  const auto seg = list("RIFF","DMSG",{
    chunk("segh",segh), chunk("guid",guid), list("LIST","trkl",{styTrack})
    });

  // Direct MusicRender determinism check.
  MusicRender::Resolver res;
  res.readStyle = [&](std::string_view) { return sty; };
  res.readDls   = [&](std::string_view) { return dls; };
  const auto r1 = MusicRender::renderSegment(seg,res);
  const auto r2 = MusicRender::renderSegment(seg,res);
  require(r1.ok && r2.ok && r1.wavBytes==r2.wavBytes && r1.durationMs>0 &&
          r1.sampleRate==44100 && r1.channels==2,
          "MusicRender must be deterministic: "+r1.failure.value_or("ok"));

  // Full MusicImport v2 round-trip (archive + host + broken segment).
  const auto game = dir/"music-game";
  fs::create_directories(game/"Data");
  fs::create_directories(game/"_work/Data/Music/newworld");
  {
  zenkit::Vfs vdf;
  vdf.mkdir("/_WORK/DATA/MUSIC/NEWWORLD");
  const auto add = [&vdf](const char* name, const Bytes& b) {
    vdf.mount(zenkit::VfsNode::file(name,zenkit::VfsFileDescriptor{reinterpret_cast<const std::byte*>(b.data()),b.size(),false}),
              "/_WORK/DATA/MUSIC/NEWWORLD");
    };
  add("SEG.SGT",seg);
  add("STY.STY",sty);
  add("BANK.DLS",dls);
  const Bytes badSgt = {'b','a','d'};
  add("BAD.SGT",badSgt);
  auto archive = zenkit::Write::to(game/"Data/MUSIC.VDF");
  vdf.save(archive.get(),zenkit::GameVersion::GOTHIC_2);
  }
  gothicglb::writeFile(game/"_work/Data/Music/newworld/HOST.SGT",seg.data(),seg.size());

  const auto out = dir/"music-out";
  require(BaseImport::convertMusic(game,out,false)==0 && BaseImport::convertMusic(game,out,true)==0,"music v2 import and verify");
  const auto index = MusicData::readIndex(out);
  require(index.tracks.size()==3,"music v2 index tracks count");
  const auto* s    = index.find("seg.sgt \t");
  const auto* host = index.find("_WORK/data/Music/NewWorld/host.sgt");
  const auto* bad  = index.find("BAD.SGT");
  require(s!=nullptr && !s->failure && host!=nullptr && !host->failure &&
          bad!=nullptr && bad->failure.has_value() && bad->file.empty(),"music v2 lookups and failure outcome");
  require(s->origin=="archive" && s->archive=="MUSIC.VDF" && host->origin=="host" &&
          s->sha256==host->sha256 && s->file==host->file,"identical segments share rendered WAV payload");

  std::vector<uint8_t> payload;
  MusicData::readPayload(index,*s,"SEG.SGT",payload);
  require(payload==r1.wavBytes,"music v2 payload matches MusicRender WAV");

  const auto wavFile = out/s->file;
  auto altered = payload; altered.back() ^= 1;
  gothicglb::writeFile(wavFile,altered.data(),altered.size());
  bool rejected = false;
  try { MusicData::readPayload(index,*s,"SEG.SGT",altered); }
  catch(const std::exception&) { rejected = altered.empty(); }
  require(rejected,"corrupted music payload must be rejected");
  gothicglb::writeFile(wavFile,payload.data(),payload.size());
  require(MusicData::verifyPayloadFile(index,*s,"SEG.SGT")==wavFile,"restored music payload verifies");

  const auto empty = dir/"music-empty";
  fs::create_directories(empty/"Data");
  fs::create_directories(empty/"_work");
  {
  zenkit::Vfs vdf;
  const std::vector<uint8_t> marker = {1};
  vdf.mount(zenkit::VfsNode::file("FIXTURE.BIN",zenkit::VfsFileDescriptor{reinterpret_cast<const std::byte*>(marker.data()),marker.size(),false}),"/");
  auto archive = zenkit::Write::to(empty/"Data/EMPTY.VDF");
  vdf.save(archive.get(),zenkit::GameVersion::GOTHIC_2);
  }
  require(BaseImport::convertMusic(empty,dir/"music-empty-out",false)==0,"music import of an installation without music");
  const auto emptyIndex = MusicData::readIndex(dir/"music-empty-out");
  require(emptyIndex.tracks.empty(),"an installation without music gives an empty tracks index");
  }

  StressBase::selfTest(dir);
  // Native catalog selection keeps the matching locale and the selected fight identity.
  {
  ProgramData::Index programs;
  programs.sources.resize(4);
  programs.sources[0].recordSha256=StockStoryPrograms::stockProgram;
  programs.sources[1].recordSha256=MenuDefinitions::stockProgram;
  programs.sources[2].recordSha256=BaseImport::sha256("synthetic fight tactics");
  programs.sources[3].recordSha256=BaseImport::sha256("unrelated menu");
  programs.vfs.emplace("FIGHT.DAT",2);
  programs.selections={
    {"GOTHIC.DAT",-1,{}, {},0},
    {"MENU.DAT",-1,{}, {},3},
    {"GOTHIC.DAT", 3,{}, {},0},
    {"MENU.DAT",3,{}, {},1},
    };
  OutputUnits::Index units;
  units.sources.resize(1);
  units.sources[0].sha256=NativeBaseCatalog::russian.outputUnitSha256;
  units.selections.push_back({-1,{}, {}, {},0});
  units.selections.push_back({3,{}, {}, {},0});
  auto expectedCatalog=NativeBaseCatalog::prepare(programs,units);
  {
  const auto& pl=NativeBaseCatalog::polish;
  const auto& ru=NativeBaseCatalog::russian;
  units.sources[0].sha256=pl.outputUnitSha256;
  require(!ProgramData::stockSelection(programs,units),"Russian programs accepted Polish dialogue");
  programs.sources[0].recordSha256=pl.gameSha256;
  require(!ProgramData::stockSelection(programs,units),"Polish game accepted a Russian menu");
  programs.sources[1].recordSha256=pl.menuSha256;
  const auto polish=NativeBaseCatalog::prepare(programs,units);
  require(polish.profile==&pl && polish.language==3 && polish.profile->textEncoding==GothicText::Codepage::Windows1250,
          "Polish programs and dialogue select Windows-1250");
  units.sources[0].sha256=ru.outputUnitSha256;
  require(!ProgramData::stockSelection(programs,units),"Polish programs accepted Russian dialogue");
  units.sources[0].sha256=BaseImport::sha256("unverified Polish dialogue");
  require(!ProgramData::stockSelection(programs,units),"Polish programs accepted unknown dialogue");
  programs.sources[0].recordSha256=ru.gameSha256;
  programs.sources[1].recordSha256=ru.menuSha256;
  }
  units.sources[0].sha256=BaseImport::sha256("custom Russian dialogue");
  const auto custom=NativeBaseCatalog::prepare(programs,units);
  require(custom.profile==&NativeBaseCatalog::russian && custom.outputUnitSha256==units.sources[0].sha256,
          "native catalog preserves custom output units for the original Russian DAT pair");
  for(auto* identity : {&programs.sources[0].recordSha256,&programs.sources[1].recordSha256}) {
    auto savedIdentity=*identity;
    *identity=BaseImport::sha256("unregistered localization");
    bool accepted=false;
    try {
      (void)NativeBaseCatalog::prepare(programs,units);
      accepted=true;
      }
    catch(const std::runtime_error&) {}
    require(!accepted,"native catalog accepted a mixed game, menu and dialogue set");
    *identity=std::move(savedIdentity);
    }
  expectedCatalog.directorFirstId=502;
  expectedCatalog.states={
    {7,"ZS_TEST",8,9},
    {8,"ZS_TEST_LOOP",std::nullopt,std::nullopt},
    {9,"ZS_TEST_END",std::nullopt,std::nullopt},
    {10,"ZS_SINGLE",std::nullopt,std::nullopt},
    {11,"ZS_LOOP_ONLY",12,std::nullopt},
    {12,"ZS_LOOP_ONLY_LOOP",std::nullopt,std::nullopt},
    };
  expectedCatalog.initialState={
    {20,"INTS",std::vector<int32_t>{0,-1,12}},
    {21,"REALS",std::vector<float>{-0.f,1.25f}},
    {22,"STRINGS",std::vector<std::string>{"","Miłość"}},
    {23,"ACTOR",NativeBaseCatalog::Alias::Npc},
    {24,"ITEM",NativeBaseCatalog::Alias::Item},
    };
  expectedCatalog.constants={
    {"CONST_INT",{25,std::vector<int32_t>{2,3}}},
    {"CONST_TEXT",{26,std::vector<std::string>{"example"}}},
    };
  expectedCatalog.identities={{{100,"NPC_TEST"}},{{200,"IT_TEST"}},{{300,"DIA_TEST"}}};
  expectedCatalog.routines={{400,"RTN_START_100"}};
  expectedCatalog.itemCallbacks={{500,"EQUIP_TEST"}};
  expectedCatalog.npcCallbacks={{499,"B_ASSESSDAMAGE"}};
  using ConstructorType = NativeBaseCatalog::NpcConstructorType;
  expectedCatalog.npcConstructor.members={{"C_NPC.ID",{450,1,ConstructorType::Integer}}};
  expectedCatalog.npcConstructor.calls={{"CREATEINVITEM",{451,false,{ConstructorType::Instance,ConstructorType::Integer}}}};
  const auto output=dir/"native-catalog";
  auto plCatalog=expectedCatalog;
  plCatalog.profile=&NativeBaseCatalog::polish;
  plCatalog.outputUnitSha256=plCatalog.profile->outputUnitSha256;
  NativeBaseCatalog::write(output,plCatalog);
  const auto restored=NativeBaseCatalog::read(output);
  require(restored.profile==plCatalog.profile && restored.outputUnitSha256==plCatalog.outputUnitSha256,
          "Polish catalog provenance round trip");
  NativeBaseCatalog::write(output,expectedCatalog);
  const auto catalog=NativeBaseCatalog::read(output);
  require(catalog.profile==expectedCatalog.profile && catalog.outputUnitSha256==expectedCatalog.outputUnitSha256 &&
          catalog.fight==programs.sources[2].recordSha256 && catalog.language==3 && catalog.states==expectedCatalog.states &&
          catalog.directorFirstId==expectedCatalog.directorFirstId &&
          catalog.initialState==expectedCatalog.initialState && catalog.identities==expectedCatalog.identities &&
          catalog.constants==expectedCatalog.constants && catalog.routines==expectedCatalog.routines &&
          catalog.itemCallbacks==expectedCatalog.itemCallbacks && catalog.npcCallbacks==expectedCatalog.npcCallbacks &&
          catalog.npcConstructor==expectedCatalog.npcConstructor &&
          std::signbit(std::get<std::vector<float>>(catalog.initialState[1].value)[0]),
          "native catalog identities, language, NPC phases, constants, routines, callbacks, constructors and initial state round trip");
  const auto stateFile=NativeBaseCatalog::section(output);
  auto invalid=DefinitionJson::read(stateFile);
  {
  invalid["text_encoding"].SetString("windows-1250");
  DefinitionJson::write(stateFile,invalid);
  bool accepted=false;
  try {
    (void)NativeBaseCatalog::read(output);
    accepted=true;
    }
  catch(const std::runtime_error&) {}
  require(!accepted,"native catalog accepted a code page belonging to a different profile");
  for(const auto field : {"profile","text_encoding","game_sha256","menu_sha256","output_units_sha256"})
    invalid.RemoveMember(field);
  invalid["version"].SetInt(9);
  DefinitionJson::write(stateFile,invalid);
  const auto previous=NativeBaseCatalog::read(output);
  require(previous.outputUnitSha256.empty() && previous.profile==catalog.profile && previous.initialState==catalog.initialState,"legacy v9 UTF-8 text and profile");
  NativeBaseCatalog::write(output,catalog);
  invalid=DefinitionJson::read(stateFile);
  }
  invalid["npc_states"][0][2].SetNull();
  DefinitionJson::write(stateFile,invalid);
  bool rejected=false;
  try {
    (void)NativeBaseCatalog::read(output);
    }
  catch(const std::runtime_error&) {
    rejected=true;
    }
  require(rejected,"native catalog rejects a missing link to an existing NPC state phase");
  invalid["npc_states"][0][2].SetUint(8);
  invalid["initial_session_state"][1][0].SetUint(20);
  DefinitionJson::write(stateFile,invalid);
  rejected=false;
  try {
    (void)NativeBaseCatalog::read(output);
    }
  catch(const std::runtime_error& error) {
    rejected=std::string_view(error.what()).find("duplicate or unordered initial state identity")!=std::string_view::npos;
    }
  require(rejected,"native catalog rejects duplicate initial state IDs");
  invalid["initial_session_state"][1][0].SetUint(21);
  invalid["initial_session_state"][1][1].SetString("INTS");
  DefinitionJson::write(stateFile,invalid);
  rejected=false;
  try {
    (void)NativeBaseCatalog::read(output);
    }
  catch(const std::runtime_error& error) {
    rejected=std::string_view(error.what()).find("duplicate or unordered initial state identity")!=std::string_view::npos;
    }
  require(rejected,"native catalog rejects duplicate initial state names");
  invalid["initial_session_state"][1][1].SetString("REALS");
  invalid["item_archetypes"][0][0].SetUint(24);
  DefinitionJson::write(stateFile,invalid);
  rejected=false;
  try {
    (void)NativeBaseCatalog::read(output);
    }
  catch(const std::runtime_error& error) {
    rejected=std::string_view(error.what()).find("invalid or duplicate content identity")!=std::string_view::npos;
    }
  require(rejected,"native catalog separates item archetype IDs and live item aliases");
  invalid["item_archetypes"][0][0].SetUint(200);
  invalid["routines"][0][0].SetUint(25);
  DefinitionJson::write(stateFile,invalid);
  rejected=false;
  try {
    (void)NativeBaseCatalog::read(output);
    }
  catch(const std::runtime_error& error) {
    rejected=std::string_view(error.what()).find("invalid or duplicate constant identity")!=std::string_view::npos;
    }
  require(rejected,"native catalog separates routine IDs and named constants");
  }

  // base_gothic UI export and parity verification.
  {
  const auto uiBase=dir/"ui-base";
  fs::create_directories(uiBase);
  MenuDefinitions::Catalog menuCat;
  {
    MenuDefinitions::Menu mainMenu{};
    mainMenu.back_pic    = "STARTSCREEN.TGA";
    mainMenu.back_world  = "NEWWORLD.ZEN";
    mainMenu.music_theme = "SYS_MENU";
    mainMenu.flags       = static_cast<MenuDefinitions::MenuFlag>(
      MenuDefinitions::MenuFlag::EXCLUSIVE | MenuDefinitions::MenuFlag::SHOW_INFO);
    mainMenu.default_outgame = 0;
    mainMenu.default_ingame  = 1;
    mainMenu.pos_x = 0;
    mainMenu.pos_y = 0;
    mainMenu.dim_x = 8191;
    mainMenu.dim_y = 8191;
    mainMenu.items[0] = "MENUITEM_MAIN_NEWGAME";
    mainMenu.items[1] = "MENUITEM_MAIN_OPTIONS";
    menuCat.menus.emplace("MENU_MAIN",std::move(mainMenu));

    MenuDefinitions::MenuItem newItem{};
    newItem.type        = MenuDefinitions::MenuItemType::TEXT;
    newItem.text[0]     = "New Game";
    newItem.fontname    = "FONT_OLD_20_WHITE.TGA";
    newItem.pos_x       = 0;
    newItem.pos_y       = 2500;
    newItem.dim_x       = 8191;
    newItem.dim_y       = 600;
    newItem.flags       = static_cast<MenuDefinitions::MenuItemFlag>(
      MenuDefinitions::MenuItemFlag::SELECTABLE | MenuDefinitions::MenuItemFlag::CENTERED);
    newItem.on_sel_action[0]   = int32_t(MenuDefinitions::MenuItemSelectAction::START_MENU);
    newItem.on_sel_action_s[0] = "MENU_NEW";
    newItem.on_event_action[0] = int32_t(MenuDefinitions::MenuItemSelectEvent::INIT);
    menuCat.items.emplace("MENUITEM_MAIN_NEWGAME",std::move(newItem));

    MenuDefinitions::MenuItem optItem{};
    optItem.type        = MenuDefinitions::MenuItemType::TEXT;
    optItem.text[0]     = "Options";
    optItem.fontname    = "FONT_OLD_20_WHITE.TGA";
    optItem.pos_x       = 0;
    optItem.pos_y       = 3200;
    optItem.dim_x       = 8191;
    optItem.dim_y       = 600;
    optItem.flags       = MenuDefinitions::MenuItemFlag::SELECTABLE;
    optItem.on_sel_action[0]   = int32_t(MenuDefinitions::MenuItemSelectAction::START_MENU);
    optItem.on_sel_action_s[0] = "MENU_OPTIONS";
    menuCat.items.emplace("MENUITEM_MAIN_OPTIONS",std::move(optItem));

    MenuDefinitions::Menu optMenu{};
    optMenu.back_pic = "MENU_INGAME.TGA";
    optMenu.items[0] = "MENUITEM_VID_RES_CHOICE";
    optMenu.items[1] = "MENUITEM_VID_BRIGHTNESS";
    optMenu.items[2] = "MENUITEM_KEY_JUMP";
    optMenu.items[3] = "MENUITEM_LOG_LIST";
    menuCat.menus.emplace("MENU_OPT_VIDEO",std::move(optMenu));

    MenuDefinitions::MenuItem choiceItem{};
    choiceItem.type     = MenuDefinitions::MenuItemType::CHOICEBOX;
    choiceItem.text[0]  = "640x480|800x600|1920x1080";
    choiceItem.flags    = static_cast<MenuDefinitions::MenuItemFlag>(
      MenuDefinitions::MenuItemFlag::SELECTABLE | MenuDefinitions::MenuItemFlag::HOR_SELECTABLE);
    choiceItem.on_chg_set_option_section = "VIDEO";
    choiceItem.on_chg_set_option         = "zVidResFullscreenX";
    choiceItem.on_sel_action[0]          = int32_t(MenuDefinitions::MenuItemSelectAction::EXECUTE_COMMANDS);
    choiceItem.on_sel_action_s[0]        = "EFFECTS";
    menuCat.items.emplace("MENUITEM_VID_RES_CHOICE",std::move(choiceItem));

    MenuDefinitions::MenuItem sliderItem{};
    sliderItem.type          = MenuDefinitions::MenuItemType::SLIDER;
    sliderItem.user_float[0] = 10.f;
    sliderItem.user_string[0]= "BAR_MISC.TGA";
    sliderItem.flags         = static_cast<MenuDefinitions::MenuItemFlag>(
      MenuDefinitions::MenuItemFlag::SELECTABLE | MenuDefinitions::MenuItemFlag::NEEDS_APPLY);
    menuCat.items.emplace("MENUITEM_VID_BRIGHTNESS",std::move(sliderItem));

    MenuDefinitions::MenuItem keyItem{};
    keyItem.type     = MenuDefinitions::MenuItemType::INPUT;
    keyItem.flags    = MenuDefinitions::MenuItemFlag::SELECTABLE;
    keyItem.on_chg_set_option_section = "KEYS";
    keyItem.on_chg_set_option         = "keyJump";
    menuCat.items.emplace("MENUITEM_KEY_JUMP",std::move(keyItem));

    MenuDefinitions::MenuItem listItem{};
    listItem.type  = MenuDefinitions::MenuItemType::LISTBOX;
    listItem.flags = MenuDefinitions::MenuItemFlag::MULTILINE;
    menuCat.items.emplace("MENUITEM_LOG_LIST",std::move(listItem));

    MenuDefinitions::Action vidAct{MenuDefinitions::Action::Kind::Video, "MENU_OPT_VIDEO"};
    MenuDefinitions::Action applyVid{MenuDefinitions::Action::Kind::ApplyVideoOptions, {}};
    MenuDefinitions::Action applyPerf{MenuDefinitions::Action::Kind::ApplyPerformanceOptions, {}};
    menuCat.actions.emplace(1,std::vector<MenuDefinitions::Action>{vidAct,applyVid,applyPerf});
  }
  const std::string menuSha(NativeBaseCatalog::russian.menuSha256);
  MenuDefinitions::write(uiBase,menuSha,menuCat);
  NativeBaseCatalog::Selection uiSel;
  uiSel.profile          = &NativeBaseCatalog::russian;
  uiSel.outputUnitSha256 = uiSel.profile->outputUnitSha256;
  uiSel.fight            = BaseImport::sha256("ui test fight");
  uiSel.language         = 3;
  uiSel.directorFirstId  = 502;
  uiSel.states           = {{1,"ZS_TEST",std::nullopt,std::nullopt}};
  uiSel.initialState     = {{20,"INTS",std::vector<int32_t>{1}}};
  uiSel.constants        = {{"CONST_INT",{25,std::vector<int32_t>{2}}}};
  uiSel.identities       = {{{100,"NPC_TEST"}},{{200,"IT_TEST"}},{{300,"DIA_TEST"}}};
  uiSel.routines         = {{400,"RTN_TEST"}};
  uiSel.itemCallbacks    = {{500,"EQ_TEST"}};
  uiSel.npcCallbacks     = {{499,"B_TEST"}};
  uiSel.npcConstructor.members = {{"C_NPC.ID",{450,1,NativeBaseCatalog::NpcConstructorType::Integer}}};
  uiSel.npcConstructor.calls   = {{"CREATEINVITEM",{451,false,{NativeBaseCatalog::NpcConstructorType::Instance,NativeBaseCatalog::NpcConstructorType::Integer}}}};
  NativeBaseCatalog::write(uiBase,uiSel);

  BaseGothicUi::exportUi(uiBase);
  BaseGothicUi::verifyUi(uiBase,&menuCat);
  BaseGothicUi::verifyUi(uiBase,nullptr);

  // Verify mod.json has "ui": [...] and menus.json rejects tampered back_tex.
  const auto manifestDoc = DefinitionJson::read(uiBase/"mod.json");
  require(manifestDoc.HasMember("ui") && manifestDoc["ui"].IsArray() && manifestDoc["ui"].Size()==7,
          "base_gothic mod.json ui array exported");
  auto brokenMenus = DefinitionJson::read(uiBase/"ui/menus.json");
  brokenMenus["ui_screens"][0]["back_tex"].SetString("TAMPERED.TGA");
  DefinitionJson::write(uiBase/"ui/menus.json",brokenMenus);
  bool uiRejected = false;
  try {
    BaseGothicUi::verifyUi(uiBase,&menuCat);
    }
  catch(const std::runtime_error&) {
    uiRejected = true;
    }
  require(uiRejected,"BaseGothicUi::verifyUi must reject tampered back_tex");
  }
  {
  const fs::path aiSrc = dir/"ai_src";
  const fs::path aiOut = dir/"ai_out";
  fs::create_directories(aiSrc);
  {
    std::ofstream f(aiSrc/"world.json");
    f << "{\"id\":\"base_gothic\",\"is_gothic_default\":true}\n";
  }
  {
    std::ofstream f(aiSrc/"voices.json");
    f << "{\"hero_voice\":\"15\"}\n";
  }
  BaseGothicAi::exportAi(aiOut,aiSrc);
  require(fs::is_regular_file(aiOut/"ai/world.json"),"BaseGothicAi::exportAi must copy world.json");
  require(fs::is_regular_file(aiOut/"ai/voices.json"),"BaseGothicAi::exportAi must copy voices.json");
  const fs::path emptyOut = dir/"ai_empty";
  BaseGothicAi::exportAi(emptyOut,dir/"missing_ai_src");
  require(!fs::exists(emptyOut/"ai"),"BaseGothicAi::exportAi must be a no-op when source dir is missing");
  }

  {
  // Regression test: Gothic II Speech_Addon.vdf contains CP1252 0xDF ('ß') in
  // DIA_ADDON_SATURAS_HALLO_WEI\xdfTDU_*.WAV, which is invalid UTF-8 and must
  // not be passed to std::filesystem::path on Windows (utf8.manifest).
  const fs::path gothicDir = dir/"non_utf8_vfs";
  fs::create_directories(gothicDir/"Data");
  const std::string rawSpeechName = std::string("DIA_ADDON_SATURAS_HALLO_WEI") + char(0xDF) + "TDU_14_00.WAV";
  const std::string wavPayload(
      "RIFF\x24\x00\x00\x00WAVEfmt \x10\x00\x00\x00\x01\x00\x01\x00"
      "\x44\xac\x00\x00\x88\x58\x01\x00\x02\x00\x10\x00data\x00\x00\x00\x00",44);
  std::vector<uint8_t> vdf;
  auto putU32 = [&](uint32_t v) {
    for(int i=0; i<4; ++i) vdf.push_back(uint8_t((v>>(i*8))&0xFFu));
    };
  auto putEntry = [&](std::string_view name, uint32_t offset, uint32_t size, uint32_t type) {
    require(name.size()<=64,"synthetic VDF entry name too long");
    vdf.insert(vdf.end(),name.begin(),name.end());
    vdf.insert(vdf.end(),64-name.size(),uint8_t(' '));
    putU32(offset);
    putU32(size);
    putU32(type);
    putU32(0);
    };
  constexpr uint32_t catalogOffset = 296;
  constexpr uint32_t entryCount    = 2;
  const uint32_t payloadOffset     = catalogOffset + entryCount*80;
  const uint32_t archiveSize       = payloadOffset + uint32_t(wavPayload.size());
  vdf.insert(vdf.end(),256,uint8_t(0x1A));
  const std::string_view sig("PSVDSC_V2.00\n\r\n\r",16);
  vdf.insert(vdf.end(),sig.begin(),sig.end());
  putU32(entryCount);
  putU32(1);
  putU32(0);
  putU32(archiveSize);
  putU32(catalogOffset);
  putU32(0x50);
  putEntry("SPEECH",1,0,0x80000000u|0x40000000u);
  putEntry(rawSpeechName,payloadOffset,uint32_t(wavPayload.size()),0x40000000u);
  vdf.insert(vdf.end(),wavPayload.begin(),wavPayload.end());
  gothicglb::writeFile(gothicDir/"Data"/"Speech_Addon.vdf",vdf.data(),vdf.size());

  const fs::path modelsOut = dir/"non_utf8_models";
  require(BaseImport::convertModels(gothicDir,modelsOut,false)==0,
          "convertModels must ignore non-UTF8 non-model VFS entries");
  const fs::path audioOut = dir/"non_utf8_audio";
  require(BaseImport::convertAudio(gothicDir,audioOut,false)==0,
          "convertAudio must import non-UTF8 speech VFS entries");
  const auto audioIndex = AudioData::readIndex(audioOut);
  const auto* speechEntry = audioIndex.find(rawSpeechName);
  require(speechEntry!=nullptr && speechEntry->cls=="speech",
          "non-UTF8 VFS WAV must round-trip in audio.json as speech");
  const auto videoId = VideoData::identify(gothicDir);
  require(!videoId.fingerprint.empty(),"VideoData::identify must tolerate non-UTF8 VFS entries");
  }

  ContentPrepare::selfTest(dir);
  fs::remove_all(dir);
  std::cout << "self-test passed\n";
  return 0;
  }

}

int main(int argc, char** argv) {
  try {
    zenkit::Logger::set(zenkit::LogLevel::ERROR,[](auto level,const char* component,const char* message) {
      std::cerr << "ZenKit " << component << ": " << message << '\n';
      BaseImport::onZenkitLog(level,component,message);
      });
#ifdef _WIN32
    const auto rawArgs=FileUtil::windowsArguments(1);
#else
    const std::vector<std::string> rawArgs(argv+1,argv+argc);
#endif
    std::vector<std::string> args;
    args.reserve(rawArgs.size());
    for(size_t i=0; i<rawArgs.size(); ++i) {
      if(rawArgs[i]=="--ai-gamedata" && i+1<rawArgs.size()) {
        BaseGothicAi::setGamedataDir(FileUtil::pathFromUtf8(rawArgs[++i]));
        (void)BaseGothicAi::resolveGamedataDir();
        // A provider inherits the same authored data override as its caller.
#ifdef _WIN32
        require(_wputenv_s(L"GOTHIC_AI_GAMEDATA",FileUtil::pathFromUtf8(rawArgs[i]).c_str())==0,"cannot set gamedata");
#else
        require(setenv("GOTHIC_AI_GAMEDATA",rawArgs[i].c_str(),1)==0,"cannot set gamedata");
#endif
        continue;
        }
      args.push_back(rawArgs[i]);
      }
    const auto path=[&](size_t i) { return FileUtil::pathFromUtf8(args[i]); };
    if(args.size()==1 && args[0]=="formats") {
      std::cout << "{\"base\":\"" << BaseFormatSha256 << "\",\"import_sha256\":\"" << BaseImportSha256
                << "\",\"videos\":\"" << VideoData::formatSha256()
                << "\",\"script_base\":\"native\",\"catalog_version\":" << NativeBaseCatalog::catalogVersion << "}\n";
      return 0;
      }
    if(args.size()==1 && args[0]=="--self-test")
      return selfTest();
    if(args.size()==5 && args[0]=="stress-base" && args[3]=="--meshes" &&
       args[4].size()==1 && args[4][0]>='0' && args[4][0]<='3') {
      stressOwnMeshContent(path(1),path(2),args[4][0]-'0');
      return 0;
      }
    if(const auto stress=StressBase::run(args)) return *stress;
    if(args.size()==2 && args[0]=="prepare") {
      ContentPrepare::prepare(path(1));
      return 0;
      }
    if(const auto cooked=WorldCook::run(args)) return *cooked;
    if(!args.empty() && args[0]=="cook-tree-nanite") {
      if(args.size()!=4 && args.size()!=5) {
        std::cerr << "usage: content-convert cook-tree-nanite <glb|firg> <materials.json> <out> [rig.json]\n";
        return 2;
        }
      cookTreeNanite(path(1),path(2),path(3),args.size()==5 ? path(4) : std::filesystem::path{});
      return 0;
      }
    if(!args.empty() && args[0]=="cook-tree-clod") {
      bool enableVoxels = false;
      float baseVoxelCm = 4.0f, transitionErrorMult = 1.f, crownLevelMult = 0.f;
      const auto positive = [](std::string_view text) {
        size_t used = 0;
        const auto value = std::stof(std::string(text), &used);
        if(used!=text.size() || !std::isfinite(value) || value<=0.f)
          throw std::runtime_error("Expected a positive finite voxel size or transition multiplier");
        return value;
        };
      fs::path voxelSource, shootSource;
      std::string_view crownMotion;
      bool orientedCrown = false;
      std::vector<std::filesystem::path> pos;
      for(size_t i=1; i<args.size(); ++i) {
        if(args[i]=="--voxels") {
          enableVoxels = true;
          } else if(args[i]=="--oriented-crown") {
          if(orientedCrown)
            throw std::runtime_error("Duplicate --oriented-crown");
          orientedCrown = true;
          } else if(args[i]=="--crown-motion" && i+1<args.size()) {
          if(!crownMotion.empty())
            throw std::runtime_error("Duplicate crown motion mode");
          crownMotion = args[++i];
          if(crownMotion!="fixed" && crownMotion!="adaptive")
            throw std::runtime_error("Expected --crown-motion fixed or adaptive");
          } else if((args[i]=="--voxel-source" || args[i]=="--shoots") &&
                    i+1<args.size() && !args[i+1].empty()) {
          auto& source = args[i]=="--shoots" ? shootSource : voxelSource;
          if(!source.empty())
            throw std::runtime_error("Duplicate tree instance list");
          source = path(++i);
          enableVoxels = true;
          } else if(args[i]=="--voxel-cm" && i+1<args.size()) {
          baseVoxelCm = positive(args[++i]);
          enableVoxels = true;
          } else if(args[i]=="--transition-error-mult" && i+1<args.size()) {
          const auto factors = args[++i];
          const auto comma = factors.find(',');
          transitionErrorMult = positive(factors.substr(0,comma));
          crownLevelMult = comma==std::string_view::npos ? 0.f : positive(factors.substr(comma+1));
          enableVoxels = true;
          } else if(args[i].starts_with("--")) {
          pos.clear();
          break;
          } else {
          pos.push_back(path(i));
          }
        }
      if(pos.size()!=3 && pos.size()!=4) {
        std::cerr << "usage: content-convert cook-tree-clod <glb|firg> <materials.json> <target.glb> [rig.json] [--voxels] [--voxel-cm <cm>] [--transition-error-mult <entry>[,<crown-levels>]] [--voxel-source <instances.txt>] [--shoots <instances.txt>] [--crown-motion fixed|adaptive] [--oriented-crown]\n";
        return 2;
        }
      cookTreeClod(pos[0],pos[1],pos[2],pos.size()==4 ? pos[3] : std::filesystem::path{},enableVoxels,baseVoxelCm,
                   transitionErrorMult,voxelSource,shootSource,crownMotion,crownLevelMult,orientedCrown);
      return 0;
      }
    if(!args.empty() && (args[0]=="cook-mesh-lod" || (args.size()>=2 && args[0]=="cluster-lod-census" && args[1]=="--meshes"))) {
      const bool cook = args[0]=="cook-mesh-lod";
      const size_t first = cook ? 1 : 2;
      std::vector<fs::path> roots;
      fs::path output;
      for(size_t i=first; i<args.size(); ++i) {
        if(!cook && i+2==args.size() && args[i]=="--out" && !args[i+1].empty()) {
          output = path(i+1);
          break;
          }
        if(args[i].empty() || args[i].starts_with("--")) {
          roots.clear();
          break;
          }
        roots.push_back(path(i));
        }
      if(roots.empty()) {
        std::cerr << "usage: " << clusterLodCensusUsage;
        return 2;
        }
      runOwnMeshClusterLod(roots,output,cook);
      return 0;
      }
    if(!args.empty() && args[0]=="cluster-lod-census") {
      if(args.size()!=2 && (args.size()!=4 || args[2]!="--out" || args[3].empty())) {
        std::cerr << "usage: " << clusterLodCensusUsage;
        return 2;
        }
      runClusterLodCensus(path(1),args.size()==4 ? path(3) : fs::path());
      return 0;
      }
    if(args.size()==3 && args[0]=="check-particles") {
      const auto result=ParticleContentVm::check(path(1),path(2));
      for(const auto& error:result.errors)
        std::cerr << error << '\n';
      if(!result.errors.empty()) return 1;
      std::cout << args[2] << ": valid (" << result.effects.size() << " particle effects)\n";
      return 0;
      }
    if((args.size()==3 || args.size()==4) && (args[0]=="check-vob-layer" || args[0]=="check-vob-tree")) {
      WorldData::AttachmentGroup group;
      const auto content=args.size()==4 ? path(3) : fs::path();
      const auto result=args[0]=="check-vob-tree" ? VobLayer::readGroup(group,path(1),path(2),ParticleContentVm::nameChecker(),content)
                                                  : VobLayer::check(path(1),path(2),ParticleContentVm::nameChecker(),content);
      for(const auto& error:result.errors)
        std::cerr << error << '\n';
      if(!result.errors.empty()) return 1;
      std::cout << args[2] << ": valid (" << result.added << " added, " << result.removed
                << " removed, " << result.moved << " moved)\n";
      return 0;
      }
    if(args.size()==4 && args[0]=="world-component-layer") {
      const auto manifest=readWorldChunkManifest(path(1));
      const auto base=WorldEntities::Catalogue::open(path(1)/"entities",manifest);
      base.writeLayer(path(3),WorldEntities::Catalogue::open(path(2),manifest));
      return 0;
      }
    if((args.size()==4 || args.size()==5) && args[0]=="world-entities") {
      const auto stats=WorldEntities::writeStandalone(path(1),args[2],path(3),{args.size()==5 ? path(4) : fs::path{},{}});
      std::cout << stats.summary() << "\n";
      return 0;
      }
    if(args.size()==5 && args[0]=="world")
      return publishConversion(path(3),path(4),[&](const auto& out) {
        return BaseImport::convertWorld(path(1),args[2],out,path(4));
        });
    if(args.size()==4 && args[0]=="world")
      return BaseImport::convertWorld(path(1),args[2],path(3));
    if(args.size()==4 && args[0]=="base")
      return publishConversion(path(2),path(3),[&](const auto& out) {
        BaseImport::build(path(1),out,{},path(3));
        return 0;
        });
    if(args.size()==3 && args[0]=="base") {
      BaseImport::build(path(1),path(2));
      return 0;
      }
    if(args.size()==3 && args[0]=="native-base-v3") {
      prepareProgramProjection(path(1),path(2),ProgramProjection::NativeCatalogs);
      return 0;
      }
    if(args.size()==3 && (args[0]=="no-programs-fixture" || args[0]=="native-base")) {
      prepareProgramProjection(path(1),path(2),args[0]=="native-base" ? ProgramProjection::Native
                                                                    : ProgramProjection::TestFixture);
      return 0;
      }
    if(args.size()==3 && (args[0]=="zen" || args[0]=="verify-zen"))
      return BaseImport::convertZen(path(1),path(2),args[0]=="verify-zen");
    if(!args.empty() && args[0]=="build-meshes") {
      if(args.size()!=3)
        throw std::runtime_error("usage: content-convert build-meshes <static GLB directory> <build directory>");
      ContentPrepare::buildMeshes(path(1),path(2));
      return 0;
      }
    if(!args.empty() && args[0]=="build-skin") {
      if(args.size()!=3)
        throw std::runtime_error("usage: content-convert build-skin <model.glb> <model.jsk>");
      ContentPrepare::buildSkin(path(1),path(2));
      return 0;
      }
    if(!args.empty() && args[0]=="pack-meshes") {
      if(args.size()!=4 || (args[3]!="raw" && args[3]!="meshopt"))
        throw std::runtime_error("usage: content-convert pack-meshes <base meshes dir> <cache dir or .gpa file> raw|meshopt");
      ContentPrepare::packMeshes(path(1),path(2),args[3]=="meshopt");
      return 0;
      }
    if(args.size()==3 && (args[0]=="meshes" || args[0]=="verify-meshes"))
      return BaseImport::convertMeshes(path(1),path(2),args[0]=="verify-meshes");
    if(args.size()==3 && (args[0]=="models" || args[0]=="verify-models"))
      return BaseImport::convertModels(path(1),path(2),args[0]=="verify-models");
    if(args.size()==3 && (args[0]=="fonts" || args[0]=="verify-fonts"))
      return BaseImport::convertFonts(path(1),path(2),args[0]=="verify-fonts");
    if(args.size()==3 && (args[0]=="npc-snapshot" || args[0]=="verify-npc-snapshot")) {
      const auto base = fs::weakly_canonical(path(1));
      const auto output = fs::weakly_canonical(path(2));
      const auto relative = output.lexically_relative(base);
      if(relative.empty() || *relative.begin()!="..")
        throw std::runtime_error("NPC snapshot output must be outside the base");
      const auto program = NpcSnapshot::load(base);
      if(args[0]=="verify-npc-snapshot")
        return NpcSnapshot::verify(program,path(2))==0 ? 0 : 1;
      NpcSnapshot::write(program,path(2));
      return 0;
      }
    if(args.size()==3 && (args[0]=="programs" || args[0]=="verify-programs"))
      return BaseImport::convertPrograms(path(1),path(2),args[0]=="verify-programs");
    if(args.size()==3 && (args[0]=="outputunits" || args[0]=="verify-outputunits"))
      return BaseImport::convertOutputUnits(path(1),path(2),args[0]=="verify-outputunits");
    if(args.size()>=3 && args[0]=="outputunits-file") {
      const auto options = outputUnitOptions(args);
      return BaseImport::convertOutputUnitsFile(path(1),path(2),options.encoding,options.version);
      }
    if(args.size()==3 && (args[0]=="audio" || args[0]=="verify-audio"))
      return BaseImport::convertAudio(path(1),path(2),args[0]=="verify-audio");
    if(args.size()==3 && (args[0]=="music" || args[0]=="verify-music"))
      return BaseImport::convertMusic(path(1),path(2),args[0]=="verify-music");
    if(args.size()==3 && (args[0]=="videos" || args[0]=="verify-videos"))
      return VideoData::convert(path(1),path(2),args[0]=="verify-videos");
    if((args.size()==2 || (args.size()==4 && args[2]=="--game")) && (args[0]=="resolve-base" || args[0]=="resolve" || args[0]=="resolve-videos")) {
      const auto installation=path(1);
      // Importers also write detailed reports to cout. Keep stdout exclusively for the result path.
      struct StdoutRedirect {
        std::streambuf* original;
        ~StdoutRedirect() { std::cout.rdbuf(original); }
        } redirect{std::cout.rdbuf(std::cerr.rdbuf())};
      std::ostream output(redirect.original);
      const auto progress=[](std::string_view message) { std::cerr << message << '\n'; };
      fs::path selected;
      const auto* explicitBase=std::getenv("JIVAT_BASE");
      const auto* fingerprint=std::getenv("JIVAT_BASE_FINGERPRINT");
      const auto* videoFingerprint=std::getenv("JIVAT_VIDEOS_FINGERPRINT");
      const bool pinned=args[0]=="resolve-videos" ? videoFingerprint!=nullptr :
                        (explicitBase && *explicitBase) || (fingerprint && *fingerprint);
      if(args.size()==4 && args[3].empty()) throw std::runtime_error("empty game");
      const auto package=Provider::package(installation,args.size()==4 ? args[3] : "",args[0],pinned);
      if(package && (!package->combined || args[0]=="resolve-base")) {
        output << FileUtil::pathToUtf8(package->path) << std::endl;
        return 0;
        }
      BaseStore::Selection base;
      if(package && args[0]=="resolve") {
        const auto identity=BaseStore::nativeCatalogIdentity(package->path,NativeBaseCatalog::catalogVersion);
        base=BaseStore::resolve(installation,{},progress,[&](const auto& temporary) {
          prepareProgramProjection(package->path,temporary,ProgramProjection::NativeCatalogs,true);
          },{.projectedOnly=true,.catalogVersion=NativeBaseCatalog::catalogVersion},&identity);
        }
      else if(args[0]!="resolve-videos") {
        BaseImport::Files archives;
        if((explicitBase && *explicitBase) || !fingerprint || !*fingerprint)
          for(const auto& archive:BaseImport::runtimeArchives(installation))
            if(!archive.mod) archives.emplace_back(archive.name,archive.size);
        if(args[0]=="resolve")
          base=resolveNativeBase(installation,archives,progress,explicitBase && *explicitBase);
        else
          base=resolveCombined(installation,archives,progress);
        }
      if(args[0]!="resolve-videos") {
        if(base.publication.valid()) base.publication.get();
        selected=base.path;
        if(args[0]=="resolve") ContentPrepare::prepareResolved(selected);
        }
      const bool videosDisabled=args[0]=="resolve" && videoFingerprint && !*videoFingerprint;
      if(videosDisabled)
        std::cerr << "video base: disabled by JIVAT_VIDEOS_FINGERPRINT\n";
      else if(args[0]!="resolve-base") {
        try {
          BaseStore::Selection videos;
          if(package) {
            const auto source=installation/"videos";
            videos=BaseStore::resolveVideos(installation,package->path,progress,{},[&](const auto& temporary) {
              fs::copy_file(source/"videos.json",temporary/"videos.json");
              for(const auto& entry:VideoData::readIndex(source))
                fs::copy_file(source/entry.file,temporary/entry.file);
              });
            }
          else {
            videos=BaseStore::resolveVideos(installation,{},progress,{},
              [&](const auto& out) { Provider::gothic2("videos",installation,out); },
              [&] { return VideoData::identify(installation); });
            }
          if(videos.publication.valid()) videos.publication.get();
          if(args[0]=="resolve-videos") selected=videos.path;
          else if(VideoData::readIndex(videos.path).empty())
            std::cerr << "video base: warning: installation contains no videos\n";
          }
        catch(const std::exception& error) {
          if(args[0]!="resolve") throw;
          std::cerr << "video base: warning: " << error.what() << '\n';
          }
        }
      output << FileUtil::pathToUtf8(selected) << std::endl;
      return 0;
      }
    if(args.size()==3 && (args[0]=="sources" || args[0]=="verify-sources"))
      return BaseImport::convertSources(path(1),path(2),args[0]=="verify-sources");
    if(args.size()==3 && (args[0]=="textures" || args[0]=="verify-textures"))
      return BaseImport::convertTextures(path(1),path(2),args[0]=="verify-textures");
    if((args.size()==4 || args.size()==5) && args[0]=="verify-world") {
      return BaseImport::verifyWorld(path(1),args[2],path(3),args.size()==5 ? path(4) : fs::path());
      }
    std::cerr << "usage: content-convert world <gothic dir> <WORLD.ZEN> <dir> [previous entities dir]\n"
                 "       content-convert verify-world <gothic dir> <WORLD.ZEN> <dir> [override]\n"
                 "       content-convert world-component-layer <base world dir> <replacement entities dir> <new components.wclayer>\n"
                 "       content-convert world-entities <standalone world dir> <provider> <new directory> [previous entities dir]\n"
                 "       content-convert check-vob-layer <base world dir> <layer.json> [content dir]\n"
                 "       content-convert check-vob-tree <base root> <tree.json> [content root]\n"
                 "       content-convert check-particles <base root> <content dir>\n"
                 "       content-convert textures|verify-textures|meshes|verify-meshes|zen|verify-zen <gothic dir> <dir>\n"
                 "       content-convert models|verify-models <gothic dir> <dir>\n"
                 "       content-convert fonts|verify-fonts <gothic dir> <dir>\n"
                 "       content-convert npc-snapshot|verify-npc-snapshot <ready base> <dir>\n"
                 "       content-convert programs|verify-programs <gothic dir> <dir>\n"
                 "       content-convert outputunits|verify-outputunits <gothic dir> <dir>\n"
                 "       content-convert outputunits-file <OU.BIN|OU.DAT> <record.json> [windows-1250|windows-1251] [gothic1|gothic2]\n"
                 "       content-convert audio|verify-audio <gothic dir> <dir>\n"
                 "       content-convert music|verify-music <gothic dir> <dir>\n"
                 "       content-convert videos|verify-videos <gothic dir> <dir>\n"
                 "       content-convert resolve-base|resolve-videos|resolve <directory> [--game gothic1|gothic2|gothic3]\n"
                 "       content-convert sources|verify-sources <gothic dir> <dir>\n"
                 "       content-convert base <gothic dir> <dir> [previous base dir]\n"
                 "       content-convert no-programs-fixture <ready stock base> <new dir>\n"
                 "       content-convert native-base <ready stock base> <new dir>\n"
                 "       content-convert native-base-v3 <ready stock base> <new dir>\n"
                 "       content-convert formats\n"
                 "       content-convert build-skin <model.glb> <model.jsk>\n"
                 "       content-convert prepare <combined base>\n"
                 "       content-convert cook-tree-nanite <glb|firg> <materials.json> <out> [rig.json]\n" << StressBase::usage << WorldCook::usage <<
                 "       " << clusterLodCensusUsage <<
                 "       content-convert build-meshes <static GLB directory> <build directory>\n"
                 "       content-convert --self-test\n";
    return 2;
    }
  catch(const std::exception& e) {
    std::cerr << "content-convert: " << e.what() << "\n";
    return 1;
    }
  }
