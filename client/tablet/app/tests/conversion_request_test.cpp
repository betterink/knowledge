#include "ConversionFixtures.h"
#include "ConversionRequest.h"
#include "PageConversion.h"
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
    conversion.setInkStore(&ink);
    conversion.setProperty("evidence", QVariant::fromValue(&evidence));
    conversion.setProperty("notePath", path);
    conversion.setProperty("sourceHash", hash);
    conversion.setProperty("source", source);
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

} // namespace

int main() {
    heldBack();
    strikes();
    convertsStrikes();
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
