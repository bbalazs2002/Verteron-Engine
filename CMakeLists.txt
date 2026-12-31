cmake_minimum_required(VERSION 3.22)

project(Verteron
    VERSION 0.8.0
    DESCRIPTION "Web-based 2D/3D game engine and editor (C++ / WebAssembly / WebGPU)"
    LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

option(VT_BUILD_TESTS "Build the test suites" ON)
option(VT_BUILD_RUNTIME "Build the runtime (game launcher)" ON)
option(VT_BUILD_EDITOR "Build the editor (web: the full editor; native: its GPU-independent core and tests)" ON)
option(VT_NATIVE_GPU "Native builds: enable the WebGPU backend through Dawn" OFF)
option(VT_WARNINGS_AS_ERRORS "Treat compiler warnings as errors" OFF)

if(EMSCRIPTEN)
    set(VT_PLATFORM_WEB ON)
    set(VT_GPU_ENABLED ON)
else()
    set(VT_PLATFORM_WEB OFF)
    set(VT_GPU_ENABLED ${VT_NATIVE_GPU})
endif()

list(APPEND CMAKE_MODULE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/cmake")
include(VtCompilerOptions)
include(VtDependencies)

add_subdirectory(engine)

if(VT_BUILD_RUNTIME AND VT_GPU_ENABLED)
    add_subdirectory(runtime)
endif()

if(VT_BUILD_EDITOR)
    add_subdirectory(editor)
endif()

if(VT_BUILD_TESTS)
    enable_testing()
    add_subdirectory(tests)
endif()

message(STATUS "Verteron ${PROJECT_VERSION}: web=${VT_PLATFORM_WEB} gpu=${VT_GPU_ENABLED} tests=${VT_BUILD_TESTS}")
