-- Verteron app service: accounts, sessions, projects, saves, blobs, uploads (Architecture 13.4).
-- Applied in migrations.txt order by the server at start-up (table schema_migrations), inside a transaction.

CREATE TABLE users (
    id                  uuid PRIMARY KEY,
    email               text NOT NULL,
    created_at          timestamptz NOT NULL DEFAULT now(),
    storage_quota_bytes bigint NOT NULL
);
CREATE UNIQUE INDEX users_email_key ON users (lower(email));

CREATE TABLE user_identities (
    id          uuid PRIMARY KEY,
    user_id     uuid NOT NULL REFERENCES users (id) ON DELETE CASCADE,
    provider    text NOT NULL,
    subject     text NOT NULL,
    secret_hash text,
    UNIQUE (provider, subject)
);
CREATE INDEX user_identities_user_idx ON user_identities (user_id);

-- The cookie carries a random token; only its SHA-256 is stored.
CREATE TABLE sessions (
    id         uuid PRIMARY KEY,
    user_id    uuid NOT NULL REFERENCES users (id) ON DELETE CASCADE,
    token_hash text NOT NULL UNIQUE,
    created_at timestamptz NOT NULL DEFAULT now(),
    expires_at timestamptz NOT NULL
);
CREATE INDEX sessions_user_idx ON sessions (user_id);
CREATE INDEX sessions_expires_idx ON sessions (expires_at);

CREATE TABLE projects (
    id             uuid PRIMARY KEY,
    owner_id       uuid NOT NULL REFERENCES users (id) ON DELETE CASCADE,
    name           text NOT NULL,
    engine_version text NOT NULL,
    created_at     timestamptz NOT NULL DEFAULT now(),
    updated_at     timestamptz NOT NULL DEFAULT now()
);
CREATE INDEX projects_owner_idx ON projects (owner_id, updated_at DESC);

-- Content-addressed file contents (the bytes live in the blob volume, named by hash).
CREATE TABLE blobs (
    hash       text PRIMARY KEY CHECK (hash ~ '^[0-9a-f]{64}$'),
    size_bytes bigint NOT NULL,
    created_at timestamptz NOT NULL DEFAULT now()
);
CREATE INDEX blobs_created_idx ON blobs (created_at);

CREATE TABLE project_saves (
    id             uuid PRIMARY KEY,
    project_id     uuid NOT NULL REFERENCES projects (id) ON DELETE CASCADE,
    kind           text NOT NULL CHECK (kind IN ('autosave', 'manual', 'system')),
    label          text NOT NULL DEFAULT '',
    manifest_hash  text NOT NULL REFERENCES blobs (hash),
    engine_version text NOT NULL,
    size_bytes     bigint NOT NULL,
    created_at     timestamptz NOT NULL DEFAULT now()
);
CREATE INDEX project_saves_project_idx ON project_saves (project_id, created_at DESC);
-- At most one autosave and one system save per project.
CREATE UNIQUE INDEX project_saves_single_kind ON project_saves (project_id, kind) WHERE kind <> 'manual';

-- Every blob a save references (the manifest and its files): garbage-collection roots, quota accounting.
CREATE TABLE save_blobs (
    save_id   uuid NOT NULL REFERENCES project_saves (id) ON DELETE CASCADE,
    blob_hash text NOT NULL REFERENCES blobs (hash),
    PRIMARY KEY (save_id, blob_hash)
);
CREATE INDEX save_blobs_blob_idx ON save_blobs (blob_hash);

-- Proof of possession: a user may reference a blob in a save only if they uploaded its bytes (a grant) or
-- one of their saves already references it. Knowing a hash alone gives no access to someone else's file.
-- Grants also protect fresh uploads from garbage collection until they expire.
CREATE TABLE blob_grants (
    user_id    uuid NOT NULL REFERENCES users (id) ON DELETE CASCADE,
    blob_hash  text NOT NULL REFERENCES blobs (hash),
    expires_at timestamptz NOT NULL,
    PRIMARY KEY (user_id, blob_hash)
);
CREATE INDEX blob_grants_blob_idx ON blob_grants (blob_hash);
CREATE INDEX blob_grants_expires_idx ON blob_grants (expires_at);

CREATE TABLE upload_sessions (
    id             uuid PRIMARY KEY,
    user_id        uuid NOT NULL REFERENCES users (id) ON DELETE CASCADE,
    project_id     uuid NOT NULL REFERENCES projects (id) ON DELETE CASCADE,
    expected_hash  text NOT NULL CHECK (expected_hash ~ '^[0-9a-f]{64}$'),
    size_bytes     bigint NOT NULL,
    received_bytes bigint NOT NULL DEFAULT 0,
    expires_at     timestamptz NOT NULL
);
CREATE INDEX upload_sessions_expires_idx ON upload_sessions (expires_at);
