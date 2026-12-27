#pragma once
#include <QtCore/QObject>
#include <QtCore/QVariantList>
#include <QtQml/qqmlregistration.h>

// Markdown text to wire-schema blocks (see MarkdownView.qml): CommonMark with GFM tables, strikethrough, task
// lists and autolinks, plus Obsidian wikilinks, embeds, callouts, highlights, tags and footnotes. Leading YAML
// frontmatter is skipped. start and end are UTF-16 indexes into source; a block spans its source lines minus quote
// markers. Segments and frames locate rendered text and markup in source. Referenced footnotes come last, by number.
class MarkdownParser : public QObject {
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
public:
    using QObject::QObject;
    Q_INVOKABLE static QVariantList parse(const QString &source);
};
