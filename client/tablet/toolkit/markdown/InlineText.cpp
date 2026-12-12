#include "InlineText.h"
#include <QtCore/QUrl>

using namespace Qt::StringLiterals;

QVariantMap InlineText::link(const QString &href) {
    const QString kind = href.section(':', 0, 0);
    QString value = href.section(':', 1);
    int start = -1;
    if (kind == "wikilink"_L1) {
        start = value.section(':', 0, 0).toInt();
        value = value.section(':', 1);
    } else if (kind != "tag"_L1 && kind != "url"_L1) {
        return {{u"kind"_s, QString()}, {u"value"_s, QString()}, {u"start"_s, -1}};
    }
    return {{u"kind"_s, kind}, {u"value"_s, QUrl::fromPercentEncoding(value.toLatin1())}, {u"start"_s, start}};
}
