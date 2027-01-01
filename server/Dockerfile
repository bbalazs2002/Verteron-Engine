# syntax=docker/dockerfile:1
# The Verteron app service image. Build context: the repository root, after the web editor was built
# (build/web-release/editor); see .dockerignore for what is sent.
#   docker build -f server/Dockerfile -t verteron:<version> --build-arg VERSION=<version> .

# Node.js is pinned exactly (tag and digest) and matches server/.node-version; CI checks that they agree.
# Upgrading Node is a separate maintenance task: change both, then run the full CI.
ARG NODE_IMAGE=node:26.15.1-alpine3.25@sha256:5f34ae846dc28d3666d2929d94301a3cf79ca946c36f467525ee869dfb171e33

FROM ${NODE_IMAGE} AS build
WORKDIR /src/server
COPY server/package.json server/package-lock.json ./
RUN npm ci --no-audit --no-fund
COPY server/ ./
COPY docs/design/logos /src/docs/design/logos
COPY editor/assets/fonts /src/editor/assets/fonts
# The website's documentation pages and the SDK version they show (scripts/site-content.mjs).
COPY docs/guide /src/docs/guide
COPY sdk/VERSION /src/sdk/VERSION
COPY deploy/stable-releases.txt /src/deploy/stable-releases.txt
RUN npm run build && npm prune --omit=dev
# Production dependencies without what only development reads: source maps, TypeScript sources and
# declarations, docs (licenses stay), tests, benchmarks and examples (about 28 MB to 8 MB).
RUN set -eux; \
    find node_modules -type f \( -name '*.map' -o -name '*.ts' -o -name '*.mts' -o -name '*.cts' \
        -o \( -iname '*.md' ! -iname 'license*' \) \) -delete; \
    find node_modules -depth -type d \( -name test -o -name tests -o -name __tests__ -o -name benchmark \
        -o -name benchmarks -o -name bench -o -name example -o -name examples -o -name docs -o -name .github \) \
        -prune -exec rm -rf {} +

# The Node.js image without the tooling the service never runs (npm, corepack, yarn), the C headers for
# native addons and the package index cache; flattened below so that the removed files are really gone.
FROM ${NODE_IMAGE} AS runtime
RUN set -eux; \
    rm -rf /usr/local/lib/node_modules /usr/local/bin/npm /usr/local/bin/npx /usr/local/bin/corepack \
        /usr/local/bin/yarn /usr/local/bin/yarnpkg /opt/yarn-* /usr/local/include/node \
        /usr/local/share/doc /usr/local/share/man /usr/local/*.md /var/cache/apk/*; \
    node --version

FROM scratch
COPY --from=runtime / /
ARG VERSION=0.0.0-dev
ENV PATH=/usr/local/sbin:/usr/local/bin:/usr/sbin:/usr/bin:/sbin:/bin \
    NODE_ENV=production \
    PORT=2580 \
    VERTERON_VERSION=${VERSION} \
    VERTERON_BLOB_DIR=/data/blobs \
    VERTERON_EDITOR_DIR=/app/editor \
    VERTERON_PLAYER_DIR=/app/player
WORKDIR /app
COPY --from=build /src/server/package.json ./
COPY --from=build /src/server/node_modules ./node_modules
COPY --from=build /src/server/dist/src ./dist/src
COPY --from=build /src/server/public ./public
COPY --from=build /src/server/generated ./generated
COPY --from=build /src/server/views ./views
COPY --from=build /src/server/migrations ./migrations
COPY build/web-release/editor/index.html build/web-release/editor/index.js build/web-release/editor/index.wasm ./editor/
COPY build/web-release/editor/brand ./editor/brand
# The player that game exports contain (Architecture 18).
COPY build/web-release/runtime/index.html build/web-release/runtime/index.js build/web-release/runtime/index.wasm ./player/
COPY build/web-release/runtime/brand ./player/brand
RUN mkdir -p /data/blobs && chown -R node:node /data
USER node
VOLUME ["/data/blobs"]
EXPOSE 2580
HEALTHCHECK --interval=30s --timeout=5s --start-period=20s \
    CMD wget -qO- "http://127.0.0.1:${PORT}/healthz" >/dev/null || exit 1
CMD ["node", "dist/src/main.js"]
