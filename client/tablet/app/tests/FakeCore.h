#pragma once
#include <QtCore/QByteArray>
#include <QtCore/QList>
#include <QtCore/QUrl>
#include <QtNetwork/QTcpServer>
#include <QtNetwork/QTcpSocket>
#include <functional>
#include <memory>

struct CoreRequest {
    QByteArray method, path, body;
};
// Status 0 closes the connection unanswered.
struct CoreAnswer {
    int status = 0;
    QByteArray body;
};

// Records each request, then sends what answer returns for it.
struct FakeCore {
    const std::unique_ptr<QTcpServer> listener;
    QTcpServer &server = *listener;
    QList<CoreRequest> requests;
    std::function<CoreAnswer(const CoreRequest &)> answer;
    // Runs on each connection, before any byte is read.
    std::function<void()> connected = [] {};
    explicit FakeCore(std::unique_ptr<QTcpServer> listener = std::make_unique<QTcpServer>())
        : listener(std::move(listener)) {
        server.listen(QHostAddress::LocalHost);
        QObject::connect(&server, &QTcpServer::pendingConnectionAvailable, &server, [this] {
            QTcpSocket *socket = server.nextPendingConnection();
            connected();
            QObject::connect(socket, &QTcpSocket::readyRead, socket, [this, socket, bytes = QByteArray()]() mutable {
                bytes += socket->readAll();
                if (complete(bytes)) reply(socket, parse(bytes));
            });
        });
    }
    QUrl url() const { return QUrl(QString("http://127.0.0.1:%1/").arg(server.serverPort())); }
private:
    static bool complete(const QByteArray &bytes) {
        const qsizetype head = bytes.indexOf("\r\n\r\n");
        const qsizetype field = bytes.toLower().indexOf("content-length:");
        const qsizetype length = field < 0 || field > head ? 0 : bytes.mid(field + 15).split('\r').first().toLongLong();
        return head >= 0 && bytes.size() >= head + 4 + length;
    }
    static CoreRequest parse(const QByteArray &bytes) {
        const QByteArrayList line = bytes.split('\r').first().split(' ');
        return {line.value(0), line.value(1), bytes.mid(bytes.indexOf("\r\n\r\n") + 4)};
    }
    void reply(QTcpSocket *socket, const CoreRequest &request) {
        requests << request;
        const CoreAnswer sent = answer(request);
        if (sent.status)
            socket->write("HTTP/1.1 " + QByteArray::number(sent.status) + " Status\r\nContent-Length: "
                          + QByteArray::number(sent.body.size()) + "\r\nConnection: close\r\n\r\n" + sent.body);
        socket->disconnectFromHost();
    }
};
