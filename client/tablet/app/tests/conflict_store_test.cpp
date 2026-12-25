#include "ConflictStore.h"
#include "InstanceCache.h"
#include "TestSupport.h"
#include <QtCore/QCoreApplication>
#include <QtCore/QDebug>
#include <QtCore/QJsonDocument>
#include <QtCore/QJsonObject>
#include <QtCore/QTemporaryDir>
#include <QtNetwork/QTcpServer>
#include <QtNetwork/QTcpSocket>
#include <memory>
#include <utility>

namespace {

using Choice = ConflictStore::Choice;

QByteArray comparison(const QString &hash, const QString &current) {
    return QJsonDocument(QJsonObject{{"id", "c 1"},
                                     {"notePath", "a.md"},
                                     {"currentHash", hash},
                                     {"baseExcerpt", "base"},
                                     {"currentExcerpt", current},
                                     {"proposedExcerpt", "mine"}})
        .toJson(QJsonDocument::Compact);
}

const QByteArray receipt = R"({"applicationId":"p","proposals":[],"resultingSourceHash":"h2"})";
const QByteArray reused = R"({"code":409,"message":"Request ID was used for another decision"})";

// Answers GET with conflict, and each POST with the next reply; an empty reply drops the connection.
struct ConflictServer {
    QTcpServer server;
    QByteArray conflict = comparison("h1", "theirs");
    QList<std::pair<int, QByteArray>> replies;
    QByteArrayList posts;
    QByteArrayList targets;
    QHash<QByteArray, int> gets;
    ConflictServer() {
        server.listen(QHostAddress::LocalHost);
        QObject::connect(&server, &QTcpServer::newConnection, &server, [this] {
            QTcpSocket *socket = server.nextPendingConnection();
            QObject::connect(socket, &QTcpSocket::readyRead, socket, [this, socket, request = QByteArray()]() mutable {
                request += socket->readAll();
                const bool post = request.startsWith("POST ");
                if (post ? !request.endsWith("}") : !request.endsWith("\r\n\r\n")) return;
                const QByteArray target = request.split(' ').value(1);
                std::pair<int, QByteArray> reply{200, conflict};
                if (post) {
                    targets << target;
                    posts << request.mid(request.indexOf("\r\n\r\n") + 4);
                    reply = replies.takeFirst();
                } else ++gets[target];
                if (reply.first)
                    socket->write("HTTP/1.1 " + QByteArray::number(reply.first)
                                  + " Reply\r\nContent-Length: " + QByteArray::number(reply.second.size())
                                  + "\r\nConnection: close\r\n\r\n" + reply.second);
                socket->disconnectFromHost();
            });
        });
    }
    QJsonObject decision(qsizetype i) const { return QJsonDocument::fromJson(posts.value(i)).object(); }
    QString requestId(qsizetype i) const { return decision(i)["requestId"].toString(); }
    QUrl url() const { return QUrl(QString("http://127.0.0.1:%1/").arg(server.serverPort())); }
};

const std::pair<int, QByteArray> dropped{0, {}};

struct Fixture {
    ConflictServer server;
    HttpClient http{server.url()};
    QString error;
    std::unique_ptr<Database> db;
    QueryClient client;
    ConflictStore store;
    Query conflict;
    int changesFetched = 0;
    QStringList outcomes;
    QVariantMap refreshed;
    explicit Fixture(const QString &path)
        : db(openInstanceCache(path, "aa11", &error)), client(&http, *db, 1 << 20, 5), store(&http, client, 5),
          conflict(&client, {"conflict", "c 1"}) {
        client.define("changes", {[this](const QStringList &key) {
                                      ++changesFetched;
                                      return key.join('/');
                                  },
                                  [](const QByteArray &body, QString *) { return QVariant(body); }});
        QObject::connect(&store, &ConflictStore::resolved, [this](const QString &id) { outcomes << "resolved " + id; });
        QObject::connect(&store, &ConflictStore::changed, [this](const QString &id, const QVariantMap &next) {
            outcomes << "changed " + id;
            refreshed = next;
        });
        QObject::connect(&store, &ConflictStore::failed, [this](const QString &id) { outcomes << "failed " + id; });
        check(waitUntil([this] { return conflict.data().isValid(); }), "the conflict is fetched");
    }
    // Sends a decision and waits for its outcome.
    QString decide(const QVariantMap &shown, Choice choice, const QString &replacement = {}) {
        outcomes.clear();
        store.resolve(shown, choice, replacement);
        check(waitUntil([this] { return !outcomes.isEmpty(); }), "a decision has an outcome");
        return outcomes.value(0);
    }
};

void decisions(const QString &path) {
    Fixture fixture(path);
    const Query changes(&fixture.client, {"changes", "a.md"});
    waitUntil([&] { return changes.fetchStatus() == Query::FetchStatus::Idle; });
    const QVariantMap shown = fixture.conflict.data().toMap();
    const QByteArray target = "/v1/conversions/conflicts/c%201";
    check(shown
                  == QVariantMap{{"id", "c 1"},
                                 {"path", "a.md"},
                                 {"hash", "h1"},
                                 {"base", "base"},
                                 {"current", "theirs"},
                                 {"proposed", "mine"}}
              && fixture.server.gets.value(target) == 1,
          "a conflict holds its note, hash and three excerpts");

    const int before = fixture.changesFetched;
    fixture.server.replies = {dropped, dropped, {200, receipt}};
    fixture.store.resolve(shown, Choice::Edit, "both");
    fixture.store.resolve(shown, Choice::KeepCurrent);
    check(fixture.store.sending() == QStringList{"c 1"}, "a conflict being decided says so");
    check(waitUntil([&] { return fixture.outcomes == QStringList{"resolved c 1"}; }) && fixture.server.posts.size() == 3
              && fixture.server.posts[0] == fixture.server.posts[1]
              && fixture.server.posts[1] == fixture.server.posts[2] && fixture.server.targets[0] == target + "/resolve",
          "dropped connections resend one identical decision, and a second decision waits");
    const QJsonObject sent = fixture.server.decision(0);
    check(!sent["requestId"].toString().isEmpty() && sent["reviewedHash"] == "h1" && sent["choice"] == "edit"
              && sent["editedReplacement"] == "both",
          "a decision names the reviewed hash, choice and edited text");
    check(waitUntil([&] { return fixture.server.gets.value(target) == 2 && fixture.changesFetched == before + 1; })
              && fixture.store.sending().isEmpty(),
          "a resolved conflict refetches itself and its note's changes");
}

void retries(const QString &path) {
    Fixture fixture(path);
    const QVariantMap shown = fixture.conflict.data().toMap();
    fixture.server.replies = {dropped, dropped, dropped, dropped};
    check(fixture.decide(shown, Choice::ApplyMine) == "failed c 1" && fixture.server.posts.size() == 4
              && fixture.store.sending().isEmpty(),
          "an unreachable server fails the decision after three retries");
    fixture.server.replies = {{500, "{}"}, {200, receipt}};
    check(fixture.decide(shown, Choice::ApplyMine) == "failed c 1"
              && fixture.decide(shown, Choice::ApplyMine) == "resolved c 1"
              && fixture.server.requestId(5) == fixture.server.requestId(0),
          "repeating an unacknowledged decision repeats its request ID");
    check(fixture.server.decision(0)["choice"] == "apply_mine"
              && fixture.server.decision(0)["editedReplacement"].isNull(),
          "only an edit sends text");
    fixture.server.replies = {{500, "{}"}, {200, receipt}};
    fixture.decide(shown, Choice::ApplyMine);
    fixture.decide(shown, Choice::KeepCurrent);
    check(fixture.server.requestId(6) != fixture.server.requestId(0)
              && fixture.server.requestId(7) != fixture.server.requestId(6),
          "an acknowledged or different decision gets its own request ID");
}

void changedNote(const QString &path) {
    Fixture fixture(path);
    const QVariantMap shown = fixture.conflict.data().toMap();
    fixture.server.conflict = comparison("h2", "theirs again");
    fixture.server.replies = {{412, fixture.server.conflict}, {409, reused}, {200, receipt}};
    check(fixture.decide(shown, Choice::KeepCurrent) == "changed c 1" && fixture.refreshed["hash"] == "h2"
              && fixture.refreshed["current"] == "theirs again" && fixture.server.posts.size() == 1,
          "a note changed since review returns the new comparison and sends nothing more");
    check(waitUntil([&] { return fixture.conflict.data().toMap() == fixture.refreshed; }),
          "the conflict query follows the new comparison");
    check(fixture.decide(fixture.refreshed, Choice::KeepCurrent) == "failed c 1"
              && fixture.server.decision(1)["reviewedHash"] == "h2"
              && fixture.server.requestId(1) != fixture.server.requestId(0),
          "the new decision reviews the new hash under a new request ID");
    check(fixture.decide(fixture.refreshed, Choice::KeepCurrent) == "resolved c 1"
              && fixture.server.requestId(2) != fixture.server.requestId(1),
          "a rejected request ID is not used again");
}

void followUp(const QString &path) {
    Fixture fixture(path);
    const QVariantMap shown = fixture.conflict.data().toMap();
    fixture.server.replies = {{409, reused}, dropped, {200, receipt}};
    bool followed = false;
    QObject::connect(&fixture.store, &ConflictStore::sendingChanged, [&] {
        if (fixture.store.sending().isEmpty() && !std::exchange(followed, true))
            fixture.store.resolve(shown, Choice::ApplyMine);
    });
    fixture.store.resolve(shown, Choice::KeepCurrent);
    check(waitUntil([&] { return fixture.outcomes.contains("resolved c 1"); }) && fixture.server.posts.size() == 3
              && fixture.server.decision(1)["choice"] == "apply_mine"
              && fixture.server.posts[1] == fixture.server.posts[2],
          "a decision made as the last one settles is kept for its retry");
}

} // namespace

int main(int argc, char **argv) {
    QCoreApplication app(argc, argv);
    const QTemporaryDir directory;
    decisions(directory.filePath("decisions"));
    retries(directory.filePath("retries"));
    changedNote(directory.filePath("changed"));
    followUp(directory.filePath("follow"));
    if (failures) return 1;
    qInfo() << "PASS: a conflict decision keeps one request ID until answered, refetches its note once resolved, and"
               " is made again when the note changed";
    return 0;
}
