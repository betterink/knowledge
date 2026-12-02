#include "WorkspaceStore.h"
#include <QtCore/QDebug>
#include <QtCore/QMetaEnum>
#include <QtCore/QTimeZone>

static const QString path = "v1/workspace";
static const QString eventsPath = "v1/events";
static constexpr int maxReconnectMs = 60000;

template <class... Visitors> struct Overloaded : Visitors... {
    using Visitors::operator()...;
};
template <class... Visitors> Overloaded(Visitors...) -> Overloaded<Visitors...>;

static QString formatName(api::FileFormat format) {
    switch (format) {
    case api::FileFormat::FOLDER: return "FOLDER";
    case api::FileFormat::MARKDOWN: return "MARKDOWN";
    case api::FileFormat::EXCALIDRAW: return "EXCALIDRAW";
    case api::FileFormat::CANVAS: return "CANVAS";
    case api::FileFormat::BASE: return "BASE";
    case api::FileFormat::PDF: return "PDF";
    case api::FileFormat::IMAGE_JPG: return "IMAGE_JPG";
    case api::FileFormat::IMAGE_PNG: return "IMAGE_PNG";
    case api::FileFormat::VIDEO_MP4: return "VIDEO_MP4";
    case api::FileFormat::VIDEO_MOV: return "VIDEO_MOV";
    case api::FileFormat::UNKNOWN: return "UNKNOWN";
    }
    Q_UNREACHABLE_RETURN(QString());
}

template <class Item> static QVariantMap toNode(const QString &kind, const Item &item, const QString &label) {
    return {{"kind", kind},
            {"path", item.path},
            {"name", item.name},
            {"label", label},
            {"format", formatName(item.format)}};
}

template <class Item> static QVariantMap toFile(const QString &kind, const Item &item, const QString &label) {
    QVariantMap node = toNode(kind, item, label);
    node["modified"] = item.version.modified;
    node["size"] = item.version.size;
    return node;
}

static QVariantMap toNode(const api::Folder &folder) {
    QVariantList children;
    QVariantMap node = toNode("folder", folder, folder.name);
    for (const api::Node &child : folder.children) {
        children.append(
            std::visit(Overloaded{
                           [](const api::Folder &item) { return toNode(item); },
                           [](const api::Page &item) {
                               return toFile("page", item, item.title.isEmpty() ? item.name : item.title);
                           },
                           [](const api::Diagram &item) { return toFile("diagram", item, item.name); },
                           [](const api::Base &item) { return toFile("base", item, item.name); },
                           [](const api::Attachment &item) { return toFile("attachment", item, item.name); },
                       },
                       child));
        if (folder.folderNote && children.last().toMap().value("path") == folder.folderNote->path)
            node["note"] = children.last();
    }
    node["children"] = children;
    return node;
}

static void indexFolders(const QVariantMap &folder, QVariantMap &folders) {
    folders.insert(folder.value("path").toString(), folder);
    for (const QVariant &child : folder.value("children").toList())
        if (child.toMap().value("kind") == "folder") indexFolders(child.toMap(), folders);
}

const QStringList WorkspaceStore::migrations{
    "CREATE TABLE response(path TEXT PRIMARY KEY, body BLOB NOT NULL,"
    " fetched_at TEXT NOT NULL DEFAULT CURRENT_TIMESTAMP)",
};

// SQLite CURRENT_TIMESTAMP text, which is UTC.
static QDateTime fromSqlite(const QString &timestamp) {
    return QDateTime::fromString(timestamp + "Z", "yyyy-MM-dd HH:mm:sst");
}

WorkspaceStore::WorkspaceStore(Database &db, HttpClient *http, QObject *parent)
    : QObject(parent), m_db(db), m_http(http) {
    const auto rows = m_db.query("SELECT body, fetched_at FROM response WHERE path = ?", {path});
    QString error;
    auto cached =
        rows && !rows->isEmpty() ? api::parse<api::Workspace>(rows->first()[0].toByteArray(), &error) : std::nullopt;
    if (!error.isEmpty()) qWarning().noquote() << "Workspace cache unreadable:" << error;
    if (cached) m_body = rows->first()[0].toByteArray();
    show(std::move(cached));
    if (m_workspace) setSync(SyncState::Cached, fromSqlite(rows->first()[1].toString()));
    m_changeDelay.setSingleShot(true);
    m_changeDelay.setInterval(300);
    connect(&m_changeDelay, &QTimer::timeout, this, &WorkspaceStore::refresh);
    m_reconnect.setSingleShot(true);
    connect(&m_reconnect, &QTimer::timeout, this, &WorkspaceStore::listen);
    refresh();
    listen();
}

void WorkspaceStore::listen() {
    if (!m_http) return;
    m_http->stream(
        eventsPath, this,
        [this](const ServerEvent &event) {
            if (event.type == "ready") {
                // Changes since the last fetch are unknown, so fetch again.
                m_reconnectMs = 1000;
                m_changeDelay.stop();
                refresh();
            } else if (event.type == "change" && !m_changeDelay.isActive()) {
                m_changeDelay.start();
            }
        },
        [this](const QString &error) {
            qWarning().noquote() << QString("Workspace events closed (%1), retrying in %2 ms")
                                        .arg(error.isEmpty() ? "by server" : error)
                                        .arg(m_reconnectMs);
            m_reconnect.start(m_reconnectMs);
            m_reconnectMs = std::min(m_reconnectMs * 2, maxReconnectMs);
        });
}

void WorkspaceStore::refresh() {
    if (!m_http) return;
    const quint64 generation = ++m_refreshGeneration;
    setSync(SyncState::Syncing, m_syncedAt);
    m_http->get(path, this, [this, generation](const HttpResponse &response) {
        if (generation != m_refreshGeneration) return; // Superseded by a newer refresh.
        QString error = response.error.isEmpty() ? QString("HTTP %1").arg(response.status) : response.error;
        auto workspace = response.ok() ? api::parse<api::Workspace>(response.body, &error) : std::nullopt;
        if (!workspace) {
            qWarning().noquote() << "Workspace refresh failed:" << error;
            setSync(m_workspace ? SyncState::Offline : SyncState::NotSynced, m_syncedAt);
            emit refreshFailed(error);
            return;
        }
        if (!m_db.exec("INSERT INTO response(path, body) VALUES(?, ?) ON CONFLICT(path)"
                       " DO UPDATE SET body = excluded.body, fetched_at = CURRENT_TIMESTAMP",
                       {path, response.body}))
            qWarning().noquote() << "Workspace cache write failed:" << m_db.lastError();
        if (response.body != m_body) {
            m_body = response.body;
            show(std::move(workspace));
        }
        setSync(SyncState::Synced, QDateTime::currentDateTimeUtc());
    });
}

void WorkspaceStore::show(std::optional<api::Workspace> workspace) {
    static const api::Folder empty;
    if (workspace) m_workspace = std::move(workspace);
    m_root = toNode(m_workspace ? m_workspace->root : empty);
    m_folders.clear();
    indexFolders(m_root, m_folders);
    emit changed();
}

void WorkspaceStore::setSync(SyncState state, const QDateTime &syncedAt) {
    m_syncState = state;
    m_syncedAt = syncedAt;
    qInfo().noquote() << "Workspace:" << QMetaEnum::fromType<SyncState>().valueToKey(int(state))
                      << syncedAt.toString(Qt::ISODate);
    emit syncChanged();
}
