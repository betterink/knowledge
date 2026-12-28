#include "InkDatabase.h"
#include <QtCore/QStringList>

// Append only.
static const QStringList migrations{
    "CREATE TABLE ink(position INTEGER PRIMARY KEY, file_id TEXT NOT NULL, key TEXT NOT NULL,"
    " unsettled INTEGER NOT NULL, value BLOB NOT NULL, UNIQUE(file_id, key));"
    "CREATE INDEX unsettled_ink ON ink(file_id) WHERE unsettled",
    "CREATE TABLE drawing(file_id TEXT PRIMARY KEY, request BLOB NOT NULL, newer TEXT)",
    "ALTER TABLE drawing ADD COLUMN path TEXT",
    "CREATE TABLE library(file_id TEXT PRIMARY KEY, request BLOB NOT NULL, base TEXT NOT NULL)",
};

std::unique_ptr<Database> openInkDatabase(const QString &dataPath, const QString &instanceId, QString *error) {
    const QString path = instanceId.isEmpty() ? QString(":memory:") : dataPath + "/ink/" + instanceId + ".db";
    auto db = Database::open(path, migrations, error);
    // Some SQLite builds default to less in WAL mode.
    if (!db || db->exec("PRAGMA synchronous=FULL")) return db;
    *error = db->lastError();
    return nullptr;
}
