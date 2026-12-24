#include "InstanceCache.h"
#include <QtCore/QStringList>

// Append only.
static const QStringList migrations{
    "CREATE TABLE query_cache(key TEXT PRIMARY KEY, hash TEXT, body BLOB, fetched_at TEXT)",
};

std::unique_ptr<Database> openInstanceCache(const QString &dataPath, const QString &instanceId, QString *error) {
    const QString path = instanceId.isEmpty() ? QString(":memory:") : dataPath + "/cache/" + instanceId + ".db";
    return Database::open(path, migrations, error);
}
