# Getting started

Create a project in the browser, look around in the editor, and run a first change to the game code.

> Verteron is **experimental**: project files and the game API can still change between versions. Keep a copy of
> important projects with *File > Export project (.zip)*.

## 1. Check your browser

Verteron needs WebGPU and WebAssembly threads. Chrome or Edge 113 or newer on a desktop computer is
recommended; connecting a local folder works only in Chromium-based browsers. The **Browser check** page of
the site tests everything the editor needs and tells you what to do when something is missing.

On Linux, WebGPU may be off by default. In Chrome open `chrome://flags`, enable `#enable-unsafe-webgpu` and
`#enable-vulkan`, then restart the browser.

## 2. Create a project

1. Sign in. The online editor is open to invited people for now, and the invitation is a link from the person who
   runs the site. Open it first: it asks for a password and an authenticator app on your phone, or, if you already
   have an account with the same sign-in, only for your consent.
2. On the **Projects** page enter a name and choose **Create project**. The editor opens with a small starter
   scene and starter game code.
3. Press **Play** in the top bar (or `Ctrl+P`). Press it again to stop: the scene returns to exactly how
   it was before.

An exported project (a file ending in `-project.zip`) becomes a new project with **Import project…** on the
same page.

## 3. Change the scene

- Add something with the **Create** menu, for example *Create > Point light*.
- Click it in the Viewport or in the Outliner, and edit its components in **Details**.
- Press `2` for the move tool and drag the arrows. Hold `Ctrl` while dragging to snap.
- `Ctrl+Z` takes back any edit.

## 4. Change the game code

1. Open the **Files** view of the Content Browser and double-click `src/game.cpp`.
2. Change a number, for example the `speed` of `Bob`, and save with `Ctrl+S`.
3. The server compiles the code and the editor loads the new module without a page reload. Compile errors
   appear in the **Output Log** with the file and line.

A component's defaults apply to components added afterwards; an entity already in the scene keeps its own
values, which you edit in Details.

## 5. Save

`Ctrl+S` saves the project to the server. The editor also saves by itself every two minutes, into one autosave
slot. *File > Save version…* keeps a named version.

## Next steps

- [The editor](editor.md): panels, controls, saves and files
- [Building a game](building-a-game.md): physics, animation, particles, UI and input
- [Game code](game-code.md): components and systems in C++
- [Exporting and hosting](export-and-hosting.md): publish your game
- *File > Load demo > Spire* copies a complete first-person sample game into the open project. It replaces
  the project's scene and code, so try it in a new project.
