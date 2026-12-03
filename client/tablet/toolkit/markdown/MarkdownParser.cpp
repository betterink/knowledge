#include "MarkdownParser.h"
#include "third_party/md4c/md4c.h"
#include <QtCore/QCryptographicHash>
#include <QtCore/QHash>
#include <QtCore/QRegularExpression>
#include <algorithm>
#include <array>
#include <functional>
#include <vector>

using namespace Qt::StringLiterals;

namespace {

enum Mark { Strong, Emphasis, Strike, Highlight, MarkCount };
const std::array<QString, MarkCount> markNames = {u"STRONG"_s, u"EMPHASIS"_s, u"STRIKE"_s, u"HIGHLIGHT"_s};

// Fences an Obsidian plugin draws; they become unsupported blocks, not code.
const QStringList pluginFences = {u"dataview"_s, u"dataviewjs"_s, u"query"_s, u"tasks"_s, u"base"_s};

// Core's LinkUtils pattern, so start, end and raw match Page.links in /v1/workspace.
const QRegularExpression wikilinkPattern(uR"((!?)\[\[([^\[\]\n]+?)\]\])"_s);
const QRegularExpression tagPattern(uR"((?<!\S)#([\p{L}\p{N}_/-]*[\p{L}_/-][\p{L}\p{N}_/-]*))"_s);
const QRegularExpression calloutPattern(uR"(\[!([^\]\s]+)\]([+-]?)[ \t]*)"_s);
const QRegularExpression breakTag(uR"(^<br\s*/?>$)"_s, QRegularExpression::CaseInsensitiveOption);

struct Wikilink {
    qsizetype start, end;
    QString raw;
    bool embed;
};

// One inline in source order. Text holds verbatim source at [start, end) when start >= 0.
struct Piece {
    enum Kind { Text, Code, Link, Url, Image, Break } kind;
    QString text;
    int marks = 0;
    qsizetype start = -1, end = -1;
    QString href;
    int link = -1;
    bool softBreak = false;
};

// An md4c block. first and last bound the source of the text it saw, children excluded.
struct Node {
    MD_BLOCKTYPE type;
    std::vector<Node> children;
    std::vector<Piece> pieces;
    qsizetype first = -1, last = -1;
    qsizetype opener = -1; // Fenced code: the info string's position on the opening fence line.
    int level = 0;
    unsigned start = 1;
    bool task = false, checked = false;
    MD_ALIGN align = MD_ALIGN_DEFAULT;
    char fence = 0;
    QString language, text;
};

QString attribute(const MD_ATTRIBUTE &value) { return QString::fromUtf8(value.text, value.size); }

QString entity(const QString &raw) {
    static const QHash<QString, QString> named = {
        {u"&amp;"_s, u"&"_s},   {u"&lt;"_s, u"<"_s},     {u"&gt;"_s, u">"_s},
        {u"&quot;"_s, u"\""_s}, {u"&apos;"_s, u"'"_s},   {u"&nbsp;"_s, QString(QChar(0xA0))},
        {u"&copy;"_s, u"©"_s},  {u"&reg;"_s, u"®"_s},    {u"&mdash;"_s, u"—"_s},
        {u"&ndash;"_s, u"–"_s}, {u"&hellip;"_s, u"…"_s}, {u"&rarr;"_s, u"→"_s},
        {u"&larr;"_s, u"←"_s},  {u"&times;"_s, u"×"_s},  {u"&middot;"_s, u"·"_s},
        {u"&deg;"_s, u"°"_s}};
    if (raw.startsWith("&#"_L1)) {
        const bool hex = raw.size() > 2 && (raw[2] == 'x' || raw[2] == 'X');
        bool ok = false;
        const uint code = raw.mid(hex ? 3 : 2).chopped(1).toUInt(&ok, hex ? 16 : 10);
        return ok && code > 0 && code <= 0x10FFFF ? QString::fromUcs4(reinterpret_cast<const char32_t *>(&code), 1)
                                                  : QString(QChar::ReplacementCharacter);
    }
    return named.value(raw, raw);
}

// Pass 1: md4c events to a Node tree.
struct Builder {
    const QString &source;
    const char *bytes;
    const std::vector<qsizetype> &utf16;
    const std::vector<Wikilink> &links;
    std::vector<Node> stack;
    std::array<int, MarkCount> open{};
    int collecting = 0; // Depth of code, link and image spans; their text goes to one piece.
    int lastLink = -1;

    qsizetype position(const char *pointer) const {
        // md4c may pass pointers outside the buffer; compare before subtracting.
        if (std::less<>{}(pointer, bytes) || !std::less<>{}(pointer, bytes + utf16.size())) return -1;
        return utf16[pointer - bytes];
    }
    int marks() const {
        int bits = 0;
        for (int mark = 0; mark < MarkCount; ++mark)
            if (open[mark]) bits |= 1 << mark;
        return bits;
    }
    void see(Node &node, qsizetype start, qsizetype end) {
        if (start < 0) return;
        node.first = node.first < 0 ? start : std::min(node.first, start);
        node.last = std::max(node.last, end);
    }
    void addText(Node &node, qsizetype start, qsizetype end) {
        node.pieces.push_back({Piece::Text, source.mid(start, end - start), marks(), start, end});
    }

    void enterBlock(MD_BLOCKTYPE type, void *detail) {
        Node node{type};
        if (type == MD_BLOCK_H) node.level = int(static_cast<MD_BLOCK_H_DETAIL *>(detail)->level);
        else if (type == MD_BLOCK_OL) node.start = static_cast<MD_BLOCK_OL_DETAIL *>(detail)->start;
        else if (type == MD_BLOCK_TH || type == MD_BLOCK_TD)
            node.align = static_cast<MD_BLOCK_TD_DETAIL *>(detail)->align;
        else if (type == MD_BLOCK_LI) {
            const auto *item = static_cast<MD_BLOCK_LI_DETAIL *>(detail);
            node.task = item->is_task;
            node.checked = item->is_task && (item->task_mark == 'x' || item->task_mark == 'X');
        } else if (type == MD_BLOCK_CODE) {
            const auto *code = static_cast<MD_BLOCK_CODE_DETAIL *>(detail);
            node.fence = code->fence_char;
            node.language = attribute(code->lang);
            if (code->info.size > 0) node.opener = position(code->info.text);
        }
        stack.push_back(std::move(node));
    }
    void leaveBlock(MD_BLOCKTYPE type) {
        if (type == MD_BLOCK_DOC) return;
        Node node = std::move(stack.back());
        stack.pop_back();
        stack.back().children.push_back(std::move(node));
    }
    void enterSpan(MD_SPANTYPE type, void *detail) {
        Node &node = stack.back();
        switch (type) {
        case MD_SPAN_STRONG: ++open[Strong]; break;
        case MD_SPAN_EM: ++open[Emphasis]; break;
        case MD_SPAN_DEL: ++open[Strike]; break;
        case MD_SPAN_MARK: ++open[Highlight]; break;
        case MD_SPAN_CODE:
            if (collecting++ == 0) node.pieces.push_back({Piece::Code});
            break;
        case MD_SPAN_A:
            if (collecting++ == 0)
                node.pieces.push_back(
                    {Piece::Url, {}, 0, -1, -1, attribute(static_cast<MD_SPAN_A_DETAIL *>(detail)->href)});
            break;
        case MD_SPAN_IMG:
            if (collecting++ == 0)
                node.pieces.push_back(
                    {Piece::Image, {}, 0, -1, -1, attribute(static_cast<MD_SPAN_IMG_DETAIL *>(detail)->src)});
            break;
        default: break;
        }
    }
    void leaveSpan(MD_SPANTYPE type) {
        switch (type) {
        case MD_SPAN_STRONG: --open[Strong]; break;
        case MD_SPAN_EM: --open[Emphasis]; break;
        case MD_SPAN_DEL: --open[Strike]; break;
        case MD_SPAN_MARK: --open[Highlight]; break;
        case MD_SPAN_CODE:
        case MD_SPAN_A:
        case MD_SPAN_IMG: --collecting; break;
        default: break;
        }
    }
    void text(MD_TEXTTYPE type, const char *pointer, MD_SIZE size) {
        Node &node = stack.back();
        const qsizetype start = position(pointer), end = position(pointer + size);
        see(node, start, end);
        const QString value = start >= 0 ? source.mid(start, end - start) : QString::fromUtf8(pointer, size);
        if (node.type == MD_BLOCK_CODE || node.type == MD_BLOCK_HTML) node.text += value;
        else if (collecting > 0) node.pieces.back().text += type == MD_TEXT_ENTITY ? entity(value) : value;
        else if (type == MD_TEXT_BR) node.pieces.push_back({Piece::Break});
        else if (type == MD_TEXT_SOFTBR) node.pieces.push_back({Piece::Text, u" "_s, marks(), -1, -1, {}, -1, true});
        else if (type == MD_TEXT_HTML) {
            if (breakTag.match(value).hasMatch()) node.pieces.push_back({Piece::Break});
        } else if (type == MD_TEXT_ENTITY) node.pieces.push_back({Piece::Text, entity(value), marks()});
        else if (type == MD_TEXT_NULLCHAR) node.pieces.push_back({Piece::Text, QString(QChar::ReplacementCharacter)});
        else if (start < 0) node.pieces.push_back({Piece::Text, value, marks()});
        else splitLinks(node, start, end);
    }
    // Text pieces around the wikilinks in [start, end); each link becomes one piece where it first appears.
    void splitLinks(Node &node, qsizetype start, qsizetype end) {
        auto link = std::lower_bound(links.begin(), links.end(), start,
                                     [](const Wikilink &candidate, qsizetype at) { return candidate.end <= at; });
        qsizetype at = start;
        for (; link != links.end() && link->start < end; ++link) {
            if (at < link->start) addText(node, at, link->start);
            const int index = int(link - links.begin());
            if (index != lastLink) node.pieces.push_back({Piece::Link, {}, 0, link->start, link->end, {}, index});
            lastLink = index;
            at = std::min(end, link->end);
        }
        if (at < end) addText(node, at, end);
    }
};

// Pass 2: the Node tree to wire-schema blocks.
struct Converter {
    const QString &source;
    const std::vector<Wikilink> &links;
    qsizetype cursor; // End of the last placed block; content-less blocks start on the next line after it.
    QHash<QByteArray, int> seen;
    QCryptographicHash hasher{QCryptographicHash::Sha256};

    bool space(qsizetype at) const { return at < source.size() && (source[at] == ' ' || source[at] == '\t'); }
    qsizetype begin(qsizetype at) const { return at > 0 ? source.lastIndexOf('\n', at - 1) + 1 : 0; }
    // A line's content: past indentation and up to depth quote markers.
    qsizetype contentStart(qsizetype lineBegin, int depth) const {
        qsizetype start = lineBegin;
        while (space(start))
            ++start;
        for (int marker = 0; marker < depth && start < source.size() && source[start] == '>'; ++marker)
            for (++start; space(start);)
                ++start;
        return start;
    }
    qsizetype lineStart(qsizetype at, int depth) const { return std::min(contentStart(begin(at), depth), at); }
    // The end of the line holding at, before trailing whitespace.
    qsizetype lineEnd(qsizetype at) const {
        qsizetype end = source.indexOf('\n', at);
        if (end < 0) end = source.size();
        while (end > at && source[end - 1].isSpace())
            --end;
        return end;
    }
    // The content of the first non-blank line after the cursor.
    qsizetype nextLine(int depth) const {
        qsizetype at = cursor;
        if (at > 0 && source[at - 1] != '\n') {
            const qsizetype newline = source.indexOf('\n', at);
            if (newline < 0) return source.size();
            at = newline + 1;
        }
        while (at < source.size()) {
            const qsizetype content = contentStart(at, depth);
            if (content < source.size() && !source[content].isSpace()) return content;
            const qsizetype newline = source.indexOf('\n', at);
            if (newline < 0) break;
            at = newline + 1;
        }
        return source.size();
    }
    QVariantMap place(QVariantMap block, qsizetype start, qsizetype end) {
        cursor = std::max(cursor, end);
        hasher.reset();
        hasher.addData(QStringView(source).mid(start, end - start).toUtf8());
        const QByteArray hash = hasher.result().toHex().left(16);
        block[u"id"_s] = QString::fromLatin1(hash) + '-' + QString::number(seen[hash]++);
        block[u"start"_s] = start;
        block[u"end"_s] = end;
        return block;
    }
    // A leaf spans the lines of the text it saw, or the next line when it saw none.
    QVariantMap leaf(QVariantMap block, qsizetype first, qsizetype last, int depth) {
        const qsizetype start = first >= 0 ? lineStart(first, depth) : nextLine(depth);
        return place(std::move(block), start, lineEnd(first >= 0 ? std::max(last - 1, start) : start));
    }
    static void extent(const Node &node, qsizetype &first, qsizetype &last) {
        if (node.first >= 0) {
            first = first < 0 ? node.first : std::min(first, node.first);
            last = std::max(last, node.last);
        }
        for (const Node &child : node.children)
            extent(child, first, last);
    }

    QVariantList inlines(const std::vector<Piece> &pieces, size_t from = 0) const {
        QVariantList out;
        QString run;
        int runMarks = 0;
        const auto text = [&](const QString &value) {
            QStringList marks;
            for (int mark = 0; mark < MarkCount; ++mark)
                if (runMarks & (1 << mark)) marks << markNames[mark];
            out << QVariantMap{{u"kind"_s, u"text"_s}, {u"text"_s, value}, {u"marks"_s, marks}};
        };
        const auto flush = [&] {
            qsizetype at = 0;
            for (const QRegularExpressionMatch &tag : tagPattern.globalMatch(run)) {
                if (tag.capturedStart() > at) text(run.mid(at, tag.capturedStart() - at));
                out << QVariantMap{{u"kind"_s, u"tag"_s}, {u"name"_s, tag.captured(1)}};
                at = tag.capturedEnd();
            }
            if (at < run.size()) text(run.mid(at));
            run.clear();
        };
        for (size_t index = from; index < pieces.size(); ++index) {
            const Piece &piece = pieces[index];
            if (piece.kind == Piece::Text) {
                if (piece.marks != runMarks) {
                    flush();
                    runMarks = piece.marks;
                }
                run += piece.text;
                continue;
            }
            flush();
            if (piece.kind == Piece::Code) out << QVariantMap{{u"kind"_s, u"codeSpan"_s}, {u"text"_s, piece.text}};
            else if (piece.kind == Piece::Break) out << QVariantMap{{u"kind"_s, u"lineBreak"_s}};
            else if (piece.kind == Piece::Url || piece.kind == Piece::Image)
                out << QVariantMap{{u"kind"_s, u"url"_s}, {u"href"_s, piece.href}, {u"text"_s, piece.text}};
            else {
                const Wikilink &link = links[piece.link];
                out << QVariantMap{{u"kind"_s, u"wikilink"_s},
                                   {u"raw"_s, link.raw},
                                   {u"alias"_s, alias(link.raw)},
                                   {u"start"_s, link.start},
                                   {u"end"_s, link.end}};
            }
        }
        flush();
        return out;
    }
    static QVariant alias(const QString &raw) {
        const QString value = raw.section('|', 1);
        return value.isEmpty() ? QVariant() : QVariant(value);
    }

    QVariantList blocks(const std::vector<Node> &nodes, int depth, size_t from = 0) {
        QVariantList out;
        for (size_t index = from; index < nodes.size(); ++index)
            add(nodes[index], depth, out);
        return out;
    }
    void add(const Node &node, int depth, QVariantList &out) {
        switch (node.type) {
        case MD_BLOCK_H:
            out << leaf({{u"kind"_s, u"heading"_s}, {u"level"_s, node.level}, {u"inlines"_s, inlines(node.pieces)}},
                        node.first, node.last, depth);
            break;
        case MD_BLOCK_P: out << paragraph(node, depth); break;
        case MD_BLOCK_QUOTE: out << quote(node, depth); break;
        case MD_BLOCK_UL:
        case MD_BLOCK_OL: list(node, depth, 0, out); break;
        case MD_BLOCK_HR: out << leaf({{u"kind"_s, u"thematicBreak"_s}}, -1, -1, depth); break;
        case MD_BLOCK_CODE: out << code(node, depth); break;
        case MD_BLOCK_TABLE: out << table(node, depth); break;
        case MD_BLOCK_HTML: {
            const QVariantMap block = leaf({{u"kind"_s, u"unsupported"_s}}, node.first, node.last, depth);
            if (node.text.trimmed().startsWith("<!--"_L1)) break;
            out << withSlice(block);
            break;
        }
        default: break;
        }
    }
    // An unsupported block shows its source.
    QVariantMap withSlice(QVariantMap block) const {
        if (block.value(u"kind"_s) != "unsupported"_L1) return block;
        const qsizetype start = block.value(u"start"_s).toLongLong();
        block[u"text"_s] = source.mid(start, block.value(u"end"_s).toLongLong() - start);
        return block;
    }
    // A paragraph holding only one embed is an embed block; a .base embed is a baseEmbed for the host to fill.
    QVariantMap paragraph(const Node &node, int depth) {
        std::vector<const Piece *> content;
        for (const Piece &piece : node.pieces)
            if (piece.kind != Piece::Text || !piece.text.trimmed().isEmpty()) content.push_back(&piece);
        const Piece *only = content.size() == 1 ? content.front() : nullptr;
        if (only && (only->kind == Piece::Image || (only->kind == Piece::Link && links[only->link].embed))) {
            const QString raw = only->kind == Piece::Image ? only->href : links[only->link].raw;
            QString destination = raw.section('|', 0, 0);
            if (destination.endsWith('\\')) destination.chop(1);
            if (destination.section('#', 0, 0).endsWith(".base"_L1))
                return leaf({{u"kind"_s, u"baseEmbed"_s}, {u"raw"_s, raw}, {u"viewId"_s, QString()}}, node.first,
                            node.last, depth);
            const QString subpath = destination.section('#', 1);
            const QVariant alias = only->kind == Piece::Image
                                       ? (only->text.isEmpty() ? QVariant() : QVariant(only->text))
                                       : Converter::alias(raw);
            return leaf({{u"kind"_s, u"embed"_s},
                         {u"raw"_s, raw},
                         {u"subpath"_s, subpath.isEmpty() ? QVariant() : QVariant(subpath)},
                         {u"alias"_s, alias}},
                        node.first, node.last, depth);
        }
        return leaf({{u"kind"_s, u"paragraph"_s}, {u"inlines"_s, inlines(node.pieces)}}, node.first, node.last, depth);
    }
    // Fenced code spans its fences. The opener holds the info string, or is the line before the first code line.
    QVariantMap code(const Node &node, int depth) {
        QVariantMap block;
        if (pluginFences.contains(node.language.toLower())) {
            block = {{u"kind"_s, u"unsupported"_s}};
        } else {
            QString text = node.text;
            if (text.endsWith('\n')) text.chop(1);
            block = {{u"kind"_s, u"codeBlock"_s},
                     {u"language"_s, node.language.isEmpty() ? QVariant() : QVariant(node.language)},
                     {u"text"_s, text}};
        }
        if (!node.fence) return withSlice(leaf(block, node.first, node.last, depth));
        const qsizetype start = node.opener >= 0  ? lineStart(node.opener, depth)
                                : node.first >= 0 ? contentStart(begin(begin(node.first) - 1), depth)
                                                  : nextLine(depth);
        qsizetype end = node.last >= 0 ? lineEnd(node.last - 1) : lineEnd(start);
        const qsizetype newline = source.indexOf('\n', end);
        if (newline >= 0) {
            const qsizetype close = contentStart(newline + 1, depth);
            if (source.mid(close, 3) == QString(3, QChar::fromLatin1(node.fence))) end = lineEnd(close);
        }
        return withSlice(place(block, start, end));
    }
    QVariantMap table(const Node &node, int depth) {
        static const QHash<int, QString> alignNames = {{MD_ALIGN_DEFAULT, u"NONE"_s},
                                                       {MD_ALIGN_LEFT, u"LEFT"_s},
                                                       {MD_ALIGN_CENTER, u"CENTER"_s},
                                                       {MD_ALIGN_RIGHT, u"RIGHT"_s}};
        QVariantList align, rows;
        QVariantMap header;
        for (const Node &section : node.children)
            for (const Node &row : section.children) {
                QVariantList cells;
                for (const Node &cell : row.children)
                    cells << QVariantMap{{u"inlines"_s, inlines(cell.pieces)}};
                if (section.type == MD_BLOCK_THEAD) {
                    header = {{u"cells"_s, cells}};
                    for (const Node &cell : row.children)
                        align << alignNames.value(cell.align);
                } else {
                    rows << QVariantMap{{u"cells"_s, cells}};
                }
            }
        qsizetype first = -1, last = -1;
        extent(node, first, last);
        return leaf({{u"kind"_s, u"table"_s}, {u"align"_s, align}, {u"header"_s, header}, {u"rows"_s, rows}}, first,
                    last, depth);
    }
    void list(const Node &list, int depth, int level, QVariantList &out) {
        unsigned number = list.start;
        for (const Node &item : list.children) {
            // A tight item holds its text; a loose one holds it in a first paragraph.
            const bool loose = item.pieces.empty() && !item.children.empty() && item.children[0].type == MD_BLOCK_P;
            const Node &own = loose ? item.children[0] : item;
            QVariantMap block{{u"level"_s, level}, {u"inlines"_s, inlines(own.pieces)}};
            if (item.task) {
                block[u"kind"_s] = u"task"_s;
                block[u"checked"_s] = item.checked;
            } else {
                block[u"kind"_s] = u"listItem"_s;
                block[u"ordered"_s] = list.type == MD_BLOCK_OL;
                block[u"number"_s] = list.type == MD_BLOCK_OL ? QVariant(number) : QVariant();
            }
            out << leaf(block, own.first, own.last, depth);
            ++number;
            for (size_t index = loose ? 1 : 0; index < item.children.size(); ++index) {
                const Node &child = item.children[index];
                if (child.type == MD_BLOCK_UL || child.type == MD_BLOCK_OL) this->list(child, depth, level + 1, out);
                else add(child, depth, out);
            }
        }
    }
    // A quote whose first line is [!type] with an optional +/- and title is a callout.
    QVariantMap quote(const Node &node, int depth) {
        qsizetype first = -1, last = -1;
        extent(node, first, last);
        const qsizetype start = first >= 0 ? lineStart(first, depth) : nextLine(depth);
        const Node *head = !node.children.empty() && node.children[0].type == MD_BLOCK_P ? &node.children[0] : nullptr;
        const QRegularExpressionMatch callout =
            head && head->first >= 0
                ? calloutPattern.match(source, lineStart(head->first, depth + 1), QRegularExpression::NormalMatch,
                                       QRegularExpression::AnchorAtOffsetMatchOption)
                : QRegularExpressionMatch();
        if (!callout.hasMatch()) {
            const QVariantList children = blocks(node.children, depth + 1);
            return place({{u"kind"_s, u"quote"_s}, {u"children"_s, children}}, start,
                         children.isEmpty() ? lineEnd(start) : cursor);
        }
        // The title is the first line after the marker; the rest of that paragraph is the first child.
        const size_t split =
            std::find_if(head->pieces.begin(), head->pieces.end(), [](const Piece &piece) { return piece.softBreak; })
            - head->pieces.begin();
        std::vector<Piece> title;
        for (size_t index = 0; index < split; ++index) {
            Piece piece = head->pieces[index];
            if (piece.start >= 0 && piece.start < callout.capturedEnd()) {
                if (piece.end <= callout.capturedEnd()) continue;
                piece.text = piece.text.mid(callout.capturedEnd() - piece.start);
            }
            title.push_back(piece);
        }
        cursor = std::max(cursor, lineEnd(callout.capturedEnd()));
        QVariantList children;
        if (split < head->pieces.size()) {
            const qsizetype body = contentStart(source.indexOf('\n', callout.capturedEnd()) + 1, depth + 1);
            children << place({{u"kind"_s, u"paragraph"_s}, {u"inlines"_s, inlines(head->pieces, split + 1)}}, body,
                              lineEnd(std::max(head->last - 1, body)));
        }
        children += blocks(node.children, depth + 1, 1);
        const QString fold = callout.captured(2);
        return place({{u"kind"_s, u"callout"_s},
                      {u"type"_s, callout.captured(1).toLower()},
                      {u"title"_s, inlines(title)},
                      {u"folded"_s, fold.isEmpty() ? QVariant() : QVariant(fold == "-"_L1)},
                      {u"children"_s, children}},
                     start, cursor);
    }
};

int enterBlock(MD_BLOCKTYPE type, void *detail, void *builder) {
    static_cast<Builder *>(builder)->enterBlock(type, detail);
    return 0;
}
int leaveBlock(MD_BLOCKTYPE type, void *, void *builder) {
    static_cast<Builder *>(builder)->leaveBlock(type);
    return 0;
}
int enterSpan(MD_SPANTYPE type, void *detail, void *builder) {
    static_cast<Builder *>(builder)->enterSpan(type, detail);
    return 0;
}
int leaveSpan(MD_SPANTYPE type, void *, void *builder) {
    static_cast<Builder *>(builder)->leaveSpan(type);
    return 0;
}
int text(MD_TEXTTYPE type, const MD_CHAR *pointer, MD_SIZE size, void *builder) {
    static_cast<Builder *>(builder)->text(type, pointer, size);
    return 0;
}

// Where the body starts: after a leading --- ... --- frontmatter block, else 0.
qsizetype bodyStart(const QString &source) {
    static const QRegularExpression frontmatter(uR"(\A---[ \t]*\r?\n(?:.*\r?\n)*?---[ \t]*(?:\r?\n|\z))"_s);
    const QRegularExpressionMatch match = frontmatter.match(source);
    return match.hasMatch() ? match.capturedEnd() : 0;
}

} // namespace

QVariantList MarkdownParser::parse(const QString &source) {
    const QByteArray bytes = source.toUtf8();
    // UTF-8 byte offset to UTF-16 index; md4c reports pointers into bytes.
    std::vector<qsizetype> utf16(bytes.size() + 1);
    for (qsizetype at = 0, unit = 0; at <= bytes.size();) {
        if (at == bytes.size()) {
            utf16[at++] = unit;
            break;
        }
        const uchar lead = uchar(bytes[at]);
        const int length = lead < 0x80 ? 1 : lead >= 0xF0 ? 4 : lead >= 0xE0 ? 3 : 2;
        for (int byte = 0; byte < length && at + byte < bytes.size(); ++byte)
            utf16[at + byte] = unit;
        unit += length == 4 ? 2 : 1;
        at += length;
    }
    std::vector<Wikilink> links;
    for (const QRegularExpressionMatch &match : wikilinkPattern.globalMatch(source))
        links.push_back({match.capturedStart(), match.capturedEnd(), match.captured(2), !match.captured(1).isEmpty()});

    const qsizetype body = bodyStart(source);
    const qsizetype bodyByte = QStringView(source).left(body).toUtf8().size();
    Builder builder{source, bytes.constData(), utf16, links};
    MD_PARSER parser{};
    parser.flags =
        MD_FLAG_TABLES | MD_FLAG_STRIKETHROUGH | MD_FLAG_TASKLISTS | MD_FLAG_PERMISSIVEAUTOLINKS | MD_FLAG_HIGHLIGHT;
    parser.enter_block = enterBlock;
    parser.leave_block = leaveBlock;
    parser.enter_span = enterSpan;
    parser.leave_span = leaveSpan;
    parser.text = text;
    if (md_parse(bytes.constData() + bodyByte, MD_SIZE(bytes.size() - bodyByte), &parser, &builder) != 0
        || builder.stack.size() != 1)
        return {};
    Converter converter{source, links, body};
    return converter.blocks(builder.stack.front().children, 0);
}
