add_executable(tests_core
    core/MemoryTests.cpp
    core/HandleTests.cpp
    core/JobSystemTests.cpp
    core/CommandQueueTests.cpp
    core/ReflectionTests.cpp
    ecs/WorldTests.cpp
    asset/ObjImporterTests.cpp
    asset/AssetStoreTests.cpp
)
target_link_libraries(tests_core PRIVATE vt::core GTest::gtest_main)
vt_target_warnings(tests_core)

if(EMSCRIPTEN)
    # Runs under Node.js (CMAKE_CROSSCOMPILING_EMULATOR is set by the Emscripten toolchain).
    target_link_options(tests_core PRIVATE -sPTHREAD_POOL_SIZE=4 -sALLOW_MEMORY_GROWTH=1 -sGROWABLE_ARRAYBUFFERS=1 -Wno-pthreads-mem-growth -sEXIT_RUNTIME=1
        -sENVIRONMENT=node,worker -sSTACK_SIZE=1MB)
endif()

add_test(NAME tests_core COMMAND tests_core)
