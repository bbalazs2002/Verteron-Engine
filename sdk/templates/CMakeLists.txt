# A Verteron game project. Builds src/** into build/game.wasm, where the editor picks it up when this folder
# is the project's local workspace folder. Two ways to build:
#   vt build                                                    (the same checks as the server)
#   emcmake cmake -B build/cmake -DVerteronSDK_DIR=<sdk>/cmake && cmake --build build/cmake
# The CMake build also gives IDEs the include paths and flags (compile_commands.json in build/cmake).
cmake_minimum_required(VERSION 3.20)
project(@VT_PROJECT_NAME@ LANGUAGES CXX)

set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
find_package(VerteronSDK REQUIRED)

file(GLOB_RECURSE GAME_SOURCES CONFIGURE_DEPENDS src/*.cpp src/*.cc src/*.cxx)
verteron_add_game_module(game ${GAME_SOURCES})
