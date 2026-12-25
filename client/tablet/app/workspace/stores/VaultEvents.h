#pragma once
#include "ApiModels.h"
#include "HttpClient.h"
#include <QtCore/QObject>
#include <QtCore/QTimer>
#include <optional>

// The app's one /v1/events stream, reconnected with backoff.
class VaultEvents : public QObject {
    Q_OBJECT
public:
    // Stays idle when http is null.
    explicit VaultEvents(HttpClient *http, QObject *parent = nullptr);
signals:
    // Subscribed at revision; anything fetched earlier may be stale.
    void ready(qint64 revision);
    // nullopt when the change was unreadable; assume anything changed.
    void changed(const std::optional<api::VaultChange> &change);
    // The note's conflicts or receipts changed; its bytes may not have.
    void sourceChanged(const QString &path);
private:
    void listen();
    HttpClient *m_http;
    QTimer m_reconnect;
    int m_reconnectMs = 1000;
};
