#pragma once
#include "ApiModels.h"
#include "QueryClient.h"
#include <QtCore/QObject>
#include <QtCore/QVariantMap>
#include <QtQml/qqmlregistration.h>
#include <map>
#include <memory>
#include <optional>
#include <variant>

// Sends edited scenes to core and keeps each, across restarts, until it is saved or discarded.
class DrawingStore : public QObject {
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("Created in main.cpp")
    // By path: {state, hash, scene, error, theirs: {hash, scene}}; a path not listed is Idle.
    // hash: the version edited, else the one saved. scene: set while the {"drawing", path} query lacks it; show it
    // instead. theirs: core's version while Stale.
    Q_PROPERTY(QVariantMap saves READ saves NOTIFY savesChanged)
public:
    // Refused: core will not take the scene. Failed: core may have it; resume sends it again.
    enum class State { Idle, Saving, Saved, Stale, Refused, Failed };
    Q_ENUM(State)
    DrawingStore(HttpClient *http, QueryClient &client, Database &db, int retryDelayMs = 1000,
                 QObject *parent = nullptr);
    QVariantMap saves() const;
    // Saves a scene edited from version baseHash; the last call wins. To replace theirs, pass its hash.
    Q_INVOKABLE void save(const QString &path, const QString &baseHash, const QString &scene);
    // Drops the unsaved scene; a request already sent may still be saved.
    Q_INVOKABLE void discard(const QString &path);
    // Sends failed saves again, as once core is reachable.
    void resume();
signals:
    void savesChanged();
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
        QString base;                 // The version the writer edited.
        api::DrawingSave request;     // Repeated as it is until core answers.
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
    Draft *draft(const QString &path);
    void keep(const QString &path, Draft draft);
    void forget(const QString &path);
    void send(const QString &path);
    void receive(const QString &path, const HttpResponse &response);
    // After an answer that left something unsaved.
    void proceed(const QString &path, const HttpResponse &response, const std::optional<api::DrawingScene> &live,
                 const QString &error);
    void accept(const QString &path, const api::DrawingScene &live);
    void release(const QString &path);
    HttpClient *m_http;
    QueryClient &m_client;
    Database &m_db;
    int m_retryDelayMs;
    std::map<QString, std::variant<Draft, Saved>> m_saves;
};
