#include "VaultEvents.h"
#include <QtCore/QCoreApplication>
#include <QtCore/QDeadlineTimer>
#include <QtCore/QDebug>
#include <QtCore/QElapsedTimer>
#include <QtCore/QEventLoop>
#include <QtNetwork/QTcpServer>
#include <QtNetwork/QTcpSocket>
#include <functional>

// Runs the event loop until done() holds, or gives up after ms.
static bool waitUntil(const std::function<bool()> &done, int ms = 5000) {
    const QDeadlineTimer deadline(ms);
    while (!done() && !deadline.hasExpired())
        QCoreApplication::processEvents(QEventLoop::WaitForMoreEvents, 20);
    return done();
}

// Answers the nth /v1/events connection with scripts[n], then closes all but the last.
struct EventServer {
    QTcpServer server;
    QByteArrayList scripts;
    QList<qint64> connectedMs;
    QElapsedTimer clock;
    void start() {
        clock.start();
        QObject::connect(&server, &QTcpServer::newConnection, &server, [this] {
            QTcpSocket *socket = server.nextPendingConnection();
            QObject::connect(socket, &QTcpSocket::readyRead, socket, [this, socket] {
                if (!socket->readAll().startsWith("GET /v1/events ")) return;
                const qsizetype n = connectedMs.size();
                connectedMs.append(clock.elapsed());
                socket->write("HTTP/1.1 200 OK\r\nContent-Type: text/event-stream\r\nConnection: close\r\n\r\n"
                              + scripts.value(n));
                if (n + 1 < scripts.size()) socket->disconnectFromHost();
            });
        });
    }
    QUrl url() const { return QUrl(QString("http://127.0.0.1:%1/").arg(server.serverPort())); }
};

static int warnings = 0;

int main(int argc, char **argv) {
    QCoreApplication app(argc, argv);
    qInstallMessageHandler([](QtMsgType type, const QMessageLogContext &, const QString &message) {
        if (type == QtWarningMsg) ++warnings;
        fprintf(stderr, "%s\n", qPrintable(message));
    });

    {
        EventServer live;
        live.scripts = {
            ": heartbeat\r\n\r\nevent: ready\r\ndata: 7\r\nid: 7\r\n\r\n"
            "event: change\r\ndata: {\"revision\":8,\"upserted\":{\"A/New.md\":{\"hash\":\"7aa7a535\",\"size\":4,"
            "\"modified\":1796181460085}},\"removed\":[\"B/Same.md\"],\"folders\":[\"A\",\"C\"],"
            "\"views\":{\"v1\":\"h1\"},\"removedViews\":[\"v2\"]}\r\nid: 8\r\n\r\n"
            "event: change\r\ndata: {\"revision\":\"nine\"}\r\nid: 9\r\n\r\n"};
        if (!live.server.listen(QHostAddress::LocalHost)) return 1;
        live.start();
        HttpClient client(live.url());
        VaultEvents events(&client);
        QList<qint64> readies;
        QList<std::optional<api::VaultChange>> changes;
        QObject::connect(&events, &VaultEvents::ready, [&readies](qint64 revision) { readies.append(revision); });
        QObject::connect(&events, &VaultEvents::changed,
                         [&changes](const std::optional<api::VaultChange> &change) { changes.append(change); });
        if (!waitUntil([&] { return changes.size() == 2; }) || readies != QList<qint64>{7}) {
            qWarning() << readies << changes.size();
            return 2;
        }
        const auto &parsed = changes.first();
        if (!parsed || parsed->revision != 8 || parsed->upserted.size() != 1
            || parsed->upserted.at("A/New.md").hash != "7aa7a535" || parsed->upserted.at("A/New.md").size != 4
            || parsed->upserted.at("A/New.md").modified != 1796181460085
            || parsed->removed != std::vector<QString>{"B/Same.md"} || parsed->folders != std::vector<QString>{"A", "C"}
            || parsed->views != std::map<QString, QString>{{"v1", "h1"}}
            || parsed->removedViews != std::vector<QString>{"v2"})
            return 3;
        if (changes.last() || warnings != 1) {
            qWarning() << "unreadable change parsed or not logged once:" << warnings;
            return 4;
        }
        if (live.connectedMs.size() != 1) return 5;
    }
    qInfo() << "PASS: ready carries its revision, a change arrives parsed, an unreadable change is logged and"
               " reported as unknown";

    {
        EventServer flaky;
        // Two closes back off 1 s then 2 s; a ready resets the next wait to 1 s.
        flaky.scripts = {"", "", "event: ready\r\ndata: 3\r\n\r\n", ""};
        if (!flaky.server.listen(QHostAddress::LocalHost)) return 6;
        flaky.start();
        HttpClient client(flaky.url());
        const VaultEvents events(&client);
        if (!waitUntil([&] { return flaky.connectedMs.size() == 4; }, 8000)) {
            qWarning() << flaky.connectedMs;
            return 7;
        }
        const QList<qint64> &at = flaky.connectedMs;
        const qint64 first = at[1] - at[0], second = at[2] - at[1], afterReady = at[3] - at[2];
        if (first < 900 || first > 1500 || second < 1800 || second > 2500 || afterReady < 900 || afterReady > 1500) {
            qWarning() << first << second << afterReady;
            return 8;
        }
    }
    qInfo() << "PASS: a closed stream reconnects after 1 s, then 2 s, and a ready resets the backoff";
    return 0;
}
