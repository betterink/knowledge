#include "MarkdownParser.h"
#include <QtCore/QCryptographicHash>
#include <QtCore/QDebug>
#include <QtCore/QFile>
#include <algorithm>

static int failures = 0;

static void check(bool ok, const QString &what, const QVariant &actual = {}) {
    if (ok) return;
    qWarning().noquote() << "FAIL:" << what << "\n  actual:" << actual;
    ++failures;
}

static QVariantMap text(const QString &value, const QStringList &marks = {}) {
    return {{"kind", "text"}, {"text", value}, {"marks", marks}};
}

static QString slice(const QString &source, const QVariantMap &block) {
    const qsizetype start = block.value("start").toLongLong();
    return source.mid(start, block.value("end").toLongLong() - start);
}

static QVariantList preorder(const QVariantList &blocks) {
    QVariantList all;
    for (const QVariant &block : blocks)
        all << block << preorder(block.toMap().value("children").toList());
    return all;
}

// The parse without segments, for checks of the other fields.
static QVariant plain(const QVariant &value) {
    if (value.typeId() == QMetaType::QVariantList) {
        QVariantList list = value.toList();
        for (QVariant &item : list)
            item = plain(item);
        return list;
    }
    if (value.typeId() != QMetaType::QVariantMap) return value;
    QVariantMap map = value.toMap();
    map.remove("segments");
    for (QVariant &item : map)
        item = plain(item);
    return map;
}

// The text an inline shows.
static QString shown(const QVariantMap &in) {
    const QString kind = in.value("kind").toString(), alias = in.value("alias").toString();
    if (kind == "wikilink") return alias.isEmpty() ? in.value("raw").toString() : alias;
    if (kind == "tag") return "#" + in.value("name").toString();
    if (kind == "lineBreak") return QString(QChar(0x2028));
    if (kind == "url" && in.value("text").toString().isEmpty()) return in.value("href").toString();
    if (kind == "footnote") return in.value("number").toString();
    return in.value("text").toString();
}

// Segments render each inline; spans stay inside their block.
static void consistent(const QString &source) {
    for (const QVariant &value : preorder(MarkdownParser::parse(source))) {
        const QVariantMap block = value.toMap();
        const qsizetype start = block.value("start").toLongLong(), end = block.value("end").toLongLong();
        QVariantList runs = {block.value("inlines"), block.value("title")};
        QVariantList frames = block.value("frames").toList() + block.value("titleFrames").toList();
        for (const QVariant &row : QVariantList{block.value("header")} + block.value("rows").toList())
            for (const QVariant &cell : row.toMap().value("cells").toList()) {
                runs << cell.toMap().value("inlines");
                frames += cell.toMap().value("frames").toList();
            }
        for (const QVariant &run : runs) {
            qsizetype at = start;
            for (const QVariant &in : run.toList()) {
                const QString text = shown(in.toMap());
                qsizetype offset = 0;
                for (const QVariant &item : in.toMap().value("segments").toList()) {
                    const QVariantMap segment = item.toMap();
                    const qsizetype from = segment.value("start").toLongLong(), to = segment.value("end").toLongLong();
                    const qsizetype length = segment.value("renderLength").toLongLong();
                    check(from >= at && to > from && to <= end, "segment in order inside its block in " + source, item);
                    check(segment.value("mode") == "ATOMIC"
                              || (length == to - from && text.mid(offset, length) == source.mid(from, to - from)),
                          "verbatim segment is its slice in " + source, item);
                    offset += length;
                    at = to;
                }
                check(offset == text.size(), "segments render the inline in " + source, in);
            }
        }
        for (const QVariant &item : frames) {
            const QVariantMap frame = item.toMap();
            const QList<qsizetype> bounds = {start,
                                             frame.value("start").toLongLong(),
                                             frame.value("contentStart").toLongLong(),
                                             frame.value("contentEnd").toLongLong(),
                                             frame.value("end").toLongLong(),
                                             end};
            check(std::is_sorted(bounds.begin(), bounds.end()), "frame nests inside its block in " + source, item);
        }
        if (block.contains("marker"))
            check(QStringList{"[ ]", "[x]", "[X]"}.contains(slice(source, block.value("marker").toMap())),
                  "marker is the task box in " + source, block);
    }
}

// The single block source parses to, checked for kind and source slice.
static QVariantMap only(const QString &source, const QString &kind, const QString &expectedSlice) {
    consistent(source);
    const QVariantList blocks = plain(MarkdownParser::parse(source)).toList();
    check(blocks.size() == 1, "one block from " + source, blocks);
    const QVariantMap block = blocks.value(0).toMap();
    check(block.value("kind") == kind, kind + " from " + source, block);
    check(slice(source, block) == expectedSlice, kind + " slice from " + source, slice(source, block));
    return block;
}

static QVariantList inlines(const QString &source) {
    return only(source, "paragraph", source).value("inlines").toList();
}

static void blockKinds() {
    QVariantMap block = only("# Café ☕ title\n", "heading", "# Café ☕ title");
    check(block.value("level") == 1 && block.value("start") == 0 && block.value("end") == 14, "heading fields", block);
    check(block.value("inlines").toList() == QVariantList{text("Café ☕ title")}, "heading inlines", block);
    check(only("### Third ###", "heading", "### Third ###").value("level") == 3, "heading level 3");

    block = only("First line\nsecond line\n", "paragraph", "First line\nsecond line");
    check(block.value("inlines").toList() == QVariantList{text("First line second line")}, "paragraph inlines", block);

    const QString list = "- one\n- two\n  1. nested\n  2. next\n";
    QVariantList blocks = plain(MarkdownParser::parse(list)).toList();
    check(blocks.size() == 4, "four list items", blocks);
    const QVariantMap nested = blocks.value(2).toMap();
    check(blocks.value(0).toMap().value("kind") == "listItem" && slice(list, blocks.value(0).toMap()) == "- one",
          "first item", blocks.value(0));
    check(blocks.value(0).toMap().value("ordered") == false && blocks.value(0).toMap().value("number").isNull()
              && blocks.value(0).toMap().value("level") == 0,
          "bullet item fields", blocks.value(0));
    check(nested.value("level") == 1 && nested.value("ordered") == true && nested.value("number") == 1
              && slice(list, nested) == "1. nested" && nested.value("inlines").toList() == QVariantList{text("nested")},
          "nested numbered item", nested);
    check(blocks.value(3).toMap().value("number") == 2, "numbering continues", blocks.value(3));
    blocks = MarkdownParser::parse("3. three\n4. four\n");
    check(blocks.value(0).toMap().value("number") == 3 && blocks.value(1).toMap().value("number") == 4,
          "numbering starts at the first number", blocks);

    const QString tasks = "- [x] done\n- [ ] open\n";
    blocks = plain(MarkdownParser::parse(tasks)).toList();
    check(blocks.size() == 2 && blocks.value(0).toMap().value("kind") == "task"
              && blocks.value(0).toMap().value("checked") == true
              && slice(tasks, blocks.value(0).toMap()) == "- [x] done"
              && blocks.value(0).toMap().value("inlines").toList() == QVariantList{text("done")},
          "checked task", blocks);
    check(blocks.value(1).toMap().value("checked") == false && slice(tasks, blocks.value(1).toMap()) == "- [ ] open",
          "open task", blocks.value(1));

    const QString quote = "> quoted *text*\n> more\n";
    block = only(quote, "quote", "> quoted *text*\n> more");
    const QVariantMap quoted = block.value("children").toList().value(0).toMap();
    check(quoted.value("kind") == "paragraph" && slice(quote, quoted) == "quoted *text*\n> more"
              && quoted.value("inlines").toList()
                     == QVariantList{text("quoted "), text("text", {"EMPHASIS"}), text(" more")},
          "quote child", quoted);

    const QString callout = "> [!Warning]- Mind **the** gap\n> Body text\n> - item\n";
    block = only(callout, "callout", "> [!Warning]- Mind **the** gap\n> Body text\n> - item");
    check(block.value("type") == "warning" && block.value("folded") == true, "callout type and fold", block);
    check(block.value("title").toList() == QVariantList{text("Mind "), text("the", {"STRONG"}), text(" gap")},
          "callout title", block.value("title"));
    const QVariantList children = block.value("children").toList();
    check(children.size() == 2 && slice(callout, children.value(0).toMap()) == "Body text"
              && children.value(0).toMap().value("inlines").toList() == QVariantList{text("Body text")}
              && children.value(1).toMap().value("kind") == "listItem",
          "callout children", children);
    block = only("> [!note]+\n> body", "callout", "> [!note]+\n> body");
    check(block.value("title").toList().isEmpty() && block.value("folded") == false, "untitled open callout", block);
    check(only("> [!tip] Only a title", "callout", "> [!tip] Only a title").value("folded").isNull()
              && only("> [!tip] Only a title", "callout", "> [!tip] Only a title").value("children").toList().isEmpty(),
          "title-only callout");

    block = only("```kotlin\nval x = 1\n```\n", "codeBlock", "```kotlin\nval x = 1\n```");
    check(block.value("language") == "kotlin" && block.value("text") == "val x = 1", "fenced code", block);
    block = only("~~~\nplain\n\n  kept\n~~~", "codeBlock", "~~~\nplain\n\n  kept\n~~~");
    check(block.value("language").isNull() && block.value("text") == "plain\n\n  kept", "untagged fence", block);
    check(only("    indented\n", "codeBlock", "indented").value("text") == "indented", "indented code");

    const QString table = "| A | B |\n|:--|--:|\n| 1 | **2** |\n";
    block = only(table, "table", "| A | B |\n|:--|--:|\n| 1 | **2** |");
    check(block.value("align").toList() == QVariantList{"LEFT", "RIGHT"}, "table align", block.value("align"));
    check(block.value("header").toMap().value("cells").toList().value(1).toMap().value("inlines").toList()
              == QVariantList{text("B")},
          "table header", block.value("header"));
    check(
        block.value("rows").toList().value(0).toMap().value("cells").toList().value(1).toMap().value("inlines").toList()
            == QVariantList{text("2", {"STRONG"})},
        "table row", block.value("rows"));

    const QString rule = "a\n\n---\n\n***\nb";
    blocks = MarkdownParser::parse(rule);
    check(blocks.size() == 4 && blocks.value(1).toMap().value("kind") == "thematicBreak"
              && slice(rule, blocks.value(1).toMap()) == "---" && slice(rule, blocks.value(2).toMap()) == "***",
          "thematic breaks", blocks);

    block = only("![[Diagram.png|300]]\n", "embed", "![[Diagram.png|300]]");
    check(block.value("raw") == "Diagram.png|300" && block.value("alias") == "300" && block.value("subpath").isNull()
              && block.value("start") == 0 && block.value("end") == 20,
          "embed fields", block);
    block = only("  ![[Page#Section]]  ", "embed", "![[Page#Section]]");
    check(block.value("subpath") == "Section" && block.value("alias").isNull() && block.value("start") == 2,
          "embed subpath at the link's offset", block);
    block = only("![alt text](images/photo.jpg)", "embed", "![alt text](images/photo.jpg)");
    check(block.value("raw") == "images/photo.jpg" && block.value("alias") == "alt text", "markdown image embed",
          block);

    block = only("![[Tasks.base#Open]]", "baseEmbed", "![[Tasks.base#Open]]");
    check(block.value("raw") == "Tasks.base#Open" && block.value("viewId") == "", "base embed", block);
    only("![[chart.baseline.png]]", "embed", "![[chart.baseline.png]]");
    only("![[x.png|a .base doc]]", "embed", "![[x.png|a .base doc]]");

    const QString dataview = "```dataview\nTABLE x\n```";
    check(only(dataview, "unsupported", dataview).value("text") == dataview, "plugin fence keeps its source");
    check(only("<div>\nhi\n</div>", "unsupported", "<div>\nhi\n</div>").value("text") == "<div>\nhi\n</div>",
          "html block keeps its source");
    blocks = MarkdownParser::parse("<!-- hidden -->\n\ntext");
    check(blocks.size() == 1 && blocks.value(0).toMap().value("kind") == "paragraph", "html comment is hidden", blocks);

    const QString frontmatter = "---\ntitle: x\n---\n# H\n";
    blocks = MarkdownParser::parse(frontmatter);
    check(blocks.size() == 1 && blocks.value(0).toMap().value("kind") == "heading"
              && blocks.value(0).toMap().value("start") == 17,
          "frontmatter is skipped", blocks);
}

static void inlineKinds() {
    check(inlines("**s** *e* ~~x~~ ==h== ***both***")
              == QVariantList{text("s", {"STRONG"}), text(" "), text("e", {"EMPHASIS"}), text(" "),
                              text("x", {"STRIKE"}), text(" "), text("h", {"HIGHLIGHT"}), text(" "),
                              text("both", {"STRONG", "EMPHASIS"})},
          "marks", inlines("**s** *e* ~~x~~ ==h== ***both***"));
    check(inlines("a `b<c` d")
              == QVariantList{text("a "), QVariantMap{{"kind", "codeSpan"}, {"text", "b<c"}}, text(" d")},
          "code span", inlines("a `b<c` d"));
    const QString linked = "Ünï 😀 [[Other page|alias]] and ![[in_line.png]] [[a_b_c]]";
    check(inlines(linked)
              == QVariantList{text("Ünï 😀 "),
                              QVariantMap{{"kind", "wikilink"},
                                          {"raw", "Other page|alias"},
                                          {"alias", "alias"},
                                          {"start", 7},
                                          {"end", 27}},
                              text(" and "),
                              QVariantMap{{"kind", "wikilink"},
                                          {"raw", "in_line.png"},
                                          {"alias", QVariant()},
                                          {"start", 32},
                                          {"end", 48}},
                              text(" "),
                              QVariantMap{{"kind", "wikilink"},
                                          {"raw", "a_b_c"},
                                          {"alias", QVariant()},
                                          {"start", 49},
                                          {"end", 58}}},
          "wikilinks with UTF-16 offsets", inlines(linked));
    check(linked.mid(7, 27 - 7) == "[[Other page|alias]]" && linked.mid(32, 48 - 32) == "![[in_line.png]]",
          "wikilink offsets index the QString");
    check(inlines("[web](https://x.org) and https://y.org")
              == QVariantList{QVariantMap{{"kind", "url"}, {"href", "https://x.org"}, {"text", "web"}}, text(" and "),
                              QVariantMap{{"kind", "url"}, {"href", "https://y.org"}, {"text", "https://y.org"}}},
          "urls", inlines("[web](https://x.org) and https://y.org"));
    check(inlines("#project and a#not and #123 #a/b-c")
              == QVariantList{QVariantMap{{"kind", "tag"}, {"name", "project"}}, text(" and a#not and #123 "),
                              QVariantMap{{"kind", "tag"}, {"name", "a/b-c"}}},
          "tags", inlines("#project and a#not and #123 #a/b-c"));
    check(inlines("#nai\u0308ve") == QVariantList{QVariantMap{{"kind", "tag"}, {"name", "nai\u0308ve"}}},
          "a tag keeps its combining marks", inlines("#nai\u0308ve"));
    const QVariantList breaks = plain(MarkdownParser::parse("a  \nb<br>c").value(0).toMap().value("inlines")).toList();
    check(breaks
              == QVariantList{text("a"), QVariantMap{{"kind", "lineBreak"}}, text("b"),
                              QVariantMap{{"kind", "lineBreak"}}, text("c")},
          "line breaks", breaks);
    check(inlines("&amp; &#233; &#x1F600; &unknown;") == QVariantList{text("& é 😀 &unknown;")}, "entities",
          inlines("&amp; &#233; &#x1F600; &unknown;"));
}

// Segments as start-end, or start-end:renderLength when atomic.
static QString segments(const QVariantList &inlines) {
    QStringList out;
    for (const QVariant &in : inlines) {
        QStringList parts;
        for (const QVariant &item : in.toMap().value("segments").toList()) {
            const QVariantMap segment = item.toMap();
            parts << segment.value("start").toString() + "-" + segment.value("end").toString()
                         + (segment.value("mode") == "ATOMIC" ? ":" + segment.value("renderLength").toString() : "");
        }
        out << parts.join(' ');
    }
    return out.join(" | ");
}

// Frames as KIND start-end/contentStart-contentEnd.
static QString frames(const QVariantList &frames) {
    QStringList out;
    for (const QVariant &item : frames) {
        const QVariantMap frame = item.toMap();
        out << frame.value("kind").toString() + " " + frame.value("start").toString() + "-"
                   + frame.value("end").toString() + "/" + frame.value("contentStart").toString() + "-"
                   + frame.value("contentEnd").toString();
    }
    return out.join(", ");
}

// The first block holding inlines has exactly these source spans.
static void spans(const QString &source, const QString &expectedSegments, const QString &expectedFrames) {
    consistent(source);
    for (const QVariant &value : preorder(MarkdownParser::parse(source))) {
        const QVariantMap block = value.toMap();
        const bool callout = block.contains("title");
        if (!callout && !block.contains("inlines")) continue;
        const QString actual = segments(block.value(callout ? "title" : "inlines").toList());
        check(actual == expectedSegments, "segments of " + source, actual);
        const QString actualFrames = frames(block.value(callout ? "titleFrames" : "frames").toList());
        check(actualFrames == expectedFrames, "frames of " + source, actualFrames);
        return;
    }
    check(false, "inlines in " + source);
}

static void provenance() {
    spans("Ship **Friday**, review Friday.", "0-5 | 7-13 | 15-31", "STRONG 5-15/7-13");
    spans("😀 **b** 😀", "0-3 | 5-6 | 8-11", "STRONG 3-8/5-6");
    spans("Café *x*", "0-6 | 7-8", "EMPHASIS 6-9/7-8");
    spans("\\*", "0-2:1", "");
    spans("**\\*x**", "2-4:1 4-5", "STRONG 0-7/2-5");
    spans("&amp; &#233; &#x1F600; &unknown;", "0-5:1 5-6 6-12:1 12-13 13-22:2 22-23 23-32:9", "");
    spans("[[Page|caf&eacute;]] x", "7-18 | 20-22", "WIKILINK 0-20/7-18");
    spans("[[a `b` x@y.co]] z", "2-14 | 16-18", "WIKILINK 0-16/2-14, CODE 4-7/5-6, LINK 8-14/8-14");
    spans(QString("[[a") + QChar(0) + "b]] z", "2-5 | 7-9", "WIKILINK 0-7/2-5");
    spans("**foo**\nbar", "2-5 | 7-8:1 8-11", "STRONG 0-7/2-5");
    spans(QString("a") + QChar(0) + QChar(0) + "b", "0-1 1-2:1 2-3:1 3-4", "");
    spans("a  \nb", "0-1 | 1-4:1 | 4-5", "");
    spans("a\\\nb", "0-1 | 1-3:1 | 3-4", "");
    spans(QChar(0) + QString("a"), "0-1:1 1-2", "");
    spans(QString("a\n") + QChar(0), "0-1 1-2:1 2-3:1", "");
    spans("[\nb](u)", "1-2:1 2-3", "LINK 0-7/1-3");
    spans("x<br>y", "0-1 | 1-5:1 | 5-6", "");
    spans("*a*\r\nb  \r\nc", "1-2 | 3-5:1 5-6 | 6-10:1 | 10-11", "EMPHASIS 0-3/1-2");
    spans("---\ntitle: x\n---\nA **b**", "17-19 | 21-22", "STRONG 19-24/21-22");
    spans("> a *b\n> c* d", "2-4 | 5-6 6-7:1 9-10 | 11-13", "EMPHASIS 4-11/5-10");
    spans("- a *b\n  c* d", "2-4 | 5-6 6-7:1 9-10 | 11-13", "EMPHASIS 4-11/5-10");
    spans("***x***", "3-4", "EMPHASIS 0-7/1-6, STRONG 1-6/3-4");
    spans("***x** y*", "3-4 | 6-8", "EMPHASIS 0-9/1-8, STRONG 1-6/3-4");
    spans("*a **b***", "1-3 | 5-6", "EMPHASIS 0-9/1-8, STRONG 3-8/5-6");
    spans("_a_b_", "1-4", "EMPHASIS 0-5/1-4");
    spans("**a *b* c**", "2-4 | 5-6 | 7-9", "STRONG 0-11/2-9, EMPHASIS 4-7/5-6");
    spans("a ` b ` c", "0-2 | 4-5 | 7-9", "CODE 2-7/4-5");
    spans("`a\nb`", "1-2 2-3:1 3-4", "CODE 0-5/1-4");
    spans("`\nfoo\n`", "2-5", "CODE 0-7/2-5");
    spans("a  **b**   c", "0-1 1-3:1 | 5-6 | 8-11:1 11-12", "STRONG 3-8/5-6");
    spans("a\tb [c  d](u)", "0-1 1-2:1 2-4 | 5-6 6-8:1 8-9", "LINK 4-13/5-9");
    spans("`a  b`", "1-5", "CODE 0-6/1-5");
    spans("`\n`\na", "1-2:1 | 3-4:1 4-5", "CODE 0-3/1-2");
    spans("a`\nfoo\n`b", "0-1 | 3-6 | 6-7:1 8-9", "CODE 1-8/3-6");
    spans("a [](https://x.org) b", "0-2 | 2-19:13 | 19-21", "LINK 2-19/3-3");
    spans("[](https://x.org) b", "0-17:13 | 17-19", "LINK 0-17/1-1");
    spans("[\n](u) x", "1-2:1 | 6-8", "LINK 0-6/1-2");
    spans("[r]: /u \"[]\"\n\n[](x) y", "14-19:1 | 19-21", "LINK 14-19/15-15");
    spans("![](a.png) x", "0-10:5 | 10-12", "IMAGE 0-10/2-2");
    spans("[![](i)](u)", "0-11:1", "LINK 0-11/1-7, IMAGE 1-7/3-3");
    spans("[![b](i)](u)", "3-4", "LINK 0-12/1-8, IMAGE 1-8/3-4");
    spans("<https://x.org> https://y.org", "1-14 | 15-16 | 16-29", "LINK 0-15/1-14, LINK 16-29/16-29");
    spans("[a][r] [b] [c][] [d](</u v> \"t\") [b](x y)\n\n[r]: /u\n[b]: /u\n[c]: /u",
          "1-2 | 6-7 | 8-9 | 10-11 | 12-13 | 16-17 | 18-19 | 32-33 | 34-35 | 36-41",
          "LINK 0-6/1-2, LINK 7-10/8-9, LINK 11-16/12-13, LINK 17-32/18-19, LINK 33-36/34-35");
    const QString callout = "> [!note] Mind **the** gap\n> Body *x*";
    spans(callout, "10-15 | 17-20 | 22-26", "STRONG 15-22/17-20");
    spans("> [!x[[y]] t", "7-8 | 10-12", "WIKILINK 5-10/7-8");
    const QVariantMap body =
        MarkdownParser::parse(callout).value(0).toMap().value("children").toList().value(0).toMap();
    check(segments(body.value("inlines").toList()) == "29-34 | 35-36"
              && frames(body.value("frames").toList()) == "EMPHASIS 34-37/35-36",
          "callout body spans", body);
    const QString table = "| A | B |\n|:--|--:|\n| 1 | **2** |";
    const QVariantMap cell = MarkdownParser::parse(table)
                                 .value(0)
                                 .toMap()
                                 .value("rows")
                                 .toList()
                                 .value(0)
                                 .toMap()
                                 .value("cells")
                                 .toList()
                                 .value(1)
                                 .toMap();
    check(segments(cell.value("inlines").toList()) == "28-29"
              && frames(cell.value("frames").toList()) == "STRONG 26-31/28-29",
          "table cell spans", cell);

    const QString tasks = "- [ ]\n- [x] done\n- [ ] **a**";
    consistent(tasks);
    const QVariantList items = MarkdownParser::parse(tasks);
    check(!items.value(0).toMap().contains("marker"), "a bare box has no marker", items.value(0));
    check(items.value(1).toMap().value("marker") == QVariantMap{{"start", 8}, {"end", 11}}, "checked task marker",
          items.value(1));
    check(items.value(2).toMap().value("marker") == QVariantMap{{"start", 19}, {"end", 22}}
              && frames(items.value(2).toMap().value("frames").toList()) == "STRONG 23-28/25-26",
          "open task marker and frames", items.value(2));
}

namespace {
QVariantMap marker(const QString &label, int number, const QStringList &marks = {}) {
    return {{"kind", "footnote"}, {"label", label}, {"number", number}, {"marks", marks}};
}

// The footnotes source defines, as "number label: text slice".
QStringList footnotes(const QString &source) {
    consistent(source);
    QStringList out;
    for (const QVariant &value : MarkdownParser::parse(source)) {
        const QVariantMap block = value.toMap();
        if (block.value("kind") != "footnote") continue;
        QString shows;
        for (const QVariant &in : block.value("inlines").toList())
            shows += shown(in.toMap());
        out << block.value("number").toString() + ' ' + block.value("label").toString() + ": " + shows + " <"
                   + slice(source, block) + '>';
    }
    return out;
}

void footnoteKinds() {
    const QString remark = "Grouped by ==pause==[^1] and proximity.\n\n[^1]: and by line?\n";
    const QVariantList blocks = plain(MarkdownParser::parse(remark)).toList();
    check(blocks.size() == 2 && slice(remark, blocks.value(0).toMap()) == "Grouped by ==pause==[^1] and proximity."
              && blocks.value(0).toMap().value("inlines").toList()
                     == QVariantList{text("Grouped by "), text("pause", {"HIGHLIGHT"}), marker("1", 1),
                                     text(" and proximity.")},
          "a remark on a highlighted word", blocks);
    check(footnotes(remark) == QStringList{"1 1: and by line? <[^1]: and by line?>"}, "its footnote",
          footnotes(remark));

    const QString order = "b[^b] a[^7] b[^b]\n\n- c[^c]\n\n[^7]: seven\n[^c]: *see*\n[^b]: bee\n";
    check(footnotes(order) == QStringList{"1 b: bee <[^b]: bee>", "2 7: seven <[^7]: seven>", "3 c: see <[^c]: *see*>"},
          "footnotes are numbered by first appearance", footnotes(order));
    check(plain(MarkdownParser::parse(order).value(0).toMap().value("inlines")).toList()
              == QVariantList{text("b"), marker("b", 1), text(" a"), marker("7", 2), text(" b"), marker("b", 1)},
          "references share their footnote's number", MarkdownParser::parse(order).value(0));

    check(footnotes("Levy[^1]\n\n[^1]: tax?") == QStringList{"1 1: tax? <[^1]: tax?>"}, "a one-word definition",
          footnotes("Levy[^1]\n\n[^1]: tax?"));
    const QString list = "- one[^1]\n- [ ] two\n\n[^1]: after the list\n";
    const QVariantList items = MarkdownParser::parse(list);
    check(footnotes(list) == QStringList{"1 1: after the list <[^1]: after the list>"} && items.size() == 3
              && slice(list, items.value(1).toMap()) == "- [ ] two",
          "a definition after a list", items);
    check(footnotes("> q[^1]\n>\n> [^1]: in\n> two lines\n\nafter")
              == QStringList{"1 1: in two lines <[^1]: in\n> two lines>"},
          "a quoted definition", footnotes("> q[^1]\n>\n> [^1]: in\n> two lines\n\nafter"));
    check(footnotes("x[^R&D] y[^e]\n\n[^e]:\n[^R&D]: lab") == QStringList{"1 R&D: lab <[^R&D]: lab>", "2 e:  <[^e]:>"},
          "a label with an ampersand and an empty footnote", footnotes("x[^R&D] y[^e]\n\n[^e]:\n[^R&D]: lab"));
    check(inlines("no definition[^1]") == QVariantList{text("no definition[^1]")}, "an undefined reference is text");
    check(plain(MarkdownParser::parse("==a[^1]==\n\n[^1]: x").value(0).toMap().value("inlines")).toList()
              == QVariantList{text("a", {"HIGHLIGHT"}), marker("1", 1, {"HIGHLIGHT"})},
          "a marker inside a highlight is highlighted");
}

// Markers and definitions leave every other offset alone.
void footnoteSpans() {
    const QString note = "\n\n[^1]: n";
    spans("a ==b==[^1] c" + note, "0-2 | 4-5 | 7-11:1 | 11-13", "HIGHLIGHT 2-7/4-5, FOOTNOTE 7-11/9-10");
    spans("==a[^1] b== c" + note, "2-3 | 3-7:1 | 7-9 | 11-13", "HIGHLIGHT 0-11/2-9, FOOTNOTE 3-7/5-6");
    spans("**[^1]** b" + note, "2-6:1 | 8-10", "STRONG 0-8/2-6, FOOTNOTE 2-6/4-5");
    spans("😀[^1]\n[^1] b" + note, "0-2 | 2-6:1 | 6-7:1 | 7-11:1 | 11-13", "FOOTNOTE 2-6/4-5, FOOTNOTE 7-11/9-10");
    spans("![a[^1]](u) b" + note, "2-3 3-7:1 | 11-13", "IMAGE 0-11/2-7, FOOTNOTE 3-7/5-6");
    spans("> [!note] T[^1] x\n> body" + note, "10-11 | 11-15:1 | 15-17", "FOOTNOTE 11-15/13-14");
    for (const QString definition : {"[^1]: used\nstill used", "[^9]: unused"}) {
        const QString page = "a[^1]\n\n" + definition + "\n\n---\n\nb\n\n[^1]: later";
        check(slice(page, MarkdownParser::parse(page).value(1).toMap()) == "---",
              "a definition is not the break below it in " + page, MarkdownParser::parse(page));
    }
}
} // namespace

// Every block's [start, end) is its source text, through emoji, accents and frontmatter.
static void referenceSlices() {
    QFile file(FIXTURES "/reference.md");
    check(file.open(QIODevice::ReadOnly), "reference.md opens");
    const QString source = QString::fromUtf8(file.readAll());
    consistent(source);
    const QStringList expected = {
        "# Café ☕ reference",
        "Plain, **strong**, *emphasis*, ~~struck~~, ==highlighted==, `code <span>`, a link to [[Other page|another "
        "page]], a [web link](https://example.org) and a tag #reference.  \nAfter a hard break: 😀 naïve façade.",
        "- A bullet item with ünïcödé",
        "1. A nested numbered item",
        "- [x] A finished task 🎉",
        "- [ ] An open task",
        "> A quoted paragraph — with an em dash.",
        "A quoted paragraph — with an em dash.",
        "> [!warning]- Mind the gap 🚧\n> Callout body text.",
        "Callout body text.",
        "```kotlin\nfun main() = println(\"héllo\")\n```",
        "| Name | Status | Count |\n|:-----|:------:|------:|\n| Älpha | *done* | 12 |\n| Beta 😀 | open | 3 |",
        "---",
        "![[diagram.png]]",
        "![[Tasks.base#Open]]",
        "```dataview\nTABLE file.name FROM #reference\n```",
    };
    const QVariantList blocks = preorder(MarkdownParser::parse(source));
    check(blocks.size() == expected.size(), "reference block count", blocks.size());
    QStringList ids;
    for (qsizetype index = 0; index < std::min(blocks.size(), expected.size()); ++index) {
        const QVariantMap block = blocks[index].toMap();
        check(slice(source, block) == expected[index], "reference slice " + QString::number(index),
              slice(source, block));
        const QByteArray hash = QCryptographicHash::hash(expected[index].toUtf8(), QCryptographicHash::Sha256).toHex();
        check(block.value("id") == QString::fromLatin1(hash.left(16)) + "-0", "id is the slice hash",
              block.value("id"));
    }
    const QVariantList twice = MarkdownParser::parse("same\n\nsame");
    check(twice.value(0).toMap().value("id").toString().chopped(1)
                  == twice.value(1).toMap().value("id").toString().chopped(1)
              && twice.value(0).toMap().value("id").toString().endsWith("-0")
              && twice.value(1).toMap().value("id").toString().endsWith("-1"),
          "repeated slices count occurrences", twice);
}

int main() {
    blockKinds();
    inlineKinds();
    provenance();
    footnoteKinds();
    footnoteSpans();
    referenceSlices();
    if (failures) return 1;
    qInfo() << "PASS: parser block kinds, inline kinds, UTF-16 offsets, ids, source spans";
    return 0;
}
