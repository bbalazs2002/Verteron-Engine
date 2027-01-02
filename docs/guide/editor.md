# The editor

Find your way around the panels, the controls, Play mode, saves and project files.

![The Verteron editor with the demo scene](../../server/public/img/editor.webp)

## Panels

Every panel opens from the **Window** menu. Drag the tabs to rearrange them; *Window > Reset layout* brings back
the default.

| Panel | What it is for |
|---|---|
| Viewport | the scene; select, move, rotate and scale entities |
| Outliner | the tree of entities; search, group, reparent by dragging, hide with the eye icon |
| Details | the components of the selected entity; add and remove components |
| Content Browser | models, shapes, materials and the project's files |
| Code Editor | the text files you open from the Content Browser |
| Output Log | messages of the engine, the game and the compiler |
| Animation | keyframe animation clips |
| Input | the input actions of the project and their keys |
| Physics | gravity and global forces of the scene |
| Camera Preview | the picture of the selected or active camera |
| Compute Passes | the GPU passes of a frame |
| Uploads | progress of file uploads |
| Settings | editor settings |

`Shift+Space` maximizes the focused panel, `Shift+F11` switches to full screen.

## Controls

| Input | Action |
|---|---|
| `W A S D`, `Q E` | move the camera |
| `Shift` + wheel | movement speed |
| Right mouse | look around |
| Middle, or `Shift` + right mouse | pan |
| `Alt` + left mouse | orbit |
| Wheel | move closer or farther |
| Left click | select (`Ctrl`: toggle, `Shift`: add) |
| `1` `2` `3` `4` | select, move, rotate, scale tool |
| `Ctrl` while dragging | snap |
| `F` | focus the selection |
| `Ctrl+Z`, `Ctrl+Y` | undo, redo |
| `Ctrl+X`, `Ctrl+C`, `Ctrl+V` | cut, copy, paste entities |
| `Ctrl+D`, `Del`, `F2` | duplicate, delete, rename |
| `Ctrl+G` | group |
| `Ctrl+P` | Play, Stop |
| `Ctrl+B` | build the game code (`Ctrl+Shift+B`: compile every file again) |
| `Ctrl+S` | save |
| `Ctrl+=`, `Ctrl+-`, `Ctrl+0` | interface size: larger, smaller, automatic |

*Help > Controls* shows the main ones in the editor.

## Play mode

Play runs the game inside the editor, seen through the active camera. Click the Viewport to give the game the
mouse and keyboard; `Shift+Esc` gives them back to the editor. While the game holds the mouse pointer, the
browser keeps `Esc` for itself: it only releases the pointer, and the game never sees the key, so a game's menu
should use another key (Spire's is `P`). Nothing can be selected
while the game runs or is paused. **Stop** restores the scene as it was before Play.

## Saves

- **Save** (`Ctrl+S`) and **Save version…** make a manual save. A project keeps a limited number of them
  (5 unless the server is set up differently); at the limit you choose which one to replace.
- **Autosave** writes one slot every two minutes when something changed, and when you leave the tab.
- **File > Saves…** lists the saves and restores one.
- The **Projects** page shows how much of your storage is used.
- If a save fails because your session expired, leave the editor open, sign in on another tab with the same account,
  and save again.

## Files

- **Upload:** drop files onto the editor, or use *File > Upload files…*.
- **Models** are OBJ files with their MTL materials; textures are PNG or JPEG images.
- **Code editor:** double-click a text file in *Content Browser > Files*. It has syntax highlighting for C++
  and WGSL.
- **Export project** downloads everything as a zip file that you can import again. *File > Import project (.zip)…*
  replaces the files of the open project, after a warning and a save named "Before import".

### Work in your own IDE

*File > Open local folder…* mirrors the project to a folder on your computer, in both directions. Edit the files
in the program you like: the editor notices the change, builds the code and reloads it. This needs a
Chromium-based browser. If files differ when you connect the folder, the editor asks which side to keep.

## Your account

The **Account** page shows your storage and leads to your name, password and signed-in devices. **Sign out** signs you
out on this device everywhere you use the same sign-in, not only here.

## Engine version

Each project remembers the engine version it was made with. **Change engine version** in the project's menu on
the Projects page updates it, and asks first if the update can break the project.

After an engine update the editor compiles your game code again when you open the project, so the first opening takes
a little longer.
