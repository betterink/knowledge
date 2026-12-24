#include "InkCodec.h"
#include "TestSupport.h"
#include <QtCore/QCborArray>
#include <algorithm>

namespace {

template <class T> T id(const char *name) { return T{QUuid::createUuidV5(QUuid(), QString(name))}; }

const StrokeId A = id<StrokeId>("a"), B = id<StrokeId>("b");
const SubmissionId S = id<SubmissionId>("s"), T = id<SubmissionId>("t"), U = id<SubmissionId>("u");
const ProposalId P{"p"}, Q{"q"};
const QByteArray bytes("{\"png\":\"\0\xff\"}", 11);

// Ink holding every alternative of every variant and every enum value.
InkState everything() {
    const std::vector<Phase> phases{Drafting{},
                                    Drafting{Refusal{409, "Source changed"}},
                                    Queued{S},
                                    Queued{T},
                                    Queued{U},
                                    Delivered{},
                                    Unresolved{},
                                    Rejected{"unsupported_target"},
                                    Stale{Stale::Reason::TextDeleted},
                                    Stale{Stale::Reason::TextRewritten},
                                    LocalOnly{}};
    InkState ink;
    ink.originMs = 1'766'000'000'123;
    for (size_t i = 0; i < phases.size(); ++i) {
        const GroupId group = id<GroupId>(QByteArray::number(qulonglong(i)).constData());
        ink.groups[group] = {group, int(i) + 1, phases[i]};
    }
    const GroupId first = ink.groups.begin()->first;
    const QJsonObject sample{{"x", 12.0}, {"y", 0.1}, {"pressure", 1e-9}, {"elapsedMs", 1.0 / 3}};
    ink.strokes[A] = {A,
                      first,
                      "s1",
                      {{"points", QJsonArray{sample}}, {"path", "Café \U0001F58A.md"}, {"anchors", QJsonArray{{}}}},
                      {TextAnchor{0, TextAnchor::Affinity::Before, -0.0, 1.5},
                       TextAnchor{9, TextAnchor::Affinity::After, 2, 1.0 / 3}, std::nullopt, MarginAnchor{7, -30, 6}},
                      "s2"};
    ink.strokes[B] = {B, first, "s1", {}, {}, "s1"};
    const std::vector<Member> members{{first, 3}, {id<GroupId>("1"), 1}};
    // Their order is not the order of their IDs.
    ink.outbox = {{U, "Notes/a.md", "s1", members, bytes, Pending{}},
                  {S, "Notes/a.md", "s1", members, "body", Attempted{}},
                  {T, "Notes/a.md", "s1", {}, {}, Accepted{{"job"}, bytes}}};
    const QJsonArray hunks{QJsonObject{{"startLine", 2}, {"before", QJsonArray{"a"}}, {"after", QJsonArray{}}}};
    const std::vector<Proposal> choices{{P, {A, B}, "x", hunks}, {Q, {}, {}, {}}};
    const std::vector<EditState> states{Open{},
                                        Applying{Q},
                                        Dismissed{},
                                        Outdated{Outdated::Reason::Spent},
                                        Outdated{Outdated::Reason::Stale},
                                        Outdated{Outdated::Reason::Conflict},
                                        Outdated{Outdated::Reason::Dismissed},
                                        Outdated{Outdated::Reason::Superseded}};
    for (const EditState &state : states) {
        const EditId edit{QString("e/%1").arg(ink.edits.size())};
        ink.edits[edit] = {edit, "Notes/a.md", "s1", members, choices, state};
    }
    return ink;
}

QStringList keys(const std::vector<InkRecord> &records) {
    QStringList keys;
    for (const InkRecord &record : records)
        keys << (record.value.isNull() ? "-" : "") + record.key.section('/', 0, 0) + (record.unsettled ? "!" : "");
    return keys;
}

void roundTrips() {
    const InkState ink = everything();
    const std::vector<InkRecord> records = changedRecords({}, ink);
    QString error;
    const auto read = readRecords(records, &error);
    check(read == ink, "every kind of ink reads back as it was saved " + error);
    check(read && read->outbox.at(0).body == bytes && std::get<Accepted>(read->outbox.at(2).dispatch).job == bytes,
          "request and job bytes are kept exactly");
    check(changedRecords(ink, ink).empty(), "unchanged ink saves nothing");
    check(readRecords({}, &error) == InkState{}, "no records are empty ink");
    const std::vector<InkRecord> removed = changedRecords(ink, {});
    check(removed.size() == records.size()
              && std::all_of(removed.begin(), removed.end(), [](const auto &each) { return each.value.isNull(); }),
          "emptied ink removes every record");
}

void savesOnlyChanges() {
    const auto draw = [](const StrokeId &stroke, const char *group) {
        return Draw{{stroke, id<GroupId>(group), "s1", {}, {}}};
    };
    const auto step = [](InkState &ink, const InkAction &action) {
        const InkState from = ink;
        ink = reduce(ink, action);
        return keys(changedRecords(from, ink));
    };
    InkState ink;
    check(step(ink, draw(A, "g")) == QStringList{"stroke", "group"}, "a new stroke saves itself and its group");
    check(step(ink, draw(B, "h")) == QStringList{"stroke", "group"}, "another stroke leaves the first alone");
    const Queue queue{S, "a.md", "s1", {{id<GroupId>("g"), 1}, {id<GroupId>("h"), 1}}, "body"};
    check(step(ink, queue) == QStringList{"group", "group", "body", "submission!"},
          "queueing saves the body and work to resume");
    check(step(ink, Attempt{S}) == QStringList{"submission!"}, "an attempt does not rewrite the body");
    step(ink, Accept{S, {"job"}, "{}"});
    const Recognised result{{"r"}, {{{"e"}, {{P, {A}, {}, {}}}}}, {}};
    check(step(ink, Deliver{S, {{id<GroupId>("g"), 1, result}, {id<GroupId>("h"), 1, Unresolved{}}}})
              == QStringList{"group", "group", "-submission", "-body", "edit"},
          "a delivery retires the submission and saves its edits together");
    check(step(ink, Apply{{"e"}, P}) == QStringList{"edit!"}, "an edit being applied is work to resume");
    check(step(ink, Receipt{P, ProposalState::Applied, {A}}) == QStringList{"-stroke", "-group", "-edit"},
          "a receipt removes the applied ink and its edit together");
}

// Replaces one record's value.
std::vector<InkRecord> with(std::vector<InkRecord> records, const QString &kind, const QByteArray &value) {
    std::find_if(records.begin(), records.end(), [&](const InkRecord &each) {
        return each.key.startsWith(kind);
    })->value = value;
    return records;
}

void reportsUnreadable() {
    const std::vector<InkRecord> records = changedRecords({}, everything());
    QString error;
    const QByteArray newer = QCborValue(QCborArray{2, QCborArray{1, "new"}}).toCbor();
    check(!readRecords(with(records, "group", newer), &error) && error.contains("newer"),
          "a record from a newer app is reported");
    for (const char *kind : {"clock", "stroke", "group", "submission", "body", "edit"}) {
        const auto original = std::find_if(records.begin(), records.end(), [&](const InkRecord &each) {
                                  return each.key.startsWith(kind);
                              })->value;
        const QByteArray unknown = QCborValue(QCborArray{1, QCborArray{1, QCborArray{"unheard"}}}).toCbor();
        for (const QByteArray &value : {QByteArray(), QByteArray("junk"), original.chopped(1), unknown}) {
            error.clear();
            check(!readRecords(with(records, kind, value), &error) && error.contains(kind),
                  QString("a damaged %1 is reported").arg(kind));
        }
    }
    for (const char *kind : {"group", "submission", "body"}) {
        std::vector<InkRecord> partial = records;
        partial.erase(std::remove_if(partial.begin(), partial.end(),
                                     [&](const InkRecord &each) { return each.key.startsWith(kind); }),
                      partial.end());
        check(!readRecords(partial, &error), QString("ink missing its %1 records is reported").arg(kind));
    }
    InkState dangling = everything();
    dangling.edits.begin()->second.state = Applying{ProposalId{"gone"}};
    check(!readRecords(changedRecords({}, dangling), &error), "an edit applying an unknown proposal is reported");
}

} // namespace

int main() {
    roundTrips();
    savesOnlyChanges();
    reportsUnreadable();
    return failures ? 1 : 0;
}
