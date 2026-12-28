add_executable(verteron_runtime main.cpp SceneDemoApp.cpp)
target_link_libraries(verteron_runtime PRIVATE vt_core vt_platform vt_gpu)
target_include_directories(verteron_runtime PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
vt_target_warnings(verteron_runtime)

if(EMSCRIPTEN)
    set_target_properties(verteron_runtime PROPERTIES OUTPUT_NAME "index" SUFFIX ".html")
    target_link_options(verteron_runtime PRIVATE
        "--shell-file=${PROJECT_SOURCE_DIR}/web/shell.html"
        -sENVIRONMENT=web,worker
        -sALLOW_MEMORY_GROWTH=1
        # No GROWABLE_ARRAYBUFFERS: WebGPU (Firefox) rejects views of resizable buffers in writeBuffer & co.
        # The pthreads + growth overhead only affects JS-side heap access, which is minimal here.
        -Wno-pthreads-mem-growth
        -sPTHREAD_POOL_SIZE=navigator.hardwareConcurrency
        -sEXIT_RUNTIME=0
        # Demo assets (OBJ, MTL, height map) as an in-memory file system under /assets.
        "--embed-file=${CMAKE_CURRENT_SOURCE_DIR}/assets@/assets"
        $<$<CONFIG:Debug>:-sASSERTIONS=2>
        $<$<CONFIG:Debug>:-gsource-map>
        $<$<CONFIG:Release>:-O3>
        $<$<CONFIG:Release>:-flto>)
    set_property(TARGET verteron_runtime APPEND PROPERTY LINK_DEPENDS "${PROJECT_SOURCE_DIR}/web/shell.html")
    file(GLOB VT_DEMO_ASSETS CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/assets/*")
    set_property(TARGET verteron_runtime APPEND PROPERTY LINK_DEPENDS ${VT_DEMO_ASSETS})
    # Brand files used by the shell (favicon, error page logo); single source: docs/design/logos.
    set(VT_BRAND_DIR "${PROJECT_SOURCE_DIR}/docs/design/logos")
    add_custom_command(TARGET verteron_runtime POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E make_directory "$<TARGET_FILE_DIR:verteron_runtime>/brand"
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
                "${VT_BRAND_DIR}/verteron-icon.svg" "${VT_BRAND_DIR}/verteron-logo-dark.svg"
                "$<TARGET_FILE_DIR:verteron_runtime>/brand/"
        VERBATIM)
endif()
