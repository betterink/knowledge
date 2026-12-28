#include "InstanceCache.h"
#include "TestSupport.h"
#include "VaultQueries.h"
#include "WorkspaceStore.h"
#include <QtCore/QCoreApplication>
#include <QtCore/QDebug>
#include <QtCore/QEventLoop>
#include <QtCore/QFile>
#include <QtCore/QJsonArray>
#include <QtCore/QJsonDocument>
#include <QtCore/QJsonObject>
#include <QtCore/QTemporaryDir>
#include <QtCore/QTimeZone>
#include <QtCore/QTimer>
#include <QtNetwork/QTcpServer>
#include <QtNetwork/QTcpSocket>

using SyncState = WorkspaceStore::SyncState;

static QVariantMap child(const QVariantMap &folder, const QString &path) {
    for (const QVariant &node : folder.value("children").toList())
        if (node.toMap().value("path") == path) return node.toMap();
    return {};
}

static QStringList children(const QVariantMap &folder, const QString &key) {
    QStringList values;
    for (const QVariant &node : folder.value("children").toList())
        values.append(node.toMap().value(key).toString());
    return values;
}

static SyncState syncState(const WorkspaceStore &store) { return store.property("syncState").value<SyncState>(); }

static QDateTime syncedAt(const WorkspaceStore &store) { return store.property("syncedAt").toDateTime(); }

// Each page linking to path as "source start-end ...", in order.
static QStringList mentions(const WorkspaceStore &store, const QString &path) {
    QStringList sources;
    for (const QVariant &entry : store.backlinks(path)) {
        QVariantMap node = entry.toMap();
        QStringList line{node.value("path").toString()};
        for (const QVariant &mention : node.take("mentions").toList())
            line << mention.toMap().value("start").toString() + "-" + mention.toMap().value("end").toString();
        if (node != store.file(line.first())) line << "(not its node)";
        sources << line.join(' ');
    }
    return sources;
}

// body plus a link from source to target at start.
static QByteArray withLink(const QByteArray &body, const QString &source, const QString &target, int start) {
    const std::function<QJsonObject(QJsonObject)> visit = [&](QJsonObject node) {
        if (node.contains("children")) {
            QJsonArray children = node.value("children").toArray();
            for (QJsonValueRef child : children)
                child = visit(child.toObject());
            node["children"] = children;
        }
        if (node.value("path") == source) {
            QJsonArray links = node.value("links").toArray();
            links.append(QJsonObject{{"source", source},
                                     {"target", target},
                                     {"raw", target},
                                     {"kind", "LINK"},
                                     {"start", start},
                                     {"end", start + 8}});
            node["links"] = links;
        }
        return node;
    };
    QJsonObject workspace = QJsonDocument::fromJson(body).object();
    workspace["root"] = visit(workspace.value("root").toObject());
    return QJsonDocument(workspace).toJson();
}

// Runs the event loop until the store emits signal, or fails after five seconds.
template <class Signal> static bool waitFor(WorkspaceStore &store, Signal signal) {
    QEventLoop loop;
    QObject::connect(&store, signal, &loop, [&loop] { loop.exit(0); });
    QTimer::singleShot(5000, &loop, [&loop] { loop.exit(1); });
    return loop.exec() == 0;
}

// Answers every request with body as a 200 response.
static void serve(QTcpServer &server, const QByteArray &body) {
    QObject::connect(&server, &QTcpServer::newConnection, &server, [&server, body] {
        QTcpSocket *socket = server.nextPendingConnection();
        QObject::connect(socket, &QTcpSocket::readyRead, socket, [socket, body] {
            socket->readAll();
            socket->write("HTTP/1.1 200 OK\r\nContent-Type: application/json\r\nContent-Length: "
                          + QByteArray::number(body.size()) + "\r\nConnection: close\r\n\r\n" + body);
            socket->disconnectFromHost();
        });
    });
}

// Live vault: answers /v1/workspace with body and holds /v1/events open after a ready event.
struct LiveServer {
    QTcpServer server;
    QByteArray body;
    int workspaceRequests = 0;
    QList<QTcpSocket *> streams;
    void start() {
        QObject::connect(&server, &QTcpServer::newConnection, &server, [this] {
            QTcpSocket *socket = server.nextPendingConnection();
            QObject::connect(socket, &QTcpSocket::readyRead, socket, [this, socket] {
                if (!socket->readAll().startsWith("GET /v1/events ")) {
                    ++workspaceRequests;
                    socket->write("HTTP/1.1 200 OK\r\nContent-Length: " + QByteArray::number(body.size())
                                  + "\r\nConnection: close\r\n\r\n" + body);
                    socket->disconnectFromHost();
                    return;
                }
                streams.append(socket);
                socket->write("HTTP/1.1 200 OK\r\nContent-Type: text/event-stream\r\nConnection: close\r\n\r\n"
                              "event: ready\r\ndata: 0\r\n\r\n");
            });
        });
    }
    void change(int revision) {
        const QByteArray id = QByteArray::number(revision);
        streams.last()->write(
            "event: change\r\ndata: {\"revision\":" + id
            + ",\"upserted\":{},\"removed\":[],\"folders\":null,\"views\":{},\"removedViews\":[]}\r\nid: " + id
            + "\r\n\r\n");
    }
};

int main(int argc, char **argv) {
    qputenv("TZ", "America/New_York");
    QCoreApplication app(argc, argv);
    QTemporaryDir directory;
    QString error;
    const auto db = openInstanceCache(directory.path(), "aa11", &error);
    QFile fixture(FIXTURE);
    if (!db || !fixture.open(QIODevice::ReadOnly)) {
        qWarning() << error << fixture.errorString();
        return 1;
    }
    const QByteArray workspace = fixture.readAll();
    const QDateTime cachedAt(QDate(2026, 11, 30), QTime(11, 2), QTimeZone::UTC);
    if (!db->exec("INSERT INTO query_cache(key, hash, body, fetched_at) VALUES(?, ?, ?, ?)",
                  {"[\"workspace\"]", QVariant(), workspace, "2026-11-30 11:02:00"}))
        return 2;

    {
        QueryClient queries(nullptr, *db, 32 << 20);
        const WorkspaceStore store(queries);
        // Read through the properties QML binds to.
        if (store.property("name") != "vault-20261127-160605-98622") return 3;
        const QVariantMap root = store.property("root").toMap();
        if (root.value("path") != "" || root.value("kind") != "folder") return 4;
        const QVariantMap folders = store.property("folders").toMap();
        if (folders.keys() != QStringList{"", "A", "B", "Empty", "Projects"}) {
            qWarning() << folders.keys();
            return 5;
        }
        if (children(root, "kind") != QStringList{"folder", "folder", "folder", "folder", "page", "base"}) return 6;
        const QVariantMap projects = folders.value("Projects").toMap();
        if (children(projects, "path")
                != QStringList{"Projects/Diagram.excalidraw.md", "Projects/image.png", "Projects/Projects.md"}
            || children(projects, "kind") != QStringList{"diagram", "attachment", "page"}
            || children(projects, "format") != QStringList{"EXCALIDRAW", "IMAGE_PNG", "MARKDOWN"}
            || children(projects, "label") != QStringList{"Diagram", "image", "Projects"}) {
            qWarning() << projects;
            return 7;
        }
        if (child(root, "Home.md").value("label") != "Home Page") return 8;
        const QVariantMap other = child(folders.value("A").toMap(), "A/Other.md");
        if (other.value("modified").toLongLong() != 1795755965030 || other.value("size").toLongLong() != 8) {
            qWarning() << other;
            return 9;
        }
        if (projects.value("note").toMap().value("path") != "Projects/Projects.md"
            || folders.value("A").toMap().contains("note"))
            return 10;
        if (syncState(store) != SyncState::Cached || syncedAt(store) != cachedAt) {
            qWarning() << syncState(store) << syncedAt(store);
            return 11;
        }
        if (child(projects, "Projects/image.png").value("picture")
                != "image://vault/1795755965023/2958fd07-5917-5ad8-9c5f-8a6a98a6e65a"
            || child(projects, "Projects/Diagram.excalidraw.md").contains("picture"))
            return 23;
    }
    qInfo() << "PASS: cached workspace surfaces as root, folder index, titled labels, server order, file versions,"
               " folder notes, cached sync time";

    {
        QueryClient queries(nullptr, *db, 32 << 20);
        const WorkspaceStore store(queries);
        const auto target = [&store](const QString &host, const QString &raw) {
            const QVariantMap node = store.linkTarget(host, raw);
            return QStringList{node.value("path").toString(), node.value("format").toString(),
                               node.value("label").toString()};
        };
        const QStringList none{"", "", ""};
        const QList<std::pair<QStringList, QStringList>> cases{
            {target("Projects/Projects.md", "Home|Start"), {"Home.md", "MARKDOWN", "Home Page"}},
            {target("Projects/Projects.md", "Home\\|Escaped"), {"Home.md", "MARKDOWN", "Home Page"}},
            {target("Projects/Projects.md", "image.png|300"), {"Projects/image.png", "IMAGE_PNG", "image"}},
            {target("Projects/Projects.md", "Diagram.excalidraw"),
             {"Projects/Diagram.excalidraw.md", "EXCALIDRAW", "Diagram"}},
            {target("A/Other.md", "Same"), {"A/Same.md", "MARKDOWN", "Same"}},
            {target("Home.md", "#Local"), {"Home.md", "MARKDOWN", "Home Page"}},
            {target("Projects/Diagram.excalidraw.md", "Home"), {"Home.md", "MARKDOWN", "Home Page"}},
            {target("Home.md", "Missing"), none},
            {target("A/Other.md", "Home|Start"), none},
            {target("Gone.md", "Same"), none},
        };
        for (const auto &[actual, expected] : cases)
            if (actual != expected) {
                qWarning() << actual << "expected" << expected;
                return 29;
            }
    }
    qInfo() << "PASS: a link's raw text resolves from its host page to the target file; unresolved and other hosts'"
               " links resolve to nothing";

    {
        QueryClient queries(nullptr, *db, 32 << 20);
        const WorkspaceStore store(queries);
        const QList<std::pair<QStringList, QStringList>> cases{
            {mentions(store, "Home.md"), {"Projects/Projects.md 0-14 80-97"}},
            {mentions(store, "A/Same.md"), {"A/Other.md 0-8"}},
            {mentions(store, "Projects/image.png"), {"Projects/Projects.md 39-57"}},
            {mentions(store, ""), {}},
        };
        for (const auto &[actual, expected] : cases)
            if (actual != expected) {
                qWarning() << actual << "expected" << expected;
                return 30;
            }
    }
    qInfo() << "PASS: linked mentions invert pages' resolved links and embeds across folders, grouped by source in"
               " document order; self-links, unresolved links and diagrams stay out";

    {
        QTcpServer closed;
        closed.listen(QHostAddress::LocalHost);
        const quint16 port = closed.serverPort();
        closed.close();
        HttpClient offline(QUrl(QString("http://127.0.0.1:%1/").arg(port)));
        VaultEvents events(&offline);
        QueryClient queries(&offline, *db, 32 << 20, 10);
        VaultQueries::follow(events, queries);
        WorkspaceStore store(queries);
        if (syncState(store) != SyncState::Syncing) return 12;
        QStringList reasons;
        QObject::connect(&store, &WorkspaceStore::refreshFailed,
                         [&reasons](const QString &reason) { reasons.append(reason); });
        if (!waitFor(store, &WorkspaceStore::refreshFailed)) return 13;
        if (reasons.size() != 1 || reasons.first().isEmpty() || syncState(store) != SyncState::Offline
            || syncedAt(store) != cachedAt || store.property("name") != "vault-20261127-160605-98622") {
            qWarning() << reasons << syncState(store) << syncedAt(store);
            return 14;
        }
    }
    qInfo() << "PASS: unreachable server reports the failure once and keeps the saved copy as offline";

    {
        QTcpServer server;
        if (!server.listen(QHostAddress::LocalHost)) return 15;
        serve(server, QByteArray(workspace).replace("vault-20261127-160605-98622", "Renamed vault"));
        HttpClient client(QUrl(QString("http://127.0.0.1:%1/").arg(server.serverPort())));
        const QDateTime before = QDateTime::currentDateTimeUtc();
        VaultEvents events(&client);
        QueryClient queries(&client, *db, 32 << 20);
        VaultQueries::follow(events, queries);
        WorkspaceStore store(queries);
        int refreshFailures = 0;
        QObject::connect(&store, &WorkspaceStore::refreshFailed, [&refreshFailures] { ++refreshFailures; });
        if (!waitFor(store, &WorkspaceStore::syncChanged)) return 16;
        const QDateTime after = QDateTime::currentDateTimeUtc();
        if (refreshFailures || syncState(store) != SyncState::Synced || syncedAt(store) < before
            || syncedAt(store) > after || store.property("name") != "Renamed vault") {
            qWarning() << refreshFailures << syncState(store) << syncedAt(store);
            return 17;
        }
        QueryClient restarted(nullptr, *db, 32 << 20);
        const WorkspaceStore reopened(restarted);
        if (reopened.property("name") != "Renamed vault" || syncState(reopened) != SyncState::Cached
            || syncedAt(reopened) < before.addSecs(-1) || syncedAt(reopened) > after) {
            qWarning() << syncedAt(reopened) << before << after;
            return 18;
        }
    }
    qInfo() << "PASS: server copy replaces the cache and reports synced now";

    {
        LiveServer live;
        live.body = db->query("SELECT body FROM query_cache")->first()[0].toByteArray();
        if (!live.server.listen(QHostAddress::LocalHost)) return 23;
        live.start();
        HttpClient client(QUrl(QString("http://127.0.0.1:%1/").arg(live.server.serverPort())));
        VaultEvents events(&client);
        QueryClient queries(&client, *db, 32 << 20);
        VaultQueries::follow(events, queries);
        WorkspaceStore store(queries);
        int redraws = 0;
        QObject::connect(&store, &WorkspaceStore::changed, [&redraws] { ++redraws; });
        // Startup fetch, then a fetch on ready so changes before the subscription are not missed.
        if (!waitUntil([&] { return live.workspaceRequests == 2 && syncState(store) == SyncState::Synced; })) return 24;
        for (int revision = 1; revision <= 3; ++revision)
            live.change(revision);
        if (!waitUntil([&] { return live.workspaceRequests == 3; })
            || waitUntil([&] { return live.workspaceRequests > 3; }, 800)) {
            qWarning() << live.workspaceRequests;
            return 25;
        }
        if (redraws) return 26;
        live.body.replace("Renamed vault", "Live vault");
        live.change(4);
        if (!waitUntil([&] { return store.property("name") == "Live vault"; }) || redraws != 1) return 27;
        live.streams.last()->disconnectFromHost();
        if (!waitUntil([&] { return live.streams.size() == 2 && live.workspaceRequests == 5; })) {
            qWarning() << live.streams.size() << live.workspaceRequests;
            return 28;
        }
    }
    qInfo() << "PASS: ready refetches, a burst of changes refetches once, unchanged data skips the redraw,"
               " a closed stream reconnects and refetches";

    {
        LiveServer live;
        live.body = workspace;
        if (!live.server.listen(QHostAddress::LocalHost)) return 31;
        live.start();
        HttpClient client(QUrl(QString("http://127.0.0.1:%1/").arg(live.server.serverPort())));
        VaultEvents events(&client);
        QueryClient queries(&client, *db, 32 << 20);
        VaultQueries::follow(events, queries);
        WorkspaceStore store(queries);
        const QStringList before{"Projects/Projects.md 0-14 80-97"};
        if (!waitUntil([&] { return live.workspaceRequests == 2 && syncState(store) == SyncState::Synced; })
            || mentions(store, "Home.md") != before)
            return 32;
        // A lowercase name under a title that sorts last.
        QByteArray linked = QByteArray(workspace)
                                .replace("\"name\": \"Other\"", "\"name\": \"other\"")
                                .replace("\"title\": \"Other\"", "\"title\": \"Zed\"");
        for (const char *source : {"B/Same.md", "A/Same.md", "A/Other.md"})
            linked = withLink(linked, source, "Home.md", 2);
        live.body = linked;
        live.change(1);
        const QStringList after{"A/Other.md 2-10", "Projects/Projects.md 0-14 80-97", "A/Same.md 2-10",
                                "B/Same.md 2-10"};
        if (!waitUntil([&] { return mentions(store, "Home.md") == after; })) {
            qWarning() << mentions(store, "Home.md");
            return 33;
        }
        live.body = workspace;
        live.change(2);
        if (!waitUntil([&] { return mentions(store, "Home.md") == before; })) {
            qWarning() << mentions(store, "Home.md");
            return 34;
        }
    }
    qInfo() << "PASS: a refresh re-inverts; added links list by name ignoring case, then path; removed links leave";

    if (!db->exec("DELETE FROM query_cache")) return 19;
    QueryClient emptyQueries(nullptr, *db, 32 << 20);
    const WorkspaceStore empty(emptyQueries);
    if (syncState(empty) != SyncState::NotSynced || syncedAt(empty).isValid()
        || !empty.property("root").toMap().value("children").toList().isEmpty())
        return 20;
    qInfo() << "PASS: no saved copy and no server is not synced";

    if (!db->exec("INSERT INTO query_cache(key, hash, body, fetched_at) VALUES(?, ?, ?, ?)",
                  {"[\"workspace\"]", QVariant(), workspace, "2026-03-08 02:30:00"}))
        return 21;
    QueryClient gapQueries(nullptr, *db, 32 << 20);
    const WorkspaceStore gap(gapQueries);
    if (syncedAt(gap) != QDateTime(QDate(2026, 3, 8), QTime(2, 30), QTimeZone::UTC)) {
        qWarning() << syncedAt(gap);
        return 22;
    }
    qInfo() << "PASS: cached time in a local DST gap stays UTC";
    return 0;
}
