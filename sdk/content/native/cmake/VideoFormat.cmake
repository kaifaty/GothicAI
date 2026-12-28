# P17 is a separate part: none of these files enter BASE_FORMAT_INPUTS.
# The SDK move changed paths and build wiring only. Keep the published P17
# identity for exactly this recipe. Changes to any codec input still get a new ID.
set(VIDEO_P17_ID "0b9a42ab744bf61540f282602175cd1f4a9e8e21e3f4ad9b9ba380c510784e77")
if(BASE_READER_ONLY)
  set(VIDEO_FORMAT_SHA256 "${VIDEO_P17_ID}")
  return()
endif()
if(NOT DEFINED VIDEO_ROOT)
  get_filename_component(VIDEO_ROOT "${CMAKE_CURRENT_LIST_DIR}/.." ABSOLUTE)
endif()
set(VIDEO_FORMAT_INPUTS
  common/videodata.h common/videodata.cpp ../../../converters/zengin/videoimport.cpp common/videoio.h common/bink/video.h common/bink/video.cpp
  common/bink/frame.h common/bink/frame.cpp common/sha256.h common/sha256.cpp
  lib/miniz/miniz.h lib/miniz/miniz.c cmake/VideoImport.cmake)
list(SORT VIDEO_FORMAT_INPUTS)
set(VIDEO_FORMAT_SUMS "")
foreach(input IN LISTS VIDEO_FORMAT_INPUTS)
  if(NOT CMAKE_SCRIPT_MODE_FILE)
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${VIDEO_ROOT}/${input}")
  endif()
  file(SHA256 "${VIDEO_ROOT}/${input}" sum)
  string(APPEND VIDEO_FORMAT_SUMS "${input} ${sum}\n")
endforeach()
string(SHA256 VIDEO_FORMAT_SHA256 "${VIDEO_FORMAT_SUMS}")
if(VIDEO_FORMAT_SHA256 STREQUAL "6c861b8d716762efeee9bac2b384fcea3626fbdef783e73f00d2b25dae54e7b5")
  set(VIDEO_FORMAT_SHA256 "${VIDEO_P17_ID}")
endif()
if(CMAKE_SCRIPT_MODE_FILE)
  execute_process(COMMAND "${CMAKE_COMMAND}" -E echo "${VIDEO_FORMAT_SHA256}")
endif()
