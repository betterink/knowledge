#include "InlineText.h"
#include <QtCore/QDebug>
#include <QtCore/QVariantList>

static QVariantMap text(const QString &value, const QStringList &marks = {}) {
    return {{"kind", "text"}, {"text", value}, {"marks", marks}};
}

static int failures = 0;

static void expect(const QVariantList &inlines, const QString &expected) {
    const QString actual = InlineText::styledText(inlines);
    if (actual == expected) return;
    qWarning().noquote() << "styledText\n  expected:" << expected << "\n  actual:  " << actual;
    ++failures;
}

static void expectLink(const QString &href, const QString &kind, const QString &value, int start) {
    const QVariantMap link = InlineText::link(href);
    if (link.value("kind") == kind && link.value("value") == value && link.value("start") == start) return;
    qWarning() << "link" << href << "gave" << link << "expected" << kind << value << start;
    ++failures;
}

int main() {
    // Escaping: markup characters in any text never become tags or entities.
    expect({text(R"(<b> & "q" 'a')")}, "&lt;b&gt; &amp; &quot;q&quot; 'a'");
    expect({QVariantMap{{"kind", "codeSpan"}, {"text", "a<b>&c"}}}, "<tt>a&lt;b&gt;&amp;c</tt>");
    // Marks.
    expect({text("s", {"STRONG"})}, "<b>s</b>");
    expect({text("e", {"EMPHASIS"})}, "<i>e</i>");
    expect({text("x", {"STRIKE"})}, "<s>x</s>");
    expect({text("h", {"HIGHLIGHT"})}, "<u>h</u>");
    expect({text("all", {"HIGHLIGHT", "STRONG", "STRIKE", "EMPHASIS"})}, "<b><i><s><u>all</u></s></i></b>");
    expect({text("a"), QVariantMap{{"kind", "lineBreak"}}, text("b")}, "a<br>b");
    // Links: the label is escaped and the href carries the kind, percent-encoded value and wikilink offset.
    expect({QVariantMap{{"kind", "wikilink"}, {"raw", "Page|A & B"}, {"alias", "A & B"}, {"start", 12}, {"end", 26}}},
           R"(<a href="wikilink:12:Page%7CA%20%26%20B">A &amp; B</a>)");
    expect({QVariantMap{{"kind", "wikilink"}, {"raw", "Café \"x\""}, {"alias", QVariant()}, {"start", 3}}},
           R"(<a href="wikilink:3:Caf%C3%A9%20%22x%22">Café &quot;x&quot;</a>)");
    expect({QVariantMap{{"kind", "tag"}, {"name", "project/ink"}}}, R"(<a href="tag:project%2Fink">#project/ink</a>)");
    expect({QVariantMap{{"kind", "url"}, {"href", "https://x.org/?a=1&b=\"2\""}, {"text", "<x>"}}},
           R"(<a href="url:https%3A%2F%2Fx.org%2F%3Fa%3D1%26b%3D%222%22">&lt;x&gt;</a>)");
    expect({QVariantMap{{"kind", "url"}, {"href", "https://x.org"}, {"text", ""}}},
           R"(<a href="url:https%3A%2F%2Fx.org">https://x.org</a>)");
    // link() reverses each href styledText writes and rejects others.
    expectLink("wikilink:12:Page%7CA%20%26%20B", "wikilink", "Page|A & B", 12);
    expectLink("tag:project%2Fink", "tag", "project/ink", -1);
    expectLink("url:https%3A%2F%2Fx.org%2F%3Fa%3D1", "url", "https://x.org/?a=1", -1);
    expectLink("https://x.org", "", "", -1);
    if (failures) return 1;
    qInfo() << "PASS: InlineText escaping, marks, link hrefs";
    return 0;
}
