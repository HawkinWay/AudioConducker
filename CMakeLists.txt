cmake_minimum_required(VERSION 3.20)

project(
        AudioConducker
        VERSION 0.1.0
        LANGUAGES CXX
)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

# Third party dependencies
include(cmake/Dependencies.cmake)

# Build options
if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    set(pipewire_default ON)
else()
    set(pipewire_default OFF)
endif()
option(ENABLE_PIPEWIRE "Build the Linux PipeWire backend" ${pipewire_default})
option(BUILD_TESTS "Build tests" OFF)
option(BUILD_PIPEWIRE_TESTS "Build PipeWire integration tests" OFF)

if(BUILD_PIPEWIRE_TESTS AND (NOT ENABLE_PIPEWIRE OR NOT BUILD_TESTS))
    message(FATAL_ERROR "BUILD_PIPEWIRE_TESTS requires ENABLE_PIPEWIRE and BUILD_TESTS")
endif()

# Core library
add_library(AudioConduckerCore
    src/audio/ActivityDetector.cpp
    src/audio/MockAudioBackend.cpp

    src/cli/CLI.cpp
    src/cli/CommandParser.cpp
    src/cli/CommandDispatcher.cpp

    src/core/Logger.cpp
    src/core/AudioMonitor.cpp
    src/core/ConfigManager.cpp
    src/core/DuckingEngine.cpp
    src/core/VolumeSmoother.cpp
)

if(ENABLE_PIPEWIRE)
    find_package(PkgConfig REQUIRED)
    pkg_check_modules(PIPEWIRE REQUIRED IMPORTED_TARGET libpipewire-0.3)
    target_sources(AudioConduckerCore PRIVATE
        src/platform/pipewire/NodeObserver.cpp
        src/platform/pipewire/PipeWireContext.cpp
        src/platform/pipewire/PipeWireBackend.cpp
        src/platform/pipewire/PipeWireStream.cpp
    )
    target_link_libraries(AudioConduckerCore PUBLIC PkgConfig::PIPEWIRE)
endif()

target_include_directories(
    AudioConduckerCore
    PUBLIC
        include
)

target_link_libraries(
    AudioConduckerCore
    PUBLIC
        spdlog::spdlog
)

target_compile_features(
    AudioConduckerCore
    PUBLIC
        cxx_std_20
)


# Main executable
add_executable(AudioConducker 
    src/main.cpp
    src/cli/SpeechRecognizer.cpp
)

target_compile_definitions(AudioConducker PRIVATE
    AUDIOCONDUCKER_HAS_PIPEWIRE=$<BOOL:${ENABLE_PIPEWIRE}>
)

target_link_libraries(
    AudioConducker
    PRIVATE
        AudioConduckerCore
)



# Compiler warnings
if(MSVC)
    target_compile_options(AudioConducker PRIVATE /W4)
else ()
    target_compile_options(AudioConducker PRIVATE -Wall -Wextra -Wpedantic)
endif ()

# Tests
if(BUILD_TESTS)
    enable_testing()
    add_subdirectory(tests)
endif ()
