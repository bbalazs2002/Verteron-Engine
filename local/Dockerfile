# syntax=docker/dockerfile:1
# The LOCAL test environment's image (local/compose.yml): the web editor and player compiled from the checked-out
# sources, the app service and the development sign-in stand-in. Never used for releases: releases are built by
# .github/workflows/release.yml from server/Dockerfile, whose .dockerignore sends none of local/.
# The build context is the repository root; local/Dockerfile.dockerignore (not the root .dockerignore) says what
# is sent.

# The same pins as the release images (server/Dockerfile.compiler, server/Dockerfile).
ARG EMSDK_IMAGE=emscripten/emsdk:7.0.5@sha256:b65cf3fb6a6737d45401458342164e1e5a1f20b5917bc4dc6c445bae6a0f10c1
ARG NODE_IMAGE=node:26.15.1-alpine3.25@sha256:5f34ae846dc28d3666d2929d94301a3cf79ca946c36f467525ee869dfb171e33

# ---- The web editor and the player (WebAssembly) ----------------------------------------------------------------
FROM ${EMSDK_IMAGE} AS engine
RUN command -v ninja >/dev/null || (apt-get update && apt-get install -y --no-install-recommends ninja-build \
    && rm -rf /var/lib/apt/lists/*)
WORKDIR /src
COPY CMakeLists.txt CMakePresets.json ./
COPY cmake ./cmake
COPY toolchain ./toolchain
COPY engine ./engine
COPY runtime ./runtime
COPY editor ./editor
COPY web ./web
COPY sdk ./sdk
COPY demos ./demos
COPY docs/design/logos ./docs/design/logos
# The build folder (with the downloaded dependencies) is a build cache: after a small change only the changed
# files compile again. The outputs are copied out of it, because a cache mount is not part of the image.
RUN --mount=type=cache,id=verteron-local-web-release,target=/src/build/web-release \
    set -eux; \
    cmake --preset web-release -DVT_BUILD_TESTS=OFF; \
    cmake --build build/web-release --target verteron_editor verteron_runtime; \
    mkdir -p /out/editor /out/player; \
    cp build/web-release/editor/index.html build/web-release/editor/index.js build/web-release/editor/index.wasm /out/editor/; \
    cp -r build/web-release/editor/brand /out/editor/; \
    cp build/web-release/runtime/index.html build/web-release/runtime/index.js build/web-release/runtime/index.wasm /out/player/; \
    cp -r build/web-release/runtime/brand /out/player/

# ---- The app service (and the sign-in stand-in, which is in the test build) ---------------------------------------
FROM ${NODE_IMAGE} AS app
WORKDIR /src/server
COPY server/package.json server/package-lock.json ./
RUN --mount=type=cache,id=verteron-local-npm,target=/root/.npm npm ci --no-audit --no-fund
COPY server/ ./
COPY docs/design/logos /src/docs/design/logos
COPY editor/assets/fonts /src/editor/assets/fonts
COPY docs/guide /src/docs/guide
COPY deploy/stable-releases.txt deploy/sdk-releases.txt /src/deploy/
RUN npm run build
COPY --from=engine /out/editor /app/editor
COPY --from=engine /out/player /app/player
ENV NODE_ENV=production \
    PORT=8080 \
    VERTERON_BLOB_DIR=/data/blobs \
    VERTERON_EDITOR_DIR=/app/editor \
    VERTERON_PLAYER_DIR=/app/player \
    VERTERON_COOKIE_SECURE=false
RUN mkdir -p /data/blobs && chown -R node:node /data
USER node
EXPOSE 8080 2590
CMD ["node", "dist/src/main.js"]
