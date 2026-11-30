cmake_minimum_required(VERSION 3.22)

project(Rokaj
    VERSION 0.1.0
    DESCRIPTION "Rokaj C++20 / JUCE 8 Audio Plugin (VST3 + Standalone)"
    LANGUAGES C CXX
)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# Use static MSVC runtime on Windows so VST3 and Standalone binaries are self-contained.
if(MSVC AND NOT DEFINED CMAKE_MSVC_RUNTIME_LIBRARY)
    set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
endif()

option(ROKAJ_BUILD_PLUGIN "Build JUCE Standalone (and optional VST3) targets" ON)
option(ROKAJ_BUILD_VST3 "Also build VST3 plugin target" OFF)
option(ROKAJ_BUILD_TESTS "Build Catch2 unit tests for the DSP library" ON)
option(ROKAJ_COPY_PLUGIN_AFTER_BUILD "Copy VST3 plugin to system folder after build" OFF)

set(ROKAJ_JUCE_TAG "8.0.17-security" CACHE STRING "JUCE 8 git tag to fetch via FetchContent")
set(ROKAJ_CATCH2_TAG "v3.16.1" CACHE STRING "Catch2 v3 git tag to fetch via FetchContent")
set(ROKAJ_SHINE_TAG "3.1.1" CACHE STRING "Shine MP3 encoder git tag to fetch via FetchContent")

include(FetchContent)
include(cmake/CompilerWarnings.cmake)

FetchContent_Declare(
    shine
    GIT_REPOSITORY https://github.com/toots/shine.git
    GIT_TAG ${ROKAJ_SHINE_TAG}
    GIT_SHALLOW TRUE
)
FetchContent_MakeAvailable(shine)

add_library(shine_mp3 STATIC
    "${shine_SOURCE_DIR}/src/lib/bitstream.c"
    "${shine_SOURCE_DIR}/src/lib/huffman.c"
    "${shine_SOURCE_DIR}/src/lib/l3bitstream.c"
    "${shine_SOURCE_DIR}/src/lib/l3loop.c"
    "${shine_SOURCE_DIR}/src/lib/l3mdct.c"
    "${shine_SOURCE_DIR}/src/lib/l3subband.c"
    "${shine_SOURCE_DIR}/src/lib/layer3.c"
    "${shine_SOURCE_DIR}/src/lib/reservoir.c"
    "${shine_SOURCE_DIR}/src/lib/tables.c"
)
target_include_directories(shine_mp3 PUBLIC "${shine_SOURCE_DIR}/src/lib")
if(MSVC)
    target_compile_options(shine_mp3 PRIVATE /w "/FI${CMAKE_CURRENT_SOURCE_DIR}/cmake/shine_msvc_compat.h")
else()
    target_compile_options(shine_mp3 PRIVATE -w)
endif()
if(UNIX AND NOT APPLE)
    target_link_libraries(shine_mp3 PUBLIC m)
endif()

if(ROKAJ_BUILD_PLUGIN)
    FetchContent_Declare(
        JUCE
        GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
        GIT_TAG ${ROKAJ_JUCE_TAG}
        GIT_SHALLOW TRUE
    )
    FetchContent_MakeAvailable(JUCE)
endif()

if(ROKAJ_BUILD_TESTS)
    include(CTest)
    FetchContent_Declare(
        Catch2
        GIT_REPOSITORY https://github.com/catchorg/Catch2.git
        GIT_TAG ${ROKAJ_CATCH2_TAG}
        GIT_SHALLOW TRUE
    )
    FetchContent_MakeAvailable(Catch2)
endif()

add_subdirectory(dsp)

if(ROKAJ_BUILD_PLUGIN)
    add_subdirectory(plugin)
endif()

if(ROKAJ_BUILD_TESTS)
    add_subdirectory(tests)
endif()
