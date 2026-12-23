#include "HttpClient.h"
#include <QtNetwork/QNetworkReply>
#include <QtNetwork/QSslConfiguration>
#include <memory>

namespace {

const char *const identityMismatchError = "Server certificate does not match the paired instance";
const char *const plainTokenError = "The device token is only sent over HTTPS";

QString fingerprint(const QNetworkReply *reply) {
    return QString::fromLatin1(reply->sslConfiguration().peerCertificate().digest(QCryptographicHash::Sha256).toHex());
}

// With no trusted CA, every full handshake reports sslErrors.
QNetworkRequest untrusting(QNetworkRequest request) {
    QSslConfiguration configuration = request.sslConfiguration();
    configuration.setCaCertificates({});
    request.setSslConfiguration(configuration);
    return request;
}

} // namespace

HttpClient::HttpClient(const QUrl &baseUrl, int timeoutMs, const QString &instanceId, const QByteArray &token)
    : m_baseUrl(baseUrl), m_instanceId(instanceId), m_token(token) {
    m_network.setTransferTimeout(timeoutMs);
}

// Null when the token would travel without HTTPS.
QNetworkReply *HttpClient::send(QNetworkRequest request, QObject *context, const std::shared_ptr<bool> &mismatch,
                                const QByteArray *body) {
    if (!m_token.isEmpty()) {
        if (request.url().scheme() != "https") return nullptr;
        request.setRawHeader("Authorization", "Bearer " + m_token);
    }
    if (body) request.setHeader(QNetworkRequest::ContentTypeHeader, "application/json");
    QNetworkReply *reply = body ? m_network.post(untrusting(request), *body) : m_network.get(untrusting(request));
    reply->setParent(context); // Destroying context cancels the request.
    // Unignored errors fail the handshake before the request is written.
    QObject::connect(reply, &QNetworkReply::sslErrors, context,
                     [reply, mismatch, pinned = m_instanceId](const QList<QSslError> &errors) {
                         if (fingerprint(reply) == pinned) reply->ignoreSslErrors(errors);
                         else *mismatch = true;
                     });
    return reply;
}

void HttpClient::get(const QString &path, QObject *context, std::function<void(const HttpResponse &)> done) {
    request(path, nullptr, context, std::move(done));
}

void HttpClient::postJson(const QString &path, const QByteArray &body, QObject *context,
                          std::function<void(const HttpResponse &)> done) {
    request(path, &body, context, std::move(done));
}

void HttpClient::request(const QString &path, const QByteArray *body, QObject *context,
                         std::function<void(const HttpResponse &)> done) {
    const auto mismatch = std::make_shared<bool>(false);
    QNetworkReply *reply = send(QNetworkRequest(m_baseUrl.resolved(QUrl(path))), context, mismatch, body);
    if (!reply) {
        HttpResponse refused;
        refused.error = plainTokenError;
        QMetaObject::invokeMethod(context, [done, refused] { done(refused); }, Qt::QueuedConnection);
        return;
    }
    QObject::connect(reply, &QNetworkReply::finished, context, [reply, done, mismatch] {
        reply->deleteLater();
        HttpResponse response;
        response.status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        // Codes below ContentAccessDenied are transport failures, not HTTP statuses.
        const bool transportFailed =
            reply->error() != QNetworkReply::NoError && reply->error() < QNetworkReply::ContentAccessDenied;
        if (response.status) response.body = reply->readAll();
        response.etag = reply->rawHeader("ETag");
        response.identityMismatch = *mismatch;
        if (!response.status || transportFailed)
            response.error = *mismatch ? identityMismatchError : reply->errorString();
        done(response);
    });
}

void HttpClient::stream(const QString &path, QObject *context, std::function<void(const ServerEvent &)> onEvent,
                        std::function<void(const QString &)> done) {
    QNetworkRequest request(m_baseUrl.resolved(QUrl(path)));
    request.setRawHeader("Accept", "text/event-stream");
    const auto mismatch = std::make_shared<bool>(false);
    QNetworkReply *reply = send(request, context, mismatch);
    if (!reply) {
        QMetaObject::invokeMethod(context, [done] { done(plainTokenError); }, Qt::QueuedConnection);
        return;
    }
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
    QObject::connect(reply, &QNetworkReply::finished, context, [reply, done, mismatch] {
        reply->deleteLater();
        const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        if (status && status / 100 != 2) done(QString("HTTP %1").arg(status));
        else if (*mismatch) done(identityMismatchError);
        else done(reply->error() == QNetworkReply::NoError ? QString() : reply->errorString());
    });
}

void HttpClient::probe(QObject *context, std::function<void(const IdentityProbe &)> done) {
    QNetworkReply *reply = m_network.get(untrusting(QNetworkRequest(m_baseUrl)));
    reply->setParent(context);
    // Never completes a handshake: sslErrors stay unignored and a resumed session is aborted.
    QObject::connect(reply, &QNetworkReply::encrypted, reply, &QNetworkReply::abort);
    QObject::connect(reply, &QNetworkReply::finished, context, [reply, done] {
        reply->deleteLater();
        if (reply->sslConfiguration().peerCertificate().isNull()) done({{}, reply->errorString()});
        else done({fingerprint(reply), {}});
    });
}
