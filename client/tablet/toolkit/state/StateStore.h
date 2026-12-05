#pragma once
#include <QtCore/QJsonObject>
#include <QtCore/QObject>
#include <QtCore/QVariantMap>
#include <QtQml/qqmlregistration.h>

class StateStore : public QObject {
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(QVariantMap snapshot READ snapshot NOTIFY snapshotChanged)
public:
    explicit StateStore(QObject *parent = nullptr) : QObject(parent) {}
    QVariantMap snapshot() const { return m_snapshot.toVariantMap(); }
    Q_INVOKABLE bool replace(const QJsonObject &next);
signals:
    void snapshotChanged();
private:
    QJsonObject m_snapshot;
    bool m_notifying = false;
};
