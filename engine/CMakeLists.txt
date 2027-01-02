# vt_core: GPU-independent engine code (memory, jobs, reflection, ECS, assets, geometry).
add_library(vt_core STATIC
    core/Assert.cpp
    core/Log.cpp
    core/memory/Allocator.cpp
    core/memory/LinearArena.cpp
    core/memory/MemoryTracker.cpp
    core/memory/PoolAllocator.cpp
    core/jobs/JobSystem.cpp
    core/reflection/Reflection.cpp
    core/command/CommandQueue.cpp
    ecs/Archetype.cpp
    ecs/ComponentRegistry.cpp
    ecs/World.cpp
    geometry/MeshTopology.cpp
    geometry/MeshPacking.cpp
    geometry/PrimitiveShapes.cpp
    geometry/curves/CurveTypes.cpp
    geometry/curves/Nurbs.cpp
    geometry/curves/CurveOps.cpp
    geometry/curves/Interpolation.cpp
    geometry/curves/ArcLength.cpp
    geometry/curves/CurveFile.cpp
    geometry/curves/CurveEditing.cpp
    geometry/curves/CurveSweep.cpp
    geometry/curves/GeometryLibrary.cpp
    asset/FileReader.cpp
    asset/ObjImporter.cpp
    asset/ImageDecoder.cpp
    asset/AssetDatabase.cpp
    asset/GamePackage.cpp
    project/GameManifest.cpp
    project/ProjectGeometry.cpp
    core/Guid.cpp
    core/memory/MemoryStats.cpp
    core/memory/RangeAllocator.cpp
    core/serialization/Json.cpp
    serialization/FieldSerializer.cpp
    shader/ShaderPreprocessor.cpp
    scene/SceneSync.cpp
    render/DrawBatches.cpp
    render/MaterialTable.cpp
    render/ShadowAtlas.cpp
    render/Conemap.cpp
    render/ParticleSlices.cpp
    render/GpuLoadGovernor.cpp
    scene/LightSync.cpp
    scene/ModelInstance.cpp
    scene/Particles.cpp
    scene/Animation.cpp
    scene/Hierarchy.cpp
    scene/SceneSerializer.cpp
    scene/CameraView.cpp
    scene/CurveDraws.cpp
    scene/PathFollowing.cpp
    scene/SweepSync.cpp
    scene/SceneComponents.cpp
    physics/PhysicsComponents.cpp
    physics/ScenePhysics.cpp
    input/InputState.cpp
    input/InputActions.cpp
    ui/UiComponents.cpp
    ui/UiFont.cpp
    ui/UiSystem.cpp
    animation/AnimationClip.cpp
    animation/AnimationFile.cpp
    animation/AnimationLibrary.cpp
    animation/AnimationComponents.cpp
    animation/Animator.cpp
    project/ProjectAnimations.cpp
    ecs/EntitySnapshot.cpp
)
add_library(vt::core ALIAS vt_core)

# The engine shader library is embedded into vt_core (shaders/**.wgsl -> "engine/..." logical paths).
file(GLOB_RECURSE VT_ENGINE_SHADERS CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/shaders/*.wgsl")
set(VT_EMBEDDED_SHADERS_CPP "${CMAKE_CURRENT_BINARY_DIR}/generated/EmbeddedShaders.cpp")
add_custom_command(
    OUTPUT "${VT_EMBEDDED_SHADERS_CPP}"
    COMMAND "${CMAKE_COMMAND}" -DBASE=${CMAKE_CURRENT_SOURCE_DIR}/shaders -DPREFIX=engine
            -DOUTPUT=${VT_EMBEDDED_SHADERS_CPP} -P "${PROJECT_SOURCE_DIR}/cmake/VtEmbedTextFiles.cmake"
    DEPENDS ${VT_ENGINE_SHADERS} "${PROJECT_SOURCE_DIR}/cmake/VtEmbedTextFiles.cmake"
    COMMENT "Embedding engine shaders"
    VERBATIM)
target_sources(vt_core PRIVATE "${VT_EMBEDDED_SHADERS_CPP}")
target_include_directories(vt_core PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(vt_core PUBLIC vt_glm PRIVATE vt_tinyobjloader vt_stb)
if(NOT EMSCRIPTEN)
    target_link_libraries(vt_core PUBLIC Threads::Threads)
endif()
target_compile_definitions(vt_core PUBLIC GLM_FORCE_DEPTH_ZERO_TO_ONE GLM_ENABLE_EXPERIMENTAL)
vt_target_warnings(vt_core)


# vt_platform: window/input/main-loop adapter (web: html5 API, native: headless until SDL3 + Dawn).
if(EMSCRIPTEN)
    add_library(vt_platform STATIC platform/WebPlatform.cpp)
else()
    add_library(vt_platform STATIC platform/HeadlessPlatform.cpp)
endif()
add_library(vt::platform ALIAS vt_platform)
target_link_libraries(vt_platform PUBLIC vt_core)
if(EMSCRIPTEN)
    # JS helpers the platform services' EM_JS glue calls.
endif()
vt_target_warnings(vt_platform)

# vt_gpu: WebGPU backend (web: emdawnwebgpu; native: Dawn, optional).
if(VT_GPU_ENABLED)
    add_library(vt_gpu STATIC gpu/GpuContext.cpp gpu/GpuResources.cpp gpu/ShaderCompiler.cpp gpu/GpuScene.cpp gpu/GpuMeshPool.cpp gpu/GpuDrawQueue.cpp gpu/ForwardRenderer.cpp gpu/ShadowRenderer.cpp gpu/ConemapLibrary.cpp gpu/ToneMapper.cpp gpu/SceneRenderer.cpp gpu/HiZPyramid.cpp gpu/LightClusters.cpp gpu/ModelUploader.cpp gpu/GpuGeometry.cpp gpu/CurveLineRenderer.cpp gpu/UiRenderer.cpp gpu/ParticleRenderer.cpp)
    add_library(vt::gpu ALIAS vt_gpu)
    target_link_libraries(vt_gpu PUBLIC vt_core)
    if(EMSCRIPTEN)
        target_compile_options(vt_gpu PUBLIC --use-port=emdawnwebgpu)
        target_link_options(vt_gpu PUBLIC --use-port=emdawnwebgpu)
    else()
        find_package(Dawn CONFIG REQUIRED)
        target_link_libraries(vt_gpu PUBLIC dawn::webgpu_dawn)
    endif()
    vt_target_warnings(vt_gpu)
endif()

# vt_project: a project's content on the GPU (its models under assets/), shared by the editor and the player.
if(VT_GPU_ENABLED)
    add_library(vt_project STATIC project/ProjectAssets.cpp)
    add_library(vt::project ALIAS vt_project)
    target_link_libraries(vt_project PUBLIC vt_gpu vt_core)
    vt_target_warnings(vt_project)
endif()

# vt_physics: rigid bodies with Jolt (Architecture 6.4) behind IPhysicsWorld; the components live in vt_core.
add_library(vt_physics STATIC physics/PhysicsScene.cpp)
add_library(vt::physics ALIAS vt_physics)
target_link_libraries(vt_physics PUBLIC vt_core PRIVATE Jolt)
# Jolt is built without RTTI: UBSan's vptr check (asan preset) would need its typeinfo, so it is off here.
target_compile_options(vt_physics PRIVATE -fno-sanitize=vptr)
vt_target_warnings(vt_physics)

# vt_module: loader for relocatable user modules (own heap per module, full unload).
add_library(vt_module STATIC
    module/ModuleHeap.cpp
    module/ModuleLoader.cpp
    module/TableAllocator.cpp
    module/WasmBinary.cpp
)
add_library(vt::module ALIAS vt_module)
target_link_libraries(vt_module PUBLIC vt_core)
target_include_directories(vt_module PUBLIC ${PROJECT_SOURCE_DIR}/sdk/include)
# The import allowlist is shared with the compiler service: generate the loader's list from the same file.
set(VT_MODULE_IMPORTS_FILE ${PROJECT_SOURCE_DIR}/sdk/module-imports.txt)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${VT_MODULE_IMPORTS_FILE})
file(STRINGS ${VT_MODULE_IMPORTS_FILE} _vt_import_lines)
set(_vt_imports_inc "// Generated from sdk/module-imports.txt: do not edit.\n")
foreach(_line IN LISTS _vt_import_lines)
    string(STRIP "${_line}" _line)
    if(_line STREQUAL "" OR _line MATCHES "^#")
        continue()
    endif()
    if(NOT _line MATCHES "^[A-Za-z_][A-Za-z0-9_]*$")
        message(FATAL_ERROR "sdk/module-imports.txt: not a symbol name: '${_line}'")
    endif()
    string(APPEND _vt_imports_inc "\"${_line}\",\n")
endforeach()
file(CONFIGURE OUTPUT ${CMAKE_CURRENT_BINARY_DIR}/generated/module/AllowedImports.inc CONTENT "${_vt_imports_inc}")
target_include_directories(vt_module PRIVATE ${CMAKE_CURRENT_BINARY_DIR}/generated)
if(EMSCRIPTEN)
    # The loader grows the function table. Its EM_JS glue declares the runtime helpers it uses with
    # EM_JS_DEPS instead of EXPORTED_RUNTIME_METHODS: that is a single setting, and an executable's own list
    # (the editor's FS, ...) must not be replaced by a library's.
    target_link_options(vt_module PUBLIC -sALLOW_TABLE_GROWTH=1)
endif()
vt_target_warnings(vt_module)

# vt_script: the engine side of user game modules (module ABI host, systems, hot reload with state transfer).
add_library(vt_script STATIC
    script/ScriptHost.cpp
    script/GameCode.cpp
)
add_library(vt::script ALIAS vt_script)
target_link_libraries(vt_script PUBLIC vt_module vt_core)
vt_target_warnings(vt_script)
