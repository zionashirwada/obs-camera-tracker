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
if(WIN32)
  set(nuget https://api.nuget.org/v3-flatcontainer)
  FetchContent_Declare(onnxruntime DOWNLOAD_NAME onnxruntime.zip
    URL ${nuget}/microsoft.ml.onnxruntime.directml/1.24.4/microsoft.ml.onnxruntime.directml.1.24.4.nupkg)
  FetchContent_Declare(directml DOWNLOAD_NAME directml.zip
    URL ${nuget}/microsoft.ai.directml/1.15.4/microsoft.ai.directml.1.15.4.nupkg)
  FetchContent_MakeAvailable(directml)
else()
  FetchContent_Declare(onnxruntime
    URL https://github.com/microsoft/onnxruntime/releases/download/v1.24.4/onnxruntime-osx-arm64-1.24.4.tgz)
endif()
FetchContent_MakeAvailable(qt obs_headers onnxruntime)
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

set(runtime_dir ${CMAKE_BINARY_DIR}/_deps/runtime)
function(fetch_model path hash url)
  file(DOWNLOAD ${url} ${path} EXPECTED_HASH SHA256=${hash} SHOW_PROGRESS)
endfunction()
set(opencv_zoo https://media.githubusercontent.com/media/opencv/opencv_zoo/main/models)
fetch_model(${runtime_dir}/face.onnx ebafce4e3c118d6554634be5c27ab333b4c047a9a8c3faf1d7cf93101c22f0f0
  ${opencv_zoo}/face_detection_yunet/face_detection_yunet_2026may.onnx)
fetch_model(${runtime_dir}/identity.onnx 0ba9fbfa01b5270c96627c4ef784da859931e02f04419c829e83484087c34e79
  ${opencv_zoo}/face_recognition_sface/face_recognition_sface_2021dec.onnx)
set(original_people_model ${CMAKE_BINARY_DIR}/_deps/models/people.onnx)
fetch_model(${original_people_model} 8fb5633f433f10728d831158dee19fbcae3b654b231371b59f2e7a405d4642a0
  https://github.com/PINTO0309/DEIM/releases/download/onnx/deim_hgnetv2_s_wholebody28_ft_1250query.onnx)
find_package(Python3 REQUIRED COMPONENTS Interpreter)
execute_process(
  COMMAND ${Python3_EXECUTABLE} -I ${CMAKE_CURRENT_LIST_DIR}/fix_people_model.py ${original_people_model} ${runtime_dir}/people.onnx
  COMMAND_ERROR_IS_FATAL ANY)

add_library(onnxruntime INTERFACE)
if(WIN32)
  target_include_directories(onnxruntime SYSTEM INTERFACE
    ${onnxruntime_SOURCE_DIR}/build/native/include ${directml_SOURCE_DIR}/include)
  target_link_libraries(onnxruntime INTERFACE d3d12 dxgi)
  file(COPY ${onnxruntime_SOURCE_DIR}/runtimes/win-x64/native/onnxruntime.dll
    ${directml_SOURCE_DIR}/bin/x64-win/DirectML.dll DESTINATION ${runtime_dir})
else()
  target_include_directories(onnxruntime SYSTEM INTERFACE ${onnxruntime_SOURCE_DIR}/include)
  file(COPY_FILE ${onnxruntime_SOURCE_DIR}/lib/libonnxruntime.1.24.4.dylib ${runtime_dir}/libonnxruntime.dylib ONLY_IF_DIFFERENT)
endif()
