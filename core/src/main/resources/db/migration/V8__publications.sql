CREATE TABLE publications (
    publication_id TEXT PRIMARY KEY,
    job_id TEXT NOT NULL REFERENCES conversion_jobs (job_id),
    note_path TEXT NOT NULL,
    expected TEXT NOT NULL,
    candidate TEXT NOT NULL,
    state TEXT NOT NULL CHECK (state IN ('prepared', 'published', 'abandoned'))
);

CREATE TABLE publication_edits (
    publication_id TEXT NOT NULL REFERENCES publications (publication_id),
    edit_id TEXT NOT NULL,
    proposal_id TEXT NOT NULL,
    PRIMARY KEY (publication_id, edit_id)
);

CREATE TABLE conflicts (
    conflict_id TEXT PRIMARY KEY,
    job_id TEXT NOT NULL REFERENCES conversion_jobs (job_id),
    note_path TEXT NOT NULL,
    base TEXT NOT NULL,
    proposed TEXT NOT NULL,
    observed TEXT NOT NULL,
    state TEXT NOT NULL CHECK (state IN ('open', 'resolved'))
);

CREATE INDEX conflicts_note ON conflicts (note_path, state);

CREATE TABLE edit_receipts (
    edit_id TEXT PRIMARY KEY,
    job_id TEXT NOT NULL REFERENCES conversion_jobs (job_id),
    proposal_id TEXT NOT NULL,
    state TEXT NOT NULL CHECK (state IN ('applied', 'satisfied', 'conflict', 'dismissed')),
    publication_id TEXT REFERENCES publications (publication_id),
    conflict_id TEXT REFERENCES conflicts (conflict_id)
);

CREATE INDEX edit_receipts_job ON edit_receipts (job_id);
