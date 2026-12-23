#pragma once
#include <QtCore/QByteArray>
#include <QtCore/QUrl>
#include <QtNetwork/QNetworkAccessManager>
#include <functional>
#include <memory>

// error is set when the transfer failed (DNS, TLS, timeout, offline, truncated).
struct HttpResponse {
    int status = 0;
    QByteArray body;
    QByteArray etag; // The ETag header as sent; empty when absent.
    QString error;
    bool identityMismatch = false; // The server's certificate is not the pinned one; error is set too.
    bool ok() const { return error.isEmpty() && status >= 200 && status < 300; }
};

// One server-sent event; type is "message" when the server names none.
struct ServerEvent {
    QString type = "message";
    QByteArray data;
};

// error is set when no certificate arrived.
struct IdentityProbe {
    QString instanceId; // SHA-256 of the presented certificate, in lowercase hex.
    QString error;
};

// HTTP(S) against one base URL. HTTPS accepts only the certificate whose SHA-256 fingerprint, in lowercase hex,
// is instanceId; no CA is trusted. The token is sent as a bearer credential, and only over HTTPS.
class HttpClient {
public:
    explicit HttpClient(const QUrl &baseUrl, int timeoutMs = 15000, const QString &instanceId = {},
                        const QByteArray &token = {});
    // done runs on context's thread, and never after context is destroyed.
    void get(const QString &path, QObject *context, std::function<void(const HttpResponse &)> done);
    void postJson(const QString &path, const QByteArray &body, QObject *context,
                  std::function<void(const HttpResponse &)> done);
    // Server-sent events until the stream ends; done gets the error, empty on a clean close.
    // Both run on context's thread, and never after context is destroyed.
    void stream(const QString &path, QObject *context, std::function<void(const ServerEvent &)> onEvent,
                std::function<void(const QString &error)> done);
    // Reports the certificate the base URL presents without trusting it or sending the token.
    // done runs on context's thread, and never after context is destroyed.
    void probe(QObject *context, std::function<void(const IdentityProbe &)> done);
private:
    void request(const QString &path, const QByteArray *body, QObject *context,
                 std::function<void(const HttpResponse &)> done);
    QNetworkReply *send(QNetworkRequest request, QObject *context, const std::shared_ptr<bool> &mismatch,
                        const QByteArray *body = nullptr);
    QUrl m_baseUrl;
    QString m_instanceId;
    QByteArray m_token;
    QNetworkAccessManager m_network;
};
