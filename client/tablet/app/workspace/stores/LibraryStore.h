#pragma once
#include "QueryClient.h"
#include "SceneLibrary.h"
#include <QtCore/QObject>
#include <QtQml/qqmlregistration.h>
#include <map>
#include <memory>
#include <optional>

class WorkspaceStore;

// Shows the vault's libraries as one and saves its edits.
class LibraryStore : public QObject {
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("Created in main.cpp")
    // An excalidrawLibrary with every edit; null until a file is read or none is listed.
    Q_PROPERTY(QVariant library READ library NOTIFY libraryChanged)
public:
    LibraryStore(HttpClient *http, QueryClient &client, const WorkspaceStore &workspace, int retryDelayMs = 1000,
                 QObject *parent = nullptr);
    QVariant library() const;
    // Takes an edited library; the first file gets new items, made when there is none.
    Q_INVOKABLE void save(const excalidraw::Library &library);
    // Sends failed saves again, as once core is reachable.
    Q_INVOKABLE void resume();
signals:
    void libraryChanged();
    // An edit is not saved, but kept until closing.
    void failed(const QString &error);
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
        std::unique_ptr<Query> query;
        std::optional<Version> live;
        std::optional<Edit> edit;
        const excalidraw::Library &shown() const { return edit ? edit->mine : live->library; }
    };
    static std::optional<Version> parse(const QByteArray &body, QString *error);
    // IDs of the files read, the plugin's local one first.
    QStringList readable() const;
    QList<excalidraw::Library> shown() const;
    void follow();
    void take(const QString &fileId);
    void send(const QString &fileId);
    void receive(const QString &fileId, const excalidraw::Library &sent, const HttpResponse &response);
    HttpClient *m_http;
    QueryClient &m_client;
    const WorkspaceStore &m_workspace;
    int m_retryDelayMs;
    // By file ID, so edits follow renames; a new file goes by its path until listed.
    std::map<QString, File> m_files;
};
