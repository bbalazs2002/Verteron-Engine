-- Sign-in through the Installer's auth module. People are user_identities rows with the provider 'installer' and the
-- central account's id as the subject; the 'password' rows stay until their owners take over the old projects.

-- The address is only shown, it identifies nobody: an old and a new account may share it for a while.
DROP INDEX users_email_key;
ALTER TABLE users
    ADD COLUMN name           text NOT NULL DEFAULT '',
    ADD COLUMN email_verified boolean NOT NULL DEFAULT false;

-- Everybody signs in again. auth_sid is the service's name for the session; without the client secret it opens nothing.
DELETE FROM sessions;
ALTER TABLE sessions
    ADD COLUMN auth_sid            text,
    ADD COLUMN checked_at          timestamptz NOT NULL DEFAULT now(),
    ADD COLUMN check_after_seconds integer NOT NULL DEFAULT 60;
