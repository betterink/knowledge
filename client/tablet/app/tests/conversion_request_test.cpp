#include "ConversionFixtures.h"
#include "ConversionRequest.h"
#include "TestSupport.h"
#include <QtCore/QJsonArray>
#include <QtCore/QJsonDocument>

namespace {

// An edit covering stroke A was accepted, but core's reply never came.
void heldBack() {
    const SubmissionId request = id<SubmissionId>("s");
    const ProposalId proposal{"p"};
    InkStore ink;
    drawBoth(ink);
    ink.dispatch(Queue{request, path, hash, {{G, 2}, {H, 1}}, "body"});
    ink.dispatch(Attempt{request});
    ink.dispatch(Accept{request, JobId{"job"}, "job"});
    const Recognised recognised{ResultId{"r"}, {{EditId{"p"}, {{proposal, {A}, {}, {}}}}}, {}};
    ink.dispatch(Deliver{request, {{G, 2, recognised}, {H, 1, Superseded{}}}});
    ink.dispatch(Apply{EditId{"p"}, proposal});
    draw(ink, id<StrokeId>("d"), G);
    const std::vector<api::InkGroup> all{evidence(G, {A, B, id<StrokeId>("d")}), evidence(H, {C})};
    check(convertible(ink.state()) == std::set<GroupId>{H}, "ink that core may have written is not convertible");
    const auto during = conversionRequest(ink.state(), path, hash, source, all);
    check(during && during->members == std::vector<Member>{{H, 2}}, "a request leaves that ink out");

    ink.dispatch(Receipt{proposal, ProposalState::Applied, {A}});
    check(convertible(ink.state()) == std::set<GroupId>{G, H}, "the receipt frees the ink that stayed");
    const auto after = conversionRequest(ink.state(), path, hash, source, {evidence(G, {B, id<StrokeId>("d")})});
    check(after && after->members.size() == 1 && !after->body.contains(text(A.uuid).toUtf8()),
          "written ink is never sent again");
}

void strikes() {
    InkStore ink;
    drawBoth(ink);
    strike(ink, K);
    const auto mixed = conversionRequest(ink.state(), path, hash, source, {evidence(G, {A, B})});
    check(mixed && mixed->members == std::vector<Member>{{G, 2}, {K, 1}}, "one request holds ink and strikes");
    if (!mixed) return;
    const QJsonArray actions = QJsonDocument::fromJson(mixed->body)["actions"].toArray();
    const QJsonObject target{{"id", "strike"},
                             {"blockId", ""},
                             {"kind", "RANGE"},
                             {"start", 8},
                             {"end", 22},
                             {"markdown", "Friday, review"},
                             {"bounds", QJsonArray()},
                             {"frontmatterTarget", QJsonValue::Null},
                             {"blockKind", QJsonValue::Null}};
    const QJsonObject deletion{{"kind", "explicit_command"},
                               {"groupId", text(K.uuid)},
                               {"revision", 1},
                               {"candidates", QJsonArray{target}},
                               {"command", QJsonObject{{"kind", "delete_range"}, {"targetId", "strike"}}}};
    check(actions.size() == 2 && actions[0]["kind"] == "ink_group" && actions[1] == deletion,
          "a strike asks core to delete exactly its source text");
}

// Convert on a page that shows no ink.
void convertsStrikes() {
    InkStore ink;
    PageEvidence evidence;
    PageConversion conversion;
    show(conversion, ink);
    conversion.setProperty("evidence", QVariant::fromValue(&evidence));
    int left = 0;
    QObject::connect(&conversion, &PageConversion::leftOut, [&](int groups) { left += groups; });

    strike(ink, H, "older");
    conversion.convert();
    check(left == 1 && ink.state().outbox.empty() && conversion.count() == 1,
          "a strike on another revision is reported and stays convertible");
    strike(ink, K);
    check(conversion.count() == 2, "Convert counts strikes");
    conversion.convert();
    check(ink.state().outbox.size() == 1 && ink.state().outbox[0].members == std::vector<Member>{{K, 1}},
          "strikes alone make a request, without the one on another revision");
    ink.restrike({text(H.uuid)}, {});
    strike(ink, G);
    left = 0;
    conversion.convert();
    check(left == 0 && conversion.count() == 0, "a sent strike is neither counted nor reported");
}

const QString blocks = "Alpha 😀\n\n- one\n  - child\n- two\n\nOmega";

QJsonObject blockTarget(const QString &id, const QString &kind, int start, int end, const QString &markdown) {
    return {{"id", id},
            {"blockId", ""},
            {"kind", kind},
            {"start", start},
            {"end", end},
            {"markdown", markdown},
            {"bounds", QJsonArray()},
            {"frontmatterTarget", QJsonValue::Null},
            {"blockKind", QJsonValue::Null}};
}

void sendsBlockEdits() {
    const QJsonObject item = blockTarget("block", "BLOCK", 10, 25, "- one\n  - child");
    const QJsonObject move{{"kind", "move_range"}, {"targetId", "block"}, {"destinationGapId", "gap"}};
    const QJsonObject deletion{{"kind", "delete_range"}, {"targetId", "block"}};
    struct Case {
        std::optional<qsizetype> destination;
        QJsonArray candidates;
        QJsonObject command;
    };
    for (const auto &[destination, candidates, command] :
         {Case{0, {item, blockTarget("gap", "GAP", 0, 0, "")}, move},
          Case{32, {item, blockTarget("gap", "GAP", 32, 32, "")}, move},
          Case{38, {item, blockTarget("gap", "GAP", 38, 38, "")}, move}, Case{{}, {item}, deletion}}) {
        InkStore ink;
        PageConversion page;
        show(page, ink, blocks);
        drawBoth(ink);
        ink.dispatch(EditBlock{{K, 10, 25, destination, hash}});
        check(page.count() == 2, "Convert does not count a block edit");
        check(waitUntil([&] { return !ink.state().outbox.empty(); }, 500), "a block edit is sent without a tap");
        if (ink.state().outbox.empty()) continue;
        const Submission &sent = ink.state().outbox.front();
        const QJsonObject body = QJsonDocument::fromJson(sent.body).object();
        const QJsonObject action{{"kind", "explicit_command"},
                                 {"groupId", text(K.uuid)},
                                 {"revision", 1},
                                 {"candidates", candidates},
                                 {"command", command}};
        check(body["notePath"] == path && body["baseSourceHash"] == hash && body["actions"] == QJsonArray{action},
              "core is asked to move or delete exactly the block: " + sent.body);
        check(body["requestId"] == text(sent.requestId.uuid) && sent.members == std::vector<Member>{{K, 1}}
                  && page.count() == 2,
              "ink waits for a tap");
    }
}

// A block edit from an earlier run, opened before its note.
void sendsSavedBlockEdits() {
    InkStore ink;
    PageConversion page;
    ink.dispatch(EditBlock{{K, 33, 38, {}, "next"}});
    show(page, ink);
    waitUntil([] { return false; }, 50);
    page.setProperty("sourceHash", "next");
    page.setProperty("source", blocks);
    waitUntil([&] { return !ink.state().outbox.empty(); }, 500);
    check(!ink.state().outbox.empty() && ink.state().outbox.front().body.contains(R"("markdown":"Omega")"),
          "a saved block edit is sent once its note is shown");
}

// Moves made on older notes that then became blocks.
void followsNoteChanges() {
    struct Case {
        BlockEdit made;
        int start, end, length;
        // Where the block goes; none when it would stay.
        std::optional<int> gap;
    };
    for (const auto &[made, start, end, length, gap] : {
             Case{{K, 31, 36, 26, "older"}, 26, 26, 2, 26}, // The line below the gap became an item.
             Case{{K, 10, 25, 37, "older"}, 36, 37, 0, 33}, // It joined the line above.
             Case{{K, 26, 31, 37, "older"}, 36, 37, 0, {}}, // So did this, just below the block.
             Case{{K, 26, 31, 39, "older"}, 32, 38, 0, {}}, // The text above the gap went.
             Case{{K, 37, 42, 32, "older"}, 32, 36, 0, {}}, // The text below it went.
         }) {
        InkStore ink;
        PageConversion page;
        show(page, ink, blocks);
        ink.dispatch(EditBlock{made});
        waitUntil([] { return false; }, 50);
        check(ink.state().blockEdits.size() == 1 && ink.state().outbox.empty() && page.count() == 0,
              "a block edit waits until the page shows its revision");
        ink.rebase("older", hash, {QJsonObject{{"start", start}, {"end", end}, {"length", length}}}, {});
        const auto sent = [&] { return !ink.state().outbox.empty(); };
        if (!gap) {
            check(waitUntil([&] { return ink.state() == InkState{}; }, 500), "a move past blank lines only is dropped");
            continue;
        }
        check(waitUntil(sent, 500), "a move is sent from the revision it followed the note to");
        if (!sent()) continue;
        const QJsonValue action = QJsonDocument::fromJson(ink.state().outbox.front().body)["actions"][0];
        check(action["candidates"][1] == blockTarget("gap", "GAP", *gap, *gap, ""),
              "it goes above the line its gap is in: " + ink.state().outbox.front().body);
    }
}

} // namespace

int main(int argc, char **argv) {
    const QCoreApplication app(argc, argv);
    heldBack();
    strikes();
    convertsStrikes();
    sendsBlockEdits();
    sendsSavedBlockEdits();
    followsNoteChanges();
    InkStore ink;
    drawBoth(ink);
    const auto queue = conversionRequest(ink.state(), path, hash, source, {evidence(G, {A, B}), evidence(H, {C}, 7)});
    check(queue && queue->notePath == path && queue->baseSourceHash == hash
              && queue->members == std::vector<Member>{{G, 2}, {H, 1}},
          "one request holds every drafting group of the source");
    if (!queue) return failures;
    const auto body = api::parse<api::ConversionRequest>(queue->body);
    check(body && body->requestId == text(queue->requestId.uuid) && body->notePath == path
              && body->baseSourceHash == hash && body->actions.size() == 2,
          "the body names the request, note and source");
    if (!body || body->actions.size() != 2) return failures;
    const auto &first = std::get<api::InkGroup>(body->actions[0]), &second = std::get<api::InkGroup>(body->actions[1]);
    check(first.groupId == text(G.uuid) && first.revision == 2 && second.groupId == text(H.uuid)
              && second.revision == 1,
          "each group goes at the revision the ink holds");
    check(first.strokes.size() == 2 && first.strokes[1].id == text(B.uuid) && second.strokes[0].samples[1].x == 8
              && second.strokes[0].samples[1].elapsedMs == 12 && second.capture.pageCrop.pngBase64 == "cGFnZQ==",
          "strokes and crops go as captured");

    api::InkGroup noInk = evidence(H, {C}), noPage = evidence(H, {C});
    noInk.capture.inkCrop = {};
    noPage.capture.pageCrop = {};
    for (const api::InkGroup &unusable :
         {noInk, noPage, evidence(H, {}), evidence(H, {A}), evidence(H, {A, C}), evidence(id<GroupId>("gone"), {C})}) {
        const auto rest = conversionRequest(ink.state(), path, hash, source, {evidence(G, {A, B}), unusable});
        check(rest && rest->members == std::vector<Member>{{G, 2}},
              "evidence without a crop, or of other ink, is left out");
        check(!conversionRequest(ink.state(), path, hash, source, {unusable}), "nothing usable makes no request");
    }

    ink.dispatch(*queue);
    check(ink.state().outbox.size() == 1, "the ink accepts the request");
    check(!conversionRequest(ink.state(), path, hash, source, {evidence(G, {A, B})}),
          "a queued group is not asked for again");
    if (failures == 0)
        std::puts("PASS: a request holds exactly the drafting ink that has evidence and the strikes on its source");
    return failures;
}
