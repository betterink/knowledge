#include "VaultEvents.h"
#include <QtCore/QDebug>

static constexpr int maxReconnectMs = 60000;

VaultEvents::VaultEvents(HttpClient *http, QObject *parent) : QObject(parent), m_http(http) {
    m_reconnect.setSingleShot(true);
    connect(&m_reconnect, &QTimer::timeout, this, &VaultEvents::listen);
    listen();
}

void VaultEvents::listen() {
    if (!m_http) return;
    m_http->stream(
        "v1/events", this,
        [this](const ServerEvent &event) {
            if (event.type == "ready") {
                m_reconnectMs = 1000;
                qInfo().noquote() << "Vault events ready at revision" << event.data;
                emit ready(event.data.toLongLong());
            } else if (event.type == "change") {
                QString error;
                const auto change = api::parse<api::VaultChange>(event.data, &error);
                if (!change) qWarning().noquote() << "Vault change unreadable:" << error;
                else
                    qInfo().noquote() << QString("Vault change at revision %1: %2 upserted, %3 removed, %4 views, "
                                                 "%5 removed views")
                                             .arg(change->revision)
                                             .arg(change->upserted.size())
                                             .arg(change->removed.size())
                                             .arg(change->views.size())
                                             .arg(change->removedViews.size());
                emit changed(change);
            } else if (event.type == "source") {
                const QString path = QString::fromUtf8(event.data);
                qInfo().noquote() << "Vault source changed:" << path;
                emit sourceChanged(path);
            }
        },
        [this](const QString &error) {
            qWarning().noquote() << QString("Vault events closed (%1), retrying in %2 ms")
                                        .arg(error.isEmpty() ? "by server" : error)
                                        .arg(m_reconnectMs);
            m_reconnect.start(m_reconnectMs);
            m_reconnectMs = std::min(m_reconnectMs * 2, maxReconnectMs);
        });
}
