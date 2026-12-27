#pragma once
#include "ApiModels.h"
#include "QueryClient.h"
#include <QtCore/QObject>
#include <QtCore/QVariantMap>
#include <QtQml/qqmlregistration.h>
#include <map>
#include <memory>
#include <variant>

// Sends edited scenes to core and keeps each until it is saved or discarded.
class DrawingStore : public QObject {
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("Created in main.cpp")
    // By path: {state, hash, scene, error, theirs: {hash, scene}}; a path not listed is Idle.
    // hash: the version edited, else the one saved. scene: set while the {"drawing", path} query lacks it; show it
    // instead. theirs: core's version while Stale.
    Q_PROPERTY(QVariantMap saves READ saves NOTIFY savesChanged)
public:
    // Refused: core will not take the scene. Failed: core may have it, so saving it again repeats the request.
    enum class State { Idle, Saving, Saved, Stale, Refused, Failed };
    Q_ENUM(State)
    DrawingStore(HttpClient *http, QueryClient &client, QObject *parent = nullptr);
    QVariantMap saves() const;
    // Saves a scene edited from version baseHash; the last call wins. To replace theirs, pass its hash.
    Q_INVOKABLE void save(const QString &path, const QString &baseHash, const QString &scene);
    // Drops the unsaved scene; a request already sent may still be saved.
    Q_INVOKABLE void discard(const QString &path);
signals:
    void savesChanged();
private:
    struct Sending {};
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
        api::DrawingSave request; // Repeated as it is until core answers.
        std::variant<Sending, Stale, Refused, Failed> state;
    };
    struct Saved {
        api::DrawingScene drawing;
        std::unique_ptr<Query> fetching; // Set until the query has the drawing.
    };
    static QVariantMap describe(const Draft &draft);
    static QVariantMap describe(const Saved &saved);
    Draft *draft(const QString &path);
    void send(const QString &path);
    void receive(const QString &path, const HttpResponse &response);
    void accept(const QString &path, const api::DrawingScene &live);
    void release(const QString &path);
    HttpClient *m_http;
    QueryClient &m_client;
    std::map<QString, std::variant<Draft, Saved>> m_saves;
};
