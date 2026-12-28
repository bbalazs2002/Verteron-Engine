// Files the game export adds next to the player: the hosting guide and a local test server.

export function hostingGuide(name: string, engine: string): string {
    return `# Hosting ${name}

This folder is a complete web game made with Verteron ${engine}. Copy it to any web server that can send
two HTTP headers; no server-side code is needed.

| File | What it is |
|---|---|
| \`index.html\` | the game page |
| \`index.js\`, \`index.wasm\` | the Verteron player |
| \`game.pak\` | the game: scenes, models, textures and the compiled game code |
| \`brand/\` | icons for the page |
| \`serve.py\` | a local test server (Python 3) |

## Try it locally

\`\`\`sh
python3 serve.py            # then open http://localhost:8000/
python3 serve.py --port 9000
\`\`\`

Opening \`index.html\` directly from the disk (\`file://\`) does not work: browsers only run threaded
WebAssembly on pages served with the headers below.

## Requirements

1. **Cross-origin isolation.** Every response of the game's pages must carry
   \`\`\`
   Cross-Origin-Opener-Policy: same-origin
   Cross-Origin-Embedder-Policy: require-corp
   \`\`\`
   The player uses threads (SharedArrayBuffer), which browsers only allow on isolated pages. Without them
   the page says "The page is not cross-origin isolated".
2. **HTTPS** (or \`localhost\`): WebGPU and isolation need a secure context.
3. **MIME type** \`application/wasm\` for \`.wasm\` files (most servers already send it).
4. **A browser with WebGPU**: Chrome, Edge or another Chromium-based browser; Firefox and Safari in their
   recent versions. On Linux, Chrome may need \`chrome://flags\` → \`#enable-unsafe-webgpu\` and
   \`#enable-vulkan\`.

Compressing \`index.wasm\`, \`index.js\` and \`game.pak\` (gzip or Brotli) makes the first load much faster.

## Server examples

**nginx**

\`\`\`nginx
location /my-game/ {
    add_header Cross-Origin-Opener-Policy same-origin always;
    add_header Cross-Origin-Embedder-Policy require-corp always;
    types { application/wasm wasm; }
    gzip on;
    gzip_types application/wasm application/javascript application/octet-stream;
}
\`\`\`

**Apache** (\`.htaccess\` in this folder, with \`mod_headers\`)

\`\`\`apache
Header always set Cross-Origin-Opener-Policy "same-origin"
Header always set Cross-Origin-Embedder-Policy "require-corp"
AddType application/wasm .wasm
\`\`\`

**Caddy**

\`\`\`caddy
example.com {
    root * /srv/my-game
    file_server
    encode zstd gzip
    header Cross-Origin-Opener-Policy same-origin
    header Cross-Origin-Embedder-Policy require-corp
}
\`\`\`

**Netlify, Cloudflare Pages** (a file named \`_headers\` in this folder)

\`\`\`
/*
  Cross-Origin-Opener-Policy: same-origin
  Cross-Origin-Embedder-Policy: require-corp
\`\`\`

**GitHub Pages** cannot send custom headers, so it cannot host the game as it is.

## Embedding in another page

Put the game in an \`<iframe>\` on a page that is itself cross-origin isolated (same headers), and add
\`allow="cross-origin-isolated"\` to the iframe. Resources from other origins need
\`Cross-Origin-Resource-Policy\` or CORS headers, otherwise \`require-corp\` blocks them.
`;
}

export const SERVE_PY = `#!/usr/bin/env python3
"""Serves this folder for testing the game locally, with the headers the Verteron player needs
(cross-origin isolation for threads, application/wasm). Usage: python3 serve.py [--port 8000] [--bind ADDR]"""

import argparse
import functools
import http.server
import os


class Handler(http.server.SimpleHTTPRequestHandler):
    extensions_map = {**http.server.SimpleHTTPRequestHandler.extensions_map,
                      ".wasm": "application/wasm", ".js": "text/javascript", ".pak": "application/octet-stream"}

    def end_headers(self):
        self.send_header("Cross-Origin-Opener-Policy", "same-origin")
        self.send_header("Cross-Origin-Embedder-Policy", "require-corp")
        self.send_header("Cache-Control", "no-cache")
        super().end_headers()


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--port", type=int, default=8000)
    parser.add_argument("--bind", default="127.0.0.1", help="address to listen on (default: this computer only)")
    args = parser.parse_args()
    root = os.path.dirname(os.path.abspath(__file__))
    handler = functools.partial(Handler, directory=root)
    with http.server.ThreadingHTTPServer((args.bind, args.port), handler) as server:
        print(f"Serving {root} at http://{'localhost' if args.bind == '127.0.0.1' else args.bind}:{args.port}/ (Ctrl+C stops)", flush=True)
        try:
            server.serve_forever()
        except KeyboardInterrupt:
            pass


if __name__ == "__main__":
    main()
`;
