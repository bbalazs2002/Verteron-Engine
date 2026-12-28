# Verteron SDK - CMake package for game modules (Architecture 11.2), for IDE support and CMake-based builds:
#
#   find_package(VerteronSDK REQUIRED)   # -DVerteronSDK_DIR=<sdk>/cmake, or <sdk> in CMAKE_PREFIX_PATH
#   verteron_add_game_module(game src/game.cpp src/other.cpp)
#
# Configure with Emscripten's toolchain (emcmake cmake -B build/cmake). The module gets the same flags as a
# server build (module-flags.json), its imports are checked with the vt tool, and it is copied to
# VERTERON_MODULE_OUTPUT (default <project>/build/game.wasm), where the editor picks it up from a local
# workspace folder. The server additionally checks the sources (allowed headers and constructs); run
# "vt build" to apply those checks locally too.

cmake_minimum_required(VERSION 3.20)

get_filename_component(VERTERON_SDK_DIR "${CMAKE_CURRENT_LIST_DIR}/.." ABSOLUTE)
set(VERTERON_SDK_INCLUDE_DIR "${VERTERON_SDK_DIR}/include")
if(EXISTS "${VERTERON_SDK_DIR}/VERSION")
    file(STRINGS "${VERTERON_SDK_DIR}/VERSION" VerteronSDK_VERSION LIMIT_COUNT 1)
endif()

file(READ "${VERTERON_SDK_DIR}/module-flags.json" _vt_flags_json)
function(_verteron_json_list out key)
    string(JSON _count LENGTH "${_vt_flags_json}" ${key})
    set(_items "")
    if(_count GREATER 0)
        math(EXPR _last "${_count} - 1")
        foreach(_i RANGE ${_last})
            string(JSON _item GET "${_vt_flags_json}" ${key} ${_i})
            list(APPEND _items "${_item}")
        endforeach()
    endif()
    set(${out} "${_items}" PARENT_SCOPE)
endfunction()
_verteron_json_list(VERTERON_MODULE_COMPILE_FLAGS compile)
_verteron_json_list(VERTERON_MODULE_LINK_FLAGS link)
_verteron_json_list(_vt_exports exports)
list(TRANSFORM _vt_exports PREPEND "_")
string(JOIN "," _vt_exports ${_vt_exports})
list(APPEND VERTERON_MODULE_LINK_FLAGS "-sEXPORTED_FUNCTIONS=${_vt_exports}")
unset(_vt_exports)

set(VERTERON_MODULE_OUTPUT "${CMAKE_SOURCE_DIR}/build/game.wasm" CACHE FILEPATH
    "Where verteron_add_game_module copies the module (the project's build/game.wasm)")

function(verteron_add_game_module target)
    if(NOT EMSCRIPTEN)
        message(FATAL_ERROR "Verteron game modules are WebAssembly: configure with Emscripten (emcmake cmake -B build/cmake).")
    endif()
    if(ARGC LESS 2)
        message(FATAL_ERROR "verteron_add_game_module(${target}) needs at least one source file.")
    endif()
    add_executable(${target} ${ARGN})
    set_target_properties(${target} PROPERTIES SUFFIX ".wasm")
    target_include_directories(${target} PRIVATE "${VERTERON_SDK_INCLUDE_DIR}")
    target_compile_options(${target} PRIVATE ${VERTERON_MODULE_COMPILE_FLAGS})
    target_link_options(${target} PRIVATE ${VERTERON_MODULE_LINK_FLAGS})
    set(_vt_tool "${VERTERON_SDK_DIR}/bin/vt.mjs")
    if(CMAKE_CROSSCOMPILING_EMULATOR AND EXISTS "${_vt_tool}")
        add_custom_command(TARGET ${target} POST_BUILD
            COMMAND ${CMAKE_CROSSCOMPILING_EMULATOR} "${_vt_tool}" check "$<TARGET_FILE:${target}>"
            VERBATIM)
    else()
        message(WARNING "Verteron SDK: the vt tool or Node.js was not found; the module's imports are not checked at build time.")
    endif()
    get_filename_component(_vt_output_dir "${VERTERON_MODULE_OUTPUT}" DIRECTORY)
    add_custom_command(TARGET ${target} POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E make_directory "${_vt_output_dir}"
        COMMAND ${CMAKE_COMMAND} -E copy_if_different "$<TARGET_FILE:${target}>" "${VERTERON_MODULE_OUTPUT}"
        VERBATIM)
endfunction()
