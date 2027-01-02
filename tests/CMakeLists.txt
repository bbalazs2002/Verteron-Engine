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
    core/FormatTests.cpp
    core/MemoryStatsTests.cpp
    core/RangeAllocatorTests.cpp
    serialization/FieldSerializerTests.cpp
    asset/AssetDatabaseTests.cpp
    shader/ShaderPreprocessorTests.cpp
    scene/SceneSyncTests.cpp
    scene/ModelInstanceTests.cpp
    scene/HierarchyTests.cpp
    scene/SceneSerializerTests.cpp
    scene/CameraViewTests.cpp
    asset/GamePackageTests.cpp
    geometry/MeshPackingTests.cpp
    geometry/CurveTests.cpp
    geometry/SurfaceTests.cpp
    geometry/GeometryLibraryTests.cpp
    geometry/CurveEditingTests.cpp
    geometry/CurveSweepTests.cpp
    geometry/ParametrizationTests.cpp
    render/DrawBatchesTests.cpp
    render/ShadingDataTests.cpp
    render/ShadowAtlasTests.cpp
    render/ConemapTests.cpp
    render/ParticleSlicesTests.cpp
    render/GpuLoadGovernorTests.cpp
    module/ModuleHeapTests.cpp
    module/ModuleLoaderTests.cpp
    script/ScriptHostTests.cpp
    script/GameCodeTests.cpp
    physics/PhysicsSceneTests.cpp
    animation/AnimationTests.cpp
    ui/UiTests.cpp
    input/InputTests.cpp
    scene/ParticleTests.cpp
    demo/SpireTests.cpp
)
target_link_libraries(tests_core PRIVATE vt::core vt::module vt::script vt::physics vt_stb GTest::gtest_main)
target_compile_definitions(tests_core PRIVATE VT_UI_FONT_FILE="${PROJECT_SOURCE_DIR}/editor/assets/fonts/Inter-Regular.ttf"
                                             VT_SPIRE_DIR="${PROJECT_SOURCE_DIR}/demos/spire")
vt_target_warnings(tests_core)

if(EMSCRIPTEN)
    # Runs under Node.js (CMAKE_CROSSCOMPILING_EMULATOR is set by the Emscripten toolchain).
    target_link_options(tests_core PRIVATE -sPTHREAD_POOL_SIZE=4 -sALLOW_MEMORY_GROWTH=1 -Wno-pthreads-mem-growth -sEXIT_RUNTIME=1
        -sENVIRONMENT=node,worker -sSTACK_SIZE=1MB)
endif()

if(EMSCRIPTEN)
    # User-module fixtures: built as relocatable side modules exactly like user game code will be, then
    # embedded into the test binary as byte arrays.
    # The flags come from sdk/module-flags.json, the file the compiler service and the SDK read.
    set(_vt_flags_file "${PROJECT_SOURCE_DIR}/sdk/module-flags.json")
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${_vt_flags_file}")
    file(READ "${_vt_flags_file}" _vt_flags_json)
    set(_vt_module_flags "")
    foreach(_key compile link)
        string(JSON _count LENGTH "${_vt_flags_json}" ${_key})
        math(EXPR _last "${_count} - 1")
        foreach(_i RANGE ${_last})
            string(JSON _flag GET "${_vt_flags_json}" ${_key} ${_i})
            list(APPEND _vt_module_flags "${_flag}")
        endforeach()
    endforeach()
    list(REMOVE_DUPLICATES _vt_module_flags)
    list(APPEND _vt_module_flags -I${PROJECT_SOURCE_DIR}/engine -I${PROJECT_SOURCE_DIR}/sdk/include)
    set(_exports_good_module "_vt_module_register,_vt_module_shutdown")
    set(_exports_trapping_module "_vt_module_register")
    set(_exports_forbidden_module "_vt_module_register")
    set(_game_exports "_vt_module_register,_vt_module_shutdown")
    set(_exports_game_v1 ${_game_exports})
    set(_exports_game_v2 ${_game_exports})
    set(_exports_game_trap ${_game_exports})
    set(_exports_game_fail ${_game_exports})
    set(_exports_game_parallel ${_game_exports})
    set(_exports_game_parallel_misuse ${_game_exports})
    set(_source_game_parallel_misuse game_parallel)
    set(_exports_game_template ${_game_exports})
    set(_exports_game_flow ${_game_exports})
    set(_exports_game_spire ${_game_exports}) # the Spire sample game (demos/spire/src)
    set(_source_game_template ../../../sdk/templates/game) # the starter game code of new projects
    set(_defines_game_parallel_misuse -DVT_FIXTURE_PARALLEL_MISUSE=1)
    set(_source_game_trap game_bad)
    set(_source_game_fail game_bad)
    set(_defines_game_fail -DVT_FIXTURE_FAIL_REGISTER=1)
    foreach(_fixture good_module trapping_module forbidden_module game_v1 game_v2 game_trap game_fail game_parallel
                     game_parallel_misuse game_template game_flow game_spire)
        if(DEFINED _source_${_fixture})
            set(_source "${CMAKE_CURRENT_SOURCE_DIR}/module/fixtures/${_source_${_fixture}}.cpp")
        else()
            set(_source "${CMAKE_CURRENT_SOURCE_DIR}/module/fixtures/${_fixture}.cpp")
        endif()
        set(_wasm "${CMAKE_CURRENT_BINARY_DIR}/fixtures/${_fixture}.wasm")
        set(_embedded "${CMAKE_CURRENT_BINARY_DIR}/fixtures/${_fixture}_wasm.cpp")
        add_custom_command(OUTPUT "${_wasm}"
            COMMAND ${CMAKE_COMMAND} -E make_directory "${CMAKE_CURRENT_BINARY_DIR}/fixtures"
            COMMAND ${CMAKE_CXX_COMPILER} ${_vt_module_flags} ${_defines_${_fixture}} "-sEXPORTED_FUNCTIONS=${_exports_${_fixture}}"
                    "${_source}" -o "${_wasm}"
            DEPENDS "${_source}" "${_vt_flags_file}" "${PROJECT_SOURCE_DIR}/sdk/include/verteron/abi.h" "${PROJECT_SOURCE_DIR}/sdk/include/verteron/sdk.h"
            COMMENT "Building user-module fixture ${_fixture}"
            VERBATIM)
        add_custom_command(OUTPUT "${_embedded}"
            COMMAND ${CMAKE_COMMAND} -DINPUT=${_wasm} -DOUTPUT=${_embedded} -DSYMBOL=k_${_fixture}_wasm
                    -P "${PROJECT_SOURCE_DIR}/cmake/VtEmbedFile.cmake"
            DEPENDS "${_wasm}" "${PROJECT_SOURCE_DIR}/cmake/VtEmbedFile.cmake"
            VERBATIM)
        target_sources(tests_core PRIVATE "${_embedded}")
    endforeach()
    # The Spire fixture includes the game's sources; its scene is embedded too (the WebAssembly tests do not see
    # the source tree).
    file(GLOB _spire_sources CONFIGURE_DEPENDS "${PROJECT_SOURCE_DIR}/demos/spire/src/*")
    add_custom_command(OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/fixtures/game_spire.wasm" APPEND DEPENDS ${_spire_sources})
    set(_spire_scene "${CMAKE_CURRENT_BINARY_DIR}/fixtures/spire_scene.cpp")
    add_custom_command(OUTPUT "${_spire_scene}"
        COMMAND ${CMAKE_COMMAND} -DINPUT=${PROJECT_SOURCE_DIR}/demos/spire/scenes/main.vtscene -DOUTPUT=${_spire_scene}
                -DSYMBOL=k_spire_scene -P "${PROJECT_SOURCE_DIR}/cmake/VtEmbedFile.cmake"
        DEPENDS "${PROJECT_SOURCE_DIR}/demos/spire/scenes/main.vtscene" "${PROJECT_SOURCE_DIR}/cmake/VtEmbedFile.cmake"
        VERBATIM)
    target_sources(tests_core PRIVATE "${_spire_scene}")
    target_compile_definitions(tests_core PRIVATE VT_TEST_MODULE_FIXTURES=1)
endif()

add_test(NAME tests_core COMMAND tests_core)

if(VT_BUILD_EDITOR)
    # Editor framework and panels, drawn headlessly with ImGui's null backend.
    add_executable(tests_editor editor/EditorTests.cpp)
    target_link_libraries(tests_editor PRIVATE vt_editor_core GTest::gtest_main)
    target_compile_definitions(tests_editor PRIVATE
        VT_EDITOR_FONT_DIR="${PROJECT_SOURCE_DIR}/editor/assets/fonts"
        VT_SPIRE_DIR="${PROJECT_SOURCE_DIR}/demos/spire")
    vt_target_warnings(tests_editor)
    if(EMSCRIPTEN)
        target_link_options(tests_editor PRIVATE -sPTHREAD_POOL_SIZE=4 -sALLOW_MEMORY_GROWTH=1
            -Wno-pthreads-mem-growth -sEXIT_RUNTIME=1 -sENVIRONMENT=node,worker -sSTACK_SIZE=1MB -sNODERAWFS=1)
    endif()
    add_test(NAME tests_editor COMMAND tests_editor)
endif()
