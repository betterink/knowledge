CREATE TABLE conversion_proposals (
    proposal_id TEXT PRIMARY KEY,
    job_id TEXT NOT NULL,
    group_id TEXT NOT NULL,
    FOREIGN KEY (job_id, group_id) REFERENCES conversion_groups (job_id, group_id)
);

CREATE TABLE conversion_confirmations (
    job_id TEXT NOT NULL,
    group_id TEXT NOT NULL,
    proposal_id TEXT NOT NULL REFERENCES conversion_proposals (proposal_id),
    state TEXT NOT NULL CHECK (state IN ('applied', 'stale')),
    PRIMARY KEY (job_id, group_id),
    FOREIGN KEY (job_id, group_id) REFERENCES conversion_groups (job_id, group_id)
);
