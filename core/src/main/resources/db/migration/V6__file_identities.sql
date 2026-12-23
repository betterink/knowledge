CREATE TABLE file_identities (
    id TEXT PRIMARY KEY,
    path TEXT NOT NULL UNIQUE,
    file_key TEXT,
    hash TEXT NOT NULL
);
