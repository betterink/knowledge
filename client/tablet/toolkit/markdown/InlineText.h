#pragma once
#include <QtCore/QObject>
#include <QtCore/QVariantMap>
#include <QtQml/qqmlregistration.h>

// Reads the link hrefs InlineDocument writes.
class InlineText : public QObject {
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
public:
    using QObject::QObject;
    // An InlineDocument href as {kind, value, wikilink start}.
    Q_INVOKABLE static QVariantMap link(const QString &href);
};
