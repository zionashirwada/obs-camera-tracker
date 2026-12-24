include(FetchContent)
set(FETCHCONTENT_QUIET OFF)
cmake_policy(SET CMP0135 NEW)

set(qt_release https://github.com/obsproject/obs-deps/releases/download/2024-05-08)
if(WIN32)
  FetchContent_Declare(qt URL ${qt_release}/windows-deps-qt6-2024-05-08-x64.zip)
else()
  FetchContent_Declare(qt URL ${qt_release}/macos-deps-qt6-2024-05-08-universal.tar.xz)
endif()
FetchContent_Declare(obs_headers
  URL https://github.com/obsproject/obs-studio/archive/refs/tags/30.2.0.tar.gz
  SOURCE_SUBDIR none)
FetchContent_MakeAvailable(qt obs_headers)
list(PREPEND CMAKE_PREFIX_PATH ${qt_SOURCE_DIR})

add_library(obs INTERFACE)
target_include_directories(obs SYSTEM INTERFACE
  ${obs_headers_SOURCE_DIR}/libobs
  ${obs_headers_SOURCE_DIR}/UI/obs-frontend-api)
if(WIN32)
  foreach(library obs obs-frontend-api)
    execute_process(
      COMMAND ${CMAKE_AR} /nologo /machine:x64 /def:${CMAKE_CURRENT_LIST_DIR}/${library}.def
              /out:${CMAKE_BINARY_DIR}/${library}.lib
      COMMAND_ERROR_IS_FATAL ANY)
    target_link_libraries(obs INTERFACE ${CMAKE_BINARY_DIR}/${library}.lib)
  endforeach()
elseif(APPLE)
  target_link_options(obs INTERFACE -undefined dynamic_lookup)
endif()
