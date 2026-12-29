#pragma once
#include "ApiModels.h"
#include "QueryClient.h"
#include <QtCore/QHash>
#include <QtCore/QObject>
#include <QtCore/QSet>
#include <QtCore/QVariantMap>
#include <QtQml/qqmlregistration.h>
#include <map>
#include <memory>
#include <optional>
#include <variant>

class WorkspaceStore;

// Sends edited scenes to core and keeps each, across restarts, until it is saved or discarded.
// Drafts are saved under core's ID for the file, so they follow renames.
class DrawingStore : public QObject {
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("Created in main.cpp")
    // By path: {state, hash, scene, images, error, theirs: {hash, scene, images}}; a path not listed is Idle.
    // hash: the version to edit from. scene and images: set while the {"drawing", path} query lacks them; show them
    // instead. theirs: core's version while Stale.
    Q_PROPERTY(QVariantMap saves READ saves NOTIFY savesChanged)
    // Files gone from the vault with a scene still unsaved: {id, path, error}. id: core's for the
    // file. path: its last. error: why restore() failed; those come last.
    Q_PROPERTY(QVariantList deleted READ deleted NOTIFY savesChanged)
public:
    // Refused: core will not take the scene. Failed: core may have it; resume sends it again.
    enum class State { Idle, Saving, Saved, Stale, Refused, Failed };
    Q_ENUM(State)
    DrawingStore(HttpClient *http, QueryClient &client, Database &db, const WorkspaceStore &workspace,
                 int retryDelayMs = 1000, QObject *parent = nullptr);
    QVariantMap saves() const;
    QVariantList deleted() const;
    // Saves a scene of a file the workspace lists, edited from version baseHash; the last call wins. To replace theirs,
    // pass its hash. images: the vault path of every image known, by file ID; core lists those the scene shows.
    Q_INVOKABLE void save(const QString &path, const QString &baseHash, const QString &scene,
                          const QVariantMap &images = {});
    // Drops the unsaved scene; a request already sent may still be saved.
    Q_INVOKABLE void discard(const QString &path);
    // Creates a deleted file again from its unsaved scene, beside any file now at its path.
    Q_INVOKABLE void restore(const QString &fileId);
    // Drops the unsaved scene of a deleted file.
    Q_INVOKABLE void drop(const QString &fileId);
    // Sends failed saves again, as once core is reachable.
    void resume();
signals:
    void savesChanged();
    // Files were renamed: each old path and its new one. Comes before savesChanged.
    void moved(const QHash<QString, QString> &paths);
private:
    struct Sending {
        int failures = 0;
        int conflicts = 0;
    };
    struct Stale {
        api::DrawingScene theirs;
    };
    struct Refused {
        QString error;
    };
    struct Failed {
        QString error;
    };
    // A scene core is not known to have.
    struct Draft {
        // Repeated until core answers, with each image's current path; without a baseHash, it creates the file.
        // Its entries are those last seen, which a deleted file no longer lists.
        api::DrawingSave request;
        std::optional<QString> newer; // A later scene, sent after the request.
        std::variant<Sending, Stale, Refused, Failed> state;
        const QString &scene() const { return newer ? *newer : request.scene; }
    };
    struct Saved {
        api::DrawingScene drawing;
        std::unique_ptr<Query> fetching; // Set until the query has the drawing.
    };
    static QVariantMap describe(const Draft &draft);
    static QVariantMap describe(const Saved &saved);
    // Whether another drawing was restored, or is being restored, at this path.
    bool claimed(const QString &path, const QString &fileId) const;
    // Whether a restored drawing needs another path.
    bool taken(const QString &path, const QString &fileId) const;
    // The file's current path, or its last; empty when unknown or another file's now.
    QString pathOf(const QString &fileId) const;
    // Where the file last listed at this path is now; the same path when unknown.
    QString currentPath(const QString &path) const;
    // Takes the workspace's paths; unsaved scenes of moved files are sent again.
    void follow(const WorkspaceStore &workspace);
    Draft *draft(const QString &fileId);
    void keep(const QString &fileId, Draft draft);
    void keepPath(const QString &fileId);
    void forget(const QString &fileId);
    void send(const QString &fileId);
    void receive(const QString &fileId, const HttpResponse &response);
    // After an answer that left something unsaved.
    void proceed(const QString &fileId, const HttpResponse &response, const std::optional<api::DrawingScene> &live,
                 const QString &error);
    void accept(const QString &fileId, const api::DrawingScene &live);
    void release(const QString &fileId);
    HttpClient *m_http;
    QueryClient &m_client;
    Database &m_db;
    int m_retryDelayMs;
    // The file last listed at each path, and each file's last path.
    QHash<QString, QString> m_ids, m_paths;
    // The files listed now; unset before the first listing.
    std::optional<QSet<QString>> m_listed;
    // By file ID.
    std::map<QString, std::variant<Draft, Saved>> m_saves;
};
