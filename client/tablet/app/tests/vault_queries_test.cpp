#include "ApiModels.h"
#include "TestSupport.h"
#include "VaultQueries.h"
#include <QtCore/QCoreApplication>
#include <QtCore/QDebug>
#include <QtCore/QJsonArray>
#include <QtCore/QJsonDocument>
#include <QtCore/QJsonObject>
#include <QtCore/QTemporaryDir>
#include <QtCore/QTimer>
#include <QtNetwork/QTcpServer>
#include <QtNetwork/QTcpSocket>
#include <memory>

namespace {

qsizetype contentLength(const QByteArray &headers) {
    const QByteArray name = "\r\ncontent-length: ";
    const qsizetype at = headers.toLower().indexOf(name);
    return at < 0 ? 0 : headers.mid(at + name.size()).split('\r').first().toLongLong();
}

// Answers source requests after delayMs with answers[note] as it was when asked, or 404; holds /v1/events open.
struct SourceServer {
    QTcpServer server;
    QHash<QString, QByteArray> answers;
    QList<api::SourceRequest> requests;
    QByteArray target; // The last source request's method and path.
    QTcpSocket *events = nullptr;
    int delayMs = 0;
    SourceServer() {
        server.listen(QHostAddress::LocalHost);
        QObject::connect(&server, &QTcpServer::newConnection, &server, [this] {
            QTcpSocket *socket = server.nextPendingConnection();
            QObject::connect(socket, &QTcpSocket::readyRead, socket, [this, socket, request = QByteArray()]() mutable {
                request += socket->readAll();
                const qsizetype head = request.indexOf("\r\n\r\n") + 4;
                if (head < 4 || request.size() < head + contentLength(request.left(head))) return;
                if (request.startsWith("GET /v1/events ")) {
                    events = socket;
                    socket->write("HTTP/1.1 200 OK\r\nContent-Type: text/event-stream\r\n\r\n");
                    ready();
                } else answer(socket, request, head);
            });
        });
    }
    void answer(QTcpSocket *socket, const QByteArray &request, qsizetype head) {
        target = request.left(request.indexOf(" HTTP/"));
        requests << api::parse<api::SourceRequest>(request.mid(head)).value_or(api::SourceRequest());
        const QByteArray body = answers.value(requests.last().notePath);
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
        const QJsonObject upserted{{path, QJsonObject{{"hash", hash}, {"size", 1}, {"modified", 0}}}};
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

QByteArray source(const QString &markdown, const QString &hash, const QJsonArray &transformations = {},
                  const QJsonArray &unavailable = {}, const QJsonArray &conflicts = {}) {
    return QJsonDocument(QJsonObject{{"source", markdown},
                                     {"sourceHash", hash},
                                     {"transformations", transformations},
                                     {"unavailableHashes", unavailable},
                                     {"openConflictIds", conflicts}})
        .toJson(QJsonDocument::Compact);
}

struct Fixture {
    SourceServer server;
    HttpClient http{server.url()};
    QString error;
    std::unique_ptr<Database> db;
    QueryClient client;
    VaultEvents events;
    QStringList outstanding;
    explicit Fixture(const QString &path)
        : db(Database::open(path, VaultQueries::migrations, &error)), client(&http, *db, 1 << 20), events(&http) {
        VaultQueries::defineSources(client, [this](const QString &) { return outstanding; });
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

std::vector<QString> hashes(const Fixture &fixture) { return fixture.server.requests.last().fromSourceHashes; }

void answers(const QString &path) {
    Fixture fixture(path);
    const QJsonObject splice{{"start", 1}, {"end", 2}, {"length", 3}};
    const QJsonObject transformation{{"fromSourceHash", "a"},
                                     {"toSourceHash", "b"},
                                     {"splices", QJsonArray{splice}},
                                     {"appliedProposalIds", QJsonArray{"p"}}};
    fixture.server.answers["N/A b.md"] = source("# Title\n", "b", {transformation}, {"z"}, {"c1"});
    const Query query(&fixture.client, {"source", "N/A b.md"});
    check(fixture.shows(query, "b") && fixture.server.target == "POST /v1/conversions/source"
              && fixture.server.requests.first().notePath == "N/A b.md" && hashes(fixture).empty(),
          "the first request names the note and no revisions");
    const QVariantMap data = query.data().toMap();
    const QVariantMap step = data["transformations"].toList().value(0).toMap();
    check(data["source"] == "# Title\n" && data["blocks"].toList().size() == 1
              && data["unavailable"].toStringList() == QStringList{"z"}
              && data["conflicts"].toStringList() == QStringList{"c1"},
          "an answer holds the source, its blocks, unavailable revisions and open conflicts");
    check(step["from"] == "a" && step["to"] == "b" && step["applied"].toStringList() == QStringList{"p"}
              && step["splices"].toList() == QVariantList{QVariantMap{{"start", 1}, {"end", 2}, {"length", 3}}},
          "an answer holds its transformations");
}

void invalidations(const QString &path) {
    Fixture fixture(path);
    fixture.server.answers = {{"a.md", source("one", "h1")}, {"b.md", source("bee", "b1")}};
    Query query(&fixture.client, {"source", "a.md"});
    check(fixture.shows(query, "h1"), "the first revision is shown");

    fixture.outstanding = {"h1", "o1", "o2", "o3", "o4", "o5", "o1"};
    fixture.server.delayMs = 100;
    fixture.server.answers["a.md"] = source("two", "h2");
    fixture.server.change("a.md", "h2");
    fixture.server.change("a.md", "h2");
    check(fixture.shows(query, "h2") && fixture.server.requests.size() == 2
              && hashes(fixture) == std::vector<QString>{"h1", "o1", "o2", "o3", "o4", "o5"},
          "a repeated change makes one request with each held and outstanding revision once");

    fixture.server.answers["a.md"] = source("two", "h2", {}, {}, {"c1"});
    fixture.server.sourceChanged("b.md");
    fixture.server.sourceChanged("a.md");
    check(waitUntil([&] { return query.data().toMap()["conflicts"].toStringList() == QStringList{"c1"}; })
              && fixture.server.requests.size() == 3,
          "a source event refetches its own note at an unchanged revision");

    fixture.server.answers["a.md"] = source("three", "h3");
    fixture.server.ready();
    check(fixture.shows(query, "h3"), "a reconnect refetches a change that was missed");

    fixture.server.answers["a.md"] = source("four", "h4");
    fixture.server.change("a.md", "h4");
    check(waitUntil([&] { return query.fetchStatus() == Query::FetchStatus::Fetching; }), "h4 is requested");
    query.setKey({"source", "b.md"});
    QStringList shown;
    QObject::connect(&query, &Query::dataChanged, [&] { shown << query.data().toMap()["hash"].toString(); });
    check(fixture.shows(query, "b1") && shown == QStringList{"b1"},
          "a late answer never replaces the note opened since");

    fixture.server.answers.remove("b.md");
    fixture.server.remove("b.md");
    check(waitUntil([&] { return query.httpStatus() == 404; }) && query.data().toMap()["hash"] == "b1",
          "a removed note reports 404 and keeps its last source");
}

} // namespace

int main(int argc, char **argv) {
    QCoreApplication app(argc, argv);
    const QTemporaryDir directory;
    answers(directory.filePath("answers.db"));
    invalidations(directory.filePath("invalidations.db"));
    if (failures) return 1;
    qInfo() << "PASS: a note's source, transformations and conflicts arrive in one request per change,"
               " source event or reconnect, and late answers never replace the note opened since";
    return 0;
}
