#include "InlineDocument.h"
#include "InlineText.h"
#include "MarkdownParser.h"
#include <QtCore/QDebug>
#include <QtCore/QVariantList>
#include <QtGui/QGuiApplication>
#include <QtGui/QTextBlock>
#include <QtGui/QTextDocument>

static const QString mono = "Geist Mono";
static const QColor highlight("#ebebeb");
static const QColor linkColor("#4a4a4a");

static QVariantMap text(const QString &value, const QStringList &marks = {}) {
    return {{"kind", "text"}, {"text", value}, {"marks", marks}};
}

static QVariantMap code(const QString &value) { return {{"kind", "codeSpan"}, {"text", value}}; }

static QVariantMap wikilink(const QString &raw, const QVariant &alias, int start) {
    return {{"kind", "wikilink"}, {"raw", raw}, {"alias", alias}, {"start", start}};
}

static int failures = 0;

static void expect(const QVariantList &inlines, const QString &expected, bool rich = false) {
    const QVariantMap actual = InlineText::format(inlines, mono, highlight, linkColor);
    if (actual.value("text") == expected && actual.value("rich") == rich) return;
    qWarning().noquote() << "format\n  expected:" << rich << expected << "\n  actual:  " << actual.value("rich")
                         << actual.value("text").toString();
    ++failures;
}

static void expectLink(const QString &href, const QString &kind, const QString &value, int start) {
    const QVariantMap link = InlineText::link(href);
    if (link.value("kind") == kind && link.value("value") == value && link.value("start") == start) return;
    qWarning() << "link" << href << "gave" << link << "expected" << kind << value << start;
    ++failures;
}

// The rich text as Qt lays it out: each fragment's text with its font, background, colour and href.
static QList<QTextFragment> fragments(const QVariantList &inlines, QTextDocument &document) {
    document.setHtml(InlineText::format(inlines, mono, highlight, linkColor).value("text").toString());
    QList<QTextFragment> all;
    for (QTextBlock block = document.begin(); block.isValid(); block = block.next())
        for (auto it = block.begin(); !it.atEnd(); ++it)
            all << it.fragment();
    return all;
}

static void check(bool ok, const QString &what) {
    if (ok) return;
    qWarning().noquote() << "FAIL:" << what;
    ++failures;
}

static InlineDocument document(const QString &markdown) {
    const QVariantList inlines = MarkdownParser::parse(markdown).value(0).toMap().value("inlines").toList();
    return InlineDocument::build(inlines, {mono, highlight, linkColor});
}

static QTextCharFormat formatAt(const InlineDocument &document, int position) {
    for (const QTextLayout::FormatRange &range : document.formats)
        if (range.start <= position && position < range.start + range.length) return range.format;
    return {};
}

// Builder output against offsets counted by hand.
static void documents() {
    const auto after = Affinity::After, before = Affinity::Before;
    const InlineDocument ship = document("Ship **Friday**, review Friday.");
    check(ship.text == "Ship Friday, review Friday.", "text drops delimiters: " + ship.text);
    check(formatAt(ship, 5).fontWeight() == QFont::Bold && formatAt(ship, 4).isEmpty(), "Friday alone is bold");
    const SourceMap &map = ship.map;
    check(map.source(5, before) == 5 && map.source(5, after) == 7, "the ** gap gives each side its own offset");
    check(map.source(11, before) == 13 && map.source(11, after) == 15, "the closing ** gap too");
    check(map.source(20, after) == 24 && map.source(27, before) == 31, "the plain Friday maps unit for unit");
    check(map.source(0, before) == -1 && map.source(27, after) == -1, "no unit beyond either end");
    check(map.render(7, after) == 5 && map.render(13, before) == 11, "bold content maps back");
    check(map.render(6, after) == 5 && map.render(6, before) == 5 && map.render(14, after) == 11,
          "offsets inside ** snap to the nearest rendered position");
    check(map.render(31, before) == 27 && map.render(99, after) == 27 && map.render(0, before) == 0,
          "offsets past the text clamp to its ends");

    const InlineDocument entity = document("&amp; x");
    check(entity.text == "& x", "entity renders decoded: " + entity.text);
    check(entity.map.source(0, after) == 0 && entity.map.source(1, before) == 5 && entity.map.source(1, after) == 5,
          "an entity maps only its two ends");
    check(entity.map.render(2, after) == 0 && entity.map.render(2, before) == 1,
          "an offset inside an entity snaps outward");

    const InlineDocument broken = document("a  \nb");
    check(broken.text == QString("a") + QChar(QChar::LineSeparator) + "b", "a hard break renders U+2028");
    check(broken.map.source(1, after) == 1 && broken.map.source(2, before) == 4, "the break covers its spaces");

    const InlineDocument styled =
        document("`a  b` ==h== ~~s~~ *e* [[Page|A & B]] [web](https://x.org/?a=1) #project/ink");
    check(styled.text == "a  b h s e A & B web #project/ink", "spaces are kept: " + styled.text);
    check(formatAt(styled, 0).fontFamilies().toStringList() == QStringList{mono}
              && !formatAt(styled, 0).hasProperty(QTextFormat::BackgroundBrush),
          "a code span sets the mono family only");
    check(formatAt(styled, 5).background().color() == highlight, "a highlight has its background");
    check(formatAt(styled, 7).fontStrikeOut() && formatAt(styled, 9).fontItalic(), "strike and emphasis");
    QStringList hrefs;
    for (const InlineLink &link : styled.links) {
        hrefs << link.href;
        const QTextCharFormat format = formatAt(styled, link.start);
        check(format.fontUnderline() && format.foreground().color() == linkColor, "links are underlined in colour");
    }
    check(styled.links.value(0).start == 11 && styled.links.value(0).end == 16, "the alias is the link's text");
    check(InlineText::link(hrefs.value(0)) == QVariantMap{{"kind", "wikilink"}, {"value", "Page|A & B"}, {"start", 23}}
              && InlineText::link(hrefs.value(1)).value("value") == "https://x.org/?a=1"
              && InlineText::link(hrefs.value(2)).value("value") == "project/ink",
          "link hrefs read back: " + hrefs.join(' '));

    const QVariantMap url{{"kind", "url"}, {"href", "https://x.org"}, {"text", ""}};
    const InlineDocument bare = InlineDocument::build({text("no segments "), url}, {mono, highlight, linkColor});
    check(bare.text == "no segments https://x.org", "a url without text shows its href: " + bare.text);
    check(bare.map.source(3, after) == -1 && bare.map.render(3, after) == 0, "inlines without segments map nowhere");
}

int main(int argc, char **argv) {
    QGuiApplication app(argc, argv);
    documents();
    // Without a code span or highlight: Text.StyledText.
    // Escaping: markup characters in any text never become tags or entities.
    expect({text(R"(<b> & "q" 'a')")}, "&lt;b&gt; &amp; &quot;q&quot; 'a'");
    // Marks.
    expect({text("s", {"STRONG"})}, "<b>s</b>");
    expect({text("e", {"EMPHASIS"})}, "<i>e</i>");
    expect({text("x", {"STRIKE"})}, "<s>x</s>");
    expect({text("a"), QVariantMap{{"kind", "lineBreak"}}, text("b")}, "a<br>b");
    // Links: the label is escaped and the href carries the kind, percent-encoded value and wikilink offset.
    expect({wikilink("Page|A & B", "A & B", 12)}, R"(<a href="wikilink:12:Page%7CA%20%26%20B">A &amp; B</a>)");
    expect({wikilink("Café \"x\"", QVariant(), 3)},
           R"(<a href="wikilink:3:Caf%C3%A9%20%22x%22">Café &quot;x&quot;</a>)");
    expect({QVariantMap{{"kind", "tag"}, {"name", "project/ink"}}}, R"(<a href="tag:project%2Fink">#project/ink</a>)");
    expect({QVariantMap{{"kind", "url"}, {"href", "https://x.org/?a=1&b=\"2\""}, {"text", "<x>"}}},
           R"(<a href="url:https%3A%2F%2Fx.org%2F%3Fa%3D1%26b%3D%222%22">&lt;x&gt;</a>)");
    expect({QVariantMap{{"kind", "url"}, {"href", "https://x.org"}, {"text", ""}}},
           R"(<a href="url:https%3A%2F%2Fx.org">https://x.org</a>)");

    // A code span or a highlight anywhere in the list makes it rich text: mono code, a highlight background, and
    // the same escaping and hrefs with the link colour.
    expect({code("a<b>&c")}, R"(<span style="font-family:'Geist Mono'">a&lt;b&gt;&amp;c</span>)", true);
    expect({text("h", {"HIGHLIGHT"})}, R"(<span style="background-color:#ebebeb">h</span>)", true);
    expect({text("all", {"HIGHLIGHT", "STRONG", "STRIKE", "EMPHASIS"})},
           R"(<b><i><s><span style="background-color:#ebebeb">all</span></s></i></b>)", true);
    expect(
        {text(R"(<b> & "q")"), wikilink("Page|A & B", "A & B", 12), code("x")},
        R"(&lt;b&gt; &amp; &quot;q&quot;<a href="wikilink:12:Page%7CA%20%26%20B" style="color:#4a4a4a">A &amp; B</a>)"
        R"(<span style="font-family:'Geist Mono'">x</span>)",
        true);
    expect({QVariantMap{{"kind", "tag"}, {"name", "a b"}}, text("h", {"HIGHLIGHT"})},
           R"(<a href="tag:a%20b" style="color:#4a4a4a">#a b</a><span style="background-color:#ebebeb">h</span>)",
           true);

    // Qt reads the rich markup as intended.
    QTextDocument document;
    const QList<QTextFragment> laid = fragments(
        {text(R"(<b> & )"), wikilink("Page|A & B", "A & B", 12), code("a<b>"), text("hl", {"HIGHLIGHT"})}, document);
    check(document.toPlainText() == R"(<b> & A & Ba<b>hl)", "rich text escapes: " + document.toPlainText());
    const auto find = [&laid](const QString &value) {
        for (const QTextFragment &fragment : laid)
            if (fragment.text() == value) return fragment.charFormat();
        return QTextCharFormat();
    };
    check(find("A & B").anchorHref() == "wikilink:12:Page%7CA%20%26%20B", "rich link keeps its href");
    check(find("A & B").foreground().color() == linkColor, "rich link takes the link colour");
    check(find("a<b>").fontFamilies().toStringList() == QStringList{mono}, "code span is set in mono");
    check(find("hl").background().color() == highlight, "highlight has the highlight background");
    check(find("hl").fontFamilies().toStringList() != QStringList{mono}, "highlight keeps the body font");

    // link() reverses each href format writes and rejects others.
    expectLink("wikilink:12:Page%7CA%20%26%20B", "wikilink", "Page|A & B", 12);
    expectLink("tag:project%2Fink", "tag", "project/ink", -1);
    expectLink("url:https%3A%2F%2Fx.org%2F%3Fa%3D1", "url", "https://x.org/?a=1", -1);
    expectLink("https://x.org", "", "", -1);
    if (failures) return 1;
    qInfo() << "PASS: InlineText escaping, marks, link hrefs; code spans and highlights choose rich text; "
               "InlineDocument text, formats, links and source map";
    return 0;
}
