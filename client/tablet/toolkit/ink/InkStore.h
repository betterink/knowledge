#pragma once
#include "InkState.h"
#include <QtCore/QJsonArray>
#include <QtCore/QObject>
#include <QtCore/QVariantList>
#include <QtCore/QVariantMap>
#include <QtQml/qqmlregistration.h>
#include <functional>
#include <optional>

// Anchors as QML sees them; legacy, null and malformed parse as none.
std::optional<Anchor> toAnchor(const QJsonObject &json);
QJsonObject toJson(const Anchor &anchor);

// Makes a change durable before it shows; false refuses it.
using SaveInk = std::function<bool(const InkState &from, const InkState &to)>;

class InkStore : public QObject {
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(QVariantList strokes READ strokes NOTIFY changed)
    Q_PROPERTY(int strokeCount READ strokeCount NOTIFY changed)
    Q_PROPERTY(QVariant originMs READ originMs NOTIFY changed)
    // {id, revision, phase, retryable}, with reason or refusal when the phase has one.
    Q_PROPERTY(QVariantList groups READ groups NOTIFY changed)
    // {groupId, start, end, placedOn, phase}, with reason or refusal when the phase has one.
    Q_PROPERTY(QVariantList strikes READ strikes NOTIFY changed)
    // As strikes, with the destination of a move.
    Q_PROPERTY(QVariantList blockEdits READ blockEdits NOTIFY changed)
    // {id, state, placedOn, contributors, proposals}, with proposalId while applying and reason once outdated.
    Q_PROPERTY(QVariantList edits READ edits NOTIFY changed)
    Q_PROPERTY(bool canUndo READ canUndo NOTIFY changed)
    Q_PROPERTY(bool canRedo READ canRedo NOTIFY changed)
    // Whether new ink would be kept; false from a failed save until one succeeds.
    Q_PROPERTY(bool writable READ writable NOTIFY saveSettled)
public:
    // Ink in memory only.
    explicit InkStore(QObject *parent = nullptr)
        : InkStore({}, [](const InkState &, const InkState &) { return true; }, parent) {}
    // Continues from saved ink; without a save every change is refused.
    InkStore(InkState ink, SaveInk save, QObject *parent = nullptr)
        : QObject(parent), m_ink(std::move(ink)), m_save(std::move(save)) {}
    const InkState &state() const { return m_ink; }
    int strokeCount() const { return int(m_ink.strokes.size()); }
    // A change that cannot be saved leaves state() as it was and waits for resave.
    void dispatch(const InkAction &action) { dispatch(std::vector{action}); }
    // Saves and shows several actions as one change.
    void dispatch(const std::vector<InkAction> &actions);
    bool writable() const { return m_save && !unsaved(); }
    bool unsaved() const { return m_unsaved.has_value(); }
    // Saves the refused changes again.
    Q_INVOKABLE void resave();
    // Forgets ink whose file is gone.
    void clear();
    QVariantList strokes() const;
    QVariantList groups() const;
    QVariantList strikes() const;
    QVariantList blockEdits() const;
    QVariantList edits() const;
    QVariant originMs() const { return m_originMs ? QVariant(*m_originMs) : QVariant(); }
    bool canUndo() const { return !m_ink.history.undo.empty(); }
    bool canRedo() const { return !m_ink.history.redo.empty(); }
    // Revisions of ink, undo steps, strikes, block and open edits.
    Q_INVOKABLE QStringList outstanding() const;
    Q_INVOKABLE void startClock(qint64 ms);
    Q_INVOKABLE void draw(const QJsonObject &capture, const QString &groupId, bool localOnly = false);
    // Adds built strokes with one save.
    void drawMany(const std::vector<InkStroke> &strokes, bool localOnly) {
        dispatch(DrawMany{strokes, localOnly, m_originMs});
    }
    Q_INVOKABLE void erase(const QStringList &strokeIds);
    Q_INVOKABLE void undo() { dispatch(Undo{}); }
    Q_INVOKABLE void redo() { dispatch(Redo{}); }
    // Adds {groupId, start, end, placedOn} strikes as it removes others.
    Q_INVOKABLE void restrike(const QStringList &removed, const QJsonArray &added);
    Q_INVOKABLE void rebase(const QString &from, const QString &to, const QJsonArray &splices,
                            const QStringList &applied);
    // Ends applied strikes and block edits whose revision leads nowhere.
    Q_INVOKABLE void strand(const QString &from) { dispatch(Strand{from}); }
    Q_INVOKABLE void apply(const QString &editId, const QString &proposalId) {
        dispatch(Apply{{editId}, {proposalId}});
    }
    // Applies several edits in one request: proposal IDs by edit ID.
    Q_INVOKABLE void applyAll(const QVariantMap &proposals);
    Q_INVOKABLE void dismiss(const QString &editId) { dispatch(Dismiss{{editId}}); }
    Q_INVOKABLE void retry(const QString &groupId, int revision) {
        dispatch(Retry{{QUuid::fromString(groupId)}, revision});
    }
signals:
    void changed();
    // A save failed, or succeeded after one that did.
    void saveSettled();
private:
    void settle(InkState next);
    InkState m_ink;
    SaveInk m_save;
    // This launch's clock origin, saved with the strokes drawn.
    std::optional<qint64> m_originMs;
    // The ink with every refused change in it.
    std::optional<InkState> m_unsaved;
};
