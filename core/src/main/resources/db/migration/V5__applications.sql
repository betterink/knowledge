CREATE TABLE application_targets (
    target_id TEXT PRIMARY KEY,
    job_id TEXT NOT NULL,
    group_id TEXT NOT NULL,
    FOREIGN KEY (job_id, group_id) REFERENCES conversion_groups (job_id, group_id)
);

CREATE TABLE applications (
    edit_id TEXT PRIMARY KEY,
    job_id TEXT NOT NULL REFERENCES conversion_jobs (job_id),
    proposal_id TEXT NOT NULL,
    state TEXT NOT NULL CHECK (state IN ('applied', 'stale'))
);

CREATE INDEX applications_job ON applications (job_id);
