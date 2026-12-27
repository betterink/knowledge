#include "MarkdownParser.h"
#include "third_party/md4c/md4c.h"
#include <QtCore/QCryptographicHash>
#include <QtCore/QHash>
#include <QtCore/QRegularExpression>
#include <algorithm>
#include <array>
#include <functional>
#include <limits>
#include <vector>

using namespace Qt::StringLiterals;

namespace {

enum Mark { Strong, Emphasis, Strike, Highlight, MarkCount };
const std::array<QString, MarkCount> markNames = {u"STRONG"_s, u"EMPHASIS"_s, u"STRIKE"_s, u"HIGHLIGHT"_s};
const QHash<int, QString> frameKinds = {
    {MD_SPAN_STRONG, u"STRONG"_s},  {MD_SPAN_EM, u"EMPHASIS"_s},       {MD_SPAN_DEL, u"STRIKE"_s},
    {MD_SPAN_MARK, u"HIGHLIGHT"_s}, {MD_SPAN_CODE, u"CODE"_s},         {MD_SPAN_A, u"LINK"_s},
    {MD_SPAN_IMG, u"IMAGE"_s},      {MD_SPAN_WIKILINK, u"WIKILINK"_s}, {MD_SPAN_FOOTNOTE_REF, u"FOOTNOTE"_s}};

// Fences an Obsidian plugin draws; they become unsupported blocks, not code.
const QStringList pluginFences = {u"dataview"_s, u"dataviewjs"_s, u"query"_s, u"tasks"_s, u"base"_s};

// Core's LinkUtils pattern, so start, end and raw match Page.links in /v1/workspace.
const QRegularExpression wikilinkPattern(uR"((!?)\[\[([^\[\]\n]+?)\]\])"_s);
const QRegularExpression tagPattern(uR"((?<!\S)#([\p{L}\p{M}\p{N}_/-]*[\p{L}_/-][\p{L}\p{M}\p{N}_/-]*))"_s);
const QRegularExpression calloutPattern(uR"(\[!([^\]\s]+)\]([+-]?)[ \t]*)"_s);
const QRegularExpression breakTag(uR"(^<br\s*/?>$)"_s, QRegularExpression::CaseInsensitiveOption);

struct Wikilink {
    qsizetype start, end;
    QString raw;
    bool embed;
};

// Source behind rendered text, verbatim or one unsplittable run.
struct Segment {
    qsizetype start, end, render;
    bool atomic;
};

void append(std::vector<Segment> &segments, const Segment &segment) {
    Segment *last = segments.empty() ? nullptr : &segments.back();
    if (last && !last->atomic && !segment.atomic && last->end == segment.start) {
        last->end = segment.end;
        last->render += segment.render;
    } else {
        segments.push_back(segment);
    }
}

// Shows each blank run in verbatim text as one space.
void collapse(QString &text, std::vector<Segment> &segments) {
    QString shown;
    std::vector<Segment> kept;
    qsizetype at = 0;
    const auto blank = [&](qsizetype index) { return text[index] == ' ' || text[index] == '\t'; };
    for (const Segment &segment : segments) {
        if (segment.atomic) {
            shown += text.mid(at, segment.render);
            kept.push_back(segment);
            at += segment.render;
            continue;
        }
        for (const qsizetype end = at + segment.render; at < end;) {
            qsizetype next = at;
            while (next < end && blank(next))
                ++next;
            const qsizetype source = segment.start + at - (end - segment.render);
            if (next - at > 1 || (next > at && text[at] == '\t')) {
                shown += ' ';
                kept.push_back({source, source + next - at, 1, true});
            } else {
                next = std::max(next, at + 1);
                shown += text[at];
                append(kept, {source, source + 1, 1, false});
            }
            at = next;
        }
    }
    text = shown;
    segments = kept;
}

// An md4c span or wikilink; its content excludes delimiters.
struct Frame {
    MD_SPANTYPE type;
    qsizetype start = -1, end = -1, contentStart = -1, contentEnd = -1;
    bool autolink = false;
    int piece = -1; // The piece collecting the span's text.
};

// One inline in source order. Text holds verbatim source at [start, end) when start >= 0.
struct Piece {
    enum Kind { Text, Code, Link, Url, Image, Break, Footnote } kind;
    QString text;
    int marks = 0;
    qsizetype start = -1, end = -1;
    QString href;
    int link = -1;
    bool softBreak = false;
    std::vector<Segment> segments;
    unsigned number = 0; // Footnote: its place among the page's footnotes.
};

// An md4c block. first and last bound the source of the text it saw, children excluded.
struct Node {
    MD_BLOCKTYPE type;
    std::vector<Node> children;
    std::vector<Piece> pieces;
    std::vector<Frame> frames;
    qsizetype first = -1, last = -1;
    qsizetype opener = -1; // Fenced code: the info string's position on the opening fence line.
    qsizetype marker = -1; // Task: the position of its [ ] box. Footnote: its first reference.
    int level = 0;
    unsigned start = 1; // Ordered list: its first number. Footnote: its number.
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

// A span event or made-up text awaiting its source.
struct Event {
    int frame;
    bool enter = false;
    MD_TEXTTYPE type = MD_TEXT_NORMAL;
    int piece = -1;
};

// Pass 1: md4c events to a Node tree.
struct Builder {
    const QString &source;
    const char *bytes;
    const char *input; // md4c's input; task mark offsets count from it.
    const std::vector<qsizetype> &utf16;
    const std::vector<Wikilink> &links;
    qsizetype cursor; // End of the source consumed so far.
    std::vector<Node> stack;
    std::array<int, MarkCount> open{};
    int collecting = 0; // Depth of code, link and image spans; their text goes to one piece.
    int lastLink = -1;
    bool fresh = true;                          // The current block has consumed no source yet.
    std::vector<int> spans;                     // Open frames of the current block.
    std::vector<Event> gap;                     // Events since the last consumed source.
    QHash<unsigned, qsizetype> references = {}; // Each footnote's first reference, by number.

    bool blank(qsizetype at) const { return source[at] == ' ' || source[at] == '\t'; }
    qsizetype run(qsizetype at, QChar mark) const {
        while (at < source.size() && source[at] == mark)
            ++at;
        return at;
    }
    // A hard break also takes trailing blanks or a backslash.
    qsizetype breakStart(qsizetype ending, qsizetype floor) const {
        qsizetype start = ending;
        while (start > floor && blank(start - 1))
            --start;
        return start == ending && start > floor && source[start - 1] == '\\' ? start - 1 : start;
    }
    // Source a made-up text event replaces, searched forward.
    std::pair<qsizetype, qsizetype> synthetic(MD_TEXTTYPE type, qsizetype at) const {
        if (type == MD_TEXT_NULLCHAR) {
            const qsizetype nul = source.indexOf(QChar(0), at);
            return {nul, nul + 1};
        }
        qsizetype ending = at;
        while (ending < source.size() && source[ending] != '\n' && source[ending] != '\r')
            ++ending;
        const qsizetype end = ending + (QStringView(source).mid(ending, 2) == u"\r\n" ? 2 : 1);
        return {type == MD_TEXT_BR ? breakStart(ending, at) : ending, end};
    }
    // End of a link's closing bracket and destination or label.
    qsizetype tail(qsizetype at) const {
        const auto spaces = [this](qsizetype from) {
            while (from < source.size() && source[from].isSpace())
                ++from;
            return from;
        };
        const qsizetype after = at + 1;
        if (after < source.size() && source[after] == '[') return source.indexOf(']', after) + 1;
        if (after >= source.size() || source[after] != '(') return after;
        qsizetype end = spaces(after + 1);
        if (end < source.size() && source[end] == '<') {
            while (++end < source.size() && source[end] != '>' && source[end] != '\n')
                end += source[end] == '\\';
            ++end;
        } else {
            for (int depth = 0; end < source.size() && !source[end].isSpace(); ++end) {
                if (source[end] == '\\') ++end;
                else if (source[end] == '(') ++depth;
                else if (source[end] == ')' && depth-- == 0) break;
            }
        }
        const qsizetype title = spaces(end);
        if (title > end && title < source.size() && QStringView(u"\"'(").contains(source[title])) {
            const QChar close = source[title] == '(' ? QChar(')') : source[title];
            for (end = title + 1; end < source.size() && source[end] != close; ++end)
                end += source[end] == '\\';
            ++end;
        }
        end = spaces(end);
        return end < source.size() && source[end] == ')' ? end + 1 : after;
    }
    // End of a frame's opener or closer starting at at.
    qsizetype delimiter(const Frame &frame, bool enter, qsizetype at) const {
        switch (frame.type) {
        case MD_SPAN_EM: return at + 1;
        case MD_SPAN_DEL: return run(at, '~');
        case MD_SPAN_CODE: return run(source.indexOf('`', at), '`');
        case MD_SPAN_A:
            if (frame.autolink) return at + (at < source.size() && source[at] == (enter ? '<' : '>'));
            return enter ? at + 1 : tail(at);
        case MD_SPAN_IMG: return enter ? at + 2 : tail(at);
        default: return at + 2;
        }
    }
    // Start of an opener or made-up text ending at at.
    qsizetype before(const Event &event, qsizetype at) const {
        if (event.frame < 0) {
            if (event.type == MD_TEXT_NULLCHAR) return source.lastIndexOf(QChar(0), at - 1);
            const qsizetype ending = std::max(source.lastIndexOf('\n', at - 1), source.lastIndexOf('\r', at - 1));
            return breakStart(ending > 0 && source[ending] == '\n' && source[ending - 1] == '\r' ? ending - 1 : ending,
                              0);
        }
        const Frame &frame = stack.back().frames[event.frame];
        switch (frame.type) {
        case MD_SPAN_EM: return at - 1;
        case MD_SPAN_DEL:
        case MD_SPAN_CODE: {
            const QChar mark = frame.type == MD_SPAN_DEL ? '~' : '`';
            at = source.lastIndexOf(mark, at - 1) + 1;
            while (at > 0 && source[at - 1] == mark)
                --at;
            return at;
        }
        case MD_SPAN_A:
        case MD_SPAN_IMG:
            if (!event.enter && !frame.autolink) {
                // The nearest ] whose destination or label ends at at.
                qsizetype close = source.lastIndexOf(']', at - 1);
                while (close >= 0 && tail(close) != at)
                    close = source.lastIndexOf(']', close - 1);
                return close;
            }
            if (frame.type == MD_SPAN_IMG) return at - 2;
            return at - (!frame.autolink || (at > 0 && source[at - 1] == (event.enter ? '<' : '>')));
        default: return at - 2;
        }
    }
    // Start of a block's first gap, walking back from next.
    qsizetype gapStart(qsizetype next) const {
        auto event = gap.end();
        if (next < 0) {
            // Without later text, an empty link's [] anchors the walk.
            event = std::find_if(gap.begin(), gap.end(), [this](const Event &candidate) {
                return candidate.frame >= 0 && !candidate.enter
                       && QList{MD_SPAN_A, MD_SPAN_IMG}.contains(stack.back().frames[candidate.frame].type);
            });
            if (event == gap.end()) return cursor;
            next = source.indexOf("[]"_L1, cursor) + 1;
        }
        while (event != gap.begin())
            next = before(*--event, next);
        return next;
    }
    // Places gap delimiters and made-up text before source at next.
    void place(qsizetype next) {
        if (gap.empty()) return;
        Node &node = stack.back();
        qsizetype at = fresh ? gapStart(next) : cursor;
        for (size_t index = 0; index < gap.size(); ++index) {
            const Event &event = gap[index];
            if (event.frame < 0) {
                // md4c repeats a code closer's line ending as a break.
                const Event *last = index > 0 ? &gap[index - 1] : nullptr;
                const bool code =
                    last && last->frame >= 0 && !last->enter && node.frames[last->frame].type == MD_SPAN_CODE;
                const auto [start, end] = synthetic(event.type, code ? node.frames[last->frame].contentEnd : at);
                // A wikilink already shows a NUL inside it.
                if (event.type == MD_TEXT_NULLCHAR && linked(start) && node.pieces[event.piece].kind == Piece::Text)
                    node.pieces[event.piece] = {Piece::Text};
                else if (event.piece >= 0) append(node.pieces[event.piece].segments, {start, end, 1, true});
                see(node, start, end);
                if (end <= at) continue;
                for (at = end;
                     event.type != MD_TEXT_NULLCHAR && at < source.size() && (blank(at) || source[at] == '>');)
                    ++at;
                continue;
            }
            Frame &frame = node.frames[event.frame];
            if (event.enter) {
                frame.start = at;
                const bool code = frame.type == MD_SPAN_CODE;
                at = !code                    ? delimiter(frame, true, at)
                     : index + 1 < gap.size() ? synthetic(gap[index + 1].type, at).first
                                              : next;
                frame.contentStart = at;
            } else {
                frame.contentEnd = at;
                frame.end = at = delimiter(frame, false, at);
                see(node, frame.start, frame.end);
                if (frame.piece < 0) continue;
                // A wikilink already shows the source of spans inside it.
                Piece &piece = node.pieces[frame.piece];
                if (linked(frame.start)) piece = {Piece::Text};
                else if (piece.text.isEmpty())
                    append(piece.segments, {frame.start, frame.end, piece.href.size(), true});
            }
        }
        gap.clear();
        cursor = at;
    }
    bool linked(qsizetype at) const {
        const auto link = std::lower_bound(links.begin(), links.end(), at,
                                           [](const Wikilink &candidate, qsizetype at) { return candidate.end <= at; });
        return link != links.end() && link->start <= at;
    }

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
        node.pieces.back().segments = {{start, end, end - start, false}};
    }

    // A [^label], shown as its footnote's number.
    void addReference(Node &node, const MD_SPAN_FOOTNOTE_REF_DETAIL &reference) {
        // md4c copies a label that holds & or a backslash.
        const qsizetype label = position(reference.label.text);
        const qsizetype start = label < 0 ? source.indexOf("[^"_L1, cursor) : label - 2;
        const qsizetype end = source.indexOf(']', start) + 1;
        place(start);
        fresh = false;
        cursor = end;
        see(node, start, end);
        if (!references.contains(reference.id)) references[reference.id] = start;
        // A wikilink already shows its source.
        if (linked(start)) return;
        const QString number = QString::number(reference.id);
        const Segment segment{start, end, number.size(), true};
        node.frames.push_back({MD_SPAN_FOOTNOTE_REF, start, end, start + 2, end - 1});
        if (collecting > 0) {
            node.pieces.back().text += number;
            append(node.pieces.back().segments, segment);
        } else {
            node.pieces.push_back({Piece::Footnote, {}, marks(), start, end, {}, -1, false, {segment}, reference.id});
        }
    }

    void enterBlock(MD_BLOCKTYPE type, void *detail) {
        place(-1);
        fresh = true;
        Node node{type};
        if (type == MD_BLOCK_H) node.level = int(static_cast<MD_BLOCK_H_DETAIL *>(detail)->level);
        else if (type == MD_BLOCK_OL) node.start = static_cast<MD_BLOCK_OL_DETAIL *>(detail)->start;
        else if (type == MD_BLOCK_TH || type == MD_BLOCK_TD)
            node.align = static_cast<MD_BLOCK_TD_DETAIL *>(detail)->align;
        else if (type == MD_BLOCK_LI) {
            const auto *item = static_cast<MD_BLOCK_LI_DETAIL *>(detail);
            node.task = item->is_task;
            node.checked = item->is_task && (item->task_mark == 'x' || item->task_mark == 'X');
            if (item->is_task) node.marker = position(input + item->task_mark_offset - 1);
        } else if (type == MD_BLOCK_CODE) {
            const auto *code = static_cast<MD_BLOCK_CODE_DETAIL *>(detail);
            node.fence = code->fence_char;
            node.language = attribute(code->lang);
            if (code->info.size > 0) node.opener = position(code->info.text);
        } else if (type == MD_BLOCK_FOOTNOTE_DEF) {
            const auto *footnote = static_cast<MD_BLOCK_FOOTNOTE_DEF_DETAIL *>(detail);
            node.start = footnote->id;
            node.marker = references.value(footnote->id);
            if (const qsizetype label = position(footnote->label.text); label >= 0) {
                cursor = position(footnote->label.text + footnote->label.size) + 2;
                see(node, label - 2, cursor);
            }
        }
        stack.push_back(std::move(node));
    }
    void leaveBlock(MD_BLOCKTYPE type) {
        place(-1);
        fresh = true;
        if (type == MD_BLOCK_DOC) return;
        Node node = std::move(stack.back());
        stack.pop_back();
        stack.back().children.push_back(std::move(node));
    }
    void enterSpan(MD_SPANTYPE type, void *detail) {
        Node &node = stack.back();
        switch (type) {
        case MD_SPAN_FOOTNOTE_REF: return addReference(node, *static_cast<MD_SPAN_FOOTNOTE_REF_DETAIL *>(detail));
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
        Frame frame{type};
        if (type == MD_SPAN_A) frame.autolink = static_cast<MD_SPAN_A_DETAIL *>(detail)->is_autolink;
        if ((type == MD_SPAN_A || type == MD_SPAN_IMG || type == MD_SPAN_CODE) && collecting == 1)
            frame.piece = int(node.pieces.size()) - 1;
        spans.push_back(int(node.frames.size()));
        gap.push_back({spans.back(), true});
        node.frames.push_back(frame);
    }
    void leaveSpan(MD_SPANTYPE type) {
        switch (type) {
        case MD_SPAN_FOOTNOTE_REF: return;
        case MD_SPAN_STRONG: --open[Strong]; break;
        case MD_SPAN_EM: --open[Emphasis]; break;
        case MD_SPAN_DEL: --open[Strike]; break;
        case MD_SPAN_MARK: --open[Highlight]; break;
        case MD_SPAN_CODE:
        case MD_SPAN_A:
        case MD_SPAN_IMG: --collecting; break;
        default: break;
        }
        gap.push_back({spans.back()});
        spans.pop_back();
    }
    void text(MD_TEXTTYPE type, const char *pointer, MD_SIZE size) {
        Node &node = stack.back();
        const qsizetype start = position(pointer), end = position(pointer + size);
        see(node, start, end);
        const QString value = start >= 0 ? source.mid(start, end - start) : QString::fromUtf8(pointer, size);
        if (node.type == MD_BLOCK_CODE || node.type == MD_BLOCK_HTML) {
            node.text += value;
            cursor = std::max(cursor, end);
            return;
        }
        if (start < 0) {
            if (collecting > 0) node.pieces.back().text += value;
            else if (type == MD_TEXT_BR) node.pieces.push_back({Piece::Break});
            else if (type == MD_TEXT_SOFTBR)
                node.pieces.push_back({Piece::Text, u" "_s, marks(), -1, -1, {}, -1, true});
            else if (type == MD_TEXT_NULLCHAR)
                node.pieces.push_back({Piece::Text, QString(QChar::ReplacementCharacter)});
            else if (type != MD_TEXT_HTML) node.pieces.push_back({Piece::Text, value, marks()});
            gap.push_back({-1, false, type, collecting > 0 || type != MD_TEXT_HTML ? int(node.pieces.size()) - 1 : -1});
            return;
        }
        // md4c emits an escape from the character after its backslash.
        const bool escape =
            type == MD_TEXT_NORMAL && size == 1 && start > 0 && source[start - 1] == '\\' && (fresh || cursor < start);
        const QString render = type == MD_TEXT_ENTITY ? entity(value) : value;
        const Segment segment{start - escape, end, render.size(), escape || type == MD_TEXT_ENTITY};
        place(segment.start);
        fresh = false;
        cursor = end;
        if (collecting > 0) {
            node.pieces.back().text += render;
            append(node.pieces.back().segments, segment);
        } else if (type == MD_TEXT_HTML) {
            if (breakTag.match(value).hasMatch())
                node.pieces.push_back({Piece::Break, {}, 0, -1, -1, {}, -1, false, {{start, end, 1, true}}});
        } else if (!segment.atomic) {
            splitLinks(node, start, end);
        } else if (!linked(start)) {
            node.pieces.push_back(
                {Piece::Text, render, marks(), escape ? start : -1, escape ? end : -1, {}, -1, false, {segment}});
        }
    }
    // Text pieces around the wikilinks in [start, end); each link becomes one piece where it first appears.
    void splitLinks(Node &node, qsizetype start, qsizetype end) {
        auto link = std::lower_bound(links.begin(), links.end(), start,
                                     [](const Wikilink &candidate, qsizetype at) { return candidate.end <= at; });
        qsizetype at = start;
        for (; link != links.end() && link->start < end; ++link) {
            if (at < link->start) addText(node, at, link->start);
            const int index = int(link - links.begin());
            if (index != lastLink) {
                // It shows its alias, else its raw target.
                const QString alias = link->raw.section('|', 1);
                const qsizetype close = link->end - 2,
                                open = alias.isEmpty() ? close - link->raw.size() : close - alias.size();
                node.pieces.push_back({Piece::Link, {}, 0, link->start, link->end, {}, index});
                node.pieces.back().segments = {{open, close, close - open, false}};
                node.frames.push_back({MD_SPAN_WIKILINK, link->start, link->end, open, close});
            }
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
    // Whether at opens a footnote definition.
    bool defines(qsizetype at) const {
        return QStringView(source).sliced(at).startsWith("[^"_L1) && source.mid(source.indexOf(']', at), 2) == "]:"_L1;
    }
    // The content of the first line after the cursor that is neither blank nor a footnote definition.
    qsizetype nextLine(int depth) const {
        qsizetype at = cursor;
        if (at > 0 && source[at - 1] != '\n') {
            const qsizetype newline = source.indexOf('\n', at);
            if (newline < 0) return source.size();
            at = newline + 1;
        }
        for (bool defining = false; at < source.size();) {
            const qsizetype content = contentStart(at, depth);
            const bool blank = content >= source.size() || source[content].isSpace();
            // A definition runs to the next blank line.
            defining = !blank && (defining || defines(content));
            if (!blank && !defining) return content;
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

    static QVariantList variant(const std::vector<Segment> &segments) {
        QVariantList out;
        for (const Segment &segment : segments)
            out << QVariantMap{{u"start"_s, segment.start},
                               {u"end"_s, segment.end},
                               {u"renderLength"_s, segment.render},
                               {u"mode"_s, segment.atomic ? u"ATOMIC"_s : u"VERBATIM"_s}};
        return out;
    }
    // Segments behind the next count rendered units, cutting verbatim ones.
    static std::vector<Segment> take(std::vector<Segment> &segments, size_t &next, qsizetype count) {
        std::vector<Segment> out;
        for (; count > 0 && segments[next].render <= count; count -= segments[next++].render)
            out.push_back(segments[next]);
        if (count > 0) {
            Segment &cut = segments[next];
            out.push_back({cut.start, cut.start + count, count, false});
            cut.start += count;
            cut.render -= count;
        }
        return out;
    }
    static QVariantList frames(const std::vector<Frame> &frames, qsizetype from = 0,
                               qsizetype to = std::numeric_limits<qsizetype>::max()) {
        QVariantList out;
        for (const Frame &frame : frames)
            if (frame.start >= from && frame.start < to)
                out << QVariantMap{{u"kind"_s, frameKinds.value(frame.type)},
                                   {u"start"_s, frame.start},
                                   {u"end"_s, frame.end},
                                   {u"contentStart"_s, frame.contentStart},
                                   {u"contentEnd"_s, frame.contentEnd}};
        return out;
    }

    static QStringList names(int marks) {
        QStringList names;
        for (int mark = 0; mark < MarkCount; ++mark)
            if (marks & (1 << mark)) names << markNames[mark];
        return names;
    }
    QVariantList inlines(const std::vector<Piece> &pieces, size_t from = 0) const {
        QVariantList out;
        QString run;
        std::vector<Segment> runSegments;
        size_t next = 0;
        int runMarks = 0;
        const auto text = [&](const QString &value) {
            out << QVariantMap{{u"kind"_s, u"text"_s},
                               {u"text"_s, value},
                               {u"marks"_s, names(runMarks)},
                               {u"segments"_s, variant(take(runSegments, next, value.size()))}};
        };
        const auto flush = [&] {
            qsizetype at = 0;
            for (const QRegularExpressionMatch &tag : tagPattern.globalMatch(run)) {
                if (tag.capturedStart() > at) text(run.mid(at, tag.capturedStart() - at));
                out << QVariantMap{{u"kind"_s, u"tag"_s},
                                   {u"name"_s, tag.captured(1)},
                                   {u"segments"_s, variant(take(runSegments, next, tag.capturedLength()))}};
                at = tag.capturedEnd();
            }
            if (at < run.size()) text(run.mid(at));
            run.clear();
            runSegments.clear();
            next = 0;
        };
        for (size_t index = from; index < pieces.size(); ++index) {
            Piece piece = pieces[index];
            if (piece.kind == Piece::Text || piece.kind == Piece::Url) collapse(piece.text, piece.segments);
            if (piece.kind == Piece::Text) {
                if (piece.marks != runMarks) {
                    flush();
                    runMarks = piece.marks;
                }
                run += piece.text;
                for (const Segment &segment : piece.segments)
                    append(runSegments, segment);
                continue;
            }
            flush();
            QVariantMap item{{u"segments"_s, variant(piece.segments)}};
            if (piece.kind == Piece::Code) item.insert({{u"kind"_s, u"codeSpan"_s}, {u"text"_s, piece.text}});
            else if (piece.kind == Piece::Break) item.insert(u"kind"_s, u"lineBreak"_s);
            else if (piece.kind == Piece::Url || piece.kind == Piece::Image)
                item.insert({{u"kind"_s, u"url"_s}, {u"href"_s, piece.href}, {u"text"_s, piece.text}});
            else if (piece.kind == Piece::Footnote) item.insert(marker(piece));
            else {
                const Wikilink &link = links[piece.link];
                item.insert({{u"kind"_s, u"wikilink"_s},
                             {u"raw"_s, link.raw},
                             {u"alias"_s, alias(link.raw)},
                             {u"start"_s, link.start},
                             {u"end"_s, link.end}});
            }
            out << item;
        }
        flush();
        return out;
    }
    // The label of the [^label] at start.
    QString label(qsizetype start) const { return source.mid(start + 2, source.indexOf(']', start) - start - 2); }
    QVariantMap marker(const Piece &piece) const {
        return {{u"kind"_s, u"footnote"_s},
                {u"label"_s, label(piece.start)},
                {u"number"_s, piece.number},
                {u"marks"_s, names(piece.marks)}};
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
            out << leaf({{u"kind"_s, u"heading"_s},
                         {u"level"_s, node.level},
                         {u"inlines"_s, inlines(node.pieces)},
                         {u"frames"_s, frames(node.frames)}},
                        node.first, node.last, depth);
            break;
        case MD_BLOCK_P: out << paragraph(node, depth); break;
        case MD_BLOCK_QUOTE: out << quote(node, depth); break;
        case MD_BLOCK_UL:
        case MD_BLOCK_OL: list(node, depth, 0, out); break;
        case MD_BLOCK_HR: out << leaf({{u"kind"_s, u"thematicBreak"_s}}, -1, -1, depth); break;
        case MD_BLOCK_CODE: out << code(node, depth); break;
        case MD_BLOCK_TABLE: out << table(node, depth); break;
        case MD_BLOCK_FOOTNOTE_DEF_SECTION: out << blocks(node.children, 0); break;
        case MD_BLOCK_FOOTNOTE_DEF: out << footnote(node); break;
        case MD_BLOCK_HTML: {
            const QVariantMap block = leaf({{u"kind"_s, u"unsupported"_s}}, node.first, node.last, depth);
            if (node.text.trimmed().startsWith("<!--"_L1)) break;
            out << withSlice(block);
            break;
        }
        default: break;
        }
    }
    // A footnote spans its definition, wherever the page holds it.
    QVariantMap footnote(const Node &node) {
        const qsizetype start = source.lastIndexOf("[^"_L1, node.first);
        return place({{u"kind"_s, u"footnote"_s},
                      {u"label"_s, label(start)},
                      {u"number"_s, node.start},
                      {u"reference"_s, node.marker},
                      {u"inlines"_s, inlines(node.pieces)},
                      {u"frames"_s, frames(node.frames)}},
                     start, lineEnd(std::max(node.last - 1, start)));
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
        return leaf(
            {{u"kind"_s, u"paragraph"_s}, {u"inlines"_s, inlines(node.pieces)}, {u"frames"_s, frames(node.frames)}},
            node.first, node.last, depth);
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
                    cells << QVariantMap{{u"inlines"_s, inlines(cell.pieces)}, {u"frames"_s, frames(cell.frames)}};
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
            QVariantMap block{
                {u"level"_s, level}, {u"inlines"_s, inlines(own.pieces)}, {u"frames"_s, frames(own.frames)}};
            if (item.task) {
                block[u"kind"_s] = u"task"_s;
                block[u"checked"_s] = item.checked;
                if (!own.pieces.empty())
                    block[u"marker"_s] = QVariantMap{{u"start"_s, item.marker}, {u"end"_s, item.marker + 3}};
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
                const QString text = piece.text.mid(callout.capturedEnd() - piece.start);
                size_t cut = 0;
                take(piece.segments, cut, piece.text.size() - text.size());
                piece.segments.erase(piece.segments.begin(), piece.segments.begin() + cut);
                piece.text = text;
            }
            title.push_back(piece);
        }
        cursor = std::max(cursor, lineEnd(callout.capturedEnd()));
        QVariantList children;
        // Frames starting on the title line stay with it.
        const qsizetype bodyFrom =
            split < head->pieces.size() ? head->pieces[split].segments.front().end : source.size();
        if (split < head->pieces.size()) {
            const qsizetype body = contentStart(source.indexOf('\n', callout.capturedEnd()) + 1, depth + 1);
            children << place({{u"kind"_s, u"paragraph"_s},
                               {u"inlines"_s, inlines(head->pieces, split + 1)},
                               {u"frames"_s, frames(head->frames, bodyFrom)}},
                              body, lineEnd(std::max(head->last - 1, body)));
        }
        children += blocks(node.children, depth + 1, 1);
        const QString fold = callout.captured(2);
        return place({{u"kind"_s, u"callout"_s},
                      {u"type"_s, callout.captured(1).toLower()},
                      {u"title"_s, inlines(title)},
                      {u"titleFrames"_s, frames(head->frames, 0, bodyFrom)},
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
    Builder builder{source, bytes.constData(), bytes.constData() + bodyByte, utf16, links, body};
    MD_PARSER parser{};
    parser.flags = MD_FLAG_TABLES | MD_FLAG_STRIKETHROUGH | MD_FLAG_TASKLISTS | MD_FLAG_PERMISSIVEAUTOLINKS
                   | MD_FLAG_HIGHLIGHT | MD_FLAG_FOOTNOTES;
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
