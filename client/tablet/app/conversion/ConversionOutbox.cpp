#include "ConversionOutbox.h"
#include "ApiModels.h"
#include <QtCore/QDebug>
#include <QtCore/QJsonDocument>
#include <QtCore/QJsonObject>
#include <algorithm>
#include <optional>

namespace {

constexpr int pollMs = 1000;
constexpr int maxRetryMs = 60000;

const Submission *submission(const InkState &ink, const SubmissionId &request) {
    const auto entry = std::find_if(ink.outbox.begin(), ink.outbox.end(),
                                    [&](const Submission &each) { return each.requestId == request; });
    return entry != ink.outbox.end() ? &*entry : nullptr;
}

// Core answers a known request before checking it, so a 4xx means it holds no job.
// A 401 says nothing about the request.
bool refused(const HttpResponse &response) {
    return response.error.isEmpty() && response.status / 100 == 4 && response.status != 401;
}

QString message(const HttpResponse &response) { return QJsonDocument::fromJson(response.body)["message"].toString(); }

QString name(const SubmissionId &request) { return request.uuid.toString(QUuid::WithoutBraces); }

} // namespace

ConversionOutbox::ConversionOutbox(HttpClient &http, InkStore &ink) : QObject(&ink), m_http(http), m_ink(ink) {
    m_timer.setSingleShot(true);
    connect(&m_timer, &QTimer::timeout, this, &ConversionOutbox::advance);
    connect(&ink, &InkStore::changed, this, &ConversionOutbox::wake);
    wake();
}

void ConversionOutbox::hurry() {
    for (auto &entry : m_turns)
        entry.second.next = {};
    wake();
}

// Queued, so no step runs inside the dispatch that caused it.
void ConversionOutbox::wake() { QMetaObject::invokeMethod(this, &ConversionOutbox::advance, Qt::QueuedConnection); }

void ConversionOutbox::advance() {
    std::map<SubmissionId, Turn> turns;
    for (const Submission &each : m_ink.state().outbox)
        turns[each.requestId] = m_turns[each.requestId];
    m_turns = std::move(turns);
    m_timer.stop();
    std::vector<SubmissionId> due;
    for (const auto &[request, turn] : m_turns) {
        if (turn.inFlight) continue;
        const int left = int(turn.next.remainingTime());
        if (left <= 0) due.push_back(request);
        else if (!m_timer.isActive() || left < m_timer.remainingTime()) m_timer.start(left);
    }
    for (const SubmissionId &request : due)
        send(request);
}

void ConversionOutbox::send(const SubmissionId &request) {
    m_turns[request].inFlight = true;
    m_ink.dispatch(Attempt{request});
    const Submission *entry = submission(m_ink.state(), request);
    // An attempt that was not saved must not reach core.
    if (!entry || std::holds_alternative<Pending>(entry->dispatch)) return wait(request, false);
    const auto done = [this, request](const HttpResponse &response) { receive(request, response); };
    if (const auto *accepted = std::get_if<Accepted>(&entry->dispatch))
        return m_http.get("v1/conversions/" + accepted->jobId.value, this, done);
    qInfo().noquote() << "Conversion" << name(request) << "sent:" << entry->members.size() << "groups,"
                      << entry->body.size() << "bytes";
    m_http.postJson("v1/conversions", entry->body, this, done);
}

void ConversionOutbox::receive(const SubmissionId &request, const HttpResponse &response) {
    QString error = response.error;
    const auto job = response.ok() ? api::parse<api::ConversionJob>(response.body, &error) : std::nullopt;
    if (job) m_ink.dispatch(Accept{request, JobId{job->jobId}, response.body});
    else
        qWarning().noquote() << "Conversion" << name(request) << "got HTTP" << response.status << message(response)
                             << error;
    if (refused(response)) m_ink.dispatch(Refuse{request, {response.status, message(response)}});
    wait(request, job.has_value());
}

void ConversionOutbox::wait(const SubmissionId &request, bool answered) {
    Turn &turn = m_turns[request];
    turn.inFlight = false;
    turn.next = QDeadlineTimer(answered ? pollMs : turn.retryMs);
    turn.retryMs = answered ? Turn().retryMs : std::min(turn.retryMs * 2, maxRetryMs);
    wake();
}
