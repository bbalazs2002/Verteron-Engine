# WebGPU + WGSL vs. WebGL2 + GLSL ES 3.0 — és a C++ → Emscripten → WebAssembly menet

> Cél: döntés-előkészítés a Verteron motor grafikus backendjéhez. Fő szempont: **hatékonyság**.
> Viszonyítási alap: a `reference/ConeStepMapping_thesis` (OpenGL 4.5, SDL3, ImGui, C++20) architektúrája.
> Állapot: 2026. december. A böngészőtámogatás gyorsan változik — a táblázatot élesítés előtt ellenőrizni kell.

---

## 1. Rövid összefoglaló és javaslat

| | WebGPU + WGSL | WebGL2 + GLSL ES 3.0 |
|---|---|---|
| Natív megfelelő | Vulkan / Metal / D3D12 (modern, explicit API) | OpenGL ES 3.0 (2012) |
| Programozási modell | Előre validált objektumok: pipeline, bind group, command buffer | Globális állapotgép (`glBind*`, `glUniform*`) |
| CPU-költség / draw call | Alacsony (a validáció a pipeline/bind group létrehozásakor fut) | Magas (minden hívás validálva, sok JS↔natív átmenet) |
| Compute shader | **Van** | **Nincs** (fragment shaderes kerülőút) |
| Storage buffer (SSBO), atomikus műveletek | **Van** (fragment shaderből is írható) | **Nincs** |
| Geometry / tessellation shader | Nincs | Nincs |
| Indirect draw | Van (`drawIndirect`, `drawIndexedIndirect`) | Nincs |
| GPU időmérés | `timestamp-query` feature | `EXT_disjoint_timer_query_webgl2` (gyakran letiltva) |
| Shadernyelv | WGSL (Rust-szerű szintaxis, szigorú típusok) | GLSL ES 3.00 (ismerős a thesis kódjából) |
| Elérhetőség | Chrome/Edge (Win, macOS, ChromeOS, Android), Safari 26+, Firefox 141+ (Windows), 145+ (Apple Silicon Mac); **Linuxon még nem alapértelmezett** (2025 végi állapot) | Gyakorlatilag mindenhol |
| C++ API WASM-ban | `webgpu_cpp.h` (Dawn), `--use-port=emdawnwebgpu` | OpenGL ES 3 hívások, Emscripten fordítja WebGL-re |
| Natív build ugyanabból a kódból | Igen, Dawn-nal (Vulkan/D3D12/Metal) → natív tesztek, RenderDoc | Igen, GLES3/ANGLE-lel |

**Javaslat:** a hatékonysági szempont és a thesis meglévő funkciói (compute alapú conemap-generálás,
SSBO-s debug rendszer) alapján **WebGPU + WGSL** legyen az egyetlen backend.

- A thesis 2 geometry shaderét mindkét API esetén át kell írni (compute vagy vertex pulling) — ez nem különbség.
- A compute + SSBO hiánya WebGL2-ben a thesis *két* alrendszerét is kerülőútra kényszerítené.
- A renderelő maradjon interfész mögött (a thesis `OpenGLRendererVisitor` mintájára egy
  `WebGPURendererVisitor`), így egy WebGL2 fallback később hozzáadható lenne — de első körben nem éri meg
  két backendet fenntartani.
- A **Linux-támogatás hiánya** az egyetlen komoly kockázat: ha a célközönség jelentős része Linuxon,
  Firefoxban játszana, ezt újra kell gondolni (vagy a WebGL2 fallbacket előrehozni).

---

## 2. A két programozási modell

### WebGL2 — állapotgép

Minden draw call előtt a globális állapotot állítjuk be. A böngésző **minden egyes hívást**
validál, majd átküld a GPU-processznek. WASM-ból ráadásul minden `gl*` hívás egy JS-függvényen
megy át (Emscripten glue).

```
glUseProgram → glBindVertexArray → glBindBufferBase → glUniform* → glBindTexture → glDrawElements
  (minden egyes objektumra, minden képkockában, minden hívás validálva)
```

### WebGPU — előre összerakott objektumok

A drága munka (shader fordítás, állapot-validáció, erőforrás-összerendelés) **egyszer**, létrehozáskor
történik. Képkockánként csak parancsokat rögzítünk egy encoderbe, és egyben küldjük el.

```
Init:     ShaderModule → RenderPipeline (minden állapot benne) → BindGroup-ok (erőforrás-csomagok)
Képkocka: CommandEncoder → RenderPass → SetPipeline / SetBindGroup / Draw … → Finish → Queue.Submit
```

Plusz lehetőségek:
- **Render bundle:** egy draw-hívás sorozat előre rögzíthető és képkockánként egyetlen hívással
  visszajátszható (statikus jelenetrészekre nagyon olcsó).
- **Indirect draw + compute culling:** a GPU maga dönti el, mit rajzol (frustum culling compute-ban,
  a CPU csak egy `DrawIndexedIndirect`-et küld).

---

## 3. Shader-összehasonlítás: ugyanaz a Lambert-shader

Kamera uniform blokk, objektumonkénti world mátrix és szín, egy irányfény.

### GLSL ES 3.00 (WebGL2)

```glsl
// --- vertex ---
#version 300 es
layout(location = 0) in vec3 aPos;
layout(location = 1) in vec3 aNormal;

layout(std140) uniform Camera {
    mat4 viewProj;
    vec4 eyePos;
};
uniform mat4 uWorld;

out vec3 vNormal;
out vec3 vWorldPos;

void main() {
    vec4 wp   = uWorld * vec4(aPos, 1.0);
    vWorldPos = wp.xyz;
    vNormal   = mat3(uWorld) * aNormal;
    gl_Position = viewProj * wp;
}
```

```glsl
// --- fragment ---
#version 300 es
precision highp float;           // kötelező precízió-megadás ES-ben

in vec3 vNormal;
in vec3 vWorldPos;

uniform vec3 uColor;
const vec3 LIGHT_DIR = vec3(-0.4, -1.0, -0.3);

out vec4 fragColor;

void main() {
    vec3 n  = normalize(vNormal);
    float d = max(dot(n, -normalize(LIGHT_DIR)), 0.0);
    fragColor = vec4(uColor * (0.1 + 0.9 * d), 1.0);
}
```

### WGSL (WebGPU)

Egy fájlban lehet a vertex és a fragment belépési pont is.

```wgsl
struct Camera {
    viewProj : mat4x4f,
    eyePos   : vec4f,
};
struct Object {
    world : mat4x4f,
    color : vec4f,
};

// @group = bind group (kb. "melyik csomag"), @binding = hely a csomagon belül
@group(0) @binding(0) var<uniform> camera : Camera;   // képkockánként egyszer kötve
@group(1) @binding(0) var<uniform> object : Object;   // objektumonként

struct VSIn {
    @location(0) pos    : vec3f,
    @location(1) normal : vec3f,
};
struct VSOut {
    @builtin(position) clip     : vec4f,
    @location(0)       normal   : vec3f,
    @location(1)       worldPos : vec3f,
};

@vertex
fn vs_main(input : VSIn) -> VSOut {
    var out : VSOut;
    let wp       = object.world * vec4f(input.pos, 1.0);
    out.worldPos = wp.xyz;
    out.normal   = (object.world * vec4f(input.normal, 0.0)).xyz;
    out.clip     = camera.viewProj * wp;
    return out;
}

const LIGHT_DIR = vec3f(-0.4, -1.0, -0.3);

@fragment
fn fs_main(input : VSOut) -> @location(0) vec4f {
    let n = normalize(input.normal);
    let d = max(dot(n, -normalize(LIGHT_DIR)), 0.0);
    return vec4f(object.color.rgb * (0.1 + 0.9 * d), 1.0);
}
```

### Nyelvi különbségek dióhéjban

| GLSL ES | WGSL | Megjegyzés |
|---|---|---|
| `vec3`, `mat4` | `vec3f`, `mat4x4f` (vagy `vec3<f32>`) | |
| `float x = 1.0;` | `var x : f32 = 1.0;` / `let x = 1.0;` | `let` = nem módosítható |
| `in` / `out` globálisok | struktúra-paraméter és visszatérési érték | |
| `gl_Position`, `gl_FragCoord` | `@builtin(position)` | |
| `uniform` blokk | `var<uniform>` + `@group/@binding` | |
| — | `var<storage, read_write>` | SSBO megfelelő |
| implicit `int`→`float` konverzió | **nincs** implicit konverzió: `f32(i)` | szigorúbb, kevesebb rejtett hiba |
| `#include`, `#define` | **nincs preprocesszor** | saját preprocesszort írunk (lásd 6. pont) |
| `texture(sampler2D, uv)` | `textureSample(tex, samp, uv)` | textúra és sampler külön objektum |
| `precision highp float;` | nincs (`f32` mindig 32 bites, `f16` opcionális feature) | |

---

## 4. Host-oldali kód (C++, WASM-ra fordítva)

### WebGL2 (OpenGL ES 3 API, Emscripten)

```cpp
#include <emscripten/html5.h>
#include <GLES3/gl3.h>

// Kontextus létrehozása a canvasra
EmscriptenWebGLContextAttributes attr;
emscripten_webgl_init_context_attributes(&attr);
attr.majorVersion = 2;                               // WebGL2
auto ctx = emscripten_webgl_create_context("#canvas", &attr);
emscripten_webgl_make_context_current(ctx);

// Képkocka — minden objektumra a teljes állapotbeállítás
void RenderFrame(const Scene& scene) {
    glClearColor(0.05f, 0.05f, 0.07f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);

    glUseProgram(program);
    glBindBufferBase(GL_UNIFORM_BUFFER, 0, cameraUbo);
    glBufferSubData(GL_UNIFORM_BUFFER, 0, sizeof(CameraUBO), &scene.camera);

    for (const auto& obj : scene.objects) {
        glBindVertexArray(obj.vao);
        glUniformMatrix4fv(locWorld, 1, GL_FALSE, &obj.world[0][0]);
        glUniform3fv(locColor, 1, &obj.color[0]);
        glDrawElements(GL_TRIANGLES, obj.indexCount, GL_UNSIGNED_INT, nullptr);
        // ≈ 4 validált hívás + JS-átmenet objektumonként
    }
}
```

Ez szinte szó szerint a thesis kódja — a portolás itt a legolcsóbb.

### WebGPU (Dawn C++ API: `webgpu_cpp.h`, emdawnwebgpu)

> A `webgpu_cpp.h` részletei verzióról verzióra változhatnak (a Dawn nem garantál stabil C++ API-t);
> az alábbi vázlat a 2025–26-os állapotot követi.

**Inicializálás (aszinkron!)** — a böngészőben az adapter és a device lekérése aszinkron; a legtisztább,
ha a callbackből indítjuk a fő ciklust, így nincs szükség ASYNCIFY-ra vagy JSPI-ra.

```cpp
#include <webgpu/webgpu_cpp.h>

wgpu::Instance instance = wgpu::CreateInstance();

instance.RequestAdapter(nullptr, wgpu::CallbackMode::AllowSpontaneous,
    [](wgpu::RequestAdapterStatus status, wgpu::Adapter adapter, wgpu::StringView msg) {
        if (status != wgpu::RequestAdapterStatus::Success) { /* "WebGPU nem elérhető" képernyő */ return; }

        wgpu::DeviceDescriptor dd{};
        dd.SetUncapturedErrorCallback(
            [](const wgpu::Device&, wgpu::ErrorType, wgpu::StringView m) { Log::Error(m); });

        adapter.RequestDevice(&dd, wgpu::CallbackMode::AllowSpontaneous,
            [](wgpu::RequestDeviceStatus s, wgpu::Device device, wgpu::StringView) {
                if (s == wgpu::RequestDeviceStatus::Success)
                    App::Get().OnDeviceReady(std::move(device));   // innen indul a main loop
            });
    });
```

**Surface a canvasra (csak Emscripten alatt):**

```cpp
wgpu::EmscriptenSurfaceSourceCanvasHTMLSelector canvasSrc{};
canvasSrc.selector = "#canvas";
wgpu::SurfaceDescriptor sd{ .nextInChain = &canvasSrc };
wgpu::Surface surface = instance.CreateSurface(&sd);

wgpu::SurfaceConfiguration cfg{ .device = device, .format = surfaceFormat,
                                .width = w, .height = h };
surface.Configure(&cfg);
```

**Pipeline — egyszer, betöltéskor:**

```cpp
wgpu::ShaderSourceWGSL wgsl{};
wgsl.code = shaderSource;                          // a 3. pont WGSL kódja
wgpu::ShaderModuleDescriptor smd{ .nextInChain = &wgsl };
wgpu::ShaderModule module = device.CreateShaderModule(&smd);

// vertex layout: pos (vec3f) + normal (vec3f), interleaved
wgpu::VertexAttribute attrs[2] = {
    { .format = wgpu::VertexFormat::Float32x3, .offset = 0,  .shaderLocation = 0 },
    { .format = wgpu::VertexFormat::Float32x3, .offset = 12, .shaderLocation = 1 },
};
wgpu::VertexBufferLayout vbl{ .arrayStride = 24, .attributeCount = 2, .attributes = attrs };

wgpu::ColorTargetState color{ .format = surfaceFormat };
wgpu::FragmentState fs{ .module = module, .entryPoint = "fs_main",
                        .targetCount = 1, .targets = &color };
wgpu::DepthStencilState depth{ .format = wgpu::TextureFormat::Depth24Plus,
                               .depthWriteEnabled = true,
                               .depthCompare = wgpu::CompareFunction::Less };

wgpu::RenderPipelineDescriptor rpd{
    .vertex       = { .module = module, .entryPoint = "vs_main", .bufferCount = 1, .buffers = &vbl },
    .primitive    = { .cullMode = wgpu::CullMode::Back },
    .depthStencil = &depth,
    .fragment     = &fs,
};
wgpu::RenderPipeline pipeline = device.CreateRenderPipeline(&rpd);   // itt történik a validáció
```

**Képkocka — csak parancsrögzítés:**

```cpp
void RenderFrame(const Scene& scene) {
    queue.WriteBuffer(cameraBuffer, 0, &scene.camera, sizeof(CameraUBO));
    // objektum-adatok: egyetlen nagy buffer, egyetlen WriteBuffer (dynamic offsettel címezve)
    queue.WriteBuffer(objectBuffer, 0, scene.objectData.data(), scene.objectData.size_bytes());

    wgpu::SurfaceTexture st;
    surface.GetCurrentTexture(&st);

    wgpu::RenderPassColorAttachment ca{
        .view = st.texture.CreateView(),
        .loadOp = wgpu::LoadOp::Clear, .storeOp = wgpu::StoreOp::Store,
        .clearValue = { 0.05, 0.05, 0.07, 1.0 },
    };
    wgpu::RenderPassDepthStencilAttachment da{
        .view = depthView, .depthLoadOp = wgpu::LoadOp::Clear,
        .depthStoreOp = wgpu::StoreOp::Store, .depthClearValue = 1.0f,
    };
    wgpu::RenderPassDescriptor rp{ .colorAttachmentCount = 1, .colorAttachments = &ca,
                                   .depthStencilAttachment = &da };

    wgpu::CommandEncoder enc = device.CreateCommandEncoder();
    wgpu::RenderPassEncoder pass = enc.BeginRenderPass(&rp);
    pass.SetPipeline(pipeline);
    pass.SetBindGroup(0, cameraBindGroup);
    for (uint32_t i = 0; i < scene.objects.size(); ++i) {
        const auto& obj = scene.objects[i];
        uint32_t offset = i * kObjectStride;                     // 256 bájtos igazítás
        pass.SetBindGroup(1, objectBindGroup, 1, &offset);
        pass.SetVertexBuffer(0, obj.vbo);
        pass.SetIndexBuffer(obj.ibo, wgpu::IndexFormat::Uint32);
        pass.DrawIndexed(obj.indexCount);
    }
    pass.End();

    wgpu::CommandBuffer cb = enc.Finish();
    queue.Submit(1, &cb);
    // böngészőben a megjelenítés automatikus; natív (Dawn) buildben: surface.Present();
}
```

Több a kód, de a felépítés **explicit**: a pipeline minden állapotot tartalmaz, így képkockánként nem
lehet „elfelejtett glEnable” jellegű hibát véteni, a draw-hívások pedig olcsók.

---

## 5. Compute: conemap-generálás (a thesis `ConemapGenerator`-a)

Egyszerűsített, naiv O(N²) conemap: minden texelre a legkisebb kúparányt keressük azok közül a
texelek közül, amelyek magasabbak nála.

### WebGPU — natív compute shader

```wgsl
@group(0) @binding(0) var heightTex : texture_2d<f32>;
@group(0) @binding(1) var coneTex   : texture_storage_2d<rgba16float, write>;

@compute @workgroup_size(8, 8)
fn cs_main(@builtin(global_invocation_id) id : vec3u) {
    let size = textureDimensions(heightTex);
    if (id.x >= size.x || id.y >= size.y) { return; }

    let h0  = textureLoad(heightTex, vec2i(id.xy), 0).r;
    let uv0 = (vec2f(id.xy) + 0.5) / vec2f(size);
    var ratio = 1.0;

    for (var y = 0u; y < size.y; y++) {
        for (var x = 0u; x < size.x; x++) {
            let h = textureLoad(heightTex, vec2i(i32(x), i32(y)), 0).r;
            if (h > h0) {
                let d = distance(uv0, (vec2f(f32(x), f32(y)) + 0.5) / vec2f(size));
                ratio = min(ratio, d / (h - h0));
            }
        }
    }
    textureStore(coneTex, vec2i(id.xy), vec4f(h0, sqrt(ratio), 0.0, 1.0));
}
```

```cpp
wgpu::ComputePassEncoder cp = enc.BeginComputePass();
cp.SetPipeline(conemapPipeline);
cp.SetBindGroup(0, conemapBindGroup);
cp.DispatchWorkgroups((w + 7) / 8, (h + 7) / 8);
cp.End();
```

A workgroup shared memory (`var<workgroup>`) segítségével a heightmap csempékben betölthető, ami a
naiv változatnál nagyságrendekkel gyorsabb — ez WebGL2-ben nem érhető el.

### WebGL2 — kerülőút fragment shaderrel

Teljes képernyős háromszöget rajzolunk egy float textúrába kötött framebufferre. A float render
target **extensiont igényel** (`EXT_color_buffer_float`), shared memory nincs, és egy túl hosszú
draw call-t a böngésző (TDR / watchdog) megszakíthat, ezért a munkát több részre kell bontani.

```glsl
#version 300 es
precision highp float;
uniform sampler2D uHeight;
uniform ivec2 uRowRange;          // darabolás: egy hívásban csak néhány sort nézünk végig
out vec4 outCone;

void main() {
    ivec2 size = textureSize(uHeight, 0);
    ivec2 p    = ivec2(gl_FragCoord.xy);
    float h0   = texelFetch(uHeight, p, 0).r;
    vec2  uv0  = (vec2(p) + 0.5) / vec2(size);
    float ratio = 1.0;
    for (int y = uRowRange.x; y < uRowRange.y; ++y)
        for (int x = 0; x < size.x; ++x) {
            float h = texelFetch(uHeight, ivec2(x, y), 0).r;
            if (h > h0) {
                float d = distance(uv0, (vec2(x, y) + 0.5) / vec2(size));
                ratio = min(ratio, d / (h - h0));
            }
        }
    outCone = vec4(h0, ratio, 0.0, 1.0);   // + ping-pong a részeredmények min()-jéhez
}
```

### A thesis SSBO-s debug rendszere

- **WebGPU:** `var<storage, read_write>` buffer + `atomicAdd` a fragment shaderben — közvetlenül
  portolható.
- **WebGL2:** nincs írható buffer a shaderekből (csak transform feedback a vertex stage-ből). A
  sugárútvonalak rögzítését textúrába kódolással kellene megoldani — lényegesen bonyolultabb.

---

## 6. Felhasználói shaderek a motorban

A motor egyik fő funkciója, hogy a felhasználó saját shadert írhat. WebGPU esetén:

1. **WGSL a felhasználói nyelv.** A böngésző maga fordítja (`device.CreateShaderModule`), ehhez
   nem kell külön fordítót a WASM-ba csomagolni. A fordítási hibák soronként, pozícióval
   lekérhetők (`ShaderModule::GetCompilationInfo`) → közvetlenül megjeleníthetők a szerkesztőben.
2. **Saját preprocesszor** a thesis GLSL modulrendszerének mintájára:
   `#include "Engine/Camera.wgsl"`, `#define`, `#ifdef` (shader-permutációk). Ez egyszerű
   szöveg-előfeldolgozás C++-ban, a sorszám-leképezéssel együtt (hogy a hibaüzenet az eredeti fájl
   sorára mutasson).
3. **Motor által adott „szerződés”:** a felhasználói shader csak a megadott belépési pontokat
   írja meg (pl. `fn surface(input: SurfaceInput) -> SurfaceOutput`), a kamerát, transzformációt és
   fényeket a motor modulja adja — hasonlóan az Unreal material-rendszerének szöveges változatához.
4. **Opcionálisan GLSL támogatás később:** GLSL → WGSL fordító WASM-ba csomagolva (pl. a Rust-alapú
   *naga*, vagy glslang + Tint). Ez több MB letöltési méret, ezért csak igény esetén, lusta
   betöltéssel.

---

## 7. Hatékonysági szempontok összefoglalva

| Szempont | WebGPU | WebGL2 |
|---|---|---|
| Sok objektum (1000+ draw call) | Jó: olcsó hívások, render bundle, indirect draw | Gyenge: CPU-korlátos lesz hamar |
| JS↔WASM átmenetek | Kevesebb (egy-egy hívás több munkát végez) | Sok (minden `gl*` hívás) |
| GPU-n futó szimuláció (részecske, fizika, culling) | Compute shaderrel | Csak fragment shaderes trükkökkel |
| Shaderfordítás akadása (hitch) | Pipeline-létrehozás aszinkron is lehet (`CreateRenderPipelineAsync`) | Linkelés blokkol (részben `KHR_parallel_shader_compile`) |
| Többszálúság | Device elérhető workerből is | Egy kontextus egy szálon |
| Memória-feltöltés | `queue.WriteBuffer`, mapelt staging bufferek | `glBufferSubData` (másolás JS heapen át) |

---

## 8. C++ → Emscripten → WebAssembly: a gyakorlati menet

### 8.1 Eszközlánc telepítése

```bash
git clone https://github.com/emscripten-core/emsdk.git
cd emsdk
./emsdk install latest
./emsdk activate latest
source ./emsdk_env.sh          # emcc, em++, emcmake elérhetővé válik a PATH-ban
emcc --version                 # emdawnwebgpu-hoz ≥ 4.0.10 kell
```

### 8.2 CMake: egy forrás, két célplatform

A thesis felépítése (`CSM_lib` statikus könyvtár + vékony `main.cpp` + tesztek) **változatlanul
megtartható**. Ugyanaz a kód fordul natívra (Dawn, gyors iteráció, GoogleTest, RenderDoc) és WASM-ra.

```cmake
cmake_minimum_required(VERSION 3.24)
project(Verteron CXX)
set(CMAKE_CXX_STANDARD 20)

add_library(engine_lib STATIC ${ENGINE_SOURCES})
add_executable(engine src/main.cpp)
target_link_libraries(engine PRIVATE engine_lib)

if(EMSCRIPTEN)
    # WebGPU: compile- ÉS link-időben is meg kell adni
    target_compile_options(engine_lib PUBLIC --use-port=emdawnwebgpu)
    target_link_options(engine PRIVATE
        --use-port=emdawnwebgpu
        -sALLOW_MEMORY_GROWTH=1       # a heap dinamikusan nőhet
        -sENVIRONMENT=web
        -sEXPORTED_RUNTIME_METHODS=ccall,cwrap
        $<$<CONFIG:Release>:-O3 -flto>
        $<$<CONFIG:Debug>:-g -sASSERTIONS=2>)
    set_target_properties(engine PROPERTIES SUFFIX ".js")   # engine.js + engine.wasm, saját index.html
else()
    find_package(Dawn CONFIG REQUIRED)                       # natív WebGPU
    target_link_libraries(engine_lib PUBLIC dawn::webgpu_dawn)
endif()
```

### 8.3 Fordítás és futtatás

```bash
# WASM
emcmake cmake -B build-web -DCMAKE_BUILD_TYPE=Release
cmake --build build-web -j
emrun --no_browser --port 8080 build-web/      # vagy bármely statikus szerver

# natív (fejlesztéshez, tesztekhez)
cmake -B build-native -DCMAKE_BUILD_TYPE=Debug -DBUILD_TESTS=ON
cmake --build build-native -j && ctest --test-dir build-native
```

Függőségek: a vcpkg-nak van `wasm32-emscripten` tripletje; az SDL3 Emscripten portként is
elérhető (`--use-port=sdl3`); a Dear ImGui-nak van `imgui_impl_sdl3` és `imgui_impl_wgpu` backendje,
mindkettő támogatja az Emscriptent; a GLM header-only.

### 8.4 A fő ciklus — a legfontosabb szemléletváltás

A böngészőben **nem lehet blokkoló `while` ciklus**: a vezérlést minden képkocka után vissza kell
adni a böngészőnek.

```cpp
#ifdef __EMSCRIPTEN__
#include <emscripten.h>
#endif

int main() {
    static App app;
    app.Init();                                   // az aszinkron device-kérés innen indul
#ifdef __EMSCRIPTEN__
    // requestAnimationFrame-hez kötve, a monitor frissítési frekvenciáján
    emscripten_set_main_loop_arg([](void* p) { static_cast<App*>(p)->Frame(); }, &app, 0, false);
#else
    while (app.IsRunning()) app.Frame();
#endif
}
```

### 8.5 Fájlok és perzisztencia

| Igény | Megoldás |
|---|---|
| Motor beépített assetjei (alap shaderek, ikonok) | `--preload-file assets@/assets` → `.data` csomag, a virtuális FS-ből `fopen`-nel olvasható |
| Felhasználói projekt (jelenet, kód, shader) | szerverről `fetch` (REST API) → memóriába; mentés ugyanígy |
| Helyi cache / offline munka | OPFS vagy IndexedDB (Emscripten WasmFS / IDBFS) |
| Feltöltött textúra / modell | `<input type=file>` → JS → `Uint8Array` → WASM heap |

JS-hívás C++-ból közvetlenül (pl. mentés a szerverre):

```cpp
#include <emscripten.h>

EM_JS(void, js_save_project, (const char* id, const char* json), {
    fetch('/api/projects/' + UTF8ToString(id), {
        method: 'PUT',
        headers: { 'Content-Type': 'application/json' },
        body: UTF8ToString(json),
    });
});
```

C++ osztályok JS felé kiajánlására (pl. egy HTML-alapú szerkesztőpanelhez) az **embind** szolgál
(`EMSCRIPTEN_BINDINGS`).

### 8.6 Korlátok, amikre előre tervezni kell

- **Szálak:** a pthread-támogatás `SharedArrayBuffer`-t igényel, ehhez a szervernek
  *cross-origin isolation* fejléceket kell küldenie
  (`Cross-Origin-Opener-Policy: same-origin`, `Cross-Origin-Embedder-Policy: require-corp`) —
  ez az Apache proxy / az app konténer konfigurációját érinti.
- **Memória:** wasm32 alatt legfeljebb 4 GB (a `-sMEMORY64` még nem mindenhol stabil).
- **Kivételek:** alapból kikapcsolva; `-fwasm-exceptions` kapcsolóval olcsón bekapcsolhatók.
- **Nincs szinkron I/O és nincsenek socketek:** minden hálózat `fetch`/WebSocket, aszinkron.
- **Hibakeresés:** `-g` + a Chrome „C/C++ DevTools Support (DWARF)” bővítménye forráskód-szintű
  lépkedést ad a böngészőben; a GPU-hibákat a natív Dawn buildben, RenderDoc-kal a legkönnyebb
  vizsgálni.
- **Letöltési méret:** `-O3 -flto` (sebesség) vagy `-Oz` (méret), szerveroldali Brotli/gzip
  tömörítés a `.wasm` fájlra; a `.wasm` streaming fordítása (`WebAssembly.instantiateStreaming`)
  a helyes `application/wasm` MIME-típust igényli.
- **SIMD:** `-msimd128` bekapcsolja a WASM SIMD-et (GLM és a saját matematikai kód gyorsítására).

---

## 9. Hogyan fordítható le a thesis architektúrája?

| Thesis (OpenGL 4.5) | Verteron (WebGPU) |
|---|---|
| `IGraphicsApp` + SDL3 eseménykezelés | ugyanaz; SDL3 Emscripten porttal |
| `CommandQueue` / `ICommand` | ugyanaz — WebGPU alatt különösen jól illik, mert a GPU-erőforrás-módosítások úgyis a képkocka elejére valók |
| `ShaderManager` + GLSL modulok + hot-reload | `ShaderManager` + WGSL modulok + saját preprocesszor; a hot-reload a felhasználói shader-szerkesztés alapja |
| `OpenGLRendererVisitor` | `WebGPURendererVisitor` (pipeline-cache kulcs: shader + vertex layout + render state) |
| `ImGuiVisitor` | ugyanaz, `imgui_impl_wgpu` backenddel (szerkesztő) |
| `ConemapGenerator` (compute) | WGSL compute shader |
| SSBO debug | `var<storage, read_write>` buffer |
| Geometry shaderek | compute shader + indirect draw, vagy vertex pulling |
| `TextureManager` / `MaterialManager` `weak_ptr` cache | ugyanaz; a textúrabetöltés aszinkron `fetch`-csel |
| `tests_no_gl` / `tests_gl` | `tests_no_gpu` (natív és akár Node-on futó WASM) / `tests_gpu` (natív Dawn, headless) |

---

## Források

- [WebGPU is now supported in major browsers — web.dev](https://web.dev/blog/webgpu-supported-major-browsers)
- [emdawnwebgpu README — Dawn](https://dawn.googlesource.com/dawn/+/HEAD/src/emdawnwebgpu/pkg/README.md)
- [New in WebGPU 138 — Chrome for Developers](https://developer.chrome.com/blog/new-in-webgpu-138)
- [WebGPU specifikáció](https://www.w3.org/TR/webgpu/) · [WGSL specifikáció](https://www.w3.org/TR/WGSL/)
- [Emscripten dokumentáció](https://emscripten.org/docs/)
