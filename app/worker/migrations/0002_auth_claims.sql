-- App accounts. password_hash = "pbkdf2$<iterations>$<salt b64>$<hash b64>" (never the plain password).
CREATE TABLE users (
    id INTEGER PRIMARY KEY AUTOINCREMENT,
    username TEXT NOT NULL UNIQUE COLLATE NOCASE,
    password_hash TEXT NOT NULL,
    created_at TEXT NOT NULL
);

-- Login sessions. Only the SHA-256 of the token is stored; logout deletes the row.
CREATE TABLE sessions (
    token_hash TEXT PRIMARY KEY,
    user_id INTEGER NOT NULL REFERENCES users(id) ON DELETE CASCADE,
    created_at TEXT NOT NULL
);
CREATE INDEX idx_sessions_user ON sessions (user_id);

-- "I'm taking care of it": who is handling the current alarm of a hive.
-- Cleared when the alarm ends (alert:false) or a new alarm starts after the previous one expired.
CREATE TABLE claims (
    hive_id TEXT PRIMARY KEY REFERENCES hives(id) ON DELETE CASCADE ON UPDATE CASCADE,
    user_id INTEGER NOT NULL REFERENCES users(id) ON DELETE CASCADE,
    ts TEXT NOT NULL
);
