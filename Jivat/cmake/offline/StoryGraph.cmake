add_library(StoryGraphRuntime STATIC
  "${STORY_ROOT}/expr.cpp" "${STORY_ROOT}/expr.h"
  "${STORY_ROOT}/exprjson.cpp" "${STORY_ROOT}/exprjson.h" "${STORY_ROOT}/exprjsonwrite.h"
  "${STORY_ROOT}/predicates.cpp" "${STORY_ROOT}/predicates.h"
  "${STORY_ROOT}/nativeexec.cpp" "${STORY_ROOT}/nativeexec.h" "${STORY_ROOT}/execcore.h"
  "${STORY_ROOT}/program.h" "${STORY_ROOT}/vocab.h"
  "${COMMON_ROOT}/game/definitions/stockstoryprograms.cpp"
  "${COMMON_ROOT}/game/definitions/stockstoryprograms.h")
target_include_directories(StoryGraphRuntime PUBLIC "${STORY_ROOT}" "${STORY_ROOT}/..")
target_include_directories(StoryGraphRuntime PRIVATE "${COMMON_ROOT}")
target_include_directories(StoryGraphRuntime SYSTEM PUBLIC "${RAPIDJSON_INCLUDE_DIR}")

add_library(StoryGraphLift STATIC
  "${STORY_ROOT}/bytecode.cpp" "${STORY_ROOT}/bytecode.h"
  "${STORY_ROOT}/lifter.cpp" "${STORY_ROOT}/lifter.h")
target_link_libraries(StoryGraphLift PUBLIC StoryGraphRuntime gothic-script-data)

add_library(StoryGraph STATIC
  "${STORY_ROOT}/eval.cpp" "${STORY_ROOT}/eval.h"
  "${STORY_ROOT}/exec.cpp" "${STORY_ROOT}/exec.h"
  "${STORY_ROOT}/graphjson.cpp" "${STORY_ROOT}/graphjson.h"
  "${STORY_ROOT}/model.cpp" "${STORY_ROOT}/model.h"
  "${STORY_ROOT}/program.cpp")
target_link_libraries(StoryGraph PUBLIC StoryGraphLift gothic-script-state)
target_link_libraries(StoryGraph PRIVATE gothic-record-codecs)

if(NOT MSVC)
  target_compile_options(StoryGraphRuntime PRIVATE -Wall -Wconversion -Werror)
  target_compile_options(StoryGraphLift PRIVATE -Wall -Wconversion -Werror)
  target_compile_options(StoryGraph PRIVATE -Wall -Wconversion -Werror)
endif()
