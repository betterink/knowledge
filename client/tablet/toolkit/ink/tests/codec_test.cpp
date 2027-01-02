#include "InkCodec.h"
#include "TestSupport.h"
#include <QtCore/QCborArray>
#include <algorithm>

namespace {

template <class T> T id(const char *name) { return T{QUuid::createUuidV5(QUuid(), QString(name))}; }

const StrokeId A = id<StrokeId>("a"), B = id<StrokeId>("b");
const SubmissionId S = id<SubmissionId>("s"), T = id<SubmissionId>("t"), U = id<SubmissionId>("u");
const ApplicationId L = id<ApplicationId>("l");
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
                                    LocalOnly{},
                                    Applied{}};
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
    const GroupId struck = ink.groups.rbegin()->first;
    ink.strikes[struck] = {struck, 3, qsizetype(1) << 40, "s2"};
    ink.blockEdits[first] = {first, 0, 4, qsizetype(1) << 40, "s2"};
    ink.blockEdits[struck] = {struck, 3, 9, std::nullopt, "s1"};
    const std::vector<Member> members{{first, 3}, {id<GroupId>("1"), 1}};
    // Their order is not the order of their IDs.
    ink.outbox = {{U, "Notes/a.md", "s1", members, bytes, Pending{}},
                  {S, "Notes/a.md", "s1", members, "body", Attempted{}},
                  {T, "Notes/a.md", "s1", {}, {}, Accepted{{"job"}, bytes}}};
    const QJsonArray hunks{QJsonObject{{"startLine", 2}, {"before", QJsonArray{"a"}}, {"after", QJsonArray{}}}};
    const std::vector<Proposal> choices{{P, {A, B}, "x", hunks, {{3, 7, "Café"}, {9, 9, {}}}}, {Q, {}, {}, {}}};
    std::vector<EditState> states{Open{}, Applying{Q}, Applying{Q, L}, Dismissed{}};
    for (int reason = 0; reason <= int(Outdated::Reason::Superseded); ++reason)
        states.push_back(Outdated{Outdated::Reason(reason)});
    for (const EditState &state : states) {
        const EditId edit{QString("e/%1").arg(ink.edits.size())};
        ink.edits[edit] = {edit, "Notes/a.md", "s1", members, choices, state, "s2"};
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

// Records as format 1 saved them, whose edits had neither replacements nor placedOn.
void readsFormatOne() {
    const GroupId group = id<GroupId>("g");
    const auto saved = [](const QString &key, const QCborValue &value) {
        return InkRecord{key, QCborValue(QCborArray{1, value}).toCbor()};
    };
    const QCborArray members{QCborArray{QCborValue(group.uuid), 2}};
    const QCborArray proposals{QCborArray{"p", QCborArray{QCborValue(A.uuid)}, "x", QCborArray{}},
                               QCborArray{"q", QCborArray{}, "", QCborArray{}}};
    const auto edit = [&](const QCborValue &proposals) {
        return saved("edit/e", QCborArray{"a.md", "s1", members, proposals, QCborArray{"open"}});
    };
    QString error;
    const auto read = readRecords(
        {saved("clock", 5),
         saved("group/" + group.uuid.toString(QUuid::WithoutBraces), QCborArray{2, QCborArray{"delivered"}}),
         edit(proposals)},
        &error);
    InkState ink;
    ink.originMs = 5;
    ink.groups[group] = {group, 2, Delivered{}};
    ink.edits[{"e"}] = {{"e"}, "a.md", "s1", {{group, 2}}, {{P, {A}, "x", {}}, {Q, {}, {}, {}}}, Open{}, "s1"};
    check(read == ink, "ink saved in format 1 still loads, its edits placed on their base " + error);
    for (const QCborValue &damaged :
         {QCborValue("junk"), QCborValue(QCborArray{"p"}), QCborValue(QCborArray{QCborArray{}})})
        check(!readRecords({edit(damaged)}, &error), "a damaged format 1 edit is reported");
}

// Format 2 named no list in an edit being applied.
void readsFormatTwo() {
    const QCborArray proposals{QCborArray{"p", QCborArray{}, "", QCborArray{}, QCborArray{}}};
    const auto read = [&](const QCborArray &state) {
        const QCborArray edit{"a.md", "s1", QCborArray{}, proposals, state, "s2"};
        QString error;
        return readRecords({{"edit/e", QCborValue(QCborArray{2, edit}).toCbor()}}, &error);
    };
    InkState ink;
    ink.edits[{"e"}] = {{"e"}, "a.md", "s1", {}, {{P, {}, {}, {}}}, Applying{P}, "s2"};
    check(read({"applying", "p"}) == ink, "an edit format 2 was applying is still applying, alone");
    ink.edits.at({"e"}).state = Dismissed{};
    check(read({"dismissed"}) == ink, "every other edit of format 2 loads unchanged");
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
    check(step(ink, queue) == QStringList{"group", "group", "submission!", "body"},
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
    Draw restarted = draw(A, "g");
    restarted.originMs = 5;
    check(step(ink, StartClock{9}) == QStringList{"clock"}
              && step(ink, restarted) == QStringList{"clock", "stroke", "group"},
          "a restarted clock is saved with the stroke drawn from it");
    const GroupId struck = id<GroupId>("struck"), rest = id<GroupId>("rest");
    check(step(ink, Restrike{{}, {{struck, 3, 7, "s1"}}}) == QStringList{"strike", "group"},
          "a new strike saves itself and its group");
    check(step(ink, Restrike{{struck}, {{rest, 3, 4, "s1"}}}) == QStringList{"-strike", "strike", "-group", "group"},
          "a trimmed strike is replaced in one save");
    ink.strikes[rest].placedOn = "s2";
    ink.groups[rest].phase = Delivered{};
    ink.edits[{"e"}] = {{"e"}, "a.md", "s2", {{rest, 1}}, {{Q, {}, {}, {}}}, Applying{Q}};
    check(step(ink, Receipt{Q, ProposalState::Applied, {}}) == QStringList{"group", "-edit"},
          "a strike's receipt saves its phase and removes its edit together");
    check(step(ink, Rebase{"s2", "s3", {{3, 4, 0}}, {Q}}) == QStringList{"-strike", "-group"},
          "a rebase removes an applied strike and its group together");
    const GroupId block = id<GroupId>("block");
    check(step(ink, EditBlock{{block, 3, 7, 9, "s3"}}) == QStringList{"block", "group"},
          "a new block edit saves itself and its group");
    check(step(ink, Withdraw{block}) == QStringList{"-block", "-group"},
          "a withdrawn block edit is removed with its group");
}

void reportsUnreadable() {
    const std::vector<InkRecord> records = changedRecords({}, everything());
    const QByteArray newer = QCborValue(QCborArray{4, QCborArray{1, "new"}}).toCbor();
    const QByteArray unknown = QCborValue(QCborArray{1, QCborArray{1, QCborArray{"unheard"}}}).toCbor();
    for (size_t i = 0; i < records.size(); ++i)
        for (const QByteArray &value : {newer, unknown, QByteArray("junk"), records[i].value.chopped(1)}) {
            std::vector<InkRecord> damaged = records;
            damaged[i].value = value;
            QString error;
            check(!readRecords(damaged, &error) && error.startsWith(records[i].key)
                      && error.contains("newer") == (value == newer),
                  "a damaged or newer record is reported: " + records[i].key);
        }
}

} // namespace

int main() {
    roundTrips();
    readsFormatOne();
    readsFormatTwo();
    savesOnlyChanges();
    reportsUnreadable();
    return failures ? 1 : 0;
}
