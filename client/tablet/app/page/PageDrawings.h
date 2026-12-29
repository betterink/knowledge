#pragma once
#include "DrawingStore.h"
#include "QueryClient.h"
#include "SceneStore.h"
#include "WorkspaceStore.h"
#include <QtCore/QObject>
#include <QtCore/QRectF>
#include <QtCore/QVariantMap>
#include <QtQml/qqmlregistration.h>
#include <memory>
#include <variant>

// One drawing for all its embeds: the unsaved scene, else core's.
class PageDrawing : public QObject {
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("Kept by PageDrawings")
    // The file's path now; follows renames.
    Q_PROPERTY(QString path READ path NOTIFY changed)
    Q_PROPERTY(Status status READ status NOTIFY changed)
    Q_PROPERTY(excalidraw::Scene scene READ scene NOTIFY changed)
    // Edits the scene; replaced when another program changes it.
    Q_PROPERTY(excalidraw::SceneStore *store READ store NOTIFY changed)
    // The picture of each image and PDF page that the vault has, by file ID; see VaultMedia.
    Q_PROPERTY(QVariantMap images READ images NOTIFY changed)
    // The vault path of each image, by file ID.
    Q_PROPERTY(QVariantMap files READ files NOTIFY changed)
    // What embeds show, in scene coordinates; edits only grow it until refit().
    Q_PROPERTY(QRectF extent READ extent NOTIFY changed)
    // How the last save that core answered went; never Saving.
    Q_PROPERTY(DrawingStore::State saved READ saved NOTIFY changed)
    // Why that save was refused or failed.
    Q_PROPERTY(QString saveError READ saveError NOTIFY changed)
public:
    // Missing: no file, or no scene in it that can be read. Empty: a scene with nothing to see.
    enum class Status { Loading, Failed, Refused, Missing, Empty, Shown };
    Q_ENUM(Status)
    PageDrawing(QueryClient *client, DrawingStore *saves, const WorkspaceStore *workspace, const QString &path,
                QObject *parent);
    QString path() const { return m_path; }
    Status status() const;
    excalidraw::Scene scene() const;
    excalidraw::SceneStore *store() const;
    QVariantMap images() const;
    QVariantMap files() const;
    QRectF extent() const;
    DrawingStore::State saved() const { return m_answer["state"].value<DrawingStore::State>(); }
    QString saveError() const { return m_answer["error"].toString(); }
    // Sends the unsaved scene again, over theirs while Stale.
    Q_INVOKABLE void keepMine();
    // Adds an image of this file; see WorkspaceStore and SceneStore.
    Q_INVOKABLE void addImage(const QVariantMap &file, const QPointF &center, const QSizeF &size, int opacity = 100);
    // Shows the scene without the room that edits left around it.
    void refit();
    // Drops the unsaved scene for core's.
    Q_INVOKABLE void takeTheirs() { m_saves->discard(m_path); }
signals:
    void changed();
    // The store is about to go, with none to follow.
    void lost();
private:
    struct Shown {
        QString hash; // The version the next edit starts from.
        QString json; // The scene as last read or sent.
        // The path of each image by file ID, with those that an undo may show again.
        QVariantMap images;
        std::unique_ptr<excalidraw::SceneStore> store;
        QRectF extent;
    };
    void read();
    // For an image that the drawing lacks; empty when unknown.
    QString pathOf(const excalidraw::Element &image) const;
    Shown show(const QVariantMap &drawing, const excalidraw::Scene &scene);
    DrawingStore *m_saves;
    const WorkspaceStore *m_workspace;
    QString m_path;
    Query m_query;
    // As the query last had them; saves do not change them.
    QVariantMap m_pdfPages;
    // The DrawingStore entry now, and as core last answered.
    QVariantMap m_save, m_answer;
    // Files of images in scenes shown before, which a paste may show again.
    QVariantMap m_olderImages;
    // The scene, or why there is none.
    std::variant<Status, Shown> m_state = Status::Loading;
};

// Each embedded drawing, kept while its blocks scroll away and pages close.
class PageDrawings : public QObject {
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(QueryClient *client MEMBER m_client REQUIRED)
    Q_PROPERTY(DrawingStore *saves MEMBER m_saves REQUIRED)
    Q_PROPERTY(WorkspaceStore *workspace MEMBER m_workspace REQUIRED)
    // How the writer sized each embed, by page path and block ID, until the app closes.
    Q_PROPERTY(QVariantMap views READ views NOTIFY viewsChanged)
public:
    explicit PageDrawings(QObject *parent = nullptr) : QObject(parent) {}
    // An empty path gives a drawing that never loads.
    Q_INVOKABLE PageDrawing *at(const QString &path);
    // Fits the drawing's embeds, dropping zooms that only edits held.
    Q_INVOKABLE void refit(PageDrawing *drawing);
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
    WorkspaceStore *m_workspace = nullptr;
    QVariantMap m_views;
};
