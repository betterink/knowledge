# Storage

Storage gives C++ applications a local SQLite database with versioned schemas, bound SQL parameters, and Qt values. Link `rm::storage` when your app needs data to survive a restart. The tablet app uses it as the disk layer for its query cache.

## Quick start

Link the target in a CMake project that includes the tablet toolkit.

```cmake
target_link_libraries(my_app PRIVATE rm::storage)
```

Open a database, write a value, then query it.

```cpp
#include "Database.h"
#include <QtCore/QDebug>

void saveDraft(const QString &path) {
    QString error;
    auto db = Database::open(
        path, {"CREATE TABLE draft(id INTEGER PRIMARY KEY, title TEXT NOT NULL)"}, &error);
    if (!db) {
        qWarning().noquote() << error;
        return;
    }

    if (!db->exec("INSERT OR REPLACE INTO draft(id, title) VALUES (?, ?)", {1, "Field notes"})) {
        qWarning().noquote() << db->lastError();
        return;
    }

    const auto rows = db->query("SELECT title FROM draft WHERE id = ?", {1});
    if (!rows) {
        qWarning().noquote() << db->lastError();
        return;
    }
    if (!rows->isEmpty()) qInfo().noquote() << rows->first().first().toString();
}
```

Pass a writable database path. `Database::open` creates parent directories as needed, requests write-ahead logging, and applies pending migrations. The connection closes when the returned `std::unique_ptr` leaves scope.

## Schema migrations

Pass the full ordered list of migrations each time you open the database. Append new SQL scripts to evolve the schema. The connection uses SQLite's `PRAGMA user_version` to track the number of applied migrations. Each pending script and its version update run in one transaction. If a script fails, the connection rolls back that migration and reports the error. Earlier successful migrations stay applied. Opening a database with a schema version newer than the supplied list fails.

## API

| Method | Result |
| --- | --- |
| `Database::open(path, migrations, &error)` | An owning connection on success. A null pointer and error message on failure. |
| `exec(sql, params)` | `true` once the statement completes. `false` on failure. |
| `query(sql, params)` | An optional list of rows with values in column order. An empty list means the query returned no rows. `std::nullopt` means it failed. |
| `lastError()` | The last recorded database error. Read it after an operation reports failure. |

Use one statement per `exec` or `query` call and pass values as positional parameters. Query results map SQLite integers to `qint64`, real numbers to `double`, text to `QString`, blobs to `QByteArray`, and SQL NULL to a default `QVariant`.

## How the tablet uses it

The tablet opens `knowledge.db` in its application data directory and supplies the schema migrations at startup. It holds the paired connections. Each instance has its own query cache in `cache/<instance_id>.db`, where `QueryClient` stores response bodies, hashes, and fetch timestamps in `query_cache`. On a later launch, it can load saved responses and serve cached content while the server is unavailable. Storage runs SQL synchronously and returns values to C++. Fetching, cache invalidation, and QML notifications belong to Query.

1. [Database API](Database.h)
2. [Storage tests](tests/storage_test.cpp)
3. [Query client](../query/QueryClient.cpp)
