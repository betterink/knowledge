#include "WorkspaceStore.h"
#include "ApiModels.h"
#include <QtCore/QDebug>
#include <QtCore/QMetaEnum>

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

static QVariantMap toWorkspace(const api::Workspace &workspace) {
    const QVariantMap root = toNode(workspace.root);
    QVariantMap folders;
    indexFolders(root, folders);
    return {{"name", workspace.name}, {"root", root}, {"folders", folders}};
}

WorkspaceStore::WorkspaceStore(QueryClient &client, QObject *parent) : QObject(parent), m_client(client) {
    client.define("workspace", {[](const QStringList &) { return QString("v1/workspace"); },
                                [](const QByteArray &body, QString *error) {
                                    const auto workspace = api::parse<api::Workspace>(body, error);
                                    return workspace ? QVariant(toWorkspace(*workspace)) : QVariant();
                                }});
    m_query.setClient(&client);
    connect(&m_query, &Query::dataChanged, this, &WorkspaceStore::changed);
    connect(&m_query, &Query::stateChanged, this, [this] {
        qInfo().noquote() << "Workspace:" << QMetaEnum::fromType<SyncState>().valueToKey(int(syncState()))
                          << syncedAt().toString(Qt::ISODate);
        emit syncChanged();
    });
    connect(&m_query, &Query::failed, this, &WorkspaceStore::refreshFailed);
    m_query.setKey({"workspace"});
}

WorkspaceStore::SyncState WorkspaceStore::syncState() const {
    if (m_query.fetchStatus() == Query::FetchStatus::Fetching) return SyncState::Syncing;
    if (!m_query.data().isValid()) return SyncState::NotSynced;
    if (m_query.status() == Query::Status::Error) return SyncState::Offline;
    return m_query.fetchStatus() == Query::FetchStatus::Paused ? SyncState::Cached : SyncState::Synced;
}

void WorkspaceStore::refresh() { m_client.invalidate({"workspace"}); }

QVariantMap WorkspaceStore::workspace() const {
    static const QVariantMap empty = toWorkspace({});
    const QVariant data = m_query.data();
    return data.isValid() ? data.toMap() : empty;
}
