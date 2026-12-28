#include "AppSchema.h"
#include "TestSupport.h"
#include "VaultQueries.h"
#include <QtCore/QCoreApplication>
#include <QtCore/QDebug>
#include <QtCore/QJsonArray>
#include <QtCore/QJsonDocument>
#include <QtCore/QJsonObject>
#include <QtCore/QTemporaryDir>
#include <QtCore/QTimer>
#include <QtCore/QUrl>
#include <QtNetwork/QTcpServer>
#include <QtNetwork/QTcpSocket>
#include <memory>

namespace {

// Answers GET /v1/changes and /v1/drawings after delayMs with answers[path] as it was when asked, or 404; holds
// /v1/events open.
struct ChangesServer {
    QTcpServer server;
    QHash<QString, QByteArray> answers;
    QByteArrayList requests; // Each request's path and query.
    QTcpSocket *events = nullptr;
    int delayMs = 0;
    ChangesServer() {
        server.listen(QHostAddress::LocalHost);
        QObject::connect(&server, &QTcpServer::newConnection, &server, [this] {
            QTcpSocket *socket = server.nextPendingConnection();
            QObject::connect(socket, &QTcpSocket::readyRead, socket, [this, socket, request = QByteArray()]() mutable {
                request += socket->readAll();
                if (!request.endsWith("\r\n\r\n")) return;
                if (request.startsWith("GET /v1/events ")) {
                    events = socket;
                    socket->write("HTTP/1.1 200 OK\r\nContent-Type: text/event-stream\r\n\r\n");
                    ready();
                } else answer(socket, request.split(' ').value(1));
            });
        });
    }
    void answer(QTcpSocket *socket, const QByteArray &target) {
        requests << target;
        const QByteArray path = target.split('?').first().split('/').mid(3).join('/');
        const QByteArray body = answers.value(QUrl::fromPercentEncoding(path));
        const QByteArray response = (body.isEmpty() ? "HTTP/1.1 404 Not Found" : "HTTP/1.1 200 OK")
                                    + QByteArray("\r\nContent-Length: ") + QByteArray::number(body.size())
                                    + "\r\nConnection: close\r\n\r\n" + body;
        QTimer::singleShot(delayMs, socket, [socket, response] {
            socket->write(response);
            socket->disconnectFromHost();
        });
    }
    void ready() const { events->write("event: ready\r\ndata: 0\r\n\r\n"); }
    void change(const QString &path, const QString &hash) const {
        const QJsonObject version{{"id", path}, {"hash", hash}, {"size", 1}, {"modified", 0}};
        const QJsonObject upserted{{path, version}};
        send("change", {{"revision", 1}, {"upserted", upserted}, {"removed", QJsonArray()}});
    }
    void remove(const QString &path) const {
        send("change", {{"revision", 1}, {"upserted", QJsonObject()}, {"removed", QJsonArray{path}}});
    }
    void sourceChanged(const QString &path) const {
        events->write("event: source\r\ndata: " + path.toUtf8() + "\r\n\r\n");
    }
    QUrl url() const { return QUrl(QString("http://127.0.0.1:%1/").arg(server.serverPort())); }
private:
    void send(const QByteArray &type, QJsonObject data) const {
        data.insert("folders", QJsonValue());
        data.insert("views", QJsonObject());
        data.insert("removedViews", QJsonArray());
        events->write("event: " + type + "\r\ndata: " + QJsonDocument(data).toJson(QJsonDocument::Compact)
                      + "\r\n\r\n");
    }
};

QByteArray changes(const QString &hash, const QJsonArray &transformations = {}, const QJsonArray &unavailable = {},
                   const QJsonArray &conflicts = {}) {
    return QJsonDocument(QJsonObject{{"sourceHash", hash},
                                     {"transformations", transformations},
                                     {"unavailableHashes", unavailable},
                                     {"openConflictIds", conflicts}})
        .toJson(QJsonDocument::Compact);
}

struct Fixture {
    ChangesServer server;
    HttpClient http{server.url()};
    QString error;
    std::unique_ptr<Database> db;
    QueryClient client;
    VaultEvents events;
    explicit Fixture(const QString &path)
        : db(Database::open(path, AppSchema::migrations, &error)), client(&http, *db, 1 << 20), events(&http) {
        VaultQueries::defineChanges(client);
        VaultQueries::defineDrawings(client);
        VaultQueries::follow(events, client);
        // A ready event would refetch a query observed before it.
        check(waitUntil([this] { return server.events; }), "the event stream opens");
        bool ready = false;
        const auto connection = QObject::connect(&events, &VaultEvents::ready, [&ready] { ready = true; });
        waitUntil([&ready] { return ready; });
        QObject::disconnect(connection);
    }
    bool shows(const Query &query, const QString &hash) const {
        return waitUntil([&] {
            return query.data().toMap().value("hash") == hash && query.fetchStatus() == Query::FetchStatus::Idle;
        });
    }
};

void answers(const QString &path) {
    Fixture fixture(path);
    const QJsonObject splice{{"start", 1}, {"end", 2}, {"length", 3}};
    const QJsonObject transformation{{"fromSourceHash", "a"},
                                     {"toSourceHash", "b"},
                                     {"splices", QJsonArray{splice}},
                                     {"appliedProposalIds", QJsonArray{"p"}}};
    fixture.server.answers["N/A b.md"] = changes("b", {transformation}, {"z"}, {"c1"});
    const Query query(&fixture.client, {"changes", "N/A b.md", "a", "z"});
    check(fixture.shows(query, "b")
              && fixture.server.requests == QByteArrayList{"/v1/changes/N/A%20b.md?from=a&from=z"},
          "a request names the note and the revisions held");
    const QVariantMap data = query.data().toMap();
    const QVariantMap step = data["transformations"].toList().value(0).toMap();
    check(data["unavailable"].toStringList() == QStringList{"z"}
              && data["conflicts"].toStringList() == QStringList{"c1"},
          "an answer holds the unavailable revisions and open conflicts");
    check(step["from"] == "a" && step["to"] == "b" && step["applied"].toStringList() == QStringList{"p"}
              && step["splices"].toList() == QVariantList{QVariantMap{{"start", 1}, {"end", 2}, {"length", 3}}},
          "an answer holds its transformations");
}

void invalidations(const QString &path) {
    Fixture fixture(path);
    fixture.server.answers = {{"a.md", changes("h1")}, {"b.md", changes("b1")}};
    Query query(&fixture.client, {"changes", "a.md"});
    check(fixture.shows(query, "h1") && fixture.server.requests == QByteArrayList{"/v1/changes/a.md"},
          "no revision held asks for the conflicts alone");

    fixture.server.answers["a.md"] = changes("h2");
    fixture.server.change("a.md", "h2");
    check(fixture.shows(query, "h2") && fixture.server.requests.size() == 2, "a change refetches once");

    fixture.server.answers["a.md"] = changes("h2", {}, {}, {"c1"});
    fixture.server.sourceChanged("b.md");
    fixture.server.sourceChanged("a.md");
    check(waitUntil([&] { return query.data().toMap()["conflicts"].toStringList() == QStringList{"c1"}; })
              && fixture.server.requests.size() == 3,
          "a source event refetches its own note at an unchanged revision");

    Query held(&fixture.client, {"changes", "a.md", "h1"});
    check(fixture.shows(held, "h2"), "a held revision is its own question");
    fixture.server.answers["a.md"] = changes("h3");
    fixture.server.change("a.md", "h3");
    check(fixture.shows(query, "h3") && fixture.shows(held, "h3"), "a change refetches every question about its note");
    held.setKey({});

    fixture.server.answers["a.md"] = changes("h4");
    fixture.server.ready();
    check(fixture.shows(query, "h4"), "a reconnect refetches a change that was missed");

    fixture.server.delayMs = 100;
    fixture.server.answers["a.md"] = changes("h5");
    fixture.server.change("a.md", "h5");
    check(waitUntil([&] { return query.fetchStatus() == Query::FetchStatus::Fetching; }), "h5 is requested");
    query.setKey({"changes", "b.md"});
    QStringList shown;
    QObject::connect(&query, &Query::dataChanged, [&] { shown << query.data().toMap()["hash"].toString(); });
    check(fixture.shows(query, "b1") && shown == QStringList{"b1"},
          "a late answer never replaces the note opened since");

    fixture.server.answers.remove("b.md");
    fixture.server.remove("b.md");
    check(waitUntil([&] { return query.httpStatus() == 404; }) && query.data().toMap()["hash"] == "b1",
          "a removed note reports 404 and keeps its last answer");
}

QByteArray drawing(const QString &hash, const QString &scene, const QString &image = "N/a.png") {
    return QJsonDocument(
               QJsonObject{{"path", "N/A b.excalidraw.md"},
                           {"hash", hash},
                           {"scene", scene},
                           {"images", QJsonObject{{"f1", image}}},
                           {"entries", QJsonObject{{"f2", "https://x.org/b.png"}}},
                           {"pdfPages", QJsonObject{{"f3", QJsonObject{{"path", "N/b.pdf"}, {"page", 2}}},
                                                    {"f4", QJsonObject{{"path", "N/b.pdf"},
                                                                       {"page", 3},
                                                                       {"rect", QJsonArray{0, 10, 90, 60}}}}}}})
        .toJson(QJsonDocument::Compact);
}

void drawings(const QString &path) {
    Fixture fixture(path);
    const QString file = "N/A b.excalidraw.md";
    fixture.server.answers[file] = drawing("h1", "{}");
    const Query query(&fixture.client, {"drawing", file});
    check(fixture.shows(query, "h1") && fixture.server.requests == QByteArrayList{"/v1/drawings/N/A%20b.excalidraw.md"}
              && query.data()
                     == QVariantMap{{"path", file},
                                    {"hash", "h1"},
                                    {"scene", "{}"},
                                    {"images", QVariantMap{{"f1", "N/a.png"}}},
                                    {"entries", QVariantMap{{"f2", "https://x.org/b.png"}}},
                                    {"pdfPages",
                                     QVariantMap{{"f3", QVariantMap{{"path", "N/b.pdf"}, {"query", "page=2"}}},
                                                 {"f4", QVariantMap{{"path", "N/b.pdf"},
                                                                    {"query", "page=3&rect=0,10,90,60"}}}}}},
          "a drawing holds its path, file hash, scene, images, other files and PDF pages");

    fixture.server.change(file, "h1");
    fixture.server.answers[file] = drawing("h2", "[]");
    fixture.server.change(file, "h2");
    check(fixture.shows(query, "h2") && query.data().toMap()["scene"] == "[]" && fixture.server.requests.size() == 2,
          "only a version not held is fetched");

    const auto leadsTo = [&](const QString &image) {
        return waitUntil([&] { return query.data().toMap()["images"] == QVariantMap{{"f1", image}}; })
               && fixture.shows(query, "h2");
    };
    fixture.server.answers[file] = drawing("h2", "[]", "N/b.png");
    fixture.server.change("N/b.png", "p1");
    check(leadsTo("N/b.png"), "an image file that appears is found without a change of the drawing");
    fixture.server.answers[file] = drawing("h2", "[]", "c.png");
    fixture.server.remove("N/b.png");
    check(leadsTo("c.png"), "so is what is left when one goes");
    const qsizetype asked = fixture.server.requests.size();
    fixture.server.change("Other.md", "m1");
    fixture.server.answers[file] = drawing("h3", "[]");
    fixture.server.change(file, "h3");
    check(fixture.shows(query, "h3") && fixture.server.requests.size() == asked + 1,
          "another note's change asks for no drawing");

    fixture.server.answers.remove(file);
    fixture.server.remove(file);
    check(waitUntil([&] { return query.httpStatus() == 404; }) && query.data().toMap()["hash"] == "h3",
          "a removed drawing reports 404 and keeps its last scene");
}

} // namespace

int main(int argc, char **argv) {
    QCoreApplication app(argc, argv);
    const QTemporaryDir directory;
    answers(directory.filePath("answers.db"));
    invalidations(directory.filePath("invalidations.db"));
    drawings(directory.filePath("drawings.db"));
    if (failures) return 1;
    qInfo() << "PASS: a note's transformations and conflicts are refetched after a change, source event or"
               " reconnect, late answers never replace the note opened since, and a drawing's scene follows its file";
    return 0;
}
