#include "HttpClient.h"
#include <QtNetwork/QNetworkReply>
#include <memory>

HttpClient::HttpClient(const QUrl &baseUrl, int timeoutMs) : m_baseUrl(baseUrl) {
    m_network.setTransferTimeout(timeoutMs);
}

void HttpClient::get(const QString &path, QObject *context, std::function<void(const HttpResponse &)> done) {
    QNetworkReply *reply = m_network.get(QNetworkRequest(m_baseUrl.resolved(QUrl(path))));
    reply->setParent(context); // Destroying context cancels the request.
    QObject::connect(reply, &QNetworkReply::finished, context, [reply, done] {
        reply->deleteLater();
        HttpResponse response;
        response.status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        // Codes below ContentAccessDenied are transport failures, not HTTP statuses.
        const bool transportFailed =
            reply->error() != QNetworkReply::NoError && reply->error() < QNetworkReply::ContentAccessDenied;
        if (response.status) response.body = reply->readAll();
        response.etag = reply->rawHeader("ETag");
        if (!response.status || transportFailed) response.error = reply->errorString();
        done(response);
    });
}

void HttpClient::stream(const QString &path, QObject *context, std::function<void(const ServerEvent &)> onEvent,
                        std::function<void(const QString &)> done) {
    QNetworkRequest request(m_baseUrl.resolved(QUrl(path)));
    request.setRawHeader("Accept", "text/event-stream");
    QNetworkReply *reply = m_network.get(request);
    reply->setParent(context);
    auto buffer = std::make_shared<QByteArray>();
    auto event = std::make_shared<ServerEvent>();
    QObject::connect(reply, &QNetworkReply::readyRead, context, [reply, buffer, event, onEvent] {
        if (reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt() / 100 != 2) return;
        buffer->append(reply->readAll());
        for (qsizetype end; (end = buffer->indexOf('\n')) >= 0;) {
            QByteArray line = buffer->left(end);
            buffer->remove(0, end + 1);
            if (line.endsWith('\r')) line.chop(1);
            if (line.isEmpty()) {
                if (!event->data.isEmpty()) {
                    event->data.chop(1);
                    onEvent(*event);
                }
                *event = {};
                continue;
            }
            const qsizetype colon = line.indexOf(':');
            const QByteArray field = line.left(colon < 0 ? line.size() : colon);
            QByteArray value = colon < 0 ? QByteArray() : line.mid(colon + 1);
            if (value.startsWith(' ')) value.remove(0, 1);
            if (field == "event") event->type = QString::fromUtf8(value);
            else if (field == "data") event->data += value + '\n';
        }
    });
    QObject::connect(reply, &QNetworkReply::finished, context, [reply, done] {
        reply->deleteLater();
        const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        if (status && status / 100 != 2) done(QString("HTTP %1").arg(status));
        else done(reply->error() == QNetworkReply::NoError ? QString() : reply->errorString());
    });
}
