# Inject only into the standalone V4.5 build selected by Build.ps1.
function(add_forest_probe)
  if(NOT TARGET engine-island-lib OR JIVAT_ENABLE_FRAME_PROFILE OR
     NOT EXISTS "${CMAKE_SOURCE_DIR}/common/graphics/clustershoots.cpp")
    message(FATAL_ERROR "The forest probe requires V4.5 with profiling disabled")
  endif()
  add_executable(Forest EXCLUDE_FROM_ALL "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/Forest.cpp")
  target_link_libraries(Forest PRIVATE engine-island-lib meshoptimizer miniz)
  add_dependencies(Forest island-data)
endfunction()
cmake_language(DEFER CALL add_forest_probe)
