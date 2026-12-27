CREATE TABLE drawing_exchanges (
    path TEXT PRIMARY KEY,
    attempt_id TEXT NOT NULL,
    base_hash TEXT NOT NULL,
    candidate_hash TEXT NOT NULL
);
