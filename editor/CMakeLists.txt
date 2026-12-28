# Verteron editor (M3): the panel framework and panels as a library (native for the tests, web for the
# application) and the web editor executable (WebGPU viewport, ImGui renderer).

file(GLOB VT_EDITOR_CORE_SOURCES CONFIGURE_DEPENDS
     "${CMAKE_CURRENT_SOURCE_DIR}/core/*.cpp"
     "${CMAKE_CURRENT_SOURCE_DIR}/panels/*.cpp")
add_library(vt_editor_core STATIC ${VT_EDITOR_CORE_SOURCES})
target_include_directories(vt_editor_core PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(vt_editor_core PUBLIC vt_core vt_script vt_platform vt_imgui)
vt_target_warnings(vt_editor_core)

if(EMSCRIPTEN)
    add_executable(verteron_editor app/main.cpp app/EditorApp.cpp app/ViewportRenderer.cpp app/ProjectAssets.cpp
                   app/WebProjectHost.cpp)
    target_link_libraries(verteron_editor PRIVATE vt_editor_core vt_gpu vt_demo)
    vt_target_warnings(verteron_editor)
    set_target_properties(verteron_editor PROPERTIES OUTPUT_NAME "index" SUFFIX ".html"
                          RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/editor")
    target_link_options(verteron_editor PRIVATE
        "--shell-file=${PROJECT_SOURCE_DIR}/web/editor-shell.html"
        -sENVIRONMENT=web,worker
        -sALLOW_MEMORY_GROWTH=1
        -Wno-pthreads-mem-growth
        -sPTHREAD_POOL_SIZE=navigator.hardwareConcurrency
        -sEXIT_RUNTIME=0
        # The project bridge (server/client/editor) fills /project before main() and reads it on save.
        "-sEXPORTED_RUNTIME_METHODS=FS,addRunDependency,removeRunDependency"
        # Fonts and the brand mark under /editor (the demo assets come with vt_demo under /assets).
        "--embed-file=${CMAKE_CURRENT_SOURCE_DIR}/assets@/editor"
        $<$<CONFIG:Debug>:-sASSERTIONS=2>
        $<$<CONFIG:Debug>:-gsource-map>
        $<$<CONFIG:Release>:-O3>
        $<$<CONFIG:Release>:-flto>)
    file(GLOB_RECURSE VT_EDITOR_ASSETS CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/assets/*")
    set_property(TARGET verteron_editor APPEND PROPERTY LINK_DEPENDS
                 "${PROJECT_SOURCE_DIR}/web/editor-shell.html" ${VT_EDITOR_ASSETS} ${VT_DEMO_ASSETS})
    set(VT_BRAND_DIR "${PROJECT_SOURCE_DIR}/docs/design/logos")
    add_custom_command(TARGET verteron_editor POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E make_directory "$<TARGET_FILE_DIR:verteron_editor>/brand"
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
                "${VT_BRAND_DIR}/verteron-icon.svg" "${VT_BRAND_DIR}/verteron-logo-dark.svg"
                "${VT_BRAND_DIR}/verteron-logo-dark-animated.svg"
                "$<TARGET_FILE_DIR:verteron_editor>/brand/"
        VERBATIM)
endif()
