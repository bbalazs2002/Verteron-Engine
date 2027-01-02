# Verteron Engine — Visual Design

The visual language of every Verteron surface: the ImGui editor, the web pages served by the `app`
service (EJS), the runtime's HTML shell and the project website.

Reference mockups (HTML/CSS, by the project owner):
- [mockups/editor.html](mockups/editor.html): editor layout and components
- [mockups/landing.html](mockups/landing.html) + [landing.css](mockups/landing.css): website hero

The mockups define the *style only*: their texts, labels and example content are placeholders and are
not normative (the UI language stays English). The editor implements the look in ImGui and does not need to match them
pixel for pixel. Where ImGui cannot reproduce an effect (blur, CSS gradients, glows) the closest
cheap approximation is listed below.

## 1. Design tokens

Single source of truth. CSS uses the custom properties as written; C++ uses the same names in
`PascalCase` (e.g. `--verteron-beam` → `Palette::Beam`).

### Surfaces and text

| Token | Value | Use |
|---|---|---|
| `--verteron-bg` | `#0b0d12` | window background, viewport, tab strips, input fields |
| `--verteron-surface` | `#121620` | panels, top bar |
| `--verteron-elevated` | `#1a2030` | buttons, cards, property sections, hover rows |
| `--verteron-border` | `#273046` | default 1 px borders and separators |
| `--verteron-border-beam` | `rgba(245,158,11,0.36)` | borders of emphasized frames (top/status bar, property sections, HUD) |
| `--verteron-text` | `#f1f5f9` | primary text |
| `--verteron-text-muted` | `#9aa6bd` | secondary text, inactive tabs, log text |
| `--verteron-text-dim` | `#64708a` | labels, comments, disabled |

### Accents (semantic, not decorative)

| Token | Value | Meaning |
|---|---|---|
| `--verteron-beam` | `#f59e0b` | **primary**: the action, the selection, the active tab/tool, resize handles, Play |
| `--verteron-beam-hover` | `#fbbf24` | hover/pressed state of beam elements; brand text; active tab text |
| `--verteron-beam-soft` | `rgba(245,158,11,0.16)` | selected row and active tool background |
| `--verteron-particle` | `#7c6cf0` | **GPU/compute**: compute passes, GPU-side objects, secondary emphasis; ghost-button hover border |
| `--verteron-particle-hover` | `#9a8df7` | keywords in code, focus ring, badges |
| `--verteron-accent-sky` | `#38bdf8` | **attributes and info**: WGSL attributes, file-type tags, links |
| `--verteron-ok` | `#10b981` | success (build finished, device ready) |
| `--verteron-warn` | `#eab308` | warnings, literals in code |
| `--verteron-err` | `#ef4444` | errors, shader compile failures |

Rule: beam marks *what the user acts on or has selected*; particle marks *what runs on the GPU*. Do not
use either as plain decoration, so that they keep their meaning.

### Typography

| Token | Value | Use |
|---|---|---|
| `--font-sans` | Inter | all UI text |
| `--font-mono` | JetBrains Mono | code, numbers in fields, log, HUD, status bar, tags |

Editor sizes: UI 13 px, small UI (tabs, buttons, tags) 12 px, mono 11.5 px, micro labels 10–11 px.
Both fonts are SIL OFL 1.1 licensed and are embedded in the editor as **subsets** (Latin + Latin
Extended, incl. Hungarian accents, plus the symbols used by icons), compressed, and loaded once;
budget ≈ 250 KB total. Implemented (M3): `editor/assets/fonts` holds Inter Regular, Inter SemiBold and
JetBrains Mono Regular (164 KB together, licences next to them), regenerated with
`tools/subset_fonts.py`; the editor embeds them under `/editor/fonts` and rasterizes them at the device
pixel ratio. The top bar shows the mark (`editor/assets/brand/verteron-mark-64.png`, made from
`verteron-mark-1024.png` by `tools/make_editor_icon.py`) and the wordmark in **Verteron Display**, the
logo's titling face (`VerteronDisplay-Regular.ttf` in the editor and on the website's top bar). It is
for titles only (the wordmark, headings), never running text or UI labels: it reads poorly at length. The
editor's loading screen uses `verteron-logo-dark-animated.svg` itself (sharp and shown at once; it may pause
briefly while the engine's start-up keeps the main thread busy, which the user accepted on 2027-01-02). Until
v0.8.9 it used two animated WebP renderings of it, `verteron-logo-dark-intro.webp` (played once, 7.2 s) and
`verteron-logo-dark-loop.webp` (the seamless 6.4 s idle loop); they are kept but unused. The *Loader logo* workflow renders them (`tools/logo/render_loader_webp.mjs`); it runs only
when started by hand (Run workflow) after the SVG changes; commit its artifact to `docs/design/logos/`. The grid's bend under the falling particle is SMIL
(`<animate>`), not CSS: the renderer pauses and seeks the SVG's own clock as well, so that the grid stays flat
until the particle lands. The SVG's endless animations therefore share a 6.4 s
period and all run by 7.2 s. Limitation (checked by the user, 2026-12-31): this holds on desktop
Chrome; on a phone the animated WebP stops too while the main thread is blocked, so the loader may still
pause briefly there. Accepted: the editor targets desktop browsers.

Icons: `editor/assets/fonts/VerteronIcons.ttf` (≈ 20 KB) is a subset of **Tabler Icons** outline (MIT,
`TablerIcons-LICENSE.txt` next to it), merged into each UI font, so an icon is a string in any label.
`editor/core/IconsVerteron.h` names them `ICON_VT_*` (the editor's names, not Tabler's); both files are
generated by `tools/icons/build_icons.py` from the `@tabler/icons-webfont` package, whose table maps each
name to a Tabler icon. Buttons that show only an icon are square (`EditorTheme::IconButton`), draw the
icon centred by the glyph's own bounds (`EditorTheme::DrawIcon`) and always carry a tooltip with the action
and its shortcut. Each panel's tab (or title bar) has a maximize / restore button between the title and the
close button.

### Geometry

| Element | Radius | Other |
|---|---|---|
| windows/panels | 0 | panels are separated by 4 px resize gutters |
| buttons, fields, cards, HUD pills | 6 px (fields 4 px) | 1 px border |
| tabs | 5 px top corners | active tab: 2 px beam overline |
| property sections | 6 px | beam-tinted border, 8 px padding |

Spacing unit 2 px; common values 6, 8, 10 px. Bar heights: top bar 44 px, tab strip 32 px, status bar 26 px.

## 2. Editor layout

```mermaid
flowchart TB
    TOP["Top bar: brand · menus · undo/redo | Play · Pause · Stop | full screen"]
    subgraph WS[Dockspace]
        direction LR
        L["Outliner<br/>(over) Compute Passes"]
        C["Viewport + HUD pills<br/>(over) Content Browser · Output Log · Uploads"]
        R["Details"]
    end
    STATUS["Status bar: device state · selection · build/upload progress"]
    TOP --> WS --> STATUS
```

- Default dock layout as in the mockup: left column 260 px (Outliner 62 % / Compute Passes 38 %),
  right column 310 px (Details), bottom dock 220 px. Users can rearrange; the layout is saved per user.
- Panels are `IEditorPanel` implementations (Architecture 12.1). From the mockup, **Compute Passes** (the
  GPU passes of the frame) exists; **WGSL Preview** (the preprocessed source of a shader permutation) is
  planned with project shaders. The Code Editor opens over the viewport, Settings next to Details.
- The viewport HUD (projection, backend, FPS, active gizmo) is drawn as small overlay windows
  ("pills") in the viewport's corners.

## 3. ImGui mapping

Applied once in `EditorTheme::Apply()` (M3). ImGui colors are linear RGBA floats; the values below are
the sRGB tokens (the editor renders ImGui into an sRGB target, so no conversion is needed).

| ImGuiCol | Token |
|---|---|
| `WindowBg`, `ChildBg` | surface |
| `PopupBg`, `FrameBgHovered`* | elevated (*FrameBgHovered: elevated) |
| `MenuBarBg`, `TitleBg`, `TitleBgActive`, `TitleBgCollapsed` | bg |
| `Border`, `Separator`, `TableBorderLight` | border |
| `TableBorderStrong` | border-beam |
| `FrameBg` | bg |
| `FrameBgActive` | bg (border becomes beam: see style) |
| `Text` / `TextDisabled` | text / text-dim |
| `Button` / `ButtonHovered` / `ButtonActive` | elevated / elevated / beam-soft |
| `Header` (selected row) | beam-soft |
| `HeaderHovered` / `HeaderActive` | elevated / beam-soft |
| `Tab`, `TabDimmed` | bg |
| `TabHovered` | elevated |
| `TabSelected`, `TabDimmedSelected` | surface (+ overline) |
| `TabSelectedOverline` | beam (`TabDimmedSelectedOverline`: border) |
| `DockingPreview` | beam @ 40 % |
| `DockingEmptyBg` | bg |
| `SeparatorHovered`, `SeparatorActive`, `ResizeGrip*` | beam |
| `CheckMark`, `SliderGrab`, `SliderGrabActive` | beam / beam / beam-hover |
| `ScrollbarBg` / `ScrollbarGrab` / `…Hovered` / `…Active` | bg / border / text-dim / beam |
| `TextSelectedBg` | particle @ 35 % |
| `NavCursor` (keyboard focus) | particle-hover |
| `PlotLines` / `PlotHistogram` | particle / beam |
| `ModalWindowDimBg` | bg @ 70 % |

Style: `WindowRounding 0`, `ChildRounding 6`, `FrameRounding 4` (buttons via a `ButtonRounding` push of 6),
`PopupRounding 6`, `TabRounding 5`, `GrabRounding 4`, `ScrollbarRounding 6`, `WindowBorderSize 0`,
`FrameBorderSize 1`, `TabBarOverlineSize 2`, `ItemSpacing (6, 6)`, `FramePadding (6, 4)`,
`WindowPadding (8, 8)`, `DockingSeparatorSize 4`.

### Components without a direct ImGui equivalent

| Mockup | Editor implementation |
|---|---|
| Top/status bar gradient (beam → transparent) | `ImDrawList::AddRectFilledMultiColor` over the bar background |
| Selected outliner row with beam outline | `Header` color + `AddRect` in beam @ 55 % |
| Primary button (Play) | pushed colors: beam / beam-hover, text = bg, bold |
| Active tool button | pushed colors: beam-soft background, beam border, beam-hover text |
| Focused field border in beam | `FrameBorderSize 1` + border color pushed to beam while the item is active |
| Property section card | child window with `ChildBg = elevated`, border-beam, 6 px rounding; title in beam-hover, uppercase, 11 px bold |
| Type tags (`COMPUTE`, `MESH`, …) | right-aligned mono 10 px text; particle-hover for GPU items, beam otherwise |
| HUD pills with backdrop blur | overlay windows, surface @ 88 % (no blur), border-beam |
| Glows (brand pip, status dot) | skipped, or a 2-layer soft circle drawn once (no per-frame cost) |
| Viewport radial-gradient background | the viewport shows the scene; the empty-scene background is bg with the editor grid |

## 4. Web surfaces

- The runtime shell (`web/shell.html`), the `app` service pages and `HOSTING.md`-style pages use the
  CSS tokens above verbatim (`landing.css` is the reference).
- The website hero follows the style of `mockups/landing.html` (its copy is a placeholder). All shipped
  surfaces are in English.
- **The website's look** (user's request, 2027-01-01: futuristic, with a Star Trek mood but no LCARS panels; palette, logo
  and Verteron Display stay). It applies to the website only, not to the editor:
  - **Backdrop** (`server/client/space/`, WebGL2 so that it also runs without WebGPU): a slow star field that opens the
    first page of a visit with a short warp jump, and bodies placed by `<div class="stage" data-body="core">` (`core`,
    `knot`, `blocks`, `crystal`, `courier`). A slanted plane splits each body into lit hull and glowing wireframe. Bodies
    need an open band behind them: a `hull` band covers the canvas.
  - **Dividers:** never a horizontal rule. `.bolt` (lightning) and `.slash` close the `.band.hull` sections.
  - **Panels:** cut corners in place of rounded ones (`--edge`, `--fill`, `--cut` in `site.css`).
  - **Arrival:** `.enter` on load, `data-reveal` on scroll. Without JavaScript everything is simply visible.
  - **Limits:** documentation text stays on a calm, nearly opaque plate. Animation follows `prefers-reduced-motion` and
    the footer's Stop animations button. Beam and particle may be decorative here: beam for the lit side and the cut,
    particle for the wireframe.
- Accessibility: text/background pairs meet WCAG AA (text on bg ≈ 17:1, text-muted on surface ≈ 7:1,
  text-dim on surface ≈ 3.6:1, so text-dim is only for labels and non-essential text); focus is always
  visible (2 px particle-hover outline).

## 5. Logos

The logo files live in [logos/](logos/) (by the project owner) and are the single source: build steps
copy them, nobody redraws them.

| File | Use |
| --- | --- |
| `verteron-logo-dark.svg` | Full logo (mark + wordmark, white text) on dark backgrounds: website hero title, error pages, about dialogs |
| `verteron-logo-light.svg` | Full logo with dark text for light backgrounds (print, light-themed pages) |
| `verteron-mark.svg` | Symbol only, for small brand slots next to a text label: editor title bar (20 px), compact headers |
| `verteron-icon.svg` | Framed symbol: favicon of every web surface, app icon |
| `verteron-mark-1024.png` | Raster mark for places that need a bitmap (social previews, store listings, native icon generation) |
| `*-animated.svg` | Intro animation (CSS keyframes, about 4 s; in `verteron-logo-dark-animated.svg` only CSS, as SVG `<animate>` elements run on a second clock that can start earlier) followed by an endless idle loop (glow, hover, particles; one 6.4 s period; disabled under `prefers-reduced-motion`): for loading screens (runtime and editor start-up) and the website's hero, where the still logo replaces it when animations are stopped |
| `verteron-logo-dark-loop.svg` | The dark animated logo without its intro: complete from the first frame, only the endless idle animations. For the sign-in pages, where the intro looked like a loading screen. Made by `tools/logo/make_loop_svg.mjs`, never edited by hand |
| `verteron-logo-dark-intro.webp`, `-loop.webp` | The dark animated logo as animated WebP (1.5× of 360 px, 25 fps, quality 55, with alpha; 664 + 742 KB): the editor's loading screen until v0.8.9, now unused (the loader shows the SVG again) |

Current uses: favicon (`verteron-icon.svg`) in the runtime shell and in both mockups; the runtime
shell's error page shows `verteron-logo-dark.svg` (both copied into `brand/` next to `index.html` by
`runtime/CMakeLists.txt`); the landing hero title is `verteron-logo-dark-animated.svg`; the editor mockup's brand
slot is `verteron-mark.svg` + "VERTERON". The ImGui editor's top bar shows `verteron-mark-64.png` (from
`verteron-mark-1024.png`) and the wordmark in Verteron Display; the website's top bar does the same with the
TTF (`server/public/fonts`, copied by the client build).
