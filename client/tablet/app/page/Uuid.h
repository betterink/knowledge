#pragma once
#include <QtCore/QObject>
#include <QtCore/QUuid>
#include <QtQml/qqmlregistration.h>

// Fresh UUIDs for ids that QML creates.
class Uuid : public QObject {
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
public:
    Q_INVOKABLE QString create() const { return QUuid::createUuid().toString(QUuid::WithoutBraces); }
};
