#pragma once
#include "ApiModels.h"
#include "QueryClient.h"
#include "SceneLibrary.h"
#include <QtCore/QObject>
#include <QtQml/qqmlregistration.h>
#include <map>
#include <memory>
#include <optional>

class WorkspaceStore;

// Shows the vault's libraries as one and keeps unsaved edits.
class LibraryStore : public QObject {
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("Created in main.cpp")
    // An excalidrawLibrary with every edit; null until a file is read or none is listed.
    Q_PROPERTY(QVariant library READ library NOTIFY libraryChanged)
    // The picture of each image, by file ID; see VaultMedia.
    Q_PROPERTY(QVariantMap images READ images NOTIFY libraryChanged)
public:
    LibraryStore(HttpClient *http, QueryClient &client, Database &db, const WorkspaceStore &workspace,
                 int retryDelayMs = 1000, QObject *parent = nullptr);
    QVariant library() const;
    QVariantMap images() const;
    // Takes an edited library; the first file gets new items, made when there is none.
    Q_INVOKABLE void save(const excalidraw::Library &library, const QVariantMap &imagePaths = {});
    // Sends failed saves again, as once core is reachable.
    Q_INVOKABLE void resume();
signals:
    void libraryChanged();
    // An edit is not saved, but kept.
    void failed(const QString &error);
    // A new item's image is no file of the vault.
    void refused();
private:
    struct Version {
        QString hash; // Empty while core has no file.
        excalidraw::Library library;
    };
    // What core is not known to have.
    struct Edit {
        excalidraw::Library base, mine;
        bool sending = false;
        int failures = 0;
    };
    struct File {
        std::unique_ptr<Query> query; // Unset until the file is listed.
        std::optional<Version> live;
        std::optional<Edit> edit;
        const excalidraw::Library &shown() const { return edit ? edit->mine : live->library; }
    };
    static std::optional<Version> parse(const QByteArray &body, QString *error);
    static api::LibrarySave requestFor(const File &file);
    // Takes the edits kept by an earlier run.
    void restore();
    void keep(const QString &fileId);
    void forget(const QString &fileId);
    // IDs of the files read, the plugin's local one first.
    QStringList readable() const;
    QList<excalidraw::Library> shown() const;
    // A cached listing may be older than a kept edit, so it drops none.
    void follow(bool isCached = false);
    void take(const QString &fileId);
    void send(const QString &fileId);
    void receive(const QString &fileId, const excalidraw::Library &sent, const HttpResponse &response);
    HttpClient *m_http;
    QueryClient &m_client;
    Database &m_db;
    const WorkspaceStore &m_workspace;
    int m_retryDelayMs;
    // By file ID, so edits follow renames; a new file goes by its path until listed.
    std::map<QString, File> m_files;
};
