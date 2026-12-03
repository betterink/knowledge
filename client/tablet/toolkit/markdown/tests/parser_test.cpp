#include "MarkdownParser.h"
#include <QtCore/QCryptographicHash>
#include <QtCore/QDebug>
#include <QtCore/QFile>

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

// The single block source parses to, checked for kind and source slice.
static QVariantMap only(const QString &source, const QString &kind, const QString &expectedSlice) {
    const QVariantList blocks = MarkdownParser::parse(source);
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
    QVariantList blocks = MarkdownParser::parse(list);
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
    blocks = MarkdownParser::parse(tasks);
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
    const QVariantList breaks = MarkdownParser::parse("a  \nb<br>c").value(0).toMap().value("inlines").toList();
    check(breaks
              == QVariantList{text("a"), QVariantMap{{"kind", "lineBreak"}}, text("b"),
                              QVariantMap{{"kind", "lineBreak"}}, text("c")},
          "line breaks", breaks);
    check(inlines("&amp; &#233; &#x1F600; &unknown;") == QVariantList{text("& é 😀 &unknown;")}, "entities",
          inlines("&amp; &#233; &#x1F600; &unknown;"));
}

// Every block's [start, end) is its source text, through emoji, accents and frontmatter.
static void referenceSlices() {
    QFile file(FIXTURES "/reference.md");
    check(file.open(QIODevice::ReadOnly), "reference.md opens");
    const QString source = QString::fromUtf8(file.readAll());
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
    referenceSlices();
    if (failures) return 1;
    qInfo() << "PASS: parser block kinds, inline kinds, UTF-16 offsets, ids";
    return 0;
}
