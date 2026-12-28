#pragma once
#include "SceneLibrary.h"
#include "SceneState.h"
#include "SceneText.h"
#include <QtCore/QObject>
#include <algorithm>
#include <functional>
#include <optional>

namespace excalidraw {

// Makes a change durable before it shows; false refuses it.
using SaveScene = std::function<bool(const Scene &scene)>;
// Gives an edit its time and chance.
using DateEdit = std::function<SceneAction(const Edit &edit)>;
SceneAction dateNow(const Edit &edit);

// A text that is still being typed.
struct TextDraft {
    Q_GADGET
    QML_VALUE_TYPE(excalidrawTextDraft)
    Q_PROPERTY(excalidraw::Scene scene MEMBER scene)
    Q_PROPERTY(QRectF box MEMBER box)
public:
    // As writing it now would leave the scene.
    Scene scene;
    // Around the text or the shape it labels, before and after.
    QRectF box;
};

class SceneStore : public QObject {
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("A store needs a scene and a way to save it")
    Q_PROPERTY(excalidraw::Scene scene READ scene NOTIFY changed)
    Q_PROPERTY(bool hasSelection READ hasSelection NOTIFY changed)
    // Whether a point of the selected line is chosen.
    Q_PROPERTY(bool hasPoint READ hasPoint NOTIFY changed)
    // Without the width of strokes, in scene coordinates.
    Q_PROPERTY(QRectF selectionBounds READ selectionBounds NOTIFY changed)
    // Each style key of the selection, null where elements differ.
    Q_PROPERTY(QJsonObject selectionStyle READ selectionStyle NOTIFY changed)
    Q_PROPERTY(bool canGroup READ canGroup NOTIFY changed)
    Q_PROPERTY(bool canUngroup READ canUngroup NOTIFY changed)
    // Whether an image is selected alone, not yet being cropped.
    Q_PROPERTY(bool canCrop READ canCrop NOTIFY changed)
    // Whether a library takes the selection.
    Q_PROPERTY(bool canCollect READ canCollect NOTIFY changed)
    // Whether anything in the scene is locked.
    Q_PROPERTY(bool hasLocked READ hasLocked NOTIFY changed)
    Q_PROPERTY(int alignable READ alignable NOTIFY changed)
    // Whether the selection can take a link, and the one it has or empty.
    Q_PROPERTY(bool canLink READ canLink NOTIFY changed)
    Q_PROPERTY(QString selectionLink READ selectionLink NOTIFY changed)
    // As the file names it.
    Q_PROPERTY(QString canvasColor READ canvasColor NOTIFY changed)
    Q_PROPERTY(bool hasGrid READ hasGrid WRITE setGrid NOTIFY changed)
    Q_PROPERTY(bool canUndo READ canUndo NOTIFY changed)
    Q_PROPERTY(bool canRedo READ canRedo NOTIFY changed)
    // Whether an edit would be kept; false from a failed save until one succeeds.
    Q_PROPERTY(bool writable READ writable NOTIFY saveSettled)
public:
    SceneStore(Scene scene, SaveScene save, QObject *parent = nullptr, DateEdit date = dateNow)
        : QObject(parent), m_state{std::move(scene)}, m_save(std::move(save)), m_date(std::move(date)) {}
    const SceneState &state() const { return m_state; }
    const Scene &scene() const { return m_state.scene; }
    bool hasSelection() const { return !m_state.selection.empty(); }
    bool hasPoint() const { return m_state.point.has_value(); }
    QRectF selectionBounds() const { return m_state.selectionBounds(); }
    QJsonObject selectionStyle() const { return m_state.selectionStyle(); }
    bool canGroup() const { return m_state.canGroup(); }
    bool canUngroup() const { return m_state.canUngroup(); }
    bool canCrop() const { return m_state.image() && !m_state.cropping; }
    bool canCollect() const { return isCollectable(m_state.copied()); }
    bool hasLocked() const { return m_state.hasLocked(); }
    int alignable() const { return m_state.alignable(); }
    bool canLink() const { return m_state.linkable().has_value(); }
    QString selectionLink() const { return m_state.linkable().value_or(Element{}).link(); }
    QString canvasColor() const { return m_state.scene.canvasColor(); }
    bool hasGrid() const { return m_state.scene.grid().has_value(); }
    void setGrid(bool isOn) { dispatch(SetGrid{isOn}); }
    bool canUndo() const { return !m_state.undo.isEmpty(); }
    bool canRedo() const { return !m_state.redo.isEmpty(); }
    bool writable() const { return !m_unsaved; }
    // An edit that cannot be saved leaves state() as it was and waits for resave.
    void dispatch(const Edit &edit);
    // Saves the refused edits again.
    Q_INVOKABLE void resave();
    Q_INVOKABLE void addFreedraw(const QList<QPointF> &points, const QList<qreal> &pressures,
                                 const excalidraw::Style &style) {
        dispatch(AddFreedraw{points, pressures, style});
    }
    Q_INVOKABLE void addShape(excalidraw::Shape shape, QPointF from, QPointF to, const excalidraw::Style &style) {
        dispatch(AddShape{shape, from, to, style});
    }
    // The style is that of a new text.
    Q_INVOKABLE void write(const excalidraw::TextTarget &target, const QString &text, const excalidraw::Style &style);
    // Stores nothing.
    Q_INVOKABLE excalidraw::TextDraft draft(const excalidraw::TextTarget &target, const QString &text,
                                            const excalidraw::Style &style) const;
    // Whether it is in the scene and not deleted.
    Q_INVOKABLE bool contains(const QString &id) const {
        return std::any_of(m_state.scene.elements.begin(), m_state.scene.elements.end(),
                           [&](const Element &each) { return each.id() == id && !each.isDeleted(); });
    }
    Q_INVOKABLE excalidraw::TextTarget textAt(QPointF point, qreal radius) const {
        return excalidraw::textAt(m_state.scene, point, radius);
    }
    Q_INVOKABLE void erase(const QList<QPointF> &path, qreal radius, const QRectF &shown = {}) {
        dispatch(Erase{path, radius, shown});
    }
    Q_INVOKABLE void select(QPointF point, qreal radius) { dispatch(Select{point, radius}); }
    Q_INVOKABLE void toggleSelect(QPointF point, qreal radius) { dispatch(ToggleSelect{point, radius}); }
    Q_INVOKABLE void selectInside(const QList<QPointF> &loop) { dispatch(SelectInside{loop}); }
    Q_INVOKABLE void clearSelection() { dispatch(ClearSelection{}); }
    Q_INVOKABLE void moveSelection(qreal dx, qreal dy) { dispatch(MoveSelection{dx, dy}); }
    Q_INVOKABLE void resizeSelection(Qt::Corner anchor, qreal scaleX, qreal scaleY) {
        dispatch(ResizeSelection{anchor, scaleX, scaleY});
    }
    Q_INVOKABLE void setStyle(const QJsonObject &style) { dispatch(SetStyle{style}); }
    Q_INVOKABLE void deleteSelection() { dispatch(DeleteSelection{}); }
    Q_INVOKABLE void removePoint() { dispatch(RemovePoint{}); }
    Q_INVOKABLE void duplicateSelection() { dispatch(DuplicateSelection{}); }
    // What pasteScene can add later, also once the originals are gone.
    Q_INVOKABLE excalidraw::Scene copySelection() const { return {m_state.copied(), {}}; }
    Q_INVOKABLE void pasteScene(const excalidraw::Scene &copied, QPointF middle) {
        dispatch(Paste{copied.elements, middle});
    }
    Q_INVOKABLE void orderSelection(excalidraw::Order to) { dispatch(OrderSelection{to}); }
    Q_INVOKABLE void groupSelection() { dispatch(GroupSelection{}); }
    Q_INVOKABLE void ungroupSelection() { dispatch(UngroupSelection{}); }
    Q_INVOKABLE void lockSelection() { dispatch(LockSelection{}); }
    Q_INVOKABLE void unlockAll() { dispatch(UnlockAll{}); }
    Q_INVOKABLE void unlock(const QString &id) { dispatch(Unlock{id}); }
    Q_INVOKABLE void alignSelection(Qt::Orientation along, qreal at) { dispatch(AlignSelection{along, at}); }
    Q_INVOKABLE void distributeSelection(Qt::Orientation along) { dispatch(DistributeSelection{along}); }
    Q_INVOKABLE void flipSelection(Qt::Orientation along) { dispatch(FlipSelection{along}); }
    Q_INVOKABLE void undo() { dispatch(Undo{}); }
    Q_INVOKABLE void redo() { dispatch(Redo{}); }
    // size: of the picture, in pixels.
    Q_INVOKABLE void addImage(const QString &fileId, QPointF center, QSizeF size, int opacity = 100) {
        dispatch(AddImage{fileId, center, size, opacity});
    }
    // An empty one takes the link away.
    Q_INVOKABLE void setLink(const QString &link) { dispatch(SetLink{link}); }
    Q_INVOKABLE void setCanvasColor(const QString &color) { dispatch(SetCanvasColor{color}); }
    // What a colour of the file looks like.
    Q_INVOKABLE QColor colorOf(const QString &css) const { return toColor(css, Qt::transparent); }
    // Of the selected image; empty when it is not known.
    Q_INVOKABLE QSizeF originalSize(const excalidraw::Pictures &pictures) const;
    Q_INVOKABLE void startCrop(QSizeF original) { dispatch(StartCrop{original}); }
    // The library with the selection added; the caller keeps it.
    Q_INVOKABLE excalidraw::Library collectSelection(const excalidraw::Library &library) const;
signals:
    void changed();
    // A save failed, or succeeded after one that did.
    void saveSettled();
private:
    // Nothing for words that were deleted meanwhile and not changed.
    std::optional<Edit> writing(const TextTarget &target, const QString &text, const Style &style) const;
    void settle(SceneState next);
    SceneState m_state;
    SaveScene m_save;
    DateEdit m_date;
    // The state with every refused edit in it.
    std::optional<SceneState> m_unsaved;
};

} // namespace excalidraw
