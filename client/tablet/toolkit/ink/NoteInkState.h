#pragma once
#include "NoteInk.h"
#include <QtCore/QObject>
#include <QtCore/QVariantList>
#include <QtQml/qqmlregistration.h>

class NoteInkState : public QObject {
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(QVariantList strokes READ strokes NOTIFY changed)
    Q_PROPERTY(QVariant originMs READ originMs NOTIFY changed)
public:
    explicit NoteInkState(QObject *parent = nullptr) : QObject(parent) {}
    QVariantList strokes() const;
    QVariant originMs() const { return m_ink.originMs ? QVariant(*m_ink.originMs) : QVariant(); }
    Q_INVOKABLE void startClock(qint64 ms) { dispatch(StartClock{ms}); }
    Q_INVOKABLE void draw(const QJsonObject &capture, const QString &groupId);
    Q_INVOKABLE void erase(const QStringList &strokeIds);
signals:
    void changed();
private:
    void dispatch(const InkAction &action);
    NoteInk m_ink;
};
