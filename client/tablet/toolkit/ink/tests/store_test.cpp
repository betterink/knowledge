#include "InkCodec.h"
#include "InkStore.h"
#include "TestSupport.h"
#include <QtCore/QCoreApplication>
#include <QtCore/QDebug>
#include <QtQml/QQmlComponent>
#include <QtQml/QQmlEngine>
#include <QtQml/QQmlExtensionPlugin>
#include <algorithm>
#include <memory>

Q_IMPORT_QML_PLUGIN(Ink_StrokesPlugin)

namespace {

constexpr auto source = R"qml(
        import QtQml
        import Ink.Strokes

        QtObject {
            id: test
            property int notifications: 0
            readonly property string strokeId: "0b6f8c3e-6a1f-4f7e-9a8e-1f2d3c4b5a69"
            readonly property string groupId: "7d1e2f3a-4b5c-4d6e-8f70-8192a3b4c5d6"
            readonly property var capture: ({ id: strokeId, sourceHash: "s1", points: [{ x: 1, y: 2, pressure: 0.5 }] })
            readonly property var legacy: [{ id: "block-1", x: 3, y: 4 }, null]
            readonly property var typed: [{ affinity: "before", dx: 1.5, dy: -2, kind: "text", offset: 4 },
                                          { dx: -30, dy: 6, kind: "margin", lineOffset: 0 }, null]
            readonly property var malformed: [{ affinity: "after", dx: 0, dy: 0, kind: "text" },
                                              { affinity: "after", dx: 0, dy: 0, kind: "text", offset: -1 },
                                              { affinity: "after", dx: 0, dy: 0, kind: "text", offset: 1.5 },
                                              { affinity: "after", dx: 0, dy: 0, kind: "text", offset: "4" },
                                              { affinity: "sideways", dx: 0, dy: 0, kind: "text", offset: 4 },
                                              { dx: 0, dy: 0, kind: "text", offset: 4 },
                                              { affinity: "after", dy: 0, kind: "text", offset: 4 },
                                              { affinity: "after", dx: 0, dy: "1", kind: "text", offset: 4 },
                                              { dx: 0, dy: 0, kind: "margin" },
                                              { dx: 0, dy: 0, kind: "margin", lineOffset: -2 },
                                              { dx: 0, kind: "margin", lineOffset: 0 }]
            property InkStore ink: InkStore {
                onChanged: test.notifications++
            }

            function run(): string {
                if (ink.strokes.length !== 0 || ink.originMs !== undefined)
                    return "ink should start empty"
                ink.startClock(5)
                ink.startClock(9)
                if (ink.originMs !== 5 || notifications !== 1)
                    return "the first clock start should win and notify once"
                ink.draw(capture, groupId)
                ink.draw(capture, groupId)
                const stroke = ink.strokes[0]
                if (ink.strokes.length !== 1 || notifications !== 2 || stroke.id !== strokeId
                        || stroke.groupId !== groupId || stroke.points[0].y !== 2)
                    return "drawing should add one stroke with its id and group and notify once"
                ink.erase([strokeId])
                ink.erase([strokeId])
                if (ink.strokes.length !== 0 || notifications !== 3)
                    return "erasing should remove the stroke and notify once"
                const legacyId = "5c2a9e41-7b3d-4f60-8e1a-2d4c6b8f0a13"
                const find = id => ink.strokes.find(stroke => stroke.id === id)
                ink.draw(Object.assign({}, capture, { anchors: typed }), groupId)
                ink.draw(Object.assign({}, capture, { id: legacyId, anchors: legacy }), groupId)
                if (JSON.stringify(find(strokeId).anchors) !== JSON.stringify(typed)
                        || JSON.stringify(find(legacyId).anchors) !== JSON.stringify(legacy))
                    return "typed and legacy anchors should round-trip unchanged"
                ink.rebase("s1", "s2", [{ start: 0, end: 0, length: 3 }], [])
                ink.rebase("s1", "s2", [{ start: 0, end: 0, length: 3 }], [])
                const moved = find(strokeId)
                if (notifications !== 6 || moved.sourceHash !== "s2" || moved.drawnOn !== "s1"
                        || moved.anchors[0].offset !== 7 || moved.anchors[1].lineOffset !== 3
                        || JSON.stringify(find(legacyId).anchors) !== JSON.stringify(legacy))
                    return "rebasing should place typed anchors on the new source once and keep legacy anchors"
                for (const splices of [[], [{}], [null], [3], [[0, 0, 1]], [{ end: 0, length: 0 }],
                                       [{ start: 0, length: 0 }], [{ start: 0, end: 0 }],
                                       [{ start: "0", end: 0, length: 0 }], [{ start: 0, end: null, length: 0 }],
                                       [{ start: 0, end: 0, length: true }], [{ start: 0.5, end: 1, length: 0 }],
                                       [{ start: 0, end: 1.5, length: 0 }], [{ start: 0, end: 0, length: 2.5 }],
                                       [{ start: -1, end: 0, length: 0 }], [{ start: 2, end: 1, length: 0 }],
                                       [{ start: 0, end: 0, length: -1 }],
                                       [{ start: 0, end: 4, length: 0 }, { start: 2, end: 5, length: 0 }],
                                       [{ start: 5, end: 5, length: 1 }, { start: 0, end: 0, length: 1 }]]) {
                    ink.rebase("s2", "s3", splices, [])
                    if (notifications !== 6 || find(strokeId).sourceHash !== "s2")
                        return "invalid splices should dispatch nothing: " + JSON.stringify(splices)
                }
                const unhashedId = "3f8e2d1c-5b4a-4e9f-8d7c-6b5a4f3e2d1c"
                ink.draw({ id: unhashedId, points: capture.points }, groupId)
                ink.rebase("", "s3", [{ start: 0, end: 0, length: 3 }], [])
                ink.rebase("s2", "", [{ start: 0, end: 0, length: 3 }], [])
                if (notifications !== 7 || find(unhashedId).sourceHash !== "" || find(strokeId).sourceHash !== "s2")
                    return "a rebase from or onto no source should dispatch nothing"
                if ("stale" in find(strokeId) || find(strokeId).accepts !== "convertible")
                    return "ink that is not stale should take convertible strokes and report no reason"
                const localId = "9a3c1e57-2d4b-4c6f-8e1a-3b5d7f9a1c2e"
                const localGroup = "4e6a8c0e-1f3b-4d5f-9a7c-2e4f6a8c0e1b"
                ink.draw(Object.assign({}, capture, { id: localId, sourceHash: "s2", anchors: typed }), localGroup, true)
                ink.rebase("s2", "s3", [{ start: 0, end: 8, length: 0 }], [])
                ink.rebase("s2", "s3", [{ start: 0, end: 8, length: 0 }], [])
                if (notifications !== 9 || find(strokeId).stale !== "textDeleted" || find(strokeId).accepts !== "nothing")
                    return "deleting the text under ink should notify once, report the reason and close the group"
                if (find(localId)?.accepts !== "localOnly" || "stale" in find(localId))
                    return "local-only ink should take only local-only strokes and never go stale"
                const malformedId = "6d8f0b2c-4e6a-4c8e-9b1d-5f7a9c1e3b5d"
                ink.draw(Object.assign({}, capture, { id: malformedId, sourceHash: "s3", anchors: malformed }), groupId)
                ink.rebase("s3", "s4", [{ start: 0, end: 0, length: 3 }], [])
                if (find(malformedId).sourceHash !== "s4"
                        || JSON.stringify(find(malformedId).anchors) !== JSON.stringify(malformed))
                    return "malformed anchors should parse as none and never move"
                return strike()
            }

            property InkStore struck: InkStore {}

            function strike(): string {
                const inkedId = "5c2a9e41-7b3d-4f60-8e1a-2d4c6b8f0a13"
                const otherId = "3f8e2d1c-5b4a-4e9f-8d7c-6b5a4f3e2d1c"
                const range = { groupId: groupId, start: 3, end: 7, placedOn: "s1" }
                const shows = strike => JSON.stringify(struck.strikes)
                        === JSON.stringify([strike].map(({ end, groupId, phase, placedOn, reason, start }) =>
                                                        ({ end, groupId, phase, placedOn, reason, start })))
                struck.draw(Object.assign({}, capture, { sourceHash: "s0" }), inkedId)
                struck.restrike([], [range])
                if (!shows(Object.assign({ phase: "drafting" }, range)))
                    return "a strike should show its range, revision and phase: " + JSON.stringify(struck.strikes)
                if (struck.outstanding().join() !== "s0,s1")
                    return "a strike's revision should be outstanding beside the ink's"
                for (const wrong of [{ groupId: "" }, { start: -1 }, { start: 0.5 }, { start: "3" }, { start: 7 },
                                     { end: null }, { placedOn: "" }]) {
                    const other = { groupId: otherId, start: 3, end: 7, placedOn: "s1" }
                    struck.restrike([groupId], [other, Object.assign({}, range, wrong)])
                    if (!shows(Object.assign({ phase: "drafting" }, range)))
                        return "a malformed strike should leave every strike as it was: " + JSON.stringify(wrong)
                }
                struck.rebase("s1", "s2", [{ start: 0, end: 0, length: 3 }], [])
                if (!shows({ groupId: groupId, start: 6, end: 10, placedOn: "s2", phase: "drafting" }))
                    return "a rebase should move a strike: " + JSON.stringify(struck.strikes)
                struck.rebase("s2", "s3", [{ start: 7, end: 12, length: 0 }], [])
                if (!shows({ groupId: groupId, start: 6, end: 7, placedOn: "s3", phase: "stale", reason: "textDeleted" }))
                    return "a stale strike should show why: " + JSON.stringify(struck.strikes)
                struck.restrike([groupId], [])
                if (struck.strikes.length !== 0 || struck.outstanding().join() !== "s0")
                    return "unstriking should remove the strike and its revision"
                return ""
            }
        }
    )qml";

// One group refused, then resent and answered with two edits.
void review() {
    InkStore store;
    int notifications = 0;
    QObject::connect(&store, &InkStore::changed, [&] { ++notifications; });
    const GroupId drawn{QUuid("7d1e2f3a-4b5c-4d6e-8f70-8192a3b4c5d6")};
    const QString stroke = "0b6f8c3e-6a1f-4f7e-9a8e-1f2d3c4b5a69", group = drawn.uuid.toString(QUuid::WithoutBraces);
    store.draw({{"id", stroke}, {"sourceHash", "s1"}}, group);
    const auto send = [&](const char *name) {
        const SubmissionId request{QUuid::createUuidV5(QUuid(), QString(name))};
        store.dispatch(Queue{request, "note.md", "s1", {{drawn, 1}}, "body"});
        store.dispatch(Attempt{request});
        return request;
    };
    store.dispatch(Refuse{send("refused"), {409, "Source changed since capture"}});
    check(store.groups()
              == QVariantList{QVariantMap{
                  {"id", group},
                  {"revision", 1},
                  {"phase", "drafting"},
                  {"retryable", false},
                  {"refusal", QVariantMap{{"status", 409}, {"message", "Source changed since capture"}}}}},
          "a refused group shows its cause");

    const SubmissionId request = send("accepted");
    store.dispatch(Accept{request, {"job"}, "{}"});
    const StrokeIds strokes{{QUuid::fromString(stroke)}};
    const Proposal first{{"p"}, strokes, "x", {QJsonObject{{"startLine", 2}}}, {{3, 7, "new"}}},
        second{{"q"}, strokes, {}, {}};
    store.dispatch(Deliver{request, {{drawn, 1, Recognised{{"r"}, {{{"e"}, {first}}, {{"f"}, {second}}}, {}}}}});
    store.dispatch(Apply{{"e"}, {"p"}});
    store.dispatch(Apply{{"f"}, {"q"}});
    store.dispatch(Receipt{{"q"}, ProposalState::Conflict, {}});
    check(store.groups().at(0).toMap().value("phase") == "delivered" && store.state().edits.size() == 2,
          "a delivered group shows its phase");
    const QVariantMap shown{{"id", "p"},
                            {"label", "x"},
                            {"strokeIds", QStringList{stroke}},
                            {"hunks", QVariantList{QVariantMap{{"startLine", 2}}}},
                            {"replacements", QVariantList{QVariantMap{{"start", 3}, {"end", 7}, {"text", "new"}}}}};
    const QVariantMap contributor{{"id", group}, {"revision", 1}};
    check(store.edits().at(0)
              == QVariantMap{{"id", "e"},
                             {"state", "applying"},
                             {"proposalId", "p"},
                             {"placedOn", "s1"},
                             {"contributors", QVariantList{contributor}},
                             {"proposals", QVariantList{shown}}},
          "an applying edit names its proposal, contributors, preview and replaced ranges");
    const QVariantMap outdated = store.edits().at(1).toMap();
    check(outdated.value("state") == "outdated" && outdated.value("reason") == "conflict",
          "a conflicted edit is outdated with the reason");
    store.dispatch(Dismiss{{"e"}});
    check(notifications == 11, "each dispatch that changes the ink notifies once");
}

// One group's edit applied, reopened, dismissed and converted again.
void decide() {
    InkStore store;
    const GroupId drawn{QUuid("7d1e2f3a-4b5c-4d6e-8f70-8192a3b4c5d6")};
    const StrokeId stroke{QUuid("0b6f8c3e-6a1f-4f7e-9a8e-1f2d3c4b5a69")};
    const SubmissionId request{QUuid::createUuidV5(QUuid(), QString("request"))};
    const QString group = drawn.uuid.toString(QUuid::WithoutBraces);
    store.draw({{"id", stroke.uuid.toString(QUuid::WithoutBraces)}, {"sourceHash", "s1"}}, group);
    store.dispatch(Queue{request, "note.md", "s1", {{drawn, 1}}, "body"});
    store.dispatch(Attempt{request});
    store.dispatch(Accept{request, {"job"}, "{}"});
    const Recognised answer{{"r"}, {{{"e"}, {Proposal{{"p"}, {stroke}, {}, {}}}}}, {}};
    store.dispatch(Deliver{request, {{drawn, 1, answer}}});
    const auto state = [&] { return store.edits().value(0).toMap().value("state"); };
    const auto retryable = [&] { return store.groups().at(0).toMap().value("retryable").toBool(); };
    store.apply("e", "p");
    store.dismiss("e");
    store.retry(group, 1);
    check(state() == "applying" && !retryable(), "an applying edit can be neither dismissed nor retried");
    store.dispatch(Receipt{{"p"}, ProposalState::Pending, {}});
    store.dismiss("e");
    check(state() == "dismissed" && retryable(), "a group whose edits are all closed can be retried");
    store.retry(group, 2);
    check(store.state().groups.at(drawn).revision == 1, "a retry of another revision is ignored");
    store.retry(group, 1);
    check(store.state().groups.at(drawn).revision == 2 && store.edits().isEmpty() && !retryable(),
          "a retry reopens the group at its next revision");
}

// An edit answered after its ink moved to a newer revision.
void catchingUp() {
    InkStore store;
    const GroupId drawn{QUuid("7d1e2f3a-4b5c-4d6e-8f70-8192a3b4c5d6")};
    const StrokeId stroke{QUuid("0b6f8c3e-6a1f-4f7e-9a8e-1f2d3c4b5a69")};
    const SubmissionId request{QUuid::createUuidV5(QUuid(), QString("request"))};
    const auto rebase = [&] { store.rebase("s1", "s2", {QJsonObject{{"start", 0}, {"end", 0}, {"length", 2}}}, {}); };
    store.dispatch(Draw{{stroke, drawn, "s1", {}, {}}});
    store.dispatch(Queue{request, "note.md", "s1", {{drawn, 1}}, "body"});
    store.dispatch(Attempt{request});
    store.dispatch(Accept{request, {"job"}, "{}"});
    rebase();
    const Proposal proposal{{"p"}, {stroke}, {}, {}, {{3, 7, "new"}}};
    store.dispatch(Deliver{request, {{drawn, 1, Recognised{{"r"}, {{{"e"}, {proposal}}}, {}}}}});
    check(store.outstanding() == QStringList{"s2", "s1"}, "an open edit behind its ink is outstanding");
    rebase();
    check(store.outstanding() == QStringList{"s2"}
              && store.state().edits.at({"e"}).proposals.at(0).replacements == std::vector<Replacement>{{5, 9, "new"}},
          "the change its ink already took carries it forward");
    store.dispatch(Apply{{"e"}, {"p"}});
    store.rebase("s2", "s3", {QJsonObject{{"start", 0}, {"end", 0}, {"length", 2}}}, {});
    check(store.outstanding() == QStringList{"s3"}, "an applying edit waits for its receipt instead");
    store.dispatch(Receipt{{"p"}, ProposalState::Pending, {}});
    check(store.outstanding() == QStringList{"s3", "s2"}, "a reopened edit is outstanding again");
}

// Three edits accepted at once, first on a full disk.
void applyingAll() {
    InkState open;
    for (const char *name : {"a", "b", "c", "d"})
        open.edits[{name}] = {{name}, "note.md", "s1", {}, {{{QString("p") + name}, {}, {}, {}}}, Open{}};
    bool full = true;
    int saves = 0, changes = 0;
    InkStore store(open, [&](const InkState &, const InkState &) { return ++saves, !full; });
    QObject::connect(&store, &InkStore::changed, [&] { ++changes; });
    const QVariantMap accepted{{"a", "pa"}, {"b", "pb"}, {"c", "pc"}, {"d", "other"}, {"gone", "pa"}};
    store.applyAll(accepted);
    check(store.state() == open && changes == 0, "a list that is not saved moves no edit");
    full = false;
    store.resave();
    check(saves == 2 && changes == 1, "a list is saved and shown in one step");
    const auto applying = [&](const char *name) {
        const auto *state = std::get_if<Applying>(&store.state().edits.at({name}).state);
        return state ? *state : Applying{};
    };
    const std::optional<ApplicationId> list = applying("a").requestId;
    check(list && applying("a") == Applying{{"pa"}, list} && applying("b") == Applying{{"pb"}, list}
              && applying("c") == Applying{{"pc"}, list},
          "every edit applies its proposal under the one request");
    check(store.state().edits.at({"d"}) == open.edits.at({"d"}), "an edit without the proposal stays open");

    InkStore again(open, [](const InkState &, const InkState &) { return true; });
    again.applyAll(accepted);
    check(!(again.state() == store.state()), "each list has a request ID of its own");
    again.apply("d", "pd");
    check(again.state().edits.at({"d"}).state == EditState(Applying{{"pd"}}), "an edit applied alone names no list");
}

// An applied strike across a restart.
void landing() {
    const GroupId struck{QUuid("7d1e2f3a-4b5c-4d6e-8f70-8192a3b4c5d6")};
    const SubmissionId request{QUuid::createUuidV5(QUuid(), QString("request"))};
    InkStore store;
    store.dispatch(Restrike{{}, {{struck, 3, 7, "s1"}}});
    store.dispatch(Queue{request, "note.md", "s1", {{struck, 1}}, "body"});
    store.dispatch(Attempt{request});
    store.dispatch(Accept{request, {"job"}, "{}"});
    store.dispatch(Deliver{request, {{struck, 1, Recognised{{"r"}, {{{"e"}, {Proposal{{"p"}, {}, {}, {}}}}}, {}}}}});
    store.apply("e", "p");
    store.dispatch(Receipt{{"p"}, ProposalState::Applied, {}});
    QString error;
    const auto saved = readRecords(changedRecords({}, store.state()), &error);
    check(saved == store.state(), "an applied strike reads back as it was saved " + error);
    for (const bool reached : {true, false}) {
        InkStore restarted(saved.value_or(InkState()), [](const InkState &, const InkState &) { return true; });
        const QVariantMap group = restarted.groups().value(0).toMap(), strike = restarted.strikes().value(0).toMap();
        check(group["phase"] == "applied" && group["retryable"] == false && strike["phase"] == "applied"
                  && strike["start"] == 3 && strike["end"] == 7 && restarted.edits().isEmpty(),
              "an applied strike shows its range and nothing to review");
        check(restarted.outstanding() == QStringList{"s1"}, "an applied strike's revision stays outstanding");
        if (reached) restarted.rebase("s1", "s2", {QJsonObject{{"start", 2}, {"end", 7}, {"length", 0}}}, {"p"});
        else restarted.strand("s1");
        check(restarted.state() == InkState{} && restarted.outstanding().isEmpty(),
              "the page's next revision finishes an applied strike");
    }
}

// A move and a deletion, unsent across a restart.
void blockEdits() {
    const GroupId first{QUuid("7d1e2f3a-4b5c-4d6e-8f70-8192a3b4c5d6")};
    const GroupId second{QUuid("8d1e2f3a-4b5c-4d6e-8f70-8192a3b4c5d6")};
    InkState disk;
    const auto save = [&](const InkState &, const InkState &to) {
        disk = to;
        return true;
    };
    InkStore store({}, save);
    store.dispatch(EditBlock{{first, 10, 20, 40, "s1"}});
    store.dispatch(EditBlock{{second, 50, 60, std::nullopt, "s2"}});
    QString error;
    InkStore restarted(readRecords(changedRecords({}, disk), &error).value_or(InkState()), save);
    QVariantMap move{{"groupId", first.uuid.toString(QUuid::WithoutBraces)},
                     {"phase", "drafting"},
                     {"placedOn", "s1"},
                     {"start", 10},
                     {"end", 20},
                     {"destination", 40}};
    const QVariantMap deletion{{"groupId", second.uuid.toString(QUuid::WithoutBraces)},
                               {"phase", "drafting"},
                               {"placedOn", "s2"},
                               {"start", 50},
                               {"end", 60}};
    check(restarted.blockEdits() == QVariantList{move, deletion} && restarted.strikes().isEmpty(),
          "unsent block edits show their place and no strike after a restart " + error);
    check(restarted.outstanding() == QStringList{"s1", "s2"}, "a block edit's revision is outstanding");
    restarted.rebase("s1", "s2", {QJsonObject{{"start", 35}, {"end", 45}, {"length", 2}}}, {});
    move.insert({{"placedOn", "s2"}, {"destination", 35}, {"phase", "stale"}, {"reason", "textRewritten"}});
    check(restarted.blockEdits().value(0) == move, "a stale block edit shows why");
    restarted.dispatch(Withdraw{first});
    check(restarted.blockEdits() == QVariantList{deletion}, "a withdrawn block edit is gone");
}

// A disk that fills up under an open store.
void saving() {
    const GroupId group{QUuid("7d1e2f3a-4b5c-4d6e-8f70-8192a3b4c5d6")};
    const auto stroke = [&](const char *name) {
        return Draw{{StrokeId{QUuid::createUuidV5(QUuid(), QString(name))}, group, "s1", {}, {}}};
    };
    InkState disk = reduce({}, stroke("before"));
    bool full = false;
    InkStore store(disk, [&](const InkState &from, const InkState &to) {
        check(from == disk, "a save starts from what is on disk");
        if (!full) disk = to;
        return !full;
    });
    int changes = 0, settlements = 0;
    QObject::connect(&store, &InkStore::changed, [&] {
        ++changes;
        check(store.state() == disk, "ink shows only once it is on disk");
    });
    QObject::connect(&store, &InkStore::saveSettled, [&] { ++settlements; });
    check(store.writable() && store.state().strokes.size() == 1, "a store continues from its saved ink");

    full = true;
    const InkState saved = store.state();
    store.dispatch(stroke("refused"));
    store.dispatch(StartClock{5});
    check(store.state() == saved && changes == 0, "a failed save leaves the ink unchanged");
    check(!store.writable() && settlements == 2, "each failed save is reported and takes no more ink");
    store.resave();
    check(store.state() == saved && settlements == 3, "saving again can fail again");
    full = false;
    store.resave();
    check(store.state().strokes.size() == 2 && store.state().originMs == 5 && changes == 1,
          "every refused change is saved together");
    check(store.writable() && settlements == 4, "a save that works takes ink again");

    full = true;
    store.dispatch(stroke("later"));
    full = false;
    store.dispatch(StartClock{5});
    check(store.state().strokes.size() == 3 && store.writable(), "the next change brings a refused one with it");

    disk = {};
    store.clear();
    check(store.state() == InkState{}, "a cleared store forgets its ink");
    InkStore closed({}, nullptr);
    closed.dispatch(stroke("nowhere"));
    check(!closed.writable() && closed.state() == InkState{}, "a store without a save takes no ink");
}

// Two strokes drawn in one call, against two in turn.
void drawingMany() {
    const GroupId group{QUuid("7d1e2f3a-4b5c-4d6e-8f70-8192a3b4c5d6")};
    const TextAnchor anchor{4, TextAnchor::Affinity::After, 1, 2};
    std::vector<InkStroke> strokes;
    for (const char *name : {"0b6f8c3e-6a1f-4f7e-9a8e-1f2d3c4b5a69", "5c2a9e41-7b3d-4f60-8e1a-2d4c6b8f0a13"})
        strokes.push_back({{QUuid(name)},
                           group,
                           "s1",
                           {{"id", name}, {"sourceHash", "s1"}, {"anchors", QJsonArray{toJson(anchor)}}},
                           {anchor}});
    for (const bool localOnly : {false, true}) {
        InkStore inTurn;
        inTurn.startClock(5);
        for (const InkStroke &stroke : strokes)
            inTurn.draw(stroke.capture, group.uuid.toString(), localOnly);

        int saves = 0, changes = 0;
        bool full = true;
        InkStore store({}, [&](const InkState &, const InkState &) { return ++saves, !full; });
        store.startClock(5);
        QObject::connect(&store, &InkStore::changed, [&] { ++changes; });
        store.drawMany(strokes, localOnly);
        check(store.state() == InkState{} && !store.writable() && saves == 1,
              "a failed save refuses every stroke drawn together");
        full = false;
        store.resave();
        InkState expected = inTurn.state();
        expected.groups.at(group).revision = 1;
        expected.history = store.state().history;
        check(store.state() == expected && store.state().originMs == 5,
              "strokes drawn together are kept as if drawn in turn");
        check(saves == 2 && changes == 1, "strokes drawn together are saved and shown once");
        store.drawMany(strokes, localOnly);
        check(saves == 2 && changes == 1, "strokes already drawn are not saved again");
        store.undo();
        check(store.strokeCount() == 0 && !store.canUndo() && store.canRedo(), "one undo takes them all back");
        store.redo();
        check(store.state().strokes == expected.strokes && !store.canRedo(), "one redo returns them all");
    }
    InkStore closed({}, nullptr);
    closed.drawMany(strokes, false);
    check(closed.state() == InkState{}, "a store without a save takes no strokes drawn together");
}

// A sketch over text its group's applied edit rewrites, saved and reopened.
void reopening() {
    std::vector<InkRecord> disk;
    const SaveInk save = [&](const InkState &from, const InkState &to) {
        for (const InkRecord &record : changedRecords(from, to)) {
            const auto saved =
                std::find_if(disk.begin(), disk.end(), [&](const InkRecord &each) { return each.key == record.key; });
            if (saved == disk.end()) disk.push_back(record);
            else if (record.value.isNull()) disk.erase(saved);
            else *saved = record;
        }
        return true;
    };
    const GroupId group{QUuid("7d1e2f3a-4b5c-4d6e-8f70-8192a3b4c5d6")};
    const StrokeId word{QUuid("0b6f8c3e-6a1f-4f7e-9a8e-1f2d3c4b5a69")},
        sketch{QUuid("5c2a9e41-7b3d-4f60-8e1a-2d4c6b8f0a13")};
    const SubmissionId request{QUuid::createUuidV5(QUuid(), QString("request"))};
    const auto text = [](qsizetype offset) { return TextAnchor{offset, TextAnchor::Affinity::After, 1, 2}; };
    const QJsonArray anchors{toJson(text(10)), QJsonValue(), toJson(MarginAnchor{30, -3, 4})};
    const auto capture = [&](const StrokeId &stroke) {
        return QJsonObject{
            {"id", stroke.uuid.toString(QUuid::WithoutBraces)}, {"sourceHash", "s1"}, {"anchors", anchors}};
    };
    InkStore store({}, save);
    for (const StrokeId &stroke : {word, sketch})
        store.draw(capture(stroke), group.uuid.toString(QUuid::WithoutBraces));
    store.dispatch(Queue{request, "note.md", "s1", {{group, 2}}, "body"});
    store.dispatch(Attempt{request});
    store.dispatch(Accept{request, {"job"}, "{}"});
    store.dispatch(Deliver{request, {{group, 2, Recognised{{"r"}, {{{"e"}, {Proposal{{"p"}, {word}, {}, {}}}}}, {}}}}});
    store.apply("e", "p");
    store.rebase("s1", "s2", {QJsonObject{{"start", 8}, {"end", 14}, {"length", 3}}}, {"p"});
    store.dispatch(Receipt{{"p"}, ProposalState::Applied, {word, sketch}});
    const InkStroke moved{sketch, group, "s1", capture(sketch), {text(8), std::nullopt, MarginAnchor{27, -3, 4}}, "s2"};
    const Change stale{group, 2, Stale{Stale::Reason::TextRewritten}};
    check(store.state().strokes == std::map<StrokeId, InkStroke>{{sketch, moved}}
              && store.state().groups == std::map<GroupId, Change>{{group, stale}} && store.state().edits.empty(),
          "a sketch over rewritten text outlives its group's applied edit, Stale");

    QString error;
    const std::optional<InkState> read = readRecords(disk, &error);
    InkState kept = store.state();
    check(kept.history.undo.size() == 1, "and can still be undone");
    kept.history = {};
    check(read == kept, "the surviving sketch reads back as it was saved " + error);
    InkStore reopened(read.value_or(InkState{}), save);
    const QVariantMap shown = reopened.strokes().value(0).toMap();
    check(accepts(reopened.state(), group) == Accepts::Nothing && shown.value("accepts") == "nothing"
              && shown.value("stale") == "textRewritten",
          "a reopened stale sketch still takes no stroke and shows why");
    reopened.dispatch(Draw{{word, group, "s2", {}, {}}});
    check(reopened.strokeCount() == 2 && reopened.state().groups.at(group) == Change{group, 3, stale.phase},
          "a stroke dispatched into a stale group is stored and keeps it Stale");
    reopened.erase({sketch.uuid.toString(QUuid::WithoutBraces), word.uuid.toString(QUuid::WithoutBraces)});
    InkState left = reopened.state();
    left.history = {};
    check(left == InkState{} && readRecords(disk, &error) == InkState{},
          "erasing the reopened sketch removes it from disk");
    reopened.undo();
    check(reopened.strokeCount() == 2 && readRecords(disk, &error)->strokes == reopened.state().strokes,
          "undoing that brings it back to disk");
}

// Undo and redo on a disk that fills, then frees.
void travelling() {
    bool full = false;
    InkStore store({}, [&](const InkState &, const InkState &) { return !full; });
    QStringList notified;
    QObject::connect(&store, &InkStore::changed, [&] {
        notified << QString("%1%2%3").arg(store.strokeCount()).arg(store.canUndo()).arg(store.canRedo());
    });
    check(!store.canUndo() && !store.canRedo(), "a store without ink has nothing to undo or redo");
    store.undo();
    store.draw({{"id", "0b6f8c3e-6a1f-4f7e-9a8e-1f2d3c4b5a69"}, {"sourceHash", "s1"}},
               "7d1e2f3a-4b5c-4d6e-8f70-8192a3b4c5d6");
    store.undo();
    store.redo();
    check(notified == QStringList{"110", "001", "110"}, "each step notifies once with what can be undone and redone");
    full = true;
    store.undo();
    check(store.strokeCount() == 1 && store.canUndo() && !store.canRedo() && !store.writable(),
          "an undo that cannot be saved is refused");
    full = false;
    store.resave();
    check(store.strokeCount() == 0 && store.canRedo() && store.outstanding() == QStringList{"s1"},
          "and saved later, with its stroke still following the note");
    store.clear();
    check(!store.canUndo() && !store.canRedo(), "a cleared store has no history");
}

// Pen-downs after a relaunch, wherever its clock lands.
void relaunching() {
    const qint64 endMs = 60'200, gapMs = 60'000;
    const StrokeId stroke{QUuid("0b6f8c3e-6a1f-4f7e-9a8e-1f2d3c4b5a69")};
    const GroupId group{QUuid("7d1e2f3a-4b5c-4d6e-8f70-8192a3b4c5d6")};
    const QJsonArray points{QJsonObject{{"elapsedMs", endMs - 100}}, QJsonObject{{"elapsedMs", endMs}}};
    const InkState saved =
        reduce(reduce({}, StartClock{100'000}), Draw{{stroke, group, "s1", {{"points", points}}, {}}});
    bool full = false;
    const SaveInk save = [&](const InkState &, const InkState &) { return !full; };
    for (const qint64 landing : {-60'000, 0, 400, 3'600'000}) {
        const QString landed = QString(", %1 ms from saved ink by the saved clock").arg(landing);
        const qint64 penDown = 100'000 + endMs + landing, origin = penDown - endMs - gapMs;
        InkStore store(saved, save);
        store.startClock(penDown);
        check(store.originMs() == origin, "a relaunch puts new ink a minute after saved ink" + landed);
        check(store.state() == saved, "a pen-down alone saves nothing" + landed);
        store.erase({stroke.uuid.toString(QUuid::WithoutBraces)});
        store.startClock(penDown + 400);
        check(store.strokeCount() == 0 && store.originMs() == origin, "later pen-downs keep the origin" + landed);
    }
    InkStore refused(saved, save);
    full = true;
    refused.startClock(2000);
    check(refused.writable(), "a pen-down on a full disk keeps the pen on");
    refused.draw({{"id", "5c2a9e41-7b3d-4f60-8e1a-2d4c6b8f0a13"}}, group.uuid.toString(QUuid::WithoutBraces));
    check(!refused.writable() && refused.state() == saved, "its stroke is refused");
    full = false;
    refused.resave();
    check(refused.strokeCount() == 2 && refused.state().originMs == 2000 - endMs - gapMs,
          "a retry saves the stroke and its clock together");
}

} // namespace

int main(int argc, char **argv) {
    QCoreApplication app(argc, argv);
    QQmlEngine engine;
    QObject::connect(&engine, &QQmlEngine::warnings, [] { check(false, "the script runs without errors"); });
    QQmlComponent component(&engine);
    component.setData(source, QUrl(QStringLiteral("qrc:/InkStoreTest.qml")));
    const std::unique_ptr<QObject> root(component.create());
    if (!root) {
        qCritical().noquote() << component.errorString();
        return 1;
    }
    QString error;
    if (!QMetaObject::invokeMethod(root.get(), "run", qReturnArg(error))) return 1;
    if (!error.isEmpty()) {
        qCritical().noquote() << error;
        return 1;
    }
    review();
    decide();
    catchingUp();
    applyingAll();
    landing();
    blockEdits();
    saving();
    drawingMany();
    reopening();
    travelling();
    relaunching();
    return failures ? 1 : 0;
}
