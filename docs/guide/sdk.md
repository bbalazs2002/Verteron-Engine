# The SDK

The Verteron SDK builds game code on your own computer, with the same settings as the server. Use it to work
offline, to use your own IDE, or with a server that has no compiler service. You do not need it to write game
code in the online editor.

## Status: stable since 1.0.0

SDK **1.0.0** is the first stable version (the same API and module ABI 8 as 0.8.1; games built with SDK 0.8.x keep
working). Within 1.x your game code keeps working; only a new major version breaks. A release is stable only when its
release notes say so; with an experimental version:

- a new version can change or remove functions, so your code may need changes when you update;
- keep the SDK version your game was built with.

## Install

1. Get the newest SDK from the site's **Download** page, or a `sdk-v…` release from
   [GitHub Releases](https://github.com/bbalazs2002/Verteron-Engine/releases), and unpack it.
2. Install [Emscripten](https://emscripten.org/docs/getting_started/downloads.html), exactly the version named in
   the SDK's `emsdk-version` file:

   ```sh
   ./emsdk install <version>
   ./emsdk activate <version>
   source ./emsdk_env.sh
   ```

Linux and macOS are supported. On Windows use WSL, or the CMake route.

## Make a game

```sh
/path/to/verteron-sdk/bin/vt new mygame
/path/to/verteron-sdk/bin/vt build mygame
/path/to/verteron-sdk/bin/vt export mygame
python3 mygame/build/export/serve.py
```

| Command | What it does |
|---|---|
| `vt new <dir>` | creates a game project |
| `vt build [dir]` | compiles `src/` into `build/game.wasm` |
| `vt export [dir]` | makes the [playable game](export-and-hosting.md) in `build/export/` |
| `vt check <module.wasm>` | checks what a module imports from the engine |
| `vt version` | shows the SDK, module ABI and Emscripten versions |

## Use it with the editor

Open the game's folder in the editor with *File > Open local folder…*. When `vt build` finishes, the editor loads
the new module. Turn off *File > Build on save* if the server should not build as well.

## More

The [SDK README](../../sdk/README.md) has the details: CMake and IDE support, everything game code can use, and
the options of `vt`.
