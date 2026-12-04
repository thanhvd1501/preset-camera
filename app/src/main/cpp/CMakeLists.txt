cmake_minimum_required(VERSION 3.22.1)
project(PresetCam LANGUAGES C CXX)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

set(CMAKE_POSITION_INDEPENDENT_CODE ON)
if(MSVC)
    set(native_options /GR- /EHs-c- /utf-8 /constexpr:steps2000000)
else()
    set(native_options -fno-exceptions -fno-rtti)
endif()
add_subdirectory(third_party)
find_package(Threads REQUIRED)
add_library(preset_core STATIC
    common/plut_format.h common/neon_math.h common/thread_pool.h common/utf8.h
    parser/lightroom_params.h parser/lightroom_params.cpp
    parser/xmp_parser.cpp parser/lrtemplate_parser.cpp parser/cube_parser.cpp
    parser/batch_importer.h parser/batch_importer.cpp
    color/lut.h color/color_pipeline.h color/color_pipeline.cpp color/lut_baker.cpp
    cache/storage.h cache/file_io.cpp cache/index_store.cpp
    capture/strip_encoder.c
    cache/sample_thumb_128.h cache/thumbnail.cpp)
target_include_directories(preset_core PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
target_compile_options(preset_core PRIVATE "$<$<COMPILE_LANGUAGE:CXX>:${native_options}>")
target_link_libraries(preset_core PUBLIC Threads::Threads pugixml miniz presetcam_jpeg)

if(NOT ANDROID)
    enable_testing()
    foreach(test contract_smoke preset_tests renderer_tests capture_tests)
        add_executable(${test} tests/${test}.cpp)
        target_compile_options(${test} PRIVATE ${native_options})
        target_link_libraries(${test} PRIVATE preset_core)
    endforeach()
    add_test(NAME contract_smoke COMMAND contract_smoke)
    add_test(NAME capture_pipeline COMMAND capture_tests)
    add_test(NAME renderer_policy COMMAND renderer_tests)
    foreach(suite parsers cube color storage batch)
        add_test(NAME preset_${suite} COMMAND preset_tests ${suite})
    endforeach()
    return()
endif()

add_library(presetcam_native SHARED jni_bridge.cpp
    capture/hardware_capture.cpp capture/yuv_fallback.cpp
    egl/egl_core.cpp egl/render_thread.cpp gl/lut_cache.cpp gl/shader_cache.cpp)
target_compile_options(presetcam_native PRIVATE ${native_options}
    "$<$<CONFIG:Release,RelWithDebInfo>:-O3;-fvisibility=hidden;-flto=thin>")
# Parsers validate finite input, so retain IEEE semantics in the core.
target_compile_options(preset_core PRIVATE
    "$<$<CONFIG:Release,RelWithDebInfo>:-O3;-fvisibility=hidden;-flto=thin>")
target_link_options(presetcam_native PRIVATE -Wl,--exclude-libs,ALL
    -Wl,-z,max-page-size=16384 -Wl,-z,common-page-size=16384
    "$<$<CONFIG:Release,RelWithDebInfo>:-flto=thin;-Wl,--gc-sections>")
target_link_libraries(presetcam_native PRIVATE preset_core GLESv3 EGL android nativewindow log m)
