#pragma once
#include <QtCore/QObject>
#include <QtCore/QVariantList>
#include <QtCore/QVariantMap>
#include <QtGui/QColor>
#include <QtQml/qqmlregistration.h>

// Formats a wire-schema inline list as escaped markup. Links get wikilink:, tag: and url: hrefs.
class InlineText : public QObject {
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
public:
    using QObject::QObject;
    // {text, rich}: rich text when the list has a code span (set in mono) or a highlight (on a highlight
    // background), else Text.StyledText. Rich links take the link colour.
    Q_INVOKABLE static QVariantMap format(const QVariantList &inlines, const QString &mono, const QColor &highlight,
                                          const QColor &link);
    // {kind, value, start} for an href format wrote; kind is empty for any other href. start is -1 unless
    // kind is wikilink.
    Q_INVOKABLE static QVariantMap link(const QString &href);
};
