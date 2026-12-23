#include "QueryClient.h"
#include "TestSupport.h"
#include <QtCore/QCoreApplication>
#include <QtCore/QCryptographicHash>
#include <QtCore/QDebug>
#include <QtCore/QElapsedTimer>
#include <QtCore/QTemporaryDir>
#include <QtCore/QTimer>
#include <QtNetwork/QTcpServer>
#include <QtNetwork/QTcpSocket>
#include <QtQml/QQmlComponent>
#include <QtQml/QQmlEngine>
#include <QtQml/QQmlExtensionPlugin>

Q_IMPORT_QML_PLUGIN(Ink_QueryPlugin)

using Status = Query::Status;
using FetchStatus = Query::FetchStatus;

namespace {
qsizetype contentLength(const QByteArray &headers) {
    const QByteArray name = "\r\ncontent-length: ";
    const qsizetype at = headers.toLower().indexOf(name);
    return at < 0 ? 0 : headers.mid(at + name.size()).split('\r').first().toLongLong();
}
} // namespace

// Answers <path> after delayMs with bodies[path] and etags[path] as they were when asked, or 404; counts
// requests and keeps POST bodies by path. Held paths never answer; broken paths send a truncated body.
struct FakeServer {
    QTcpServer server;
    QHash<QByteArray, QByteArray> bodies;
    QHash<QByteArray, QByteArray> etags;
    QHash<QByteArray, int> requests;
    QHash<QByteArray, QByteArrayList> posts;
    QSet<QByteArray> held;
    QSet<QByteArray> broken;
    int delayMs = 0;
    FakeServer() {
        server.listen(QHostAddress::LocalHost);
        QObject::connect(&server, &QTcpServer::newConnection, &server, [this] {
            QTcpSocket *socket = server.nextPendingConnection();
            QObject::connect(socket, &QTcpSocket::readyRead, socket, [this, socket, request = QByteArray()]() mutable {
                request += socket->readAll();
                const qsizetype head = request.indexOf("\r\n\r\n") + 4;
                if (head < 4 || request.size() < head + contentLength(request.left(head))) return;
                const QByteArray path = request.split(' ').value(1);
                ++requests[path];
                if (request.startsWith("POST ")) posts[path] << request.mid(head);
                if (held.contains(path)) return;
                QByteArray response = "HTTP/1.1 404 Not Found\r\nContent-Length: 0\r\nConnection: close\r\n\r\n";
                if (broken.contains(path))
                    response = "HTTP/1.1 200 OK\r\nContent-Length: 100\r\nConnection: close\r\n\r\n{";
                else if (bodies.contains(path))
                    response = "HTTP/1.1 200 OK\r\nContent-Length: " + QByteArray::number(bodies[path].size())
                               + (etags.contains(path) ? "\r\nETag: " + etags[path] : QByteArray())
                               + "\r\nConnection: close\r\n\r\n" + bodies[path];
                QTimer::singleShot(delayMs, socket, [socket, response] {
                    socket->write(response);
                    socket->disconnectFromHost();
                });
            });
        });
    }
    QUrl url() const { return QUrl(QString("http://127.0.0.1:%1/").arg(server.serverPort())); }
};

static std::unique_ptr<Database> open(const QString &path) {
    QString error;
    auto db = Database::open(
        path, {"CREATE TABLE query_cache(key TEXT PRIMARY KEY, hash TEXT, body BLOB, fetched_at TEXT)"}, &error);
    if (!db) qWarning() << error;
    return db;
}

// Keys {"note", name} and {"other", name} fetch <prefix>/<name>; data is the body as text.
static void define(QueryClient &client, QHash<QString, int> &parses) {
    for (const QString prefix : {"note", "other"})
        client.define(prefix, {[](const QStringList &key) { return key.join('/'); },
                               [&parses](const QByteArray &body, QString *) {
                                   ++parses[QString::fromUtf8(body)];
                                   return QVariant(QString::fromUtf8(body));
                               }});
}

static QString sha256(const QByteArray &body) {
    return QCryptographicHash::hash(body, QCryptographicHash::Sha256).toHex();
}

namespace {

// Answers read "<version> <details>"; requests send the note and the data held.
struct PostFixture {
    FakeServer server;
    HttpClient http{server.url()};
    std::unique_ptr<Database> db;
    QueryClient client;
    explicit PostFixture(const QString &path) : db(open(path)), client(&http, *db, 1 << 20) {
        client.define("source", {[](const QStringList &key) { return key.join('/'); },
                                 [](const QByteArray &body, QString *) { return QString::fromUtf8(body); },
                                 [](const QStringList &key, const QVariant &held) {
                                     return (key.last() + ':' + held.toString()).toUtf8();
                                 },
                                 [](const QVariant &data) { return data.toString().section(' ', 0, 0); }});
    }
    bool shows(const Query &query, const QString &data) {
        return waitUntil([&] { return query.data() == data && query.fetchStatus() == FetchStatus::Idle; });
    }
    bool asked(const QByteArray &path, int count) {
        return waitUntil([&] { return server.requests[path] == count; });
    }
};

void postVersions(const QString &path) {
    PostFixture post(path);
    const QStringList a{"source", "a"};
    post.server.bodies["/source/a"] = "v1";
    const Query query(&post.client, a);
    check(post.shows(query, "v1") && post.server.posts["/source/a"] == QByteArrayList{"a:"},
          "the first request posts its key");
    post.client.setVersion(a, "v1");
    check(query.fetchStatus() == FetchStatus::Idle, "the version inside held data makes no request");

    post.server.delayMs = 100;
    post.server.bodies["/source/a"] = "v2";
    post.client.setVersion(a, "v2");
    check(post.asked("/source/a", 2), "a new version posts again");
    post.client.setVersion(a, "v2");
    check(post.shows(query, "v2") && post.server.posts["/source/a"] == QByteArrayList({"a:", "a:v1"}),
          "a repeated version shares the request in flight, which posts the data held");
}

void postSuperseded(const QString &path) {
    PostFixture post(path);
    const QStringList a{"source", "a"};
    post.server.bodies["/source/a"] = "v1";
    const Query query(&post.client, a);
    check(post.shows(query, "v1"), "the first answer arrives");
    QStringList shown;
    QObject::connect(&query, &Query::dataChanged, [&] { shown << query.data().toString(); });

    post.server.delayMs = 100;
    post.server.bodies["/source/a"] = "v2";
    post.client.setVersion(a, "v2");
    check(post.asked("/source/a", 2), "v2 is requested");
    post.server.bodies["/source/a"] = "v3";
    post.client.setVersion(a, "v3");
    check(post.shows(query, "v3") && shown == QStringList{"v3"}
              && post.server.posts["/source/a"] == QByteArrayList({"a:", "a:v1", "a:v1"}),
          "a superseded answer is discarded and its successor posts the data still held");

    // The change to v4 was missed while disconnected, then v3 returned.
    post.client.setVersion(a, "v3");
    post.server.bodies["/source/a"] = "v4";
    post.client.invalidate({});
    check(post.asked("/source/a", 4), "a reconnect requests again");
    post.server.bodies["/source/a"] = "v3 restored";
    post.client.setVersion(a, "v3");
    check(post.shows(query, "v3 restored") && !shown.contains("v4"), "a held version returning mid-fetch refetches");
}

// Conflicts and receipts change an answer without changing its source version.
void postInvalidated(const QString &path) {
    PostFixture post(path);
    const QStringList a{"source", "a"};
    post.server.bodies["/source/a"] = "v1";
    {
        const Query query(&post.client, a);
        check(post.shows(query, "v1"), "the first answer arrives");
        post.server.delayMs = 100;
        post.client.invalidate(a);
        check(post.asked("/source/a", 2), "an invalidation requests again");
        post.server.bodies["/source/a"] = "v1 conflict";
        post.client.invalidate(a);
        post.client.setVersion(a, "v1");
        check(post.shows(query, "v1 conflict"), "a version event cannot settle an invalidation in flight");
    }
    post.server.bodies["/source/a"] = "v1 resolved";
    post.client.invalidate(a);
    post.client.setVersion(a, "v1");
    const Query reopened(&post.client, a);
    check(post.shows(reopened, "v1 resolved"), "a version event cannot settle an unobserved invalidation");
}

void postKeySwitch(const QString &path) {
    PostFixture post(path);
    post.server.bodies = {{"/source/a", "a1"}, {"/source/b", "b1"}};
    post.server.delayMs = 100;
    Query query(&post.client, {"source", "a"});
    check(post.asked("/source/a", 1), "the first note is requested");
    query.setKey({"source", "b"});
    QStringList shown;
    QObject::connect(&query, &Query::dataChanged, [&] { shown << query.data().toString(); });
    check(post.shows(query, "b1") && shown == QStringList{"b1"}, "a late answer never reaches another key's observer");
    query.setKey({"source", "a"});
    check(query.data() == "a1" && post.server.requests["/source/a"] == 1, "a late answer stays with its own key");
}

} // namespace

int main(int argc, char **argv) {
    QCoreApplication app(argc, argv);
    QTemporaryDir directory;
    const QStringList a{"note", "a"};

    {
        FakeServer server;
        server.bodies["/note/a"] = "alpha";
        HttpClient http(server.url());
        const auto db = open(directory.filePath("dedup.db"));
        QueryClient client(&http, *db, 1 << 20);
        QHash<QString, int> parses;
        define(client, parses);
        {
            const Query first(&client, a);
            const Query second(&client, a);
            if (!waitUntil([&] { return first.status() == Status::Success && second.status() == Status::Success; })
                || server.requests["/note/a"] != 1 || first.data() != "alpha" || second.data() != "alpha") {
                qWarning() << server.requests << first.data() << second.data();
                return 1;
            }
        }
        const Query reopened(&client, a);
        if (reopened.status() != Status::Success || reopened.fetchStatus() != FetchStatus::Idle
            || reopened.data() != "alpha")
            return 2;
        if (waitUntil([&] { return server.requests["/note/a"] > 1; }, 300) || parses["alpha"] != 1) return 3;
    }
    qInfo() << "PASS: two observers share one request; reopening a loaded key costs no request and no parse";

    {
        FakeServer server;
        server.bodies = {{"/note/a", "alpha"}, {"/note/b", "beta"}, {"/other/c", "gamma"}};
        HttpClient http(server.url());
        const auto db = open(directory.filePath("invalidate.db"));
        QueryClient client(&http, *db, 1 << 20);
        QHash<QString, int> parses;
        define(client, parses);
        const Query noteA(&client, a);
        const Query otherC(&client, {"other", "c"});
        {
            const Query noteB(&client, {"note", "b"});
            if (!waitUntil([&] { return server.requests.size() == 3 && noteB.status() == Status::Success; })) return 4;
        }
        if (!waitUntil([&] { return otherC.status() == Status::Success && noteA.status() == Status::Success; }))
            return 5;
        client.invalidate({"note"});
        if (!waitUntil([&] { return server.requests["/note/a"] == 2; })
            || waitUntil([&] { return server.requests["/note/b"] > 1 || server.requests["/other/c"] > 1; }, 300)) {
            qWarning() << server.requests;
            return 6;
        }
        const Query noteB(&client, {"note", "b"});
        if (!waitUntil([&] { return server.requests["/note/b"] == 2; })) return 7;
    }
    qInfo()
        << "PASS: invalidating a prefix refetches its observed keys only; unobserved ones refetch when next observed";

    {
        FakeServer server;
        server.bodies["/note/a"] = "alpha";
        server.delayMs = 300;
        HttpClient http(server.url());
        const auto db = open(directory.filePath("inflight.db"));
        QueryClient client(&http, *db, 1 << 20);
        QHash<QString, int> parses;
        define(client, parses);
        const Query query(&client, a);
        if (!waitUntil([&] { return server.requests["/note/a"] == 1; })) return 27;
        server.bodies["/note/a"] = "beta";
        client.invalidate(a);
        // The answer in flight predates the change, so a second request follows it, never beside it.
        if (waitUntil([&] { return server.requests["/note/a"] > 1; }, 150)) return 28;
        if (!waitUntil([&] { return query.data() == "beta" && query.fetchStatus() == FetchStatus::Idle; })
            || server.requests["/note/a"] != 2) {
            qWarning() << server.requests << query.data();
            return 29;
        }
    }
    qInfo() << "PASS: an invalidation during a fetch refetches once that fetch settles";

    {
        FakeServer server;
        server.bodies["/note/a"] = "alpha";
        HttpClient http(server.url());
        const auto db = open(directory.filePath("version.db"));
        QueryClient client(&http, *db, 1 << 20);
        QHash<QString, int> parses;
        define(client, parses);
        const Query query(&client, a);
        if (!waitUntil([&] { return query.status() == Status::Success; })) return 8;
        int changes = 0;
        QObject::connect(&query, &Query::dataChanged, [&changes] { ++changes; });
        client.setVersion(a, sha256("alpha"));
        if (waitUntil([&] { return server.requests["/note/a"] > 1; }, 300)) return 9;
        server.bodies["/note/a"] = "beta";
        client.setVersion(a, sha256("beta"));
        client.setVersion(a, sha256("beta"));
        if (!waitUntil([&] { return query.data() == "beta" && query.fetchStatus() == FetchStatus::Idle; })
            || server.requests["/note/a"] != 2 || changes != 1) {
            qWarning() << server.requests << changes;
            return 10;
        }
    }
    qInfo() << "PASS: setVersion at the held hash makes no request; at a new hash, even repeated, it refetches once";

    {
        FakeServer server;
        server.bodies["/note/a"] = "alpha";
        server.etags["/note/a"] = "\"v1\"";
        HttpClient http(server.url());
        const auto db = open(directory.filePath("etag.db"));
        QueryClient client(&http, *db, 1 << 20);
        QHash<QString, int> parses;
        define(client, parses);
        const Query query(&client, a);
        if (!waitUntil([&] { return query.status() == Status::Success; })) return 30;
        client.setVersion(a, "v1");
        if (waitUntil([&] { return server.requests["/note/a"] > 1; }, 300)) return 31;
        server.bodies["/note/a"] = "beta";
        server.etags["/note/a"] = "\"v2\"";
        client.setVersion(a, "v2");
        if (!waitUntil([&] { return query.data() == "beta"; }) || server.requests["/note/a"] != 2) {
            qWarning() << server.requests << query.data();
            return 32;
        }
    }
    qInfo() << "PASS: an answer's ETag is its version, so setVersion at that tag makes no request";

    {
        const QString path = directory.filePath("restart.db");
        QDateTime fetchedAt;
        {
            FakeServer server;
            server.bodies["/note/a"] = "alpha";
            HttpClient http(server.url());
            const auto db = open(path);
            QueryClient client(&http, *db, 1 << 20);
            QHash<QString, int> parses;
            define(client, parses);
            const Query query(&client, a);
            if (!waitUntil([&] { return query.status() == Status::Success; })) return 11;
            fetchedAt = query.updatedAt();
        }
        {
            FakeServer silent;
            silent.held << "/note/a";
            HttpClient http(silent.url());
            const auto db = open(path);
            QueryClient client(&http, *db, 1 << 20);
            QHash<QString, int> parses;
            define(client, parses);
            const Query query(&client, a);
            if (query.status() != Status::Success || query.data() != "alpha"
                || query.fetchStatus() != FetchStatus::Fetching || qAbs(query.updatedAt().msecsTo(fetchedAt)) >= 1000) {
                qWarning() << query.status() << query.data() << query.fetchStatus() << query.updatedAt() << fetchedAt;
                return 12;
            }
            if (!waitUntil([&] { return silent.requests["/note/a"] == 1; })) return 13;
        }
        {
            FakeServer server;
            server.bodies["/note/a"] = "alpha";
            HttpClient http(server.url());
            const auto db = open(path);
            QueryClient client(&http, *db, 1 << 20);
            QHash<QString, int> parses;
            define(client, parses);
            client.setVersion(a, sha256("alpha"));
            const Query query(&client, a);
            if (query.data() != "alpha" || query.fetchStatus() != FetchStatus::Idle
                || waitUntil([&] { return !server.requests.isEmpty(); }, 300))
                return 14;
        }
    }
    qInfo() << "PASS: a restarted client shows saved data while it refetches, and skips the fetch at a known hash";

    {
        FakeServer server;
        server.bodies["/note/a"] = "alpha";
        server.broken << "/note/a";
        HttpClient http(server.url());
        const auto db = open(directory.filePath("retry.db"));
        QueryClient client(&http, *db, 1 << 20, 50);
        QHash<QString, int> parses;
        define(client, parses);
        QElapsedTimer clock;
        clock.start();
        const Query query(&client, a);
        QStringList failures;
        QObject::connect(&query, &Query::failed, [&failures](const QString &error) { failures.append(error); });
        if (!waitUntil([&] { return !failures.isEmpty(); })) return 15;
        // One request, then retries after 50, 100 and 200 ms.
        const qint64 elapsed = clock.elapsed();
        if (server.requests["/note/a"] != 4 || elapsed < 350 || failures.size() != 1 || query.error().isEmpty()
            || query.status() != Status::Error || query.fetchStatus() != FetchStatus::Paused
            || query.httpStatus() != 0) {
            qWarning() << server.requests << elapsed << failures << query.status() << query.fetchStatus()
                       << query.httpStatus();
            return 16;
        }
        server.broken.clear();
        client.invalidate({});
        if (!waitUntil([&] { return query.status() == Status::Success; }) || query.data() != "alpha"
            || query.fetchStatus() != FetchStatus::Idle || !query.error().isEmpty() || query.httpStatus() != 200)
            return 17;

        // An HTTP error is the server's answer, so it fails at once.
        const Query missing(&client, {"note", "missing"});
        QStringList missingFailures;
        QObject::connect(&missing, &Query::failed,
                         [&missingFailures](const QString &error) { missingFailures.append(error); });
        if (!waitUntil([&] { return !missingFailures.isEmpty(); }) || server.requests["/note/missing"] != 1
            || missing.status() != Status::Error || missing.fetchStatus() != FetchStatus::Idle
            || missing.httpStatus() != 404)
            return 18;
    }
    qInfo() << "PASS: a failed transfer retries three times with backoff, then pauses until invalidated;"
               " an HTTP error fails without retries; httpStatus holds the last answer's status, 0 without one";

    {
        const QByteArray bodies[] = {QByteArray(60, 'a'), QByteArray(60, 'b'), QByteArray(60, 'c')};
        const QStringList keys[] = {a, {"note", "b"}, {"note", "c"}};
        FakeServer server;
        server.bodies = {{"/note/a", bodies[0]}, {"/note/b", bodies[1]}, {"/note/c", bodies[2]}};
        HttpClient http(server.url());
        const auto db = open(directory.filePath("evict.db"));
        QueryClient client(&http, *db, 130);
        QHash<QString, int> parses;
        define(client, parses);
        for (const QStringList &key : keys) {
            const Query query(&client, key);
            if (!waitUntil([&] { return query.status() == Status::Success; })) return 19;
        }
        // 180 bytes, all unobserved, past a 130 byte limit: the oldest, a, leaves memory.
        for (int i : {2, 1}) {
            const Query query(&client, keys[i]);
            if (query.data() != QString(bodies[i]) || parses[QString(bodies[i])] != 1) return 20;
        }
        const Query query(&client, a);
        if (query.data() != QString(bodies[0]) || query.status() != Status::Success
            || query.fetchStatus() != FetchStatus::Idle || parses[QString(bodies[0])] != 2
            || server.requests.values() != QList<int>{1, 1, 1}) {
            qWarning() << query.data() << parses << server.requests;
            return 21;
        }
    }
    qInfo() << "PASS: past the memory limit the oldest unobserved data leaves memory and reloads from disk";

    {
        FakeServer server;
        server.bodies["/note/a"] = "alpha";
        HttpClient http(server.url());
        const auto db = open(directory.filePath("equal.db"));
        QueryClient client(&http, *db, 1 << 20);
        QHash<QString, int> parses;
        define(client, parses);
        const Query query(&client, a);
        if (!waitUntil([&] { return query.status() == Status::Success; })) return 22;
        const QDateTime first = query.updatedAt();
        int dataChanges = 0, stateChanges = 0;
        QObject::connect(&query, &Query::dataChanged, [&dataChanges] { ++dataChanges; });
        QObject::connect(&query, &Query::stateChanged, [&stateChanges] { ++stateChanges; });
        client.invalidate(a);
        if (!waitUntil([&] { return server.requests["/note/a"] == 2 && query.fetchStatus() == FetchStatus::Idle; })
            || dataChanges || !stateChanges || query.updatedAt() < first || parses["alpha"] != 1) {
            qWarning() << dataChanges << stateChanges << parses;
            return 23;
        }
        server.bodies["/note/a"] = "beta";
        client.invalidate(a);
        if (!waitUntil([&] { return query.data() == "beta"; }) || dataChanges != 1) return 24;
    }
    qInfo() << "PASS: a refetch with an equal body updates the state but not the data";

    {
        FakeServer server;
        server.bodies["/note/a"] = "alpha";
        HttpClient http(server.url());
        const auto db = open(directory.filePath("aba.db"));
        QueryClient client(&http, *db, 1 << 20);
        QHash<QString, int> parses;
        define(client, parses);
        const Query query(&client, a);
        if (!waitUntil([&] { return query.status() == Status::Success; })) return 33;
        server.delayMs = 300;
        server.bodies["/note/a"] = "beta";
        client.setVersion(a, sha256("beta"));
        if (!waitUntil([&] { return server.requests["/note/a"] == 2; })) return 34;
        server.bodies["/note/a"] = "alpha";
        client.setVersion(a, sha256("alpha"));
        if (!waitUntil([&] { return query.data() == "alpha" && server.requests["/note/a"] == 3; })) {
            qWarning() << server.requests << query.data();
            return 35;
        }
    }
    qInfo() << "PASS: setVersion back to the held hash during a fetch still refetches after it settles";

    {
        FakeServer server;
        server.bodies["/note/a"] = "alpha";
        HttpClient http(server.url());
        const auto db = open(directory.filePath("recreate.db"));
        QueryClient client(&http, *db, 1 << 20);
        QHash<QString, int> parses;
        define(client, parses);
        const Query query(&client, a);
        if (!waitUntil([&] { return query.status() == Status::Success; })) return 36;
        server.delayMs = 300;
        server.bodies.remove("/note/a");
        client.invalidate(a);
        if (!waitUntil([&] { return server.requests["/note/a"] == 2; })) return 37;
        server.bodies["/note/a"] = "beta";
        client.invalidate(a);
        if (!waitUntil([&] { return query.status() == Status::Success && query.data() == "beta"; })) {
            qWarning() << server.requests << query.status() << query.httpStatus();
            return 38;
        }
    }
    qInfo() << "PASS: an invalidation during a failing fetch refetches after the failure";

    {
        FakeServer server;
        server.bodies["/note/a"] = "alpha";
        HttpClient http(server.url());
        const auto db = open(directory.filePath("restore.db"));
        QueryClient client(&http, *db, 1 << 20);
        QHash<QString, int> parses;
        define(client, parses);
        const Query query(&client, a);
        if (!waitUntil([&] { return query.status() == Status::Success; })) return 39;
        server.bodies.remove("/note/a");
        client.invalidate(a);
        if (!waitUntil([&] { return query.httpStatus() == 404; })) return 40;
        server.bodies["/note/a"] = "alpha";
        client.setVersion(a, sha256("alpha"));
        if (!waitUntil([&] { return query.status() == Status::Success; }) || server.requests["/note/a"] != 3) {
            qWarning() << server.requests << query.status();
            return 41;
        }
    }
    qInfo() << "PASS: setVersion at the held hash refetches a failed query";

    {
        FakeServer server;
        server.bodies["/note/a"] = "alpha";
        HttpClient http(server.url());
        const auto db = open(directory.filePath("mismatch.db"));
        QueryClient client(&http, *db, 1);
        QHash<QString, int> parses;
        define(client, parses);
        {
            const Query query(&client, a);
            if (!waitUntil([&] { return query.status() == Status::Success; })) return 42;
        }
        // A failed cache write leaves an older version on disk.
        if (!db->exec("UPDATE query_cache SET hash = ?, body = ?", {sha256("older"), QByteArray("older")})) return 43;
        const Query query(&client, a);
        if (query.data() == "older"
            || !waitUntil([&] { return query.data() == "alpha" && server.requests["/note/a"] == 2; })) {
            qWarning() << server.requests << query.data();
            return 44;
        }
    }
    qInfo() << "PASS: a saved body at another version is not shown and the key refetches";

    {
        FakeServer server;
        server.bodies["/note/a"] = "alpha";
        server.broken << "/note/a";
        HttpClient http(server.url());
        const auto db = open(directory.filePath("reopen.db"));
        QueryClient client(&http, *db, 1 << 20, 10);
        QHash<QString, int> parses;
        define(client, parses);
        {
            const Query query(&client, a);
            if (!waitUntil([&] { return query.fetchStatus() == FetchStatus::Paused; })) return 45;
        }
        server.broken.clear();
        const Query query(&client, a);
        if (!waitUntil([&] { return query.status() == Status::Success; }) || query.data() != "alpha") {
            qWarning() << server.requests << query.status() << query.fetchStatus();
            return 46;
        }
    }
    qInfo() << "PASS: observing a paused key retries it";

    {
        FakeServer server;
        server.bodies["/note/a"] = "alpha";
        HttpClient http(server.url());
        const auto db = open(directory.filePath("qml.db"));
        QueryClient client(&http, *db, 1 << 20);
        QHash<QString, int> parses;
        define(client, parses);
        QQmlEngine engine;
        QQmlComponent component(&engine);
        component.setData("import Ink.Query\n"
                          "Query {\n"
                          "    key: [\"note\", \"a\"]\n"
                          "    readonly property bool shown: status === Query.Status.Success\n"
                          "        && fetchStatus === Query.FetchStatus.Idle\n"
                          "}\n",
                          QUrl());
        const std::unique_ptr<QObject> query(
            component.createWithInitialProperties({{"client", QVariant::fromValue(&client)}}));
        if (!query) {
            qWarning() << component.errorString();
            return 25;
        }
        if (!waitUntil([&] { return query->property("shown").toBool(); }) || query->property("data") != "alpha")
            return 26;
    }
    qInfo() << "PASS: the QML Query element binds a key's data and status";

    postVersions(directory.filePath("post-versions.db"));
    postSuperseded(directory.filePath("post-superseded.db"));
    postInvalidated(directory.filePath("post-invalidated.db"));
    postKeySwitch(directory.filePath("post-keys.db"));
    if (failures) return 47;
    qInfo() << "PASS: POST queries send the data held, share repeated versions, discard superseded answers,"
               " keep invalidations and keep late answers with their key";
    return 0;
}
