#include "AppSchema.h"

const QStringList AppSchema::migrations{
    "CREATE TABLE response(path TEXT PRIMARY KEY, body BLOB NOT NULL,"
    " fetched_at TEXT NOT NULL DEFAULT CURRENT_TIMESTAMP)",
    "CREATE TABLE query_cache(key TEXT PRIMARY KEY, hash TEXT, body BLOB, fetched_at TEXT);"
    "DROP TABLE response",
    "CREATE TABLE connection(instance_id TEXT PRIMARY KEY NOT NULL, name TEXT NOT NULL, token BLOB NOT NULL,"
    " device_info TEXT NOT NULL, endpoints TEXT NOT NULL CHECK(endpoints <> ''), position INTEGER NOT NULL)",
    "DROP TABLE query_cache",
};
