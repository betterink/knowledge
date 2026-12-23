#include "HttpClient.h"
#include "TestSupport.h"
#include <QtCore/QCoreApplication>
#include <QtCore/QEventLoop>
#include <QtCore/QTimer>
#include <QtCore/QDebug>
#include <QtCore/QFile>
#include <QtNetwork/QSslKey>
#include <QtNetwork/QSslServer>
#include <QtNetwork/QTcpServer>
#include <QtNetwork/QTcpSocket>
#include <memory>

namespace {

// openssl x509 -noout -fingerprint -sha256 -in <name>.test.crt, lowercased without colons.
const QString genuineId = "5c9f7bf04b351a1f6749d58bdb9f5af6b08aa16f8cdbdc18ba33c01f67040fe6";
const QString impostorId = "8ebb3ad181689fab5a8befe5c2c2e3d42270634b981d3c74ed98d70b086611b0";

QByteArray fixture(const QString &name) {
    QFile file(QString(NETWORK_FIXTURES "/") + name);
    return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
}

// Presents a fixture identity, answers every request with 200, and keeps every byte received after the handshake.
struct TlsServer {
    QSslServer server;
    QByteArray received;
    explicit TlsServer(const QString &identity) {
        present(identity);
        server.listen(QHostAddress::LocalHost);
        QObject::connect(&server, &QSslServer::pendingConnectionAvailable, &server, [this] {
            QTcpSocket *socket = server.nextPendingConnection();
            QObject::connect(socket, &QTcpSocket::readyRead, socket, [this, socket] {
                received += socket->readAll();
                if (received.startsWith("POST ") ? !received.endsWith("{}") : !received.endsWith("\r\n\r\n")) return;
                socket->write("HTTP/1.1 200 OK\r\nContent-Length: 2\r\nConnection: close\r\n\r\nok");
                socket->disconnectFromHost();
            });
        });
    }
    void present(const QString &identity) {
        QSslConfiguration configuration = QSslConfiguration::defaultConfiguration();
        configuration.setLocalCertificate(QSslCertificate(fixture(identity + ".test.crt")));
        configuration.setPrivateKey(QSslKey(fixture(identity + ".test.key"), QSsl::Ec));
        server.setSslConfiguration(configuration);
    }
    QUrl url() const { return QUrl(QString("https://127.0.0.1:%1/api/").arg(server.serverPort())); }
};

// Answers /api/ok with JSON, /api/truncated with a short body, /api/events with an event stream split
// mid-line, others with 404; never answers /api/slow.
void serve(QTcpServer &server) {
    QObject::connect(&server, &QTcpServer::newConnection, &server, [&server] {
        QTcpSocket *socket = server.nextPendingConnection();
        QObject::connect(socket, &QTcpSocket::readyRead, socket, [socket] {
            const QByteArray request = socket->readAll();
            if (request.startsWith("GET /api/slow")) return;
            if (request.startsWith("GET /api/events ")) {
                socket->write("HTTP/1.1 200 OK\r\nContent-Type: text/event-stream\r\nConnection: close\r\n\r\n"
                              ":heartbeat\r\n\r\nevent: ready\r\ndata: 7\r\n\r\ndata: a\r\nda");
                socket->flush();
                QTimer::singleShot(100, socket, [socket] {
                    socket->write("ta: b\r\n\r\nevent: change\nid: 8\ndata:{}\n\n");
                    socket->disconnectFromHost();
                });
                return;
            }
            if (request.startsWith("GET /api/truncated "))
                socket->write("HTTP/1.1 200 OK\r\nContent-Length: 100\r\nConnection: close\r\n\r\n{\"a\":");
            else if (request.startsWith("GET /api/ok "))
                socket->write("HTTP/1.1 200 OK\r\nContent-Length: 11\r\nConnection: close\r\n\r\n{\"a\":true}\n");
            else socket->write("HTTP/1.1 404 Not Found\r\nContent-Length: 0\r\nConnection: close\r\n\r\n");
            socket->disconnectFromHost();
        });
    });
}

HttpResponse fetch(HttpClient &client, const QString &path) {
    QEventLoop loop;
    HttpResponse result;
    client.get(path, &loop, [&](const HttpResponse &response) {
        result = response;
        loop.quit();
    });
    loop.exec();
    return result;
}

HttpResponse post(HttpClient &client) {
    QEventLoop loop;
    HttpResponse result;
    client.postJson("source", "{}", &loop, [&](const HttpResponse &response) {
        result = response;
        loop.quit();
    });
    loop.exec();
    return result;
}

struct Streamed {
    QList<ServerEvent> events;
    QString error;
};

Streamed listen(HttpClient &client, const QString &path) {
    QEventLoop loop;
    Streamed result;
    client.stream(
        path, &loop, [&](const ServerEvent &event) { result.events.append(event); },
        [&](const QString &error) {
            result.error = error;
            loop.quit();
        });
    loop.exec();
    return result;
}

// Probes, then gives any bytes the probe wrote time to reach the server.
IdentityProbe identify(HttpClient &client) {
    QEventLoop loop;
    IdentityProbe result;
    client.probe(&loop, [&](const IdentityProbe &probe) {
        result = probe;
        QTimer::singleShot(200, &loop, &QEventLoop::quit);
    });
    loop.exec();
    return result;
}

void responses(HttpClient &client) {
    const HttpResponse ok = fetch(client, "ok");
    check(ok.ok() && ok.status == 200 && ok.body == "{\"a\":true}\n",
          QString("a 2xx response carries its body: %1 %2").arg(QString::number(ok.status), ok.error));
    const HttpResponse missing = fetch(client, "missing");
    check(!missing.ok() && missing.status == 404 && missing.error.isEmpty(),
          "an HTTP error status is no transfer error");
    const HttpResponse slow = fetch(client, "slow");
    check(!slow.ok() && slow.status == 0 && !slow.error.isEmpty(), "an unanswered request times out");
    const HttpResponse truncated = fetch(client, "truncated");
    check(!truncated.ok() && truncated.status == 200 && !truncated.error.isEmpty(),
          QString("a truncated body is an error: %1 %2 %3")
              .arg(QString::number(truncated.status), truncated.error, QString::fromUtf8(truncated.body)));
}

void streams(HttpClient &client) {
    const Streamed events = listen(client, "events");
    const QStringList types{"ready", "message", "change"};
    const QByteArrayList data{"7", "a\nb", "{}"};
    bool matches = events.error.isEmpty() && events.events.size() == 3;
    for (qsizetype i = 0; matches && i < 3; ++i)
        matches = events.events[i].type == types[i] && events.events[i].data == data[i];
    QStringList received;
    for (const ServerEvent &event : events.events)
        received << event.type + " " + QString::fromUtf8(event.data);
    check(matches,
          QString("an event stream split mid-line arrives whole: %1 [%2]").arg(events.error, received.join(", ")));
    const Streamed missingStream = listen(client, "missing");
    check(missingStream.error == "HTTP 404" && missingStream.events.isEmpty(),
          "an error status ends the stream without events");
}

void refusedConnection() {
    QTcpServer closed;
    closed.listen(QHostAddress::LocalHost);
    const quint16 port = closed.serverPort();
    closed.close();
    HttpClient offline(QUrl(QString("http://127.0.0.1:%1/").arg(port)));
    const HttpResponse refused = fetch(offline, "ok");
    check(!refused.ok() && refused.status == 0 && !refused.error.isEmpty(), "a refused connection is an error");
}

// A destroyed context cancels the request and never receives the callback.
void cancelledContext(HttpClient &client) {
    bool called = false;
    auto context = std::make_unique<QObject>();
    client.get("slow", context.get(), [&](const HttpResponse &) { called = true; });
    context.reset();
    QEventLoop wait;
    QTimer::singleShot(500, &wait, &QEventLoop::quit);
    wait.exec();
    check(!called, "a destroyed context never receives the callback");
}

// The impostor's certificate is CA-trusted, as a public certificate would be; pinning still rejects it.
void pinning() {
    QSslConfiguration trusting = QSslConfiguration::defaultConfiguration();
    trusting.addCaCertificate(QSslCertificate(fixture("impostor.test.crt")));
    QSslConfiguration::setDefaultConfiguration(trusting);
    TlsServer genuine("genuine"), impostor("impostor");
    HttpClient paired(genuine.url(), 1000, genuineId, "device-token");
    const HttpResponse pinned = fetch(paired, "ok");
    check(pinned.ok() && !pinned.identityMismatch
              && genuine.received.contains("\r\nAuthorization: Bearer device-token\r\n"),
          QString("the pinned server receives the token: %1 %2 %3")
              .arg(QString::number(pinned.status), pinned.error, QString::fromUtf8(genuine.received)));
    genuine.received.clear();
    check(post(paired).ok() && genuine.received.startsWith("POST /api/source ")
              && genuine.received.contains("Authorization: Bearer device-token")
              && genuine.received.contains("Content-Type: application/json") && genuine.received.endsWith("{}"),
          "JSON posts carry the paired token and body");
    HttpClient spoofed(impostor.url(), 1000, genuineId, "device-token");
    check(post(spoofed).identityMismatch && impostor.received.isEmpty(), "posts require the paired server");
    const HttpResponse rejected = fetch(spoofed, "ok");
    check(!rejected.ok() && rejected.identityMismatch && rejected.status == 0 && !rejected.error.isEmpty(),
          "a CA-trusted impostor is rejected as a mismatch");
    check(!listen(spoofed, "events").error.isEmpty() && impostor.received.isEmpty(),
          "a stream to the impostor fails before sending anything");

    genuine.received.clear();
    const IdentityProbe genuineProbe = identify(paired);
    check(genuineProbe.instanceId == genuineId && genuineProbe.error.isEmpty() && genuine.received.isEmpty(),
          QString("a probe reports the paired identity and sends nothing: %1 %2 %3")
              .arg(genuineProbe.instanceId, genuineProbe.error, QString::fromUtf8(genuine.received)));
    check(identify(spoofed).instanceId == impostorId && impostor.received.isEmpty(),
          "a probe reports the impostor's identity and sends nothing");

    // An earlier match must not let a later handshake at the same address skip the check.
    genuine.present("impostor");
    const HttpResponse swapped = fetch(paired, "ok");
    check(swapped.identityMismatch && genuine.received.isEmpty(),
          QString("a swapped identity is rejected unsent: %1 %2 %3")
              .arg(QString::number(swapped.status), swapped.error, QString::fromUtf8(genuine.received)));
}

void tokenOverHttp() {
    QTcpServer plain;
    plain.listen(QHostAddress::LocalHost);
    HttpClient unencrypted(QUrl(QString("http://127.0.0.1:%1/").arg(plain.serverPort())), 300, genuineId,
                           "device-token");
    const HttpResponse plainToken = fetch(unencrypted, "ok");
    check(!plainToken.ok() && !plainToken.error.isEmpty() && !listen(unencrypted, "events").error.isEmpty()
              && !plain.hasPendingConnections(),
          "the token is refused over HTTP before connecting");
}

} // namespace

int main(int argc, char **argv) {
    QCoreApplication app(argc, argv);
    QTcpServer server;
    if (!server.listen(QHostAddress::LocalHost)) return 1;
    serve(server);
    const QUrl base(QString("http://127.0.0.1:%1/api/").arg(server.serverPort()));
    HttpClient client(base, 300);

    responses(client);
    streams(client);
    refusedConnection();
    cancelledContext(client);
    pinning();
    tokenOverHttp();
    if (failures) return 1;
    qInfo() << "PASS: 2xx body, HTTP error status, timeout, truncated body, event stream split mid-line,"
               " stream error status, refused connection, cancelled context, pinned token, CA-trusted impostor"
               " rejected unsent, probe sends nothing, identity swap rejected, token refused over HTTP";
    return 0;
}
