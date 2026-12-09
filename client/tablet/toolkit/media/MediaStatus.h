#pragma once
#include "MediaProvider.h"
#include <QtCore/QObject>
#include <QtCore/QUrl>
#include <QtQml/qqmlregistration.h>

// Why an image:// source last failed, for QML.
class MediaStatus : public QObject {
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
public:
    using QObject::QObject;
    // None unless a MediaProvider failed to load source.
    Q_INVOKABLE MediaFailure::Kind failure(const QUrl &source) const;
};
