#pragma once
#include "QueryClient.h"
#include <QtCore/QDateTime>
#include <QtCore/QHash>
#include <QtCore/QObject>
#include <QtCore/QSet>
#include <QtCore/QVariantMap>
#include <QtQml/qqmlregistration.h>

// The vault tree from the {"workspace"} query: the saved copy at once, then the server's.
class WorkspaceStore : public QObject {
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("Created in main.cpp")
    Q_PROPERTY(QString name READ name NOTIFY changed)
    // Node: {kind, path, name, label, format}. Files add id (core's, kept through renames), modified (ms since
    // epoch) and size (bytes); images add picture (see VaultMedia); folders add children and, when they have one, note
    // (the folder note's node).
    Q_PROPERTY(QVariantMap root READ root NOTIFY changed)
    Q_PROPERTY(QVariantMap folders READ folders NOTIFY changed)
    Q_PROPERTY(SyncState syncState READ syncState NOTIFY syncChanged)
    // When the shown workspace came from the server; invalid when nothing has synced.
    Q_PROPERTY(QDateTime syncedAt READ syncedAt NOTIFY syncChanged)
public:
    // Cached: saved copy, no server asked yet. Offline: the server failed; the saved copy stays.
    enum class SyncState { NotSynced, Cached, Syncing, Synced, Offline };
    Q_ENUM(SyncState)
    explicit WorkspaceStore(QueryClient &client, QObject *parent = nullptr);
    QString name() const { return workspace().value("name").toString(); }
    QVariantMap root() const { return workspace().value("root").toMap(); }
    QVariantMap folders() const { return workspace().value("folders").toMap(); }
    SyncState syncState() const;
    QDateTime syncedAt() const { return m_query.updatedAt(); }
    Q_INVOKABLE void refresh();
    // The file node a wikilink or embed's raw text in host resolves to; empty when unresolved.
    Q_INVOKABLE QVariantMap linkTarget(const QString &host, const QString &raw) const;
    // Other pages linking here, by name, with mentions [{start, end}].
    Q_INVOKABLE QVariantList backlinks(const QString &path) const;
    // The file node at path; empty when there is none.
    Q_INVOKABLE QVariantMap file(const QString &path) const;
    // Other files path's wikilinks reach, once each, in order.
    Q_INVOKABLE QVariantList outgoing(const QString &path) const;
    // The image files that a drawing can link to, newest first.
    Q_INVOKABLE QVariantList images() const;
    QSet<QString> fileIds() const;
    // Each file's path by ID.
    QHash<QString, QString> filePaths() const;
signals:
    // Comes before changed, which QML hears ahead of C++.
    void listed();
    void changed();
    void syncChanged();
    void refreshFailed(const QString &reason);
private:
    QVariantMap workspace() const;
    QueryClient &m_client;
    Query m_query;
};
