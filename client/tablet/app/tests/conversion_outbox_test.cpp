#include "ConversionOutbox.h"
#include "ConversionFixtures.h"
#include "ConversionRequest.h"
#include "FakeCore.h"
#include "FileInkStates.h"
#include "InkDatabase.h"
#include "TestSupport.h"
#include "VaultEvents.h"
#include <QtCore/QCborArray>
#include <QtCore/QCoreApplication>
#include <QtCore/QElapsedTimer>
#include <QtCore/QJsonArray>
#include <QtCore/QJsonDocument>

namespace {

SubmissionId convert(InkStore &ink, const std::vector<api::InkGroup> &groups) {
    const auto queue = conversionRequest(ink.state(), path, hash, source, groups);
    check(queue.has_value(), "a group with evidence makes a request");
    if (!queue) return {};
    ink.dispatch(*queue);
    return queue->requestId;
}

template <class T> bool dispatched(const InkStore &ink) {
    return ink.state().outbox.size() == 1 && std::holds_alternative<T>(ink.state().outbox.front().dispatch);
}

const Drafting *drafting(const InkStore &ink, const GroupId &group) {
    return std::get_if<Drafting>(&ink.state().groups.at(group).phase);
}

// Lets anything wrongly due be sent.
void idle(int ms) {
    waitUntil([] { return false; }, ms);
}

// Holds one job per request ID and applies each proposal once, like core.
struct Jobs {
    FakeCore core;
    HttpClient http{core.url()};
    QHash<QByteArray, QByteArray> bodies;
    // By group ID; a group without an outcome is queued.
    QHash<QString, QJsonObject> outcomes;
    QSet<QByteArray> applied;
    // By proposal ID; one without a state is applied.
    QHash<QString, QString> states;
    // Lists to apply by request ID, as first sent.
    QHash<QString, QByteArray> lists;
    // Replies to lose after core has done its part.
    int lost = 0;
    Jobs() {
        core.answer = [this](const CoreRequest &request) { return answer(request); };
    }
    CoreAnswer answer(const CoreRequest &request) {
        const QByteArray applications = "/v1/conversions/applications/";
        if (request.path.startsWith(applications)) {
            const QByteArray id = request.path.mid(applications.size());
            applied << id;
            return lost-- > 0 ? CoreAnswer{} : CoreAnswer{200, receipt(id, {id})};
        }
        if (request.path == "/v1/conversions/applications") {
            const auto json = QJsonDocument::fromJson(request.body);
            const QString id = json["requestId"].toString();
            if (lists.value(id, request.body) != request.body) return {409, R"({"message":"Request ID already used"})"};
            lists[id] = request.body;
            const QStringList proposals = json["proposalIds"].toVariant().toStringList();
            return lost-- > 0 ? CoreAnswer{} : CoreAnswer{200, receipt(id, proposals)};
        }
        if (request.method == "POST") {
            const auto json = QJsonDocument::fromJson(request.body);
            bodies[json["requestId"].toString().toUtf8()] = request.body;
            return lost-- > 0 ? CoreAnswer{} : CoreAnswer{202, job(json)};
        }
        for (const QByteArray &body : std::as_const(bodies))
            if (request.path.endsWith("/job-" + QJsonDocument::fromJson(body)["requestId"].toString().toUtf8()))
                return {200, job(QJsonDocument::fromJson(body))};
        return {404, R"({"status":404,"message":"Conversion job not found"})"};
    }
    // Proposals p, q and r cover strokes A, B and C.
    QByteArray receipt(const QString &id, const QStringList &proposals) const {
        const QHash<QString, StrokeId> covered{{"p", A}, {"q", B}, {"r", C}};
        QJsonArray each;
        for (const QString &proposal : proposals) {
            const QString state = states.value(proposal, "applied");
            const QJsonArray retired = state == "applied" ? QJsonArray{text(covered[proposal].uuid)} : QJsonArray();
            each << QJsonObject{{"proposalId", proposal}, {"state", state}, {"retiredStrokeIds", retired}};
        }
        return QJsonDocument(QJsonObject{{"applicationId", id}, {"proposals", each}}).toJson(QJsonDocument::Compact);
    }
    QByteArray job(const QJsonDocument &request) const {
        QJsonArray groups;
        for (const QJsonValue &action : request["actions"].toArray())
            groups << QJsonObject{{"groupId", action["groupId"]},
                                  {"revision", action["revision"]},
                                  {"outcome", outcomes.value(action["groupId"].toString(), {{"kind", "queued"}})}};
        const QString requestId = request["requestId"].toString();
        return QJsonDocument(QJsonObject{{"jobId", "job-" + requestId}, {"requestId", requestId}, {"groups", groups}})
            .toJson(QJsonDocument::Compact);
    }
    // How often core was asked to apply the proposal.
    int asked(const QByteArray &proposal) const {
        return int(std::count_if(core.requests.begin(), core.requests.end(), [&](const CoreRequest &request) {
            return request.path == "/v1/conversions/applications/" + proposal;
        }));
    }
    int count(const QByteArray &method) const {
        return int(std::count_if(core.requests.begin(), core.requests.end(),
                                 [&](const CoreRequest &request) { return request.method == method; }));
    }
};

void sends() {
    InkStore ink;
    drawBoth(ink);
    Jobs jobs;
    convert(ink, {evidence(G, {A, B}), evidence(H, {C})});
    bool attemptSaved = false;
    jobs.core.connected = [&] { attemptSaved = dispatched<Attempted>(ink); };
    // Lets a request sent too early out before the attempt returns.
    QObject::connect(&ink, &InkStore::changed, &ink, [&] {
        if (!dispatched<Attempted>(ink)) return;
        idle(50);
        check(jobs.core.requests.isEmpty(), "nothing is sent before the attempt is saved");
    });
    new ConversionOutbox(jobs.http, ink);
    check(waitUntil([&] { return dispatched<Accepted>(ink); }) && attemptSaved,
          "a submission is attempted, then accepted");

    const CoreRequest sent = jobs.core.requests.first();
    check(sent.method == "POST" && sent.path == "/v1/conversions" && sent.body == ink.state().outbox.front().body,
          "the saved bytes are what core gets");
}

void lostReplies() {
    InkStore ink;
    drawBoth(ink);
    Jobs jobs;
    jobs.lost = 1;
    convert(ink, {evidence(G, {A, B})});
    new ConversionOutbox(jobs.http, ink);
    check(waitUntil([&] { return jobs.count("POST") == 1; }) && dispatched<Attempted>(ink),
          "a lost reply leaves the submission attempted");
    check(waitUntil([&] { return dispatched<Accepted>(ink); }), "it is sent again");
    check(jobs.count("POST") == 2 && jobs.bodies.size() == 1
              && jobs.core.requests[0].body == jobs.core.requests[1].body,
          "the resend is identical and core holds one job");
}

void refusals() {
    for (const int status : {400, 404, 409}) {
        InkStore ink;
        drawBoth(ink);
        Jobs jobs;
        jobs.core.answer = [status](const CoreRequest &) { return CoreAnswer{status, R"({"message":"No."})"}; };
        convert(ink, {evidence(G, {A, B})});
        new ConversionOutbox(jobs.http, ink);
        check(waitUntil([&] { return ink.state().outbox.empty(); }), "a refused submission is retired");
        check(drafting(ink, G) && drafting(ink, G)->refusal == Refusal{status, "No."}, "its groups say why");
        idle(1200);
        check(jobs.core.requests.size() == 1, "a refused submission is not sent again");
    }
    for (const int status : {401, 500, 503, 200}) {
        InkStore ink;
        drawBoth(ink);
        Jobs jobs;
        jobs.core.answer = [&, status](const CoreRequest &request) {
            return jobs.core.requests.size() == 1 ? CoreAnswer{status, "{}"} : jobs.answer(request);
        };
        convert(ink, {evidence(G, {A, B})});
        new ConversionOutbox(jobs.http, ink);
        check(waitUntil([&] { return dispatched<Accepted>(ink); }) && jobs.count("POST") == 2,
              QString("HTTP %1 without a job is uncertain, so it is sent again").arg(status));
    }
}

void resumes() {
    for (const int saved : {0, 1, 2}) {
        InkStore ink;
        drawBoth(ink);
        Jobs jobs;
        const SubmissionId request = convert(ink, {evidence(G, {A, B})});
        const QByteArray body = ink.state().outbox.front().body, job = jobs.answer({"POST", {}, body}).body;
        if (saved > 0) ink.dispatch(Attempt{request});
        if (saved > 1) ink.dispatch(Accept{request, JobId{"job-" + text(request.uuid)}, job});
        new ConversionOutbox(jobs.http, ink);
        check(waitUntil([&] { return jobs.count("GET") == 1; }), "every saved state resumes to a poll");
        check(jobs.count("POST") == (saved == 2 ? 0 : 1) && jobs.bodies.size() == 1, "an accepted job is only polled");
        check(jobs.core.requests.last().path == "/v1/conversions/job-" + text(request.uuid).toUtf8(),
              "a poll names the job");
    }
}

void stops() {
    InkStore ink;
    drawBoth(ink);
    Jobs jobs;
    convert(ink, {evidence(G, {A, B})});
    new ConversionOutbox(jobs.http, ink);
    check(waitUntil([&] { return jobs.count("GET") == 2; }), "a queued job is polled until it is finished");
    draw(ink, id<StrokeId>("d"), G);
    const qsizetype before = jobs.core.requests.size();
    idle(1500);
    check(ink.state().outbox.empty() && jobs.core.requests.size() == before, "polling stops once nothing waits");

    // An attempt that did not stick, as when it could not be saved.
    const auto withdrawn = QObject::connect(&ink, &InkStore::changed, &ink, [&] {
        if (dispatched<Attempted>(ink)) ink.erase({text(C.uuid)});
    });
    convert(ink, {evidence(H, {C})});
    idle(300);
    check(jobs.core.requests.size() == before, "a submission without a saved attempt stays off the network");
    QObject::disconnect(withdrawn);
}

void forgetsRemovedFiles() {
    InkStore ink;
    drawBoth(ink);
    Jobs jobs;
    // The file leaves the vault while core has the request.
    jobs.core.answer = [&](const CoreRequest &request) {
        ink.clear();
        return jobs.answer(request);
    };
    convert(ink, {evidence(G, {A, B})});
    new ConversionOutbox(jobs.http, ink);
    idle(1500);
    check(jobs.core.requests.size() == 1 && ink.state().outbox.empty() && ink.state().groups.empty(),
          "a removed file's answer is dropped and its job is not polled");
}

// Core's result of one edit over these strokes; a strike's has none.
QJsonObject edit(const std::vector<StrokeId> &strokes, const QString &proposal = "p", const QJsonArray &splices = {}) {
    QJsonArray ids;
    for (const StrokeId &id : strokes)
        ids << text(id.uuid);
    const QJsonObject proposed{{"kind", "proposed"},    {"proposalId", proposal}, {"baseSourceHash", hash},
                               {"strokeIds", ids},      {"splices", splices},     {"resultHash", "r"},
                               {"hunks", QJsonArray()}, {"position", 0}};
    return {{"kind", "recognised"},
            {"recognitionId", "n"},
            {"edits", QJsonArray{proposed}},
            {"unresolvedStrokeIds", QJsonArray()}};
}

template <class T> bool in(const InkStore &ink, const GroupId &group) {
    return std::holds_alternative<T>(ink.state().groups.at(group).phase);
}
template <class T> bool editIs(const InkStore &ink, const char *name = "p") {
    const auto edit = ink.state().edits.find(EditId{name});
    return edit != ink.state().edits.end() && std::holds_alternative<T>(edit->second.state);
}

void delivers() {
    InkStore ink;
    drawBoth(ink);
    Jobs jobs;
    convert(ink, {evidence(G, {A, B}), evidence(H, {C})});
    new ConversionOutbox(jobs.http, ink);
    jobs.outcomes[text(G.uuid)] = edit({A});
    check(waitUntil([&] { return editIs<Open>(ink); }) && in<Delivered>(ink, G) && in<Queued>(ink, H),
          "a finished group is delivered while another waits");
    jobs.outcomes[text(H.uuid)] = {{"kind", "unresolved"}, {"strokeIds", QJsonArray{text(C.uuid)}}};
    check(waitUntil([&] { return in<Unresolved>(ink, H); }) && ink.state().outbox.empty(),
          "the last result retires the submission");
    const qsizetype before = jobs.core.requests.size();
    idle(1300);
    check(jobs.core.requests.size() == before, "a finished job is not polled");
}

void changedInFlight() {
    InkStore ink;
    drawBoth(ink);
    Jobs jobs;
    convert(ink, {evidence(G, {A, B}), evidence(H, {C})});
    new ConversionOutbox(jobs.http, ink);
    waitUntil([&] { return dispatched<Accepted>(ink); });
    ink.erase({text(B.uuid)});
    // Core read the ink as sent; its edit joins A with C.
    jobs.outcomes[text(G.uuid)] = {{"kind", "merged"}, {"groupId", text(H.uuid)}};
    jobs.outcomes[text(H.uuid)] = edit({A, C});
    check(waitUntil([&] { return ink.state().outbox.empty(); }) && ink.state().edits.empty(),
          "an edit of ink that changed since is never offered");
    check(in<Drafting>(ink, G) && in<Unresolved>(ink, H), "the changed ink can be converted again");
}

void loses() {
    InkStore ink;
    drawBoth(ink);
    Jobs jobs;
    convert(ink, {evidence(G, {A, B})});
    new ConversionOutbox(jobs.http, ink);
    waitUntil([&] { return dispatched<Accepted>(ink); });
    jobs.bodies.clear();
    check(waitUntil([&] { return in<Rejected>(ink, G); }) && ink.state().outbox.empty(),
          "a job core no longer holds ends the wait");
}

// Ink whose edit p was accepted, before anything was sent for it.
void accept(InkStore &ink) {
    const SubmissionId request = id<SubmissionId>("s");
    drawBoth(ink);
    ink.dispatch(Queue{request, path, hash, {{G, 2}}, "body"});
    ink.dispatch(Attempt{request});
    ink.dispatch(Accept{request, JobId{"job"}, "job"});
    ink.dispatch(
        Deliver{request, {{G, 2, Recognised{ResultId{"n"}, {{EditId{"p"}, {{ProposalId{"p"}, {A}, {}, {}}}}}, {}}}}});
    ink.dispatch(Apply{EditId{"p"}, ProposalId{"p"}});
}

void applies() {
    InkStore ink;
    accept(ink);
    Jobs jobs;
    jobs.lost = 1;
    new ConversionOutbox(jobs.http, ink);
    check(waitUntil([&] { return jobs.applied.size() == 1; }), "an accepted edit is sent, also after a restart");
    draw(ink, id<StrokeId>("d"), G);
    check(editIs<Applying>(ink) && convertible(ink.state()) == std::set<GroupId>{H},
          "after a lost reply the edit's ink waits, even when it changed");
    check(waitUntil([&] { return ink.state().edits.empty(); }), "the application is sent again");
    check(jobs.core.requests.size() == 2 && jobs.core.requests[0].path == "/v1/conversions/applications/p"
              && jobs.core.requests[1].path == jobs.core.requests[0].path && jobs.applied.size() == 1,
          "both sends name the one proposal");
    check(!ink.state().strokes.count(A) && ink.state().strokes.count(B)
              && convertible(ink.state()) == std::set<GroupId>{G, H},
          "the receipt removes the written ink and frees the rest");
}

void refusedApplication() {
    InkStore ink;
    accept(ink);
    Jobs jobs;
    jobs.core.answer = [](const CoreRequest &) { return CoreAnswer{404, R"({"message":"Not found"})"}; };
    new ConversionOutbox(jobs.http, ink);
    check(waitUntil([&] { return editIs<Outdated>(ink); }) && ink.state().strokes.size() == 3,
          "an edit core cannot apply is outdated and keeps its ink");
    idle(1300);
    check(jobs.core.requests.size() == 1, "it is not sent again");
}

void deletesStrikes() {
    InkStore ink;
    drawBoth(ink);
    strike(ink, K);
    Jobs jobs;
    jobs.outcomes[text(G.uuid)] = edit({A});
    jobs.outcomes[text(K.uuid)] = edit({}, "k");
    convert(ink, {evidence(G, {A, B})});
    new ConversionOutbox(jobs.http, ink);
    check(waitUntil([&] { return in<Applied>(ink, K); }) && jobs.asked("k") == 1
              && !ink.state().edits.count(EditId{"k"}),
          "a strike is applied without review");
    idle(300);
    check(jobs.asked("k") == 1 && convertible(ink.state()) == std::set<GroupId>{H},
          "an applied strike is sent no more");
    check(editIs<Open>(ink) && jobs.asked("p") == 0 && ink.state().strokes.size() == 3,
          "ink sent with it still waits for review");
}

void keepsStrikes() {
    for (const QString state : {"stale", "conflict"}) {
        InkStore ink;
        strike(ink, K);
        Jobs jobs;
        jobs.states["p"] = state;
        jobs.outcomes[text(K.uuid)] = edit({});
        convert(ink, {});
        new ConversionOutbox(jobs.http, ink);
        check(waitUntil([&] { return editIs<Outdated>(ink); }) && ink.state().strikes.count(K),
              "a strike core did not apply stays: " + state);
        idle(1300);
        check(jobs.asked("p") == 1, "it is not applied again by itself: " + state);
        ink.retry(text(K.uuid), 1);
        jobs.states.clear();
        convert(ink, {});
        check(waitUntil([&] { return in<Applied>(ink, K); }), "it can be converted again: " + state);
    }
}

// Core deletes a strike's text and the space after it.
const QJsonArray deletion{QJsonObject{{"start", 8}, {"end", 23}, {"text", ""}}};

// Ink on the character at an offset.
void drawOn(InkStore &ink, const StrokeId &stroke, const GroupId &group, qsizetype offset) {
    const QJsonArray anchors{toJson(TextAnchor{offset, TextAnchor::Affinity::After, 0, 0})};
    ink.draw({{"id", text(stroke.uuid)}, {"sourceHash", hash}, {"anchors", anchors}}, text(group.uuid));
}

void waitsForInk() {
    struct Case {
        qsizetype offset;
        std::function<void(InkStore &)> settle;
    };
    for (const auto &[offset, settle] :
         {Case{8, [](InkStore &ink) { ink.apply("p", "p"); }}, Case{22, [](InkStore &ink) { ink.dismiss("p"); }},
          Case{21, [](InkStore &ink) { ink.erase({text(A.uuid)}); }}}) {
        InkStore ink;
        strike(ink, K);
        drawOn(ink, A, G, offset);
        Jobs jobs;
        jobs.outcomes[text(K.uuid)] = edit({}, "k", deletion);
        convert(ink, {evidence(G, {A})});
        new ConversionOutbox(jobs.http, ink);
        check(waitUntil([&] { return editIs<Open>(ink, "k"); }) && in<Queued>(ink, G), "a strike waits for queued ink");
        jobs.outcomes[text(G.uuid)] = edit({A});
        check(waitUntil([&] { return editIs<Open>(ink); }), "the ink's edit arrives");
        idle(300);
        check(editIs<Open>(ink, "k") && jobs.asked("k") == 0, "a strike waits while its ink is in review");
        settle(ink);
        check(waitUntil([&] { return in<Applied>(ink, K); }) && jobs.asked("k") == 1,
              "a strike is applied once the ink on it is settled");
    }
}

void waitsForChangedInk() {
    InkStore ink;
    strike(ink, K);
    drawOn(ink, A, G, 8);
    Jobs jobs;
    jobs.outcomes[text(K.uuid)] = edit({}, "k", deletion);
    jobs.outcomes[text(G.uuid)] = edit({A});
    convert(ink, {evidence(G, {A})});
    // The page moves on before core answers.
    ink.rebase(hash, "next", {QJsonObject{{"start", 0}, {"end", 0}, {"length", 5}}}, {});
    new ConversionOutbox(jobs.http, ink);
    check(waitUntil([&] { return ink.state().edits.size() == 2; }), "both edits arrive");
    idle(300);
    check(jobs.asked("k") == 0, "a strike waits for ink on a newer revision");
    draw(ink, B, G);
    idle(300);
    check(in<Drafting>(ink, G) && jobs.asked("k") == 0, "a strike waits for ink to convert again");
}

void sparesInkBeside() {
    InkStore ink;
    strike(ink, K);
    drawOn(ink, A, G, 23);
    Jobs jobs;
    jobs.outcomes[text(K.uuid)] = edit({}, "k", deletion);
    convert(ink, {evidence(G, {A})});
    new ConversionOutbox(jobs.http, ink);
    check(waitUntil([&] { return in<Applied>(ink, K); }) && in<Queued>(ink, G),
          "ink beside a strike holds nothing back");
}

// Ink's edit p changes text that strike K deletes.
void yieldsToInk() {
    for (const qsizetype start : {8, 22}) {
        InkStore ink;
        strike(ink, K);
        drawOn(ink, A, G, 8);
        Jobs jobs;
        jobs.outcomes[text(K.uuid)] = edit({}, "k", deletion);
        jobs.outcomes[text(G.uuid)] = edit({A}, "p", {QJsonObject{{"start", start}, {"end", 22}, {"text", "Monday"}}});
        convert(ink, {evidence(G, {A})});
        new ConversionOutbox(jobs.http, ink);
        waitUntil([&] { return ink.state().edits.size() == 2; });
        ink.apply("p", "p");
        check(waitUntil([&] { return ink.state().strokes.empty(); }), "the ink's edit is applied");
        idle(300);
        check(jobs.asked("k") == 0, "core is not asked to delete what the ink changed");
        ink.rebase(hash, "next", {QJsonObject{{"start", start}, {"end", 22}, {"length", 6}}}, {"p"});
        check(ink.state().edits.empty() && convertible(ink.state()) == (start == 8 ? std::set<GroupId>{} : std::set{K}),
              "a strike ends with its text, else it can be converted again");
    }
}

const QString blocks = "Ship it.\n\nFriday review.\n";
const BlockEdit removed{K, 10, 24, {}, hash}, moved{K, 10, 24, 0, hash};
const QJsonObject cut{{"start", 9}, {"end", 25}, {"text", ""}},
    paste{{"start", 0}, {"end", 0}, {"text", "Friday review.\n\n"}};

void appliesBlockEdits() {
    for (const auto &[made, splices] : {std::pair{removed, QJsonArray{cut}}, {moved, {paste, cut}}}) {
        InkStore ink;
        PageConversion page;
        show(page, ink, blocks);
        drawBoth(ink);
        Jobs jobs;
        jobs.outcomes[text(K.uuid)] = edit({}, "k", splices);
        new ConversionOutbox(jobs.http, ink);
        ink.dispatch(EditBlock{made});
        check(waitUntil([&] { return in<Applied>(ink, K); }) && jobs.asked("k") == 1,
              "a block edit is applied without a tap or review");
        idle(300);
        check(jobs.core.requests.size() == 2 && jobs.bodies.size() == 1, "it is sent and applied once");
        check(in<Drafting>(ink, G) && in<Drafting>(ink, H), "ink beside it still waits for a tap");
    }
}

void keepsRefusedBlockEdits() {
    InkStore ink;
    PageConversion page;
    show(page, ink, blocks);
    Jobs jobs;
    jobs.core.answer = [](const CoreRequest &) { return CoreAnswer{404, R"({"message":"No."})"}; };
    new ConversionOutbox(jobs.http, ink);
    ink.dispatch(EditBlock{moved});
    check(waitUntil([&] { return drafting(ink, K) && drafting(ink, K)->refusal == Refusal{404, "No."}; }),
          "a refused block edit says why");
    draw(ink, A, G);
    idle(1200);
    check(jobs.core.requests.size() == 1 && ink.state().blockEdits.size() == 1, "it stays and is not sent again");
    check(convertible(ink.state()) == std::set<GroupId>{G}, "Convert leaves it out");
}

void blockEditsWaitForInk() {
    for (const bool behind : {false, true}) {
        InkStore ink;
        PageConversion page;
        show(page, ink, blocks);
        drawOn(ink, A, G, 10);
        Jobs jobs;
        jobs.outcomes[text(K.uuid)] = edit({}, "k", {paste, cut});
        ink.dispatch(EditBlock{moved});
        waitUntil([&] { return in<Queued>(ink, K); });
        // The page moves on before core answers.
        if (behind) ink.rebase(hash, "next", {QJsonObject{{"start", 0}, {"end", 0}, {"length", 5}}}, {});
        new ConversionOutbox(jobs.http, ink);
        check(waitUntil([&] { return editIs<Open>(ink, "k"); }), "the block edit is answered");
        idle(300);
        check(jobs.asked("k") == 0, "a block edit waits while ink on its text is unsettled");
        ink.erase({text(A.uuid)});
        check(waitUntil([&] { return in<Applied>(ink, K); }) && jobs.asked("k") == 1, "it is applied once that ink is");
    }
}

// Ink's edit p changes the block, or adds text below it.
void blockEditsYieldToInk() {
    for (const int start : {17, 24}) {
        InkStore ink;
        PageConversion page;
        show(page, ink, blocks);
        drawOn(ink, A, G, 10);
        Jobs jobs;
        jobs.outcomes[text(K.uuid)] = edit({}, "k", {cut});
        jobs.outcomes[text(G.uuid)] = edit({A}, "p", {QJsonObject{{"start", start}, {"end", 24}, {"text", "report."}}});
        convert(ink, {evidence(G, {A})});
        ink.dispatch(EditBlock{removed});
        new ConversionOutbox(jobs.http, ink);
        waitUntil([&] { return ink.state().edits.size() == 2; });
        ink.apply("p", "p");
        check(waitUntil([&] { return ink.state().strokes.empty(); }), "the ink's edit is applied");
        idle(300);
        check(jobs.asked("k") == 0 && jobs.bodies.size() == 2, "a block edit on the old text is not applied or resent");
        ink.rebase(hash, "next", {QJsonObject{{"start", start}, {"end", 24}, {"length", 7}}}, {"p"});
        check(start == 17 ? in<Stale>(ink, K) : in<Delivered>(ink, K), "it is stale only if its block changed");
        if (start == 17) continue;
        show(page, ink, blocks.left(24) + "report.\n", "next");
        ink.retry(text(K.uuid), 1);
        check(waitUntil([&] { return in<Applied>(ink, K); }), "a retry sends it on the new text");
    }
}

// Applying p takes the only ink that q also covers.
void reviewsLeftoverEdits() {
    InkStore ink;
    draw(ink, A, G);
    const SubmissionId request = convert(ink, {evidence(G, {A})});
    ink.dispatch(Attempt{request});
    ink.dispatch(Accept{request, JobId{"job"}, "job"});
    const Recognised both{
        ResultId{"n"},
        {{EditId{"p"}, {{ProposalId{"p"}, {A}, {}, {}}}}, {EditId{"q"}, {{ProposalId{"q"}, {A}, {}, {}}}}},
        {}};
    ink.dispatch(Deliver{request, {{G, 1, both}}});
    ink.dispatch(Apply{EditId{"p"}, ProposalId{"p"}});
    Jobs jobs;
    new ConversionOutbox(jobs.http, ink);
    check(waitUntil([&] { return ink.state().strokes.empty(); }), "the accepted edit takes its ink");
    idle(300);
    check(ink.state().edits.size() == 1 && ink.state().edits.at(EditId{"q"}).state == EditState(Open{})
              && jobs.asked("q") == 0,
          "an ink edit left without ink still waits for review");
}

// Ink whose strike K core answered with these proposals.
void answer(InkStore &ink, const std::vector<Proposal> &proposals) {
    strike(ink, K);
    const SubmissionId request = convert(ink, {});
    ink.dispatch(Attempt{request});
    ink.dispatch(Accept{request, JobId{"job"}, "job"});
    ink.dispatch(Deliver{request, {{K, 1, Recognised{ResultId{"n"}, {{EditId{"p"}, proposals}}, {}}}}});
}

void resumesStrikes() {
    InkStore before;
    answer(before, {{ProposalId{"p"}, {}, {}, {}}});
    check(editIs<Open>(before), "a run may end before it applies a strike");
    InkStore ink(before.state(), [](const InkState &, const InkState &) { return true; });
    Jobs jobs;
    jobs.lost = 1;
    new ConversionOutbox(jobs.http, ink);
    check(waitUntil([&] { return jobs.asked("p") == 1; }) && editIs<Applying>(ink), "the next run applies it");
    InkStore again(ink.state(), [](const InkState &, const InkState &) { return true; });
    new ConversionOutbox(jobs.http, again);
    check(waitUntil([&] { return in<Applied>(again, K); }) && jobs.applied.size() == 1,
          "a run that ends before the receipt names the same proposal again");

    InkStore choice;
    answer(choice, {{ProposalId{"q"}, {}, "first", {}}, {ProposalId{"r"}, {}, "second", {}}});
    Jobs others;
    new ConversionOutbox(others.http, choice);
    idle(300);
    check(editIs<Open>(choice) && others.core.requests.isEmpty(), "a strike with several readings waits for a choice");
}

void waitsToApply() {
    InkStore ink;
    answer(ink, {{ProposalId{"p"}, {}, {}, {}}});
    Jobs jobs;
    jobs.states["p"] = "pending";
    auto *outbox = new ConversionOutbox(jobs.http, ink);
    // Tries at 0, 1 and 3 s, as for a failed one.
    idle(3700);
    check(jobs.asked("p") == 3 && ink.state().strikes.count(K),
          "a strike core leaves pending is tried ever less often");
    jobs.states.clear();
    outbox->hurry();
    check(waitUntil([&] { return in<Applied>(ink, K); }, 500), "it lands once core can write");
}

const QVariantMap everyEdit{{"p", "p"}, {"q", "q"}, {"r", "r"}};

// Open edits p, q and r over strokes A, B and C.
void review(InkStore &ink) {
    const SubmissionId request = id<SubmissionId>("s");
    const auto edit = [](const char *name, const StrokeId &stroke) {
        return std::pair<const EditId, std::vector<Proposal>>{{name}, {{{name}, {stroke}, {}, {}}}};
    };
    drawBoth(ink);
    ink.dispatch(Queue{request, path, hash, {{G, 2}, {H, 1}}, "body"});
    ink.dispatch(Attempt{request});
    ink.dispatch(Accept{request, JobId{"job"}, "job"});
    ink.dispatch(Deliver{request,
                         {{G, 2, Recognised{ResultId{"n"}, {edit("p", A), edit("q", B)}, {}}},
                          {H, 1, Recognised{ResultId{"m"}, {edit("r", C)}, {}}}}});
}

void appliesLists() {
    InkStore ink;
    review(ink);
    Jobs jobs;
    new ConversionOutbox(jobs.http, ink);
    ink.applyAll(everyEdit);
    check(waitUntil([&] { return ink.state().edits.empty(); }) && ink.state().strokes.empty(),
          "one receipt settles a whole list");
    const CoreRequest sent = jobs.core.requests.first();
    check(jobs.core.requests.size() == 1 && sent.method == "POST" && sent.path == "/v1/conversions/applications",
          "three accepted edits make one request");
    const auto body = api::parse<api::ApplyRequest>(sent.body);
    check(body && !QUuid::fromString(body->requestId).isNull() && body->notePath == path
              && body->proposalIds == std::vector<QString>{"p", "q", "r"},
          "it has an ID and names the note and every proposal");
}

void settlesListsAsSingles() {
    InkStore singles, list;
    Jobs jobs;
    jobs.states = {{"q", "conflict"}, {"r", "pending"}};
    for (InkStore *ink : {&singles, &list}) {
        review(*ink);
        new ConversionOutbox(jobs.http, *ink);
    }
    for (const char *edit : {"p", "q", "r"})
        singles.apply(edit, edit);
    list.applyAll(everyEdit);
    int steps = 0;
    QObject::connect(&list, &InkStore::changed, [&] { ++steps; });
    for (const InkStore *ink : {&singles, &list})
        check(waitUntil([&] { return editIs<Outdated>(*ink, "q") && editIs<Open>(*ink, "r"); })
                  && !ink->state().edits.count(EditId{"p"}),
              "an applied edit goes, a conflict is outdated and a pending edit reopens");
    check(list.state() == singles.state() && steps == 1, "a list settles as single edits would, in one step");
}

void repeatsLists() {
    QString error;
    const auto db = openInkDatabase({}, {}, &error);
    if (!db) qFatal("%s", qPrintable(error));
    Jobs jobs;
    jobs.lost = 2;
    VaultEvents events(nullptr);
    {
        FileInkStates before(*db);
        ConversionOutbox::serve(before, jobs.http, events);
        review(*before.forFile("note"));
        before.forFile("note")->applyAll(everyEdit);
        check(waitUntil([&] { return jobs.core.requests.size() == 2; }), "a list is sent again after a lost reply");
    }
    FileInkStates files(*db);
    ConversionOutbox::serve(files, jobs.http, events);
    check(waitUntil([&] { return files.forFile("note")->state().edits.empty(); }), "a restart resumes the list");
    const QList<CoreRequest> &sent = jobs.core.requests;
    check(sent.size() == 3 && sent[1].body == sent[0].body && sent[2].body == sent[0].body,
          "every repeat has the same request ID and list");
}

void splitsRefusedLists() {
    InkStore ink;
    review(ink);
    Jobs jobs;
    // Core knows no edit q, so it refuses its lists.
    jobs.core.answer = [&](const CoreRequest &request) {
        const bool refused = request.path.endsWith("/applications") || request.path.endsWith("/q");
        return refused ? CoreAnswer{404, R"({"message":"Not found"})"} : jobs.answer(request);
    };
    new ConversionOutbox(jobs.http, ink);
    ink.applyAll(everyEdit);
    check(waitUntil([&] { return ink.state().edits.size() == 1 && editIs<Outdated>(ink, "q"); }),
          "one edit core cannot apply does not hold back its list");
    idle(1300);
    check(jobs.core.requests.size() == 4, "each edit of a refused list is sent once more, alone");
}

void resumesFormatTwo() {
    QString error;
    const auto db = openInkDatabase({}, {}, &error);
    if (!db) qFatal("%s", qPrintable(error));
    {
        FileInkStates before(*db);
        accept(*before.forFile("note"));
    }
    // Format 2 saved an edit being applied without a list.
    const auto rows = db->query("SELECT value FROM ink WHERE key = 'edit/p'");
    QCborArray edit = QCborValue::fromCbor(rows->first().first().toByteArray()).toArray().at(1).toArray();
    edit[4] = QCborArray{"applying", "p"};
    db->exec("UPDATE ink SET value = ? WHERE key = 'edit/p'", {QCborValue(QCborArray{2, edit}).toCbor()});
    Jobs jobs;
    VaultEvents events(nullptr);
    FileInkStates files(*db);
    ConversionOutbox::serve(files, jobs.http, events);
    check(waitUntil([&] { return jobs.applied.size() == 1 && files.forFile("note")->state().edits.empty(); })
              && jobs.core.requests.first().path == "/v1/conversions/applications/p",
          "an edit the previous version was applying is finished");
}

void waitsOffline() {
    InkStore ink;
    drawBoth(ink);
    Jobs jobs;
    jobs.core.answer = [](const CoreRequest &) { return CoreAnswer{}; };
    convert(ink, {evidence(G, {A, B})});
    auto *outbox = new ConversionOutbox(jobs.http, ink);
    // Tries at 0, 1 and 3 s; ink drawn meanwhile sends nothing.
    QElapsedTimer clock;
    clock.start();
    while (clock.elapsed() < 3700) {
        idle(100);
        draw(ink, StrokeId{QUuid::createUuid()}, H);
    }
    check(jobs.core.requests.size() == 3, "each failed try doubles the wait");
    // Core returns just too late for the try it then drops.
    jobs.core.answer = [&](const CoreRequest &) {
        outbox->hurry();
        return CoreAnswer{};
    };
    outbox->hurry();
    check(waitUntil([&] { return jobs.core.requests.size() == 5; }, 2000),
          "a try that fails as core returns is soon repeated");
    idle(100);
    jobs.core.answer = [&](const CoreRequest &request) { return jobs.answer(request); };
    outbox->hurry();
    check(waitUntil([&] { return dispatched<Accepted>(ink); }, 500), "a reachable core gets the submission at once");
}

void waitsForSaves() {
    InkStore drawn;
    drawBoth(drawn);
    convert(drawn, {evidence(G, {A, B})});
    bool full = true;
    InkStore ink(drawn.state(), [&full](const InkState &, const InkState &) { return !full; });
    Jobs jobs;
    auto *outbox = new ConversionOutbox(jobs.http, ink);
    idle(300);
    check(jobs.core.requests.isEmpty() && dispatched<Pending>(ink), "an attempt that is not saved is not sent");
    full = false;
    outbox->hurry();
    check(waitUntil([&] { return jobs.count("POST") == 1; }), "it is sent once it can be saved");
    waitUntil([&] { return dispatched<Accepted>(ink); });

    InkStore accepted(drawn.state(), [&full](const InkState &, const InkState &) { return !full; });
    accepted.dispatch(Attempt{drawn.state().outbox.front().requestId});
    full = true;
    Jobs others;
    new ConversionOutbox(others.http, accepted);
    idle(3700);
    check(others.count("POST") == 3 && others.bodies.size() == 1 && dispatched<Attempted>(accepted),
          "a job that is not saved is asked for again, ever less often");
    accepted.resave();
    check(dispatched<Attempted>(accepted), "a save that fails again changes nothing");
    full = false;
    accepted.resave();
    check(dispatched<Accepted>(accepted), "the answer is kept once saving works");
}

void servesFiles() {
    QString error;
    const auto db = openInkDatabase({}, {}, &error);
    if (!db) qFatal("%s", qPrintable(error));
    {
        FileInkStates before(*db);
        drawBoth(*before.forFile("sent"));
        drawBoth(*before.forFile("drawn"));
        convert(*before.forFile("sent"), {evidence(G, {A, B})});
    }
    Jobs jobs;
    jobs.core.answer = [](const CoreRequest &) { return CoreAnswer{}; };
    VaultEvents events(nullptr);
    FileInkStates files(*db);
    ConversionOutbox::serve(files, jobs.http, events);
    check(waitUntil([&] { return jobs.core.requests.size() == 2; }),
          "a restart sends what an earlier run left, before its note is opened");
    idle(100);
    jobs.core.answer = [&](const CoreRequest &request) { return jobs.answer(request); };
    emit events.ready(0);
    check(waitUntil([&] { return dispatched<Accepted>(*files.forFile("sent")); }, 500), "core's return ends the wait");
    convert(*files.forFile("drawn"), {evidence(H, {C})});
    check(waitUntil([&] { return dispatched<Accepted>(*files.forFile("drawn")); }),
          "a file opened later is served too");
}

} // namespace

int main(int argc, char **argv) {
    const QCoreApplication app(argc, argv);
    sends();
    lostReplies();
    refusals();
    resumes();
    stops();
    forgetsRemovedFiles();
    waitsOffline();
    delivers();
    changedInFlight();
    loses();
    applies();
    refusedApplication();
    deletesStrikes();
    keepsStrikes();
    waitsForInk();
    waitsForChangedInk();
    sparesInkBeside();
    yieldsToInk();
    appliesBlockEdits();
    keepsRefusedBlockEdits();
    blockEditsWaitForInk();
    blockEditsYieldToInk();
    reviewsLeftoverEdits();
    resumesStrikes();
    waitsToApply();
    appliesLists();
    settlesListsAsSingles();
    repeatsLists();
    splitsRefusedLists();
    resumesFormatTwo();
    waitsForSaves();
    servesFiles();
    if (failures == 0) std::puts("PASS: conversion outbox");
    return failures;
}
