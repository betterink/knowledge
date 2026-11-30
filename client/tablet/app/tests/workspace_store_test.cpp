#include "WorkspaceStore.h"
#include <QtCore/QCoreApplication>
#include <QtCore/QDebug>
#include <QtCore/QEventLoop>
#include <QtCore/QFile>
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

int main(int argc, char **argv) {
    qputenv("TZ", "America/New_York");
    QCoreApplication app(argc, argv);
    QTemporaryDir directory;
    QString error;
    const auto db = Database::open(directory.filePath("knowledge.db"), WorkspaceStore::migrations, &error);
    QFile fixture(FIXTURE);
    if (!db || !fixture.open(QIODevice::ReadOnly)) {
        qWarning() << error << fixture.errorString();
        return 1;
    }
    const QByteArray workspace = fixture.readAll();
    const QDateTime cachedAt(QDate(2026, 11, 30), QTime(11, 2), QTimeZone::UTC);
    if (!db->exec("INSERT INTO response(path, body, fetched_at) VALUES(?, ?, ?)",
                  {"v1/workspace", workspace, "2026-11-30 11:02:00"}))
        return 2;

    {
        const WorkspaceStore store(*db, nullptr);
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
    }
    qInfo() << "PASS: cached workspace surfaces as root, folder index, titled labels, server order, file versions,"
               " folder notes, cached sync time";

    {
        QTcpServer closed;
        closed.listen(QHostAddress::LocalHost);
        const quint16 port = closed.serverPort();
        closed.close();
        HttpClient offline(QUrl(QString("http://127.0.0.1:%1/").arg(port)));
        WorkspaceStore store(*db, &offline);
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
        WorkspaceStore store(*db, &client);
        int failures = 0;
        QObject::connect(&store, &WorkspaceStore::refreshFailed, [&failures] { ++failures; });
        if (!waitFor(store, &WorkspaceStore::syncChanged)) return 16;
        const QDateTime after = QDateTime::currentDateTimeUtc();
        if (failures || syncState(store) != SyncState::Synced || syncedAt(store) < before || syncedAt(store) > after
            || store.property("name") != "Renamed vault") {
            qWarning() << failures << syncState(store) << syncedAt(store);
            return 17;
        }
        const WorkspaceStore reopened(*db, nullptr);
        if (reopened.property("name") != "Renamed vault" || syncState(reopened) != SyncState::Cached
            || syncedAt(reopened) < before.addSecs(-1) || syncedAt(reopened) > after) {
            qWarning() << syncedAt(reopened) << before << after;
            return 18;
        }
    }
    qInfo() << "PASS: server copy replaces the cache and reports synced now";

    if (!db->exec("DELETE FROM response")) return 19;
    const WorkspaceStore empty(*db, nullptr);
    if (syncState(empty) != SyncState::NotSynced || syncedAt(empty).isValid()
        || !empty.property("root").toMap().value("children").toList().isEmpty())
        return 20;
    qInfo() << "PASS: no saved copy and no server is not synced";

    if (!db->exec("INSERT INTO response(path, body, fetched_at) VALUES(?, ?, ?)",
                  {"v1/workspace", workspace, "2026-03-08 02:30:00"}))
        return 21;
    const WorkspaceStore gap(*db, nullptr);
    if (syncedAt(gap) != QDateTime(QDate(2026, 3, 8), QTime(2, 30), QTimeZone::UTC)) {
        qWarning() << syncedAt(gap);
        return 22;
    }
    qInfo() << "PASS: cached time in a local DST gap stays UTC";
    return 0;
}
