#pragma once
#include "ApiModels.h"
#include "Database.h"
#include "HttpClient.h"
#include <QtCore/QDateTime>
#include <QtCore/QObject>
#include <QtCore/QTimer>
#include <QtCore/QVariantMap>
#include <QtQml/qqmlregistration.h>

// Shows the cached workspace immediately, then replaces it with the backend copy and refetches on vault changes.
class WorkspaceStore : public QObject {
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("Created in main.cpp")
    Q_PROPERTY(QString name READ name NOTIFY changed)
    // Node: {kind, path, name, label, format}. Files add modified (ms since epoch) and size (bytes);
    // folders add children and, when they have one, note (the folder note's node).
    Q_PROPERTY(QVariantMap root READ root NOTIFY changed)
    Q_PROPERTY(QVariantMap folders READ folders NOTIFY changed)
    Q_PROPERTY(SyncState syncState READ syncState NOTIFY syncChanged)
    // When the shown workspace came from the server; invalid when nothing has synced.
    Q_PROPERTY(QDateTime syncedAt READ syncedAt NOTIFY syncChanged)
public:
    // Cached: saved copy, no server asked yet. Offline: the server failed; the saved copy stays.
    enum class SyncState { NotSynced, Cached, Syncing, Synced, Offline };
    Q_ENUM(SyncState)
    static const QStringList migrations;
    WorkspaceStore(Database &db, HttpClient *http, QObject *parent = nullptr);
    QString name() const { return m_workspace ? m_workspace->name : QString(); }
    QVariantMap root() const { return m_root; }
    QVariantMap folders() const { return m_folders; }
    SyncState syncState() const { return m_syncState; }
    QDateTime syncedAt() const { return m_syncedAt; }
    Q_INVOKABLE void refresh();
signals:
    void changed();
    void syncChanged();
    void refreshFailed(const QString &reason);
private:
    void listen();
    void show(std::optional<api::Workspace> workspace);
    void setSync(SyncState state, const QDateTime &syncedAt);
    Database &m_db;
    HttpClient *m_http;
    std::optional<api::Workspace> m_workspace;
    QByteArray m_body;
    QVariantMap m_root;
    QVariantMap m_folders;
    SyncState m_syncState = SyncState::NotSynced;
    QDateTime m_syncedAt;
    quint64 m_refreshGeneration = 0;
    QTimer m_changeDelay; // Folds a burst of vault changes into one refresh.
    QTimer m_reconnect;
    int m_reconnectMs = 1000;
};
