#pragma once
#include <QtCore/QObject>
#include <QtCore/QVariantList>
#include <QtCore/QVariantMap>
#include <QtQml/qqmlregistration.h>

// Formats a wire-schema inline list as escaped Text.StyledText. Links get wikilink:, tag: and url: hrefs.
class InlineText : public QObject {
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
public:
    using QObject::QObject;
    Q_INVOKABLE static QString styledText(const QVariantList &inlines);
    // {kind, value, start} for an href styledText wrote; kind is empty for any other href. start is -1 unless
    // kind is wikilink.
    Q_INVOKABLE static QVariantMap link(const QString &href);
};
