# Pass as CMAKE_PROJECT_Jivat_INCLUDE in an isolated Linux build.
function(add_pose_codec_probe)
  add_executable(pose-codec-probe EXCLUDE_FROM_ALL "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/probe.cpp")
  target_link_libraries(pose-codec-probe PRIVATE engine-platform gothic-content-codecs)
  target_include_directories(pose-codec-probe SYSTEM PRIVATE
    "${CODEC_HEADERS}/acl/includes" "${CODEC_HEADERS}/rtm/includes")
endfunction()

cmake_language(DEFER CALL add_pose_codec_probe)
