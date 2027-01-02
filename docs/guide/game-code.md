# Game code

Games are written in C++20 against the Verteron SDK (`#include <verteron/sdk.h>`), compiled to WebAssembly and
loaded into the running engine. The code lives in the project's `src/` folder; a new project has a commented
example in `src/game.cpp`.

> The SDK is **experimental**: see [SDK status](sdk.md#status-experimental).

## Components and systems

A **component** is a plain struct with data. `VT_COMPONENT` lists the fields that the editor shows and saves. A
**system** is a function that works on every entity that has certain components.

```cpp
#include <verteron/sdk.h>

// Turns an entity around its vertical axis.
struct Turner {
    float speed = 1.0f; // radians per second
};
VT_COMPONENT(Turner, 1, VT_FIELD(speed, vt::Range(-10.0f, 10.0f)));

static void UpdateTurners(vt::SystemContext& ctx) {
    const float dt = ctx.DeltaTime();
    ctx.Each<vt::LocalTransform, const Turner>([dt](vt::LocalTransform& transform, const Turner& turner) {
        transform.rotation = vt::AngleAxis(turner.speed * dt, vt::vec3(0.0f, 1.0f, 0.0f)) * transform.rotation;
    });
}

VT_GAME_MODULE(game) {
    game.Component<Turner>();
    game.System("UpdateTurners", vt::Phase::Update, UpdateTurners);
}
```

After the build, select an entity, add the **Turner** component in Details, and press Play.

The phases are `Start` (once, when the game starts), `Update` and `LateUpdate` (every frame). A `const` component
in `Each` is only read.

## What the SDK offers

| Topic | Examples |
|---|---|
| Entities | `ctx.Each`, `ctx.ParallelEach`, `ctx.Clone` |
| Input | `game.Action("Jump")`, `vt::KeyPressed`, `vt::MouseDelta`, `vt::LockPointer` |
| Physics | `vt::Raycast`, `vt::AddForce`, `vt::AddImpulse`, `vt::SetVelocity`, `vt::ForEachContact` |
| Curves | `vt::FindCurve`, `vt::CurvePoint`, `vt::CurveTangent`, `vt::CurveClosest` |
| Animation | `vt::Animator`, `vt::FindAnimation` |
| UI | `vt::UiButton`, `vt::UiSlider`, `vt::UiText` |
| Game flow | `vt::ResetScene`, `vt::SetTimeScale` (0 pauses the world, the UI keeps working) |
| Messages | `vt::Log` writes to the Output Log |

The [SDK README](../../sdk/README.md) describes them all, with the SDK version that added each.

`ctx.ParallelEach` spreads the entities over several threads. Its function may only change the components it
is given.

## Building

The editor builds when you save a file under `src/` (*File > Build on save*) or with `Ctrl+B`. *File > Force
rebuild* compiles every file again. Errors appear in the Output Log with file and line, and the previous version keeps working until the build succeeds. Loading a new
build stops Play and keeps the state of the scene.

A server can run without the compiler service. The editor then says that builds are unavailable, and you
build on your own computer with the [SDK](sdk.md).

## Limits

- The header-only part of the standard library works (`<vector>`, `<array>`, `<algorithm>`, `<optional>`,
  `<functional>`, `<cmath>`). `std::string`, `std::unordered_map`, iostreams, threads and files do not; use
  `vt::String<N>` for text.
- The server refuses inline assembly, JavaScript blocks (`EM_JS`, `EM_ASM`), platform headers and includes
  outside the project.
- There is no audio and no saved game data yet.
