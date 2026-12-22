#pragma once
#include "InkState.h"
#include <QtCore/QJsonArray>
#include <QtCore/QObject>
#include <QtCore/QVariantList>
#include <QtQml/qqmlregistration.h>

// Anchors as QML sees them; legacy and null parse as none.
std::optional<Anchor> toAnchor(const QJsonObject &json);
QJsonObject toJson(const Anchor &anchor);

class InkStore : public QObject {
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(QVariantList strokes READ strokes NOTIFY changed)
    Q_PROPERTY(QVariant originMs READ originMs NOTIFY changed)
    // The revision on the page, which new ink is drawn on.
    Q_PROPERTY(QString shown MEMBER m_shown)
public:
    explicit InkStore(QObject *parent = nullptr) : QObject(parent) {}
    QVariantList strokes() const;
    QVariant originMs() const { return m_ink.originMs ? QVariant(*m_ink.originMs) : QVariant(); }
    // The revision shown and those ink is placed on, once each.
    QStringList outstanding() const;
    Q_INVOKABLE void startClock(qint64 ms) { dispatch(StartClock{ms}); }
    Q_INVOKABLE void draw(const QJsonObject &capture, const QString &groupId, bool localOnly = false);
    Q_INVOKABLE void erase(const QStringList &strokeIds);
    Q_INVOKABLE void rebase(const QString &from, const QString &to, const QJsonArray &splices,
                            const QStringList &applied);
    Q_INVOKABLE void markLayoutSplit(const QString &groupId);
signals:
    void changed();
private:
    void dispatch(const InkAction &action);
    InkState m_ink;
    QString m_shown;
};
