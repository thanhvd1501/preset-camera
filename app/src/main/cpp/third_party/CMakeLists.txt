if(NOT DEFINED CMAKE_POLICY_VERSION_MINIMUM)
    set(CMAKE_POLICY_VERSION_MINIMUM 3.5)
endif()
include(FetchContent)
include(ExternalProject)

# A local checkout named after the dependency takes precedence over the archive.
function(presetcam_source name repo tag)
    if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/${name}/CMakeLists.txt")
        set(${name}_source "${CMAKE_CURRENT_SOURCE_DIR}/${name}" PARENT_SCOPE)
        return()
    endif()
    # Android pins CMake 3.22.1. The timestamp option was introduced in 3.24.
    if(CMAKE_VERSION VERSION_GREATER_EQUAL 3.24)
        set(timestamp_option DOWNLOAD_EXTRACT_TIMESTAMP TRUE)
    endif()
    FetchContent_Declare(${name} URL "https://github.com/${repo}/archive/refs/tags/${tag}.tar.gz"
        ${timestamp_option})
    FetchContent_GetProperties(${name})
    if(NOT ${name}_POPULATED)
        FetchContent_Populate(${name})
    endif()
    set(${name}_source "${${name}_SOURCE_DIR}" PARENT_SCOPE)
endfunction()

presetcam_source(pugixml zeux/pugixml v1.14)
add_library(pugixml STATIC "${pugixml_source}/src/pugixml.cpp")
target_compile_definitions(pugixml PUBLIC PUGIXML_NO_EXCEPTIONS PUGIXML_NO_STL)
target_compile_options(pugixml PRIVATE ${native_options})
target_include_directories(pugixml PUBLIC "${pugixml_source}/src")

presetcam_source(miniz richgel999/miniz 3.0.2)
set(BUILD_SHARED_LIBS OFF CACHE BOOL "" FORCE)
set(AMALGAMATE_SOURCES ON CACHE BOOL "" FORCE)
add_subdirectory("${miniz_source}" miniz-build EXCLUDE_FROM_ALL)

presetcam_source(libjpeg-turbo libjpeg-turbo/libjpeg-turbo 3.1.0)
set(jpeg_build "${CMAKE_CURRENT_BINARY_DIR}/jpeg-build")
set(jpeg_name turbojpeg)
if(MSVC)
    set(jpeg_name turbojpeg-static)
endif()
set(jpeg_filename "${CMAKE_STATIC_LIBRARY_PREFIX}${jpeg_name}${CMAKE_STATIC_LIBRARY_SUFFIX}")
set(jpeg_archive "${jpeg_build}/${jpeg_filename}")
if(CMAKE_CONFIGURATION_TYPES)
    set(jpeg_archive "${jpeg_build}/$<CONFIG>/${jpeg_filename}")
    set(jpeg_config_args --config $<CONFIG>)
endif()
set(jpeg_simd OFF)
if(ANDROID_ABI STREQUAL "arm64-v8a")
    set(jpeg_simd ON)
endif()
ExternalProject_Add(jpeg_project
    SOURCE_DIR "${libjpeg-turbo_source}"
    BINARY_DIR "${jpeg_build}"
    DOWNLOAD_COMMAND ""
    UPDATE_COMMAND ""
    CMAKE_ARGS
        "-DCMAKE_POLICY_VERSION_MINIMUM=${CMAKE_POLICY_VERSION_MINIMUM}"
        "-DCMAKE_C_COMPILER=${CMAKE_C_COMPILER}"
        "-DCMAKE_TOOLCHAIN_FILE=${CMAKE_TOOLCHAIN_FILE}"
        "-DCMAKE_MAKE_PROGRAM=${CMAKE_MAKE_PROGRAM}"
        "-DANDROID_ABI=${ANDROID_ABI}"
        "-DANDROID_PLATFORM=${ANDROID_PLATFORM}"
        "-DCMAKE_BUILD_TYPE=${CMAKE_BUILD_TYPE}"
        -DANDROID_SUPPORT_FLEXIBLE_PAGE_SIZES=ON -DCMAKE_POSITION_INDEPENDENT_CODE=ON
        -DENABLE_SHARED=OFF -DENABLE_STATIC=ON -DWITH_TURBOJPEG=ON
        "-DWITH_SIMD=${jpeg_simd}" "-DREQUIRE_SIMD=${jpeg_simd}"
    BUILD_COMMAND "${CMAKE_COMMAND}" --build <BINARY_DIR> ${jpeg_config_args} --target turbojpeg-static
    BUILD_BYPRODUCTS "${jpeg_archive}" "${jpeg_build}/jconfig.h"
    INSTALL_COMMAND "")
file(MAKE_DIRECTORY "${jpeg_build}")
add_library(presetcam_jpeg STATIC IMPORTED GLOBAL)
set_target_properties(presetcam_jpeg PROPERTIES IMPORTED_LOCATION "${jpeg_archive}"
    INTERFACE_INCLUDE_DIRECTORIES "${libjpeg-turbo_source}/src;${jpeg_build}")
foreach(config IN LISTS CMAKE_CONFIGURATION_TYPES)
    string(TOUPPER "${config}" config_upper)
    set_property(TARGET presetcam_jpeg PROPERTY IMPORTED_LOCATION_${config_upper}
        "${jpeg_build}/${config}/${jpeg_filename}")
endforeach()
add_dependencies(presetcam_jpeg jpeg_project)
