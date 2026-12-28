get_filename_component(RUNTIME_CLIENT_ROOT "${CMAKE_CURRENT_LIST_DIR}/.." ABSOLUTE)
get_filename_component(BASE_ROOT "${CMAKE_CURRENT_LIST_DIR}/../../sdk/content/native" ABSOLUTE)
include("${CMAKE_CURRENT_LIST_DIR}/../../sdk/content/native/cmake/RuntimeBindingRecipe.cmake")
