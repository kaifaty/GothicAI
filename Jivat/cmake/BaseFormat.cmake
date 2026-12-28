# Reader contract of the verified v2 catalogue. Bump only for incompatible data.
set(BASE_FORMAT_SHA256 "54b59a8c9c79685a98d3d8f3d06ef6e14bdb5383002a92620262d27442bd2340")
# Changing the edition, output policy or parser build options requires a new profile.
set(BASE_IMPORT_PROFILE "gothic2-notr:combined:all-locales:precise-fp:v1")
if(NOT DEFINED BASE_ROOT)
  get_filename_component(BASE_ROOT "${CMAKE_CURRENT_LIST_DIR}/.." ABSOLUTE)
endif()
include("${CMAKE_CURRENT_LIST_DIR}/NpcSnapshot.cmake")
npc_snapshot_fields("${BASE_ROOT}" BASE_NPC_FIELDS BASE_ITEM_FIELDS)
set(BASE_SOURCES
  common/worldentities.cpp common/import/worldentities.cpp
  common/baseidentity.cpp common/sha256.cpp ../converters/zengin/baseimport.cpp ../converters/zengin/basesources.cpp ../converters/zengin/profile.cpp common/basemusic.c common/worldchunks.cpp common/worlddata.cpp common/modeldata.cpp common/fontdata.cpp
  common/programdata.cpp common/outputunits.cpp common/audiodata.cpp common/basemesh.cpp common/gothicglb.cpp common/gltfmesh.cpp ../converters/zengin/asset/fromzenkit.cpp ../converters/zengin/asset/worldfromzenkit.cpp ../converters/zengin/asset/modelfromzenkit.cpp ../converters/zengin/asset/programfromzenkit.cpp
  # The game's own path helpers, Dx8 file search and Dx8 parsers, owned here once.
  common/utils/fileutil.cpp common/dmusic/sourcefile.cpp common/dmusic/riff.cpp common/dmusic/segment.cpp common/dmusic/track.cpp
  common/dmusic/style.cpp common/dmusic/band.cpp common/dmusic/reference.cpp common/dmusic/info.cpp common/dmusic/pattern.cpp
  # P16: the Dx8 DLS parser with its SoundFont/Hydra finalization, and both music record codecs.
  common/dmusic/dlscollection.cpp common/dmusic/wave.cpp common/dmusic/soundfont.cpp common/dmusic/hydra.cpp
  common/musicdata.cpp common/dmusic/musicrecord.cpp common/musicnative.c common/musicnativeimport.c
  common/import/itemdefinitions.cpp common/itemdefinitions.cpp common/import/routinedefinitions.cpp common/routinedefinitions.cpp common/npcdefinitions.cpp common/placementdefinitions.cpp common/activitydefinitions.cpp
  common/npchelperdefinitions.cpp common/asset/npchelperdefinitions.cpp
  common/game/definitions/fightdefinitiondata.cpp common/import/fightdefinitions.cpp
  common/game/definitions/menudefinitions.cpp common/import/menudefinitions.cpp
  common/game/definitions/cameradefinitiondata.cpp common/import/cameradefinitions.cpp
  common/game/definitions/sfxdefinitiondata.cpp common/import/sfxdefinitions.cpp
  common/game/definitions/musicdefinitiondata.cpp common/import/musicthemedefinitions.cpp
  common/game/definitions/effectdefinitiondata.cpp common/import/effectdefinitions.cpp
  common/import/storygraph.cpp
  common/import/dialoginfodata.cpp common/game/definitions/dialoginfodata.cpp
  common/import/questclosuredata.cpp common/game/definitions/questclosuredata.cpp
  common/import/npcworlddata.cpp common/game/definitions/npcworlddata.cpp
  common/import/tradeinventorydata.cpp common/game/definitions/tradeinventorydata.cpp
  common/import/stockstoryprograms.cpp common/game/definitions/symbolcatalog.cpp
  common/import/deathtrophydefinitions.cpp common/game/definitions/deathtrophydefinitions.cpp
  common/dmusic/directmusic.cpp common/dmusic/directmusicimport.cpp common/dmusic/dlsruntime.cpp common/dmusic/mixer.cpp common/dmusic/music.cpp common/dmusic/patternlist.cpp common/dmusic/styleruntime.cpp common/dmusic/waveruntime.cpp common/import/musicrender.cpp
  common/import/basegothicexport.cpp common/import/basegothic_ui.cpp common/import/basegothic_effects.cpp common/import/basegothic_rules.cpp common/import/basegothic_routines.cpp common/import/basegothic_story.cpp)
set(BASE_NATIVE_IO
  lib/Tempest/Engine/io/rfile.cpp lib/Tempest/Engine/io/idevice.cpp lib/Tempest/Engine/utility/dir.cpp
  lib/Tempest/Engine/utility/textcodec.cpp lib/Tempest/Engine/exceptions/exception.cpp
  lib/Tempest/Engine/io/memreader.cpp lib/Tempest/Engine/io/memwriter.cpp lib/Tempest/Engine/io/odevice.cpp
  lib/Tempest/Engine/io/wfile.cpp lib/Tempest/Engine/utility/log.cpp)
if(BASE_READER_ONLY)
  set(BASE_IMPORT_SHA256 "")
  return()
endif()
if(CMAKE_SCRIPT_MODE_FILE)
  set(BASE_FORMAT_CONFIGURE_DEPENDS)
else()
  set(BASE_FORMAT_CONFIGURE_DEPENDS CONFIGURE_DEPENDS)
endif()
file(GLOB_RECURSE BASE_FORMAT_INPUTS ${BASE_FORMAT_CONFIGURE_DEPENDS} RELATIVE "${BASE_ROOT}"
  "${BASE_ROOT}/common/asset/*.h" "${BASE_ROOT}/../converters/zengin/asset/fromzenkit.h"
  "${BASE_ROOT}/common/import/npcsnapshot.*" "${BASE_ROOT}/common/daedalus/*" "${BASE_ROOT}/common/world/records/*"
  "${BASE_ROOT}/common/game/definitions/nativebasecatalog.*" "${BASE_ROOT}/common/game/definitions/nativeworldplacement.*"
  "${BASE_ROOT}/tools/nativebasecatalogimport.*" "${BASE_ROOT}/tools/nativeworldplacementimport.*"
  "${BASE_ROOT}/../converters/zengin/vendor/ZenKit/src/*" "${BASE_ROOT}/../converters/zengin/vendor/ZenKit/include/*"
  "${BASE_ROOT}/../converters/zengin/vendor/ZenKit/vendor/libsquish/*.h" "${BASE_ROOT}/../converters/zengin/vendor/ZenKit/vendor/libsquish/*.cpp"
  "${BASE_ROOT}/lib/rapidjson/include/*.h"
  "${BASE_ROOT}/lib/dmusic/src/*" "${BASE_ROOT}/lib/dmusic/include/*"
  "${BASE_ROOT}/lib/Tempest/Engine/io/*" "${BASE_ROOT}/lib/Tempest/Engine/utility/*" "${BASE_ROOT}/lib/Tempest/Engine/exceptions/*")
# One list for every build topology: the format digest never depends on which targets exist.
# Runtime chunk reading (worldchunksruntime.*) is deliberately outside this
# fingerprint: changing residency metadata or reading must not reimport the base.
list(APPEND BASE_FORMAT_INPUTS ${BASE_SOURCES} ${BASE_NATIVE_IO}
  ../converters/zengin/profile.h common/worldentities.h common/sceneinstance.h common/import/worldsource.h common/import/worldentities.h
  common/sha256.h common/baseimport.h common/baseidentity.h common/basemusic.h common/worldchunks.h common/worlddata.h common/modeldata.h common/fontdata.h common/programdata.h common/programdatajson.h common/import/programcodec.cpp common/outputunits.h common/audiodata.h common/basemesh.h
  common/gothicglb.h common/gltfmesh.h common/utils/fileutil.h common/dmusic/sourcefile.h common/dmusic/riff.h common/dmusic/segment.h
  common/dmusic/track.h common/dmusic/style.h common/dmusic/band.h common/dmusic/reference.h common/dmusic/info.h common/dmusic/pattern.h
  common/dmusic/structs.h common/dmusic/dlscollection.h common/dmusic/wave.h common/dmusic/soundfont.h common/dmusic/hydra.h
  common/musicdata.h common/dmusic/musicrecord.h common/dmusic/directmusic.h common/dmusic/mixer.h common/dmusic/music.h common/dmusic/patternlist.h common/import/musicrender.h common/musicnative.h lib/TinySoundFont/tsf.h lib/Tempest/Engine/sound/sound.h
  lib/Tempest/Engine/include/Tempest/Sound lib/Tempest/Engine/include/Tempest/MemReader lib/Tempest/Engine/include/Tempest/MemWriter
  lib/Tempest/Engine/include/Tempest/ODevice lib/Tempest/Engine/include/Tempest/Log
  lib/Tempest/Engine/system/platform.h lib/Tempest/Engine/include/Tempest/File lib/Tempest/Engine/include/Tempest/Dir
  lib/Tempest/Engine/include/Tempest/TextCodec lib/Tempest/Engine/include/Tempest/Except lib/Tempest/Engine/include/Tempest/IDevice
  lib/Tempest/Engine/include/Tempest/Platform lib/cgltf/cgltf.h lib/miniz/miniz.h lib/miniz/miniz.c
  common/itemdefinitions.h common/routinedefinitions.h common/npcdefinitions.h common/asset/npcdefinitions.h common/import/npcdefinitions.cpp common/asset/placementdefinitions.h common/placementdefinitions.h common/game/placementdefinitionruntime.h common/import/placementdefinitions.cpp common/activitydefinitions.h common/import/activitydefinitions.cpp cmake/NpcSnapshot.cmake)
list(APPEND BASE_FORMAT_INPUTS common/npchelperdefinitions.h common/import/npchelperdefinitions.cpp common/definitionjson.h
  common/game/definitions/fightdefinitiondata.h common/game/definitions/fightdefinitioncapture.h common/game/fighttactic.h common/records/definitions.h
  common/import/gameplaydefinitions.cpp common/game/definitions/gameplaydefinitions.h
  common/game/definitions/questclosuredata.h
  common/game/definitions/dialoginfodata.h common/game/definitions/npcworlddata.h
  common/game/definitions/tradeinventorydata.h
  common/game/definitions/menudefinitions.h common/game/definitions/menurecord.h
  common/game/definitions/cameradefinitiondata.h common/game/definitions/sfxdefinitiondata.h
  common/game/definitions/musicdefinitiondata.h common/game/definitions/effectdefinitiondata.h)
list(APPEND BASE_FORMAT_INPUTS common/game/definitions/symbolcatalog.h common/game/definitions/stockstoryprograms.h common/game/definitions/stockstoryprograms.cpp
  common/game/definitions/deathtrophydefinitions.h common/import/basegothicexport.h common/import/basegothic_ui.h
  common/import/basegothic_effects.h common/import/basegothic_rules.h common/import/basegothic_routines.h common/import/basegothic_story.h
  ai_bridge/storygraph/bytecode.h ai_bridge/storygraph/bytecode.cpp
  ai_bridge/storygraph/program.h ai_bridge/storygraph/program.cpp ai_bridge/storygraph/vocab.h
  ai_bridge/storygraph/expr.h ai_bridge/storygraph/expr.cpp ai_bridge/storygraph/exprjson.h ai_bridge/storygraph/exprjson.cpp ai_bridge/storygraph/exprjsonwrite.h
  common/stocklanguage.h common/utils/codepage.h common/utils/utf8.h common/utils/ascii.h)
list(APPEND BASE_FORMAT_INPUTS ai_bridge/storygraph/graphjson.h ai_bridge/storygraph/graphjson.cpp
  ai_bridge/storygraph/lifter.h ai_bridge/storygraph/lifter.cpp
  ai_bridge/storygraph/model.h ai_bridge/storygraph/model.cpp
  ai_bridge/storygraph/predicates.h ai_bridge/storygraph/predicates.cpp)
list(APPEND BASE_FORMAT_INPUTS common/import/armorprofile.h common/import/landscapematerial.h)
list(REMOVE_DUPLICATES BASE_FORMAT_INPUTS)
set(BASE_IMPORT_SUMS "")
foreach(input IN LISTS BASE_FORMAT_INPUTS)
  if(NOT CMAKE_SCRIPT_MODE_FILE)
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${BASE_ROOT}/${input}")
  endif()
  file(SHA256 "${BASE_ROOT}/${input}" sum)
  # Moving a source directory leaves the implementation key intact.
  get_filename_component(name "${input}" NAME)
  list(APPEND BASE_IMPORT_SUMS "${name} ${sum}")
endforeach()
list(SORT BASE_IMPORT_SUMS)
string(SHA256 item_sum "${BASE_ITEM_FIELDS}")
string(SHA256 npc_sum "${BASE_NPC_FIELDS}")
string(SHA256 BASE_IMPORT_SHA256
  "${BASE_FORMAT_SHA256}\n${BASE_IMPORT_PROFILE}\n${BASE_IMPORT_SUMS}\n${item_sum}\n${npc_sum}")
if(CMAKE_SCRIPT_MODE_FILE)
  set(result "${BASE_FORMAT_SHA256}")
  if(PRINT_BASE_IMPORT)
    string(APPEND result " ${BASE_IMPORT_SHA256}")
  endif()
  execute_process(COMMAND "${CMAKE_COMMAND}" -E echo "${result}")
endif()
