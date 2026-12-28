add_executable(tests_core
    core/MemoryTests.cpp
    core/HandleTests.cpp
    core/JobSystemTests.cpp
    core/CommandQueueTests.cpp
    core/ReflectionTests.cpp
    ecs/WorldTests.cpp
    asset/ObjImporterTests.cpp
    asset/ImageDecoderTests.cpp
    asset/AssetStoreTests.cpp
    core/JsonTests.cpp
    core/MemoryStatsTests.cpp
    core/RangeAllocatorTests.cpp
    serialization/FieldSerializerTests.cpp
    asset/AssetDatabaseTests.cpp
    shader/ShaderPreprocessorTests.cpp
    scene/SceneSyncTests.cpp
    scene/ModelInstanceTests.cpp
    scene/HierarchyTests.cpp
    scene/SceneSerializerTests.cpp
    geometry/MeshPackingTests.cpp
    render/DrawBatchesTests.cpp
    render/ShadingDataTests.cpp
    render/ShadowAtlasTests.cpp
    render/ConemapTests.cpp
    module/ModuleHeapTests.cpp
    module/ModuleLoaderTests.cpp
)
target_link_libraries(tests_core PRIVATE vt::core vt::module vt_stb GTest::gtest_main)
vt_target_warnings(tests_core)

if(EMSCRIPTEN)
    # Runs under Node.js (CMAKE_CROSSCOMPILING_EMULATOR is set by the Emscripten toolchain).
    target_link_options(tests_core PRIVATE -sPTHREAD_POOL_SIZE=4 -sALLOW_MEMORY_GROWTH=1 -Wno-pthreads-mem-growth -sEXIT_RUNTIME=1
        -sENVIRONMENT=node,worker -sSTACK_SIZE=1MB)
endif()

if(EMSCRIPTEN)
    # User-module fixtures: built as relocatable side modules exactly like user game code will be, then
    # embedded into the test binary as byte arrays.
    set(_vt_module_flags -O2 -std=c++20 -fno-exceptions -fno-rtti -matomics -mbulk-memory
        -sSIDE_MODULE=2 -Wl,--shared-memory
        -I${PROJECT_SOURCE_DIR}/engine)
    set(_exports_good_module "_vt_module_register,_vt_module_shutdown")
    set(_exports_trapping_module "_vt_module_register")
    set(_exports_forbidden_module "_vt_module_register")
    foreach(_fixture good_module trapping_module forbidden_module)
        set(_source "${CMAKE_CURRENT_SOURCE_DIR}/module/fixtures/${_fixture}.cpp")
        set(_wasm "${CMAKE_CURRENT_BINARY_DIR}/fixtures/${_fixture}.wasm")
        set(_embedded "${CMAKE_CURRENT_BINARY_DIR}/fixtures/${_fixture}_wasm.cpp")
        add_custom_command(OUTPUT "${_wasm}"
            COMMAND ${CMAKE_COMMAND} -E make_directory "${CMAKE_CURRENT_BINARY_DIR}/fixtures"
            COMMAND ${CMAKE_CXX_COMPILER} ${_vt_module_flags} "-sEXPORTED_FUNCTIONS=${_exports_${_fixture}}"
                    "${_source}" -o "${_wasm}"
            DEPENDS "${_source}" "${PROJECT_SOURCE_DIR}/engine/module/ModuleAbi.h"
            COMMENT "Building user-module fixture ${_fixture}"
            VERBATIM)
        add_custom_command(OUTPUT "${_embedded}"
            COMMAND ${CMAKE_COMMAND} -DINPUT=${_wasm} -DOUTPUT=${_embedded} -DSYMBOL=k_${_fixture}_wasm
                    -P "${PROJECT_SOURCE_DIR}/cmake/VtEmbedFile.cmake"
            DEPENDS "${_wasm}" "${PROJECT_SOURCE_DIR}/cmake/VtEmbedFile.cmake"
            VERBATIM)
        target_sources(tests_core PRIVATE "${_embedded}")
    endforeach()
    target_compile_definitions(tests_core PRIVATE VT_TEST_MODULE_FIXTURES=1)
endif()

add_test(NAME tests_core COMMAND tests_core)

if(VT_BUILD_EDITOR)
    # Editor framework and panels, drawn headlessly with ImGui's null backend.
    add_executable(tests_editor editor/EditorTests.cpp)
    target_link_libraries(tests_editor PRIVATE vt_editor_core GTest::gtest_main)
    target_compile_definitions(tests_editor PRIVATE
        VT_EDITOR_FONT_DIR="${PROJECT_SOURCE_DIR}/editor/assets/fonts")
    vt_target_warnings(tests_editor)
    if(EMSCRIPTEN)
        target_link_options(tests_editor PRIVATE -sPTHREAD_POOL_SIZE=4 -sALLOW_MEMORY_GROWTH=1
            -Wno-pthreads-mem-growth -sEXIT_RUNTIME=1 -sENVIRONMENT=node,worker -sSTACK_SIZE=1MB -sNODERAWFS=1)
    endif()
    add_test(NAME tests_editor COMMAND tests_editor)
endif()
