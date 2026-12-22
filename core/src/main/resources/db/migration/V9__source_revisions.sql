CREATE TABLE source_revisions (
    revision_id INTEGER PRIMARY KEY AUTOINCREMENT,
    note_path TEXT NOT NULL,
    source_hash TEXT NOT NULL,
    splices TEXT,
    applied_proposal_ids TEXT NOT NULL,
    FOREIGN KEY (note_path, source_hash) REFERENCES note_sources (note_path, source_hash)
);

CREATE INDEX source_revisions_note ON source_revisions (note_path, revision_id);
