#include "VaultQueries.h"
#include "MarkdownParser.h"
#include <QtCore/QTimer>
#include <QtCore/QUrl>

const QStringList VaultQueries::migrations{
    "CREATE TABLE response(path TEXT PRIMARY KEY, body BLOB NOT NULL,"
    " fetched_at TEXT NOT NULL DEFAULT CURRENT_TIMESTAMP)",
    "CREATE TABLE query_cache(key TEXT PRIMARY KEY, hash TEXT, body BLOB, fetched_at TEXT);"
    "DROP TABLE response",
};

void VaultQueries::defineFiles(QueryClient &client) {
    client.define("file", {[](const QStringList &key) {
                               return "v1/files/" + QString::fromLatin1(QUrl::toPercentEncoding(key.value(1), "/"));
                           },
                           [](const QByteArray &body, QString *) {
                               return QVariant(MarkdownParser::parse(QString::fromUtf8(body)));
                           }});
}

void VaultQueries::follow(VaultEvents &events, QueryClient &client) {
    auto *workspaceDelay = new QTimer(&client);
    workspaceDelay->setSingleShot(true);
    workspaceDelay->setInterval(300);
    QObject::connect(workspaceDelay, &QTimer::timeout, &client, [&client] { client.invalidate({"workspace"}); });
    // Changes since the last fetch are unknown.
    const auto everything = [&client, workspaceDelay] {
        workspaceDelay->stop();
        client.invalidate({});
    };
    QObject::connect(&events, &VaultEvents::ready, &client, everything);
    QObject::connect(&events, &VaultEvents::changed, &client,
                     [&client, workspaceDelay, everything](const std::optional<api::VaultChange> &change) {
                         if (!change) return everything();
                         for (const auto &[path, version] : change->upserted)
                             client.setVersion({"file", path}, version.hash);
                         for (const QString &path : change->removed)
                             client.invalidate({"file", path});
                         if (!workspaceDelay->isActive()) workspaceDelay->start();
                     });
}
