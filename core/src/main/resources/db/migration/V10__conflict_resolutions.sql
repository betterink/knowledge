CREATE TABLE conflict_resolutions (
    request_id TEXT PRIMARY KEY,
    conflict_id TEXT NOT NULL REFERENCES conflicts (conflict_id),
    resolution TEXT NOT NULL,
    publication_id TEXT REFERENCES publications (publication_id)
);
