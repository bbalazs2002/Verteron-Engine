# Exporting and hosting a game

*File > Export game (.zip)* makes a complete web game that runs without the editor and without a Verteron server.
You host it yourself, on any web server that can send two HTTP headers. With the [SDK](sdk.md), `vt export`
makes the same folder.

## What is in the folder

| File | What it is |
|---|---|
| `index.html`, `index.js`, `index.wasm`, `brand/` | the page and the Verteron player |
| `game.pak` | your scenes, assets and compiled code (not the source code) |
| `HOSTING.md` | settings for nginx, Apache, Caddy, Netlify and Cloudflare Pages |
| `serve.py` | a local test server |

## Try it on your computer

```sh
python3 serve.py
```

Then open <http://localhost:8000/>. Opening `index.html` directly from the disk does not work.

## Put it on the web

1. Copy the folder to your web server.
2. Serve it over HTTPS.
3. Send these headers with every file:

   ```
   Cross-Origin-Opener-Policy: same-origin
   Cross-Origin-Embedder-Policy: require-corp
   ```

4. Serve `.wasm` files as `application/wasm` (most servers already do).

`HOSTING.md` has the settings to copy for your server. GitHub Pages cannot send these headers, so it cannot host
the game as it is. Compressing `index.wasm`, `index.js` and `game.pak` makes the first load much faster.

## Players' browsers

Players need a browser with WebGPU: Chrome, Edge or another Chromium-based browser from version 113, Firefox 141 or
newer on Windows, or Safari 26 or newer. Without WebGPU the page explains what is missing.
