#include "InstanceCache.h"
#include "QueryClient.h"
#include "TestSupport.h"
#include <QtCore/QDir>
#include <QtCore/QTemporaryDir>

namespace {

const QStringList workspace{"workspace"};

std::unique_ptr<Database> open(const QTemporaryDir &directory, const QString &instanceId) {
    QString error;
    auto db = openInstanceCache(directory.path(), instanceId, &error);
    if (!db) qFatal("%s", qPrintable(error));
    return db;
}

void save(Database &db, const QByteArray &body) {
    check(db.exec("INSERT INTO query_cache(key, hash, body, fetched_at) VALUES(?, ?, ?, ?)",
                  {"[\"workspace\"]", "hash", body, "2026-11-30 11:02:00"}),
          "saves " + body);
}

// What an offline launch shows for the workspace.
QVariant shown(Database &db) {
    QueryClient client(nullptr, db, 1 << 20);
    client.define("workspace", {[](const QStringList &) { return QString("v1/workspace"); },
                                [](const QByteArray &body, QString *) { return QVariant(QString::fromUtf8(body)); }});
    return Query(&client, workspace).data();
}

void keepsInstancesApart() {
    const QTemporaryDir directory;
    save(*open(directory, "aa11"), "home vault");
    check(!shown(*open(directory, "bb22")).isValid(), "another instance starts with nothing saved");
    save(*open(directory, "bb22"), "office vault");
    check(shown(*open(directory, "aa11")) == "home vault", "the first instance keeps its saved copy");
    check(shown(*open(directory, "bb22")) == "office vault", "the second instance shows its own copy");
}

void savesNothingWithoutAnInstance() {
    const QTemporaryDir directory;
    save(*open(directory, ""), "nobody's vault");
    check(!shown(*open(directory, "")).isValid(), "no instance keeps no saved copy");
    check(QDir(directory.path()).isEmpty(), "no instance writes no file");
}

} // namespace

int main() {
    keepsInstancesApart();
    savesNothingWithoutAnInstance();
    return failures ? 1 : 0;
}
