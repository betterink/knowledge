#pragma once
#include "StateStore.h"

class Counter : public QObject {
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
    Q_PROPERTY(int count READ count NOTIFY countChanged)
    Q_PROPERTY(QString title READ title CONSTANT)
public:
    explicit Counter(QObject *parent = nullptr) : QObject(parent) {
        connect(&m_store, &StateStore::snapshotChanged, this, &Counter::countChanged);
    }

    int count() const { return m_store.snapshot().value("count").toInt(); }
    QString title() const { return QStringLiteral("Shared counter"); }
    Q_INVOKABLE void increment() { m_store.replace({{"count", count() + 1}}); }
signals:
    void countChanged();
private:
    StateStore m_store;
};
