# Third-party dependencies, pinned to exact versions and fetched at configure time.
include(FetchContent)
set(FETCHCONTENT_QUIET ON)

# GLM: header-only math library (used internally; the SDK exposes its own types).
FetchContent_Declare(glm
    GIT_REPOSITORY https://github.com/g-truc/glm.git
    GIT_TAG 1.0.1
    GIT_SHALLOW ON)

# tinyobjloader: OBJ/MTL parsing (OBJ is the default model format).
FetchContent_Declare(tinyobjloader
    GIT_REPOSITORY https://github.com/tinyobjloader/tinyobjloader.git
    GIT_TAG v2.0.0rc13
    GIT_SHALLOW ON)

# GLM is header-only: expose it through our own target with SYSTEM includes so its warnings never
# reach our targets (warnings are errors in CI).
FetchContent_GetProperties(glm)
if(NOT glm_POPULATED)
    FetchContent_Populate(glm)
endif()
add_library(vt_glm INTERFACE)
target_include_directories(vt_glm SYSTEM INTERFACE "${glm_SOURCE_DIR}")

# tinyobjloader is used as a single header (compiled in one engine source file).
FetchContent_GetProperties(tinyobjloader)
if(NOT tinyobjloader_POPULATED)
    FetchContent_Populate(tinyobjloader)
endif()
add_library(vt_tinyobjloader INTERFACE)
target_include_directories(vt_tinyobjloader SYSTEM INTERFACE "${tinyobjloader_SOURCE_DIR}")

# stb_image: image decoding (PNG, JPEG, ...) for texture and height map assets. Pinned to a commit (the
# repository has no release tags); used as a single header compiled in one engine source file.
FetchContent_Declare(stb
    GIT_REPOSITORY https://github.com/nothings/stb.git
    GIT_TAG 21866938dc8288aec83f31bb02e655a0d3847cd7)
FetchContent_GetProperties(stb)
if(NOT stb_POPULATED)
    FetchContent_Populate(stb)
endif()
add_library(vt_stb INTERFACE)
target_include_directories(vt_stb SYSTEM INTERFACE "${stb_SOURCE_DIR}")

# Dear ImGui (docking branch) and ImGuizmo: the editor UI (Architecture 12). Built only with the editor.
if(VT_BUILD_EDITOR)
    FetchContent_Declare(imgui
        GIT_REPOSITORY https://github.com/ocornut/imgui.git
        GIT_TAG v1.93.1-docking
        GIT_SHALLOW ON)
    FetchContent_GetProperties(imgui)
    if(NOT imgui_POPULATED)
        FetchContent_Populate(imgui)
    endif()
    # ImGuizmo has no releases: pinned to a commit that builds against the ImGui version above.
    FetchContent_Declare(imguizmo
        GIT_REPOSITORY https://github.com/CedricGuillemet/ImGuizmo.git
        GIT_TAG 5b473bc30438dc128520b90b688745bca85c4a91)
    FetchContent_GetProperties(imguizmo)
    if(NOT imguizmo_POPULATED)
        FetchContent_Populate(imguizmo)
    endif()
    add_library(vt_imgui STATIC
        "${imgui_SOURCE_DIR}/imgui.cpp"
        "${imgui_SOURCE_DIR}/imgui_draw.cpp"
        "${imgui_SOURCE_DIR}/imgui_tables.cpp"
        "${imgui_SOURCE_DIR}/imgui_widgets.cpp"
        "${imguizmo_SOURCE_DIR}/src/ImGuizmo.cpp"
        "${imgui_SOURCE_DIR}/backends/imgui_impl_null.cpp") # tests and headless runs (no renderer)
    target_include_directories(vt_imgui SYSTEM PUBLIC "${imgui_SOURCE_DIR}" "${imgui_SOURCE_DIR}/backends"
                               "${imguizmo_SOURCE_DIR}/src")
    target_compile_definitions(vt_imgui PUBLIC IMGUI_DISABLE_OBSOLETE_FUNCTIONS)
    if(EMSCRIPTEN)
        # WebGPU renderer backend (emdawnwebgpu port).
        target_sources(vt_imgui PRIVATE "${imgui_SOURCE_DIR}/backends/imgui_impl_wgpu.cpp")
        target_compile_definitions(vt_imgui PRIVATE IMGUI_IMPL_WEBGPU_BACKEND_DAWN)
        target_compile_options(vt_imgui PRIVATE --use-port=emdawnwebgpu)
    endif()
endif()

if(VT_BUILD_TESTS)
    FetchContent_Declare(googletest
        GIT_REPOSITORY https://github.com/google/googletest.git
        GIT_TAG v1.15.2
        GIT_SHALLOW ON)
    set(INSTALL_GTEST OFF CACHE BOOL "" FORCE)
    set(BUILD_GMOCK OFF CACHE BOOL "" FORCE)
    set(gtest_force_shared_crt ON CACHE BOOL "" FORCE)
    FetchContent_MakeAvailable(googletest)
endif()
