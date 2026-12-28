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
RUN npm run build && npm prune --omit=dev

FROM ${NODE_IMAGE}
ARG VERSION=0.0.0-dev
ENV NODE_ENV=production \
    PORT=2580 \
    VERTERON_VERSION=${VERSION} \
    VERTERON_BLOB_DIR=/data/blobs \
    VERTERON_EDITOR_DIR=/app/editor
WORKDIR /app
COPY --from=build /src/server/package.json ./
COPY --from=build /src/server/node_modules ./node_modules
COPY --from=build /src/server/dist/src ./dist/src
COPY --from=build /src/server/public ./public
COPY --from=build /src/server/views ./views
COPY --from=build /src/server/migrations ./migrations
COPY build/web-release/editor/index.html build/web-release/editor/index.js build/web-release/editor/index.wasm ./editor/
COPY build/web-release/editor/brand ./editor/brand
RUN mkdir -p /data/blobs && chown -R node:node /data
USER node
VOLUME ["/data/blobs"]
EXPOSE 2580
HEALTHCHECK --interval=30s --timeout=5s --start-period=20s \
    CMD wget -qO- "http://127.0.0.1:${PORT}/healthz" >/dev/null || exit 1
CMD ["node", "dist/src/main.js"]
