CREATE TABLE conversion_jobs (
    job_id TEXT PRIMARY KEY,
    request_id TEXT NOT NULL UNIQUE,
    request TEXT NOT NULL
);

CREATE TABLE conversion_groups (
    job_id TEXT NOT NULL REFERENCES conversion_jobs (job_id),
    position INTEGER NOT NULL,
    note_path TEXT NOT NULL,
    group_id TEXT NOT NULL,
    revision INTEGER NOT NULL,
    outcome TEXT NOT NULL,
    PRIMARY KEY (job_id, group_id)
);

CREATE INDEX conversion_groups_revision ON conversion_groups (note_path, group_id, revision);
