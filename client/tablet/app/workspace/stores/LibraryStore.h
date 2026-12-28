#pragma once
#include "QueryClient.h"
#include "SceneLibrary.h"
#include <QtCore/QObject>
#include <QtQml/qqmlregistration.h>
#include <map>
#include <memory>
#include <optional>

class WorkspaceStore;

// Shows the vault's Excalidraw libraries as one.
class LibraryStore : public QObject {
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("Created in main.cpp")
    // An excalidrawLibrary; null without a readable file.
    Q_PROPERTY(QVariant library READ library NOTIFY libraryChanged)
public:
    LibraryStore(QueryClient &client, const WorkspaceStore &workspace, QObject *parent = nullptr);
    QVariant library() const;
signals:
    void libraryChanged();
private:
    struct Version {
        QString hash;
        excalidraw::Library library;
    };
    struct File {
        std::unique_ptr<Query> query;
        std::optional<Version> live;
    };
    // IDs of the files read, the plugin's local one first.
    QStringList readable() const;
    void follow(const WorkspaceStore &workspace);
    void take(const QString &fileId);
    QueryClient &m_client;
    // By file ID.
    std::map<QString, File> m_files;
};
