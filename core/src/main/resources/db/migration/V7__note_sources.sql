CREATE TABLE note_sources (
    note_path TEXT NOT NULL,
    source_hash TEXT NOT NULL,
    source TEXT NOT NULL,
    PRIMARY KEY (note_path, source_hash)
);

INSERT OR IGNORE INTO note_sources (note_path, source_hash, source)
SELECT json_extract(request, '$.notePath'), lower(json_extract(request, '$.baseSourceHash')), source
FROM conversion_jobs WHERE source IS NOT NULL AND instr(source, char(65533)) = 0;
