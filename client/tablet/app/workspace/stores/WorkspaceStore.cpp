#include "WorkspaceStore.h"
#include "ApiModels.h"
#include "VaultMedia.h"
#include <QtCore/QDebug>
#include <QtCore/QMetaEnum>
#include <algorithm>

template <class... Visitors> struct Overloaded : Visitors... {
    using Visitors::operator()...;
};
template <class... Visitors> Overloaded(Visitors...) -> Overloaded<Visitors...>;

static QString formatName(api::FileFormat format) {
    switch (format) {
    case api::FileFormat::FOLDER: return "FOLDER";
    case api::FileFormat::MARKDOWN: return "MARKDOWN";
    case api::FileFormat::EXCALIDRAW: return "EXCALIDRAW";
    case api::FileFormat::EXCALIDRAW_LIBRARY: return "EXCALIDRAW_LIBRARY";
    case api::FileFormat::CANVAS: return "CANVAS";
    case api::FileFormat::BASE: return "BASE";
    case api::FileFormat::PDF: return "PDF";
    case api::FileFormat::EPUB: return "EPUB";
    case api::FileFormat::IMAGE_JPG: return "IMAGE_JPG";
    case api::FileFormat::IMAGE_PNG: return "IMAGE_PNG";
    case api::FileFormat::IMAGE_GIF: return "IMAGE_GIF";
    case api::FileFormat::IMAGE_WEBP: return "IMAGE_WEBP";
    case api::FileFormat::IMAGE_SVG: return "IMAGE_SVG";
    case api::FileFormat::VIDEO_MP4: return "VIDEO_MP4";
    case api::FileFormat::VIDEO_MOV: return "VIDEO_MOV";
    case api::FileFormat::VIDEO_WEBM: return "VIDEO_WEBM";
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
    node["id"] = item.version.id;
    node["modified"] = item.version.modified;
    node["size"] = item.version.size;
    if (node["format"].toString().startsWith("IMAGE_")) node["picture"] = VaultMedia::urlOf(node);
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

// Folders and files by path.
static void index(const QVariantMap &folder, QVariantMap &folders, QVariantMap &files) {
    folders.insert(folder.value("path").toString(), folder);
    for (const QVariant &child : folder.value("children").toList()) {
        const QVariantMap node = child.toMap();
        if (node.value("kind") == "folder") index(node, folders, files);
        else files.insert(node.value("path").toString(), node);
    }
}

static void indexLinks(const api::Folder &folder, QVariantMap &links, QVariantMap &outgoing,
                       QMap<QString, QVariantMap> &backlinks) {
    for (const api::Node &child : folder.children) {
        if (const auto *page = std::get_if<api::Page>(&child)) {
            QVariantMap targets;
            QStringList linked;
            for (const api::Link &link : page->links) {
                const QString target = link.target.value_or(QString());
                targets.insert(link.raw, target);
                if (!target.isEmpty() && target != page->path) {
                    QVariant &mentions = backlinks[target][page->path];
                    mentions = mentions.toList() << QVariantMap{{"start", link.start}, {"end", link.end}};
                    if (link.kind == api::LinkKind::LINK && !linked.contains(target)) linked.append(target);
                }
            }
            links.insert(page->path, targets);
            outgoing.insert(page->path, linked);
        } else if (const auto *diagram = std::get_if<api::Diagram>(&child)) {
            QVariantMap targets;
            for (const api::Link &link : diagram->links)
                targets.insert(link.raw, link.target.value_or(QString()));
            links.insert(diagram->path, targets);
        } else if (const auto *subfolder = std::get_if<api::Folder>(&child)) {
            indexLinks(*subfolder, links, outgoing, backlinks);
        }
    }
}

static QVariantMap toWorkspace(const api::Workspace &workspace) {
    const QVariantMap root = toNode(workspace.root);
    QVariantMap folders, files, links, outgoing, backlinks;
    QMap<QString, QVariantMap> inbound;
    index(root, folders, files);
    indexLinks(workspace.root, links, outgoing, inbound);
    for (auto [target, sources] : inbound.asKeyValueRange())
        backlinks.insert(target, sources);
    return {{"name", workspace.name}, {"root", root},         {"folders", folders},    {"files", files},
            {"links", links},         {"outgoing", outgoing}, {"backlinks", backlinks}};
}

WorkspaceStore::WorkspaceStore(QueryClient &client, QObject *parent) : QObject(parent), m_client(client) {
    client.define("workspace", {[](const QStringList &) { return QString("v1/workspace"); },
                                [](const QByteArray &body, QString *error) {
                                    const auto workspace = api::parse<api::Workspace>(body, error);
                                    return workspace ? QVariant(toWorkspace(*workspace)) : QVariant();
                                }});
    m_query.setClient(&client);
    connect(&m_query, &Query::dataChanged, this, &WorkspaceStore::listed);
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

QVariantMap WorkspaceStore::linkTarget(const QString &host, const QString &raw) const {
    return file(workspace().value("links").toMap().value(host).toMap().value(raw).toString());
}

QVariantList WorkspaceStore::backlinks(const QString &path) const {
    QVariantList nodes;
    const QVariantMap sources = workspace().value("backlinks").toMap().value(path).toMap();
    for (auto [source, mentions] : sources.asKeyValueRange()) {
        QVariantMap node = file(source);
        node.insert("mentions", mentions);
        nodes.append(node);
    }
    std::stable_sort(nodes.begin(), nodes.end(), [](const QVariant &a, const QVariant &b) {
        return a.toMap().value("name").toString().compare(b.toMap().value("name").toString(), Qt::CaseInsensitive) < 0;
    });
    return nodes;
}

QVariantList WorkspaceStore::images() const {
    // A wikilink ends or changes at these.
    const auto breaksLink = [](QChar each) {
        return QStringView(u"[]|#^").contains(each) || each.category() == QChar::Other_Control;
    };
    QVariantList images;
    const QVariantMap files = workspace().value("files").toMap();
    for (const auto &[path, file] : files.asKeyValueRange())
        if (file.toMap().contains("picture") && std::none_of(path.begin(), path.end(), breaksLink)) images << file;
    const auto modified = [](const QVariant &file) { return file.toMap().value("modified").toLongLong(); };
    std::stable_sort(images.begin(), images.end(),
                     [&](const QVariant &a, const QVariant &b) { return modified(a) > modified(b); });
    return images;
}

QVariantMap WorkspaceStore::file(const QString &path) const {
    return workspace().value("files").toMap().value(path).toMap();
}

QSet<QString> WorkspaceStore::fileIds() const {
    QSet<QString> ids;
    for (const QVariant &file : workspace().value("files").toMap())
        ids.insert(file.toMap().value("id").toString());
    return ids;
}

QHash<QString, QString> WorkspaceStore::filePaths() const {
    QHash<QString, QString> paths;
    const QVariantMap files = workspace().value("files").toMap();
    for (const auto &[path, file] : files.asKeyValueRange())
        paths.insert(file.toMap().value("id").toString(), path);
    return paths;
}

QVariantList WorkspaceStore::outgoing(const QString &path) const {
    QVariantList nodes;
    for (const QString &target : workspace().value("outgoing").toMap().value(path).toStringList())
        nodes.append(file(target));
    return nodes;
}

QVariantMap WorkspaceStore::workspace() const {
    static const QVariantMap empty = toWorkspace({});
    const QVariant data = m_query.data();
    return data.isValid() ? data.toMap() : empty;
}
