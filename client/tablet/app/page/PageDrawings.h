#pragma once
#include "DrawingStore.h"
#include "QueryClient.h"
#include "Scene.h"
#include <QtCore/QHash>
#include <QtCore/QObject>
#include <QtCore/QRectF>
#include <QtCore/QVariantMap>
#include <QtQml/qqmlregistration.h>
#include <variant>

// One drawing as every embed of it shows it: the writer's unsaved scene, else core's.
class PageDrawing : public QObject {
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("Kept by PageDrawings")
    Q_PROPERTY(Status status READ status NOTIFY changed)
    Q_PROPERTY(excalidraw::Scene scene READ scene NOTIFY changed)
    // What an embed shows of the scene, in scene coordinates; null without one or when Empty.
    Q_PROPERTY(QRectF extent READ extent NOTIFY changed)
public:
    // Missing: no file, or no scene in it that can be read. Empty: a scene with nothing to see.
    enum class Status { Loading, Failed, Refused, Missing, Empty, Shown };
    Q_ENUM(Status)
    PageDrawing(QueryClient *client, DrawingStore *saves, const QString &path, QObject *parent);
    Status status() const;
    excalidraw::Scene scene() const;
    QRectF extent() const;
signals:
    void changed();
private:
    struct Shown {
        QString json; // What scene was read from.
        excalidraw::Scene scene;
        QRectF extent;
    };
    void read();
    DrawingStore *m_saves;
    QString m_path;
    Query m_query;
    // The scene, or why there is none.
    std::variant<Status, Shown> m_state = Status::Loading;
};

// Each embedded drawing by path, kept while its blocks scroll away and pages close.
class PageDrawings : public QObject {
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(QueryClient *client MEMBER m_client REQUIRED)
    Q_PROPERTY(DrawingStore *saves MEMBER m_saves REQUIRED)
    // How the writer sized each embed, by page path and block ID, until the app closes.
    Q_PROPERTY(QVariantMap views READ views NOTIFY viewsChanged)
public:
    explicit PageDrawings(QObject *parent = nullptr) : QObject(parent) {}
    // An empty path gives a drawing that never loads.
    Q_INVOKABLE PageDrawing *at(const QString &path);
    QVariantMap views() const { return m_views; }
    Q_INVOKABLE void setView(const QString &embed, const QVariantMap &view) {
        m_views[embed] = view;
        emit viewsChanged();
    }
signals:
    void viewsChanged();
private:
    QueryClient *m_client = nullptr;
    DrawingStore *m_saves = nullptr;
    QHash<QString, PageDrawing *> m_drawings;
    QVariantMap m_views;
};
