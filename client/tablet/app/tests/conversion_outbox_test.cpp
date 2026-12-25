#include "ConversionOutbox.h"
#include "ConversionFixtures.h"
#include "ConversionRequest.h"
#include "FakeCore.h"
#include "TestSupport.h"
#include <QtCore/QCoreApplication>
#include <QtCore/QElapsedTimer>
#include <QtCore/QJsonArray>
#include <QtCore/QJsonDocument>

namespace {

SubmissionId convert(InkStore &ink, const std::vector<api::InkGroup> &groups) {
    const auto queue = conversionRequest(ink.state(), path, hash, groups);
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

// Holds one job per request ID, like core, with every group queued.
struct Jobs {
    FakeCore core;
    HttpClient http{core.url()};
    QHash<QByteArray, QByteArray> bodies;
    // Replies to lose after core has stored the job.
    int lost = 0;
    Jobs() {
        core.answer = [this](const CoreRequest &request) { return answer(request); };
    }
    CoreAnswer answer(const CoreRequest &request) {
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
    static QByteArray job(const QJsonDocument &request) {
        QJsonArray groups;
        for (const QJsonValue &action : request["actions"].toArray())
            groups << QJsonObject{{"groupId", action["groupId"]},
                                  {"revision", action["revision"]},
                                  {"outcome", QJsonObject{{"kind", "queued"}}}};
        const QString requestId = request["requestId"].toString();
        return QJsonDocument(QJsonObject{{"jobId", "job-" + requestId}, {"requestId", requestId}, {"groups", groups}})
            .toJson(QJsonDocument::Compact);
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
    jobs.core.answer = [&](const CoreRequest &request) { return jobs.answer(request); };
    outbox->hurry();
    check(waitUntil([&] { return dispatched<Accepted>(ink); }, 500), "a reachable core gets the submission at once");
}

} // namespace

int main(int argc, char **argv) {
    const QCoreApplication app(argc, argv);
    sends();
    lostReplies();
    refusals();
    resumes();
    stops();
    waitsOffline();
    if (failures == 0) std::puts("PASS: conversion outbox");
    return failures;
}
