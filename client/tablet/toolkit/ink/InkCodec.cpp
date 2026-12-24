#include "InkCodec.h"
#include <QtCore/QCborArray>
#include <QtCore/QCborMap>
#include <algorithm>

namespace {

// Raise when saved fields change, so an older app leaves the record alone.
constexpr int format = 1;

// The saved name of each alternative, in the variant's order.
template <class Variant> constexpr const char *names[] = {nullptr};
template <> constexpr const char *names<Anchor>[] = {"text", "margin"};
template <>
constexpr const char *names<Phase>[] = {"drafting", "queued", "delivered", "unresolved",
                                        "rejected", "stale",  "localOnly"};
template <> constexpr const char *names<Dispatch>[] = {"pending", "attempted", "accepted"};
template <> constexpr const char *names<EditState>[] = {"open", "applying", "dismissed", "outdated"};

// The number above every saved value; enums only grow at the end.
constexpr int count(TextAnchor::Affinity) { return int(TextAnchor::Affinity::After) + 1; }
constexpr int count(Stale::Reason) { return int(Stale::Reason::TextRewritten) + 1; }
constexpr int count(Outdated::Reason) { return int(Outdated::Reason::Superseded) + 1; }

// The saved fields of each type; what its record's key names is left out.
template <class Io> void fields(Io &io, TextAnchor &text) { io(text.offset, text.affinity, text.dx, text.dy); }
template <class Io> void fields(Io &io, MarginAnchor &margin) { io(margin.lineOffset, margin.dx, margin.dy); }
template <class Io> void fields(Io &io, InkStroke &stroke) {
    io(stroke.groupId, stroke.drawnOn, stroke.placedOn, stroke.capture, stroke.anchors);
}
template <class Io> void fields(Io &io, Refusal &refusal) { io(refusal.status, refusal.message); }
template <class Io> void fields(Io &io, Drafting &drafting) { io(drafting.refusal); }
template <class Io> void fields(Io &io, Queued &queued) { io(queued.submissionId); }
template <class Io> void fields(Io &io, Rejected &rejected) { io(rejected.reason); }
template <class Io> void fields(Io &io, Stale &stale) { io(stale.reason); }
template <class Io> void fields(Io &io, Change &change) { io(change.revision, change.phase); }
template <class Io> void fields(Io &io, Member &member) { io(member.groupId, member.revision); }
template <class Io> void fields(Io &io, Accepted &accepted) { io(accepted.jobId, accepted.job); }
// The body never changes, so it has a record of its own.
template <class Io> void fields(Io &io, Submission &entry) {
    io(entry.notePath, entry.baseSourceHash, entry.members, entry.dispatch);
}
template <class Io> void fields(Io &io, Proposal &proposal) {
    io(proposal.id, proposal.strokeIds, proposal.label, proposal.hunks);
}
template <class Io> void fields(Io &io, Applying &applying) { io(applying.proposalId); }
template <class Io> void fields(Io &io, Outdated &outdated) { io(outdated.reason); }
template <class Io> void fields(Io &io, Edit &edit) {
    io(edit.notePath, edit.baseSourceHash, edit.contributors, edit.proposals, edit.state);
}

struct Writer {
    QCborArray saved;
    template <class... Fields> void operator()(Fields &...each) { (saved.append(save(each)), ...); }

    static QCborValue save(int value) { return value; }
    static QCborValue save(qint64 value) { return value; }
    static QCborValue save(qreal value) { return value; }
    static QCborValue save(const QString &value) { return value; }
    static QCborValue save(const QByteArray &value) { return value; }
    static QCborValue save(const QJsonObject &value) { return QCborMap::fromJsonObject(value); }
    static QCborValue save(const QJsonArray &value) { return QCborArray::fromJsonArray(value); }
    template <class Tag> static QCborValue save(const Id<Tag> &id) { return QCborValue(id.uuid); }
    template <class Tag> static QCborValue save(const Key<Tag> &key) { return key.value; }
    template <class Item> static QCborValue save(const std::optional<Item> &item) {
        return item ? save(*item) : QCborValue(nullptr);
    }
    template <class Item> static QCborValue save(const std::vector<Item> &items) { return all(items); }
    template <class Item> static QCborValue save(const std::set<Item> &items) { return all(items); }
    template <class... Each> static QCborValue save(const std::variant<Each...> &variant) {
        static_assert(std::size(names<std::variant<Each...>>) == sizeof...(Each));
        QCborArray saved = std::visit([](const auto &each) { return save(each).toArray(); }, variant);
        saved.prepend(QString(names<std::variant<Each...>>[variant.index()]));
        return saved;
    }
    template <class Value> static QCborValue save(Value value) {
        if constexpr (std::is_enum_v<Value>) return int(value);
        else {
            Writer writer;
            if constexpr (!std::is_empty_v<Value>) fields(writer, value);
            return writer.saved;
        }
    }
private:
    template <class Items> static QCborArray all(const Items &items) {
        QCborArray saved;
        for (const auto &item : items)
            saved.append(save(item));
        return saved;
    }
};

// Reads what Writer saved; ok turns false at anything it would not have written.
struct Reader {
    QCborArray saved;
    bool ok = true;
    template <class... Fields> void operator()(Fields &...each) {
        qsizetype next = 0;
        ok = ok && saved.size() == qsizetype(sizeof...(each));
        if (ok) (read(saved.at(next++), each), ...);
    }

    void read(const QCborValue &value, int &out) { out = int(expect(value.isInteger(), value).toInteger()); }
    void read(const QCborValue &value, qint64 &out) { out = expect(value.isInteger(), value).toInteger(); }
    void read(const QCborValue &value, qreal &out) { out = expect(value.isDouble(), value).toDouble(); }
    void read(const QCborValue &value, QString &out) { out = expect(value.isString(), value).toString(); }
    void read(const QCborValue &value, QByteArray &out) { out = expect(value.isByteArray(), value).toByteArray(); }
    void read(const QCborValue &value, QJsonObject &out) { out = expect(value.isMap(), value).toMap().toJsonObject(); }
    void read(const QCborValue &value, QJsonArray &out) { out = array(value).toJsonArray(); }
    template <class Tag> void read(const QCborValue &value, Id<Tag> &id) {
        id.uuid = expect(value.isUuid(), value).toUuid();
    }
    template <class Tag> void read(const QCborValue &value, Key<Tag> &key) { read(value, key.value); }
    template <class Item> void read(const QCborValue &value, std::optional<Item> &item) {
        if (!value.isNull()) read(value, item.emplace());
    }
    template <class Item> void read(const QCborValue &value, std::vector<Item> &items) {
        for (const QCborValue each : array(value))
            read(each, items.emplace_back());
    }
    template <class Item> void read(const QCborValue &value, std::set<Item> &items) {
        std::vector<Item> each;
        read(value, each);
        items = {each.begin(), each.end()};
    }
    template <class... Each> void read(const QCborValue &value, std::variant<Each...> &variant) {
        QCborArray rest = array(value);
        const QString name = rest.isEmpty() ? QString() : rest.takeFirst().toString();
        qsizetype index = 0;
        const bool known =
            ((name == names<std::variant<Each...>>[index++] ? (read(rest, variant.template emplace<Each>()), true)
                                                            : false)
             || ...);
        ok = ok && known;
    }
    template <class Value> void read(const QCborValue &value, Value &out) {
        if constexpr (std::is_enum_v<Value>) {
            const qint64 number = expect(value.isInteger(), value).toInteger();
            ok = ok && number >= 0 && number < count(Value{});
            out = Value(number);
        } else if constexpr (std::is_empty_v<Value>) {
            ok = ok && array(value).isEmpty();
        } else {
            Reader reader{array(value), ok};
            fields(reader, out);
            ok = reader.ok;
        }
    }
private:
    QCborArray array(const QCborValue &value) { return expect(value.isArray(), value).toArray(); }
    const QCborValue &expect(bool fits, const QCborValue &value) {
        ok = ok && fits;
        return value;
    }
};

const QString clockKey = "clock";
QString named(const char *kind, const QUuid &id) { return kind + id.toString(QUuid::WithoutBraces); }
QString keyOf(const StrokeId &id) { return named("stroke/", id.uuid); }
QString keyOf(const GroupId &id) { return named("group/", id.uuid); }
QString keyOf(const SubmissionId &id) { return named("submission/", id.uuid); }
QString bodyKey(const SubmissionId &id) { return named("body/", id.uuid); }
QString keyOf(const EditId &id) { return "edit/" + id.value; }

template <class Value> InkRecord record(const QString &key, const Value &value, bool unsettled = false) {
    return {key, QCborValue(QCborArray{format, Writer::save(value)}).toCbor(), unsettled};
}
InkRecord removal(const QString &key) { return {key, {}, false}; }

template <class Value> bool unsettled(const Value &) { return false; }
bool unsettled(const Edit &edit) { return std::holds_alternative<Applying>(edit.state); }

template <class Values> void compare(const Values &from, const Values &to, std::vector<InkRecord> &records) {
    for (const auto &[id, value] : from)
        if (!to.count(id)) records.push_back(removal(keyOf(id)));
    for (const auto &[id, value] : to)
        if (const auto saved = from.find(id); saved == from.end() || !(saved->second == value))
            records.push_back(record(keyOf(id), value, unsettled(value)));
}

const Submission *find(const InkState &ink, const SubmissionId &id) {
    const auto entry = std::find_if(ink.outbox.begin(), ink.outbox.end(),
                                    [&](const Submission &each) { return each.requestId == id; });
    return entry != ink.outbox.end() ? &*entry : nullptr;
}

void compareOutboxes(const InkState &from, const InkState &to, std::vector<InkRecord> &records) {
    for (const Submission &entry : from.outbox)
        if (!find(to, entry.requestId))
            for (const QString &key : {keyOf(entry.requestId), bodyKey(entry.requestId)})
                records.push_back(removal(key));
    for (const Submission &entry : to.outbox) {
        const Submission *saved = find(from, entry.requestId);
        if (!saved) records.push_back(record(bodyKey(entry.requestId), entry.body));
        if (!saved || !(*saved == entry)) records.push_back(record(keyOf(entry.requestId), entry, true));
    }
}

using Bodies = std::map<SubmissionId, QByteArray>;

bool read(const InkRecord &record, const QCborValue &value, InkState &ink, Bodies &bodies) {
    Reader reader;
    const QString kind = record.key.section('/', 0, 0), id = record.key.section('/', 1);
    const QUuid uuid = QUuid::fromString(id);
    if (record.key == clockKey) reader.read(value, ink.originMs.emplace());
    else if (kind == "stroke") reader.read(value, ink.strokes[{uuid}]);
    else if (kind == "group") reader.read(value, ink.groups[{uuid}]);
    else if (kind == "submission") reader.read(value, ink.outbox.emplace_back());
    else if (kind == "body") reader.read(value, bodies[{uuid}]);
    else if (kind == "edit") reader.read(value, ink.edits[{id}]);
    else return false;
    if (kind == "stroke") ink.strokes[{uuid}].id = {uuid};
    else if (kind == "group") ink.groups[{uuid}].id = {uuid};
    else if (kind == "submission") ink.outbox.back().requestId = {uuid};
    else if (kind == "edit") ink.edits[{id}].id = {id};
    return reader.ok;
}

// Whether every record that another one relies on is there.
bool whole(const InkState &ink) {
    const auto grouped = [&](const auto &entry) { return ink.groups.count(entry.second.groupId) > 0; };
    const auto submitted = [&](const auto &entry) {
        const auto *queued = std::get_if<Queued>(&entry.second.phase);
        return !queued || find(ink, queued->submissionId);
    };
    const auto proposed = [&](const auto &entry) {
        const Edit &edit = entry.second;
        const auto *applying = std::get_if<Applying>(&edit.state);
        return !applying || std::any_of(edit.proposals.begin(), edit.proposals.end(), [&](const Proposal &each) {
            return each.id == applying->proposalId;
        });
    };
    return std::all_of(ink.strokes.begin(), ink.strokes.end(), grouped)
           && std::all_of(ink.groups.begin(), ink.groups.end(), submitted)
           && std::all_of(ink.edits.begin(), ink.edits.end(), proposed);
}

} // namespace

std::vector<InkRecord> changedRecords(const InkState &from, const InkState &to) {
    std::vector<InkRecord> records;
    if (from.originMs != to.originMs)
        records.push_back(to.originMs ? record(clockKey, *to.originMs) : removal(clockKey));
    compare(from.strokes, to.strokes, records);
    compare(from.groups, to.groups, records);
    compareOutboxes(from, to, records);
    compare(from.edits, to.edits, records);
    return records;
}

std::optional<InkState> readRecords(const std::vector<InkRecord> &records, QString *error) {
    const auto fail = [&](const QString &reason) {
        *error = reason;
        return std::nullopt;
    };
    InkState ink;
    Bodies bodies;
    for (const InkRecord &record : records) {
        QCborParserError parsed;
        const QCborArray saved = QCborValue::fromCbor(record.value, &parsed).toArray();
        const qint64 written = saved.at(0).toInteger();
        if (written > format)
            return fail(QString("%1 has format %2, newer than this app's %3").arg(record.key).arg(written).arg(format));
        if (parsed.error != QCborError::NoError || written != format || saved.size() != 2
            || !read(record, saved.at(1), ink, bodies))
            return fail(record.key + " is unreadable");
    }
    for (Submission &entry : ink.outbox) {
        const auto body = bodies.find(entry.requestId);
        if (body == bodies.end()) return fail(keyOf(entry.requestId) + " has no body");
        entry.body = body->second;
    }
    if (!whole(ink)) return fail("a record that another one relies on is missing");
    return ink;
}
