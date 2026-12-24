#pragma once
#include "InkState.h"
#include <QtCore/QJsonArray>
#include <QtCore/QObject>
#include <QtCore/QVariantList>
#include <QtQml/qqmlregistration.h>

// Anchors as QML sees them; legacy, null and malformed parse as none.
std::optional<Anchor> toAnchor(const QJsonObject &json);
QJsonObject toJson(const Anchor &anchor);

class InkStore : public QObject {
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(QVariantList strokes READ strokes NOTIFY changed)
    Q_PROPERTY(QVariant originMs READ originMs NOTIFY changed)
    // {id, revision, phase, retryable}, with reason or refusal when the phase has one.
    Q_PROPERTY(QVariantList groups READ groups NOTIFY changed)
    // {id, state, contributors, proposals}, with proposalId while applying and reason once outdated.
    Q_PROPERTY(QVariantList edits READ edits NOTIFY changed)
public:
    explicit InkStore(QObject *parent = nullptr) : QObject(parent) {}
    const InkState &state() const { return m_ink; }
    void dispatch(const InkAction &action);
    QVariantList strokes() const;
    QVariantList groups() const;
    QVariantList edits() const;
    QVariant originMs() const { return m_ink.originMs ? QVariant(*m_ink.originMs) : QVariant(); }
    Q_INVOKABLE void startClock(qint64 ms) { dispatch(StartClock{ms}); }
    Q_INVOKABLE void draw(const QJsonObject &capture, const QString &groupId, bool localOnly = false);
    Q_INVOKABLE void erase(const QStringList &strokeIds);
    Q_INVOKABLE void rebase(const QString &from, const QString &to, const QJsonArray &splices,
                            const QStringList &applied);
    Q_INVOKABLE void apply(const QString &editId, const QString &proposalId) {
        dispatch(Apply{{editId}, {proposalId}});
    }
    Q_INVOKABLE void dismiss(const QString &editId) { dispatch(Dismiss{{editId}}); }
    Q_INVOKABLE void retry(const QString &groupId, int revision) {
        dispatch(Retry{{QUuid::fromString(groupId)}, revision});
    }
signals:
    void changed();
private:
    InkState m_ink;
};
