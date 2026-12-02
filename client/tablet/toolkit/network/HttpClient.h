#pragma once
#include <QtCore/QByteArray>
#include <QtCore/QUrl>
#include <QtNetwork/QNetworkAccessManager>
#include <functional>

// error is set when the transfer failed (DNS, TLS, timeout, offline, truncated).
struct HttpResponse {
    int status = 0;
    QByteArray body;
    QByteArray etag; // The ETag header as sent; empty when absent.
    QString error;
    bool ok() const { return error.isEmpty() && status >= 200 && status < 300; }
};

// One server-sent event; type is "message" when the server names none.
struct ServerEvent {
    QString type = "message";
    QByteArray data;
};

// HTTP(S) against one base URL. TLS trusts the system CA bundle.
class HttpClient {
public:
    explicit HttpClient(const QUrl &baseUrl, int timeoutMs = 15000);
    // done runs on context's thread, and never after context is destroyed.
    void get(const QString &path, QObject *context, std::function<void(const HttpResponse &)> done);
    // Server-sent events until the stream ends; done gets the error, empty on a clean close.
    // Both run on context's thread, and never after context is destroyed.
    void stream(const QString &path, QObject *context, std::function<void(const ServerEvent &)> onEvent,
                std::function<void(const QString &error)> done);
private:
    QUrl m_baseUrl;
    QNetworkAccessManager m_network;
};
