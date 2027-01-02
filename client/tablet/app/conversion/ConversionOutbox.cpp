#include "ConversionOutbox.h"
#include "ApiModels.h"
#include "ConversionResults.h"
#include "FileInkStates.h"
#include "VaultEvents.h"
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

// Ends the wait for an accepted job that core no longer holds.
Deliver lost(const InkState &ink, const SubmissionId &request) {
    Deliver deliver{request, {}};
    if (const Submission *entry = submission(ink, request))
        for (const Member &member : entry->members)
            deliver.results.push_back({member.groupId, member.revision, Rejected{"The server lost this conversion."}});
    return deliver;
}

// What an open strike or block edit removes, or none.
std::optional<Rebase> taken(const InkState &ink, const Edit &edit) {
    const bool single = edit.contributors.size() == 1 && edit.proposals.size() == 1;
    if (!single || !std::holds_alternative<Open>(edit.state)) return std::nullopt;
    const auto removal = [](const auto &command) {
        return Rebase{command.placedOn, {}, {{command.start, command.end, 0}}, {}};
    };
    const GroupId &group = edit.contributors.front().groupId;
    if (const auto strike = ink.strikes.find(group); strike != ink.strikes.end()) return removal(strike->second);
    if (const auto block = ink.blockEdits.find(group); block != ink.blockEdits.end()) return removal(block->second);
    return std::nullopt;
}

// What applying a proposal does to the page's text.
Rebase effect(const Edit &edit, const ProposalId &applied) {
    Rebase rebase{edit.placedOn, {}, {}, {applied}};
    for (const Proposal &proposal : edit.proposals)
        if (proposal.id == applied)
            for (const Replacement &range : proposal.replacements)
                rebase.splices.push_back({range.start, range.end, range.text.size()});
    return rebase;
}

// Whether ink not yet settled would lose its text.
bool losesInk(const InkState &ink, const Rebase &deletion) {
    const InkState after = reduce(ink, deletion);
    return std::any_of(ink.groups.begin(), ink.groups.end(), [&](const auto &entry) {
        const Change &group = entry.second;
        const bool settled = std::holds_alternative<Stale>(group.phase) || retryable(ink, group);
        return !settled && !ink.strikes.count(group.id) && !ink.blockEdits.count(group.id)
               && std::holds_alternative<Stale>(after.groups.at(group.id).phase);
    });
}

// Open edits of strikes and block edits need no review.
std::vector<Apply> unreviewed(const InkState &ink) {
    std::vector<Apply> applications;
    for (const auto &[id, edit] : ink.edits) {
        const std::optional<Rebase> removal = taken(ink, edit);
        if (!removal) continue;
        const ProposalId &proposal = edit.proposals.front().id;
        // An edit can arrive after its text has moved on.
        if (!losesInk(ink, effect(edit, proposal)) && !losesInk(ink, *removal)) applications.push_back({id, proposal});
    }
    return applications;
}

// Drops edits whose text an applied edit changed, reopening strikes.
std::vector<InkAction> overtaken(const InkState &ink, const Receipt &receipt) {
    std::vector<InkAction> actions;
    const auto applied = std::find_if(ink.edits.begin(), ink.edits.end(), [&](const auto &entry) {
        const auto *applying = std::get_if<Applying>(&entry.second.state);
        return applying && applying->proposalId == receipt.proposalId;
    });
    if (applied == ink.edits.end() || receipt.state != ProposalState::Applied) return actions;
    const InkState after = reduce(ink, effect(applied->second, receipt.proposalId));
    for (const auto &[id, edit] : ink.edits) {
        const auto left = after.edits.find(id);
        if (!taken(ink, edit) || (left != after.edits.end() && taken(after, left->second))) continue;
        const Member &command = edit.contributors.front();
        actions.emplace_back(Dismiss{id});
        // Reopened, a block edit would go on the old text.
        if (ink.strikes.count(command.groupId)) actions.emplace_back(Retry{command.groupId, command.revision});
    }
    return actions;
}

template <class Tag> QString name(const Id<Tag> &id) { return id.uuid.toString(QUuid::WithoutBraces); }
template <class Tag> QString name(const Key<Tag> &key) { return key.value; }
template <class... Ids> QString name(const std::variant<Ids...> &owed) {
    return std::visit([](const auto &id) { return name(id); }, owed);
}

} // namespace

ConversionOutbox::ConversionOutbox(HttpClient &http, InkStore &ink) : QObject(&ink), m_http(http), m_ink(ink) {
    m_timer.setSingleShot(true);
    connect(&m_timer, &QTimer::timeout, this, &ConversionOutbox::advance);
    connect(&ink, &InkStore::changed, this, &ConversionOutbox::wake);
    wake();
}

void ConversionOutbox::serve(FileInkStates &files, HttpClient &http, const VaultEvents &events) {
    connect(&files, &FileInkStates::opened, &files, [&http, &events](const QString &, InkStore *ink) {
        connect(&events, &VaultEvents::ready, new ConversionOutbox(http, *ink), &ConversionOutbox::hurry);
    });
    for (const QString &fileId : files.unsettled())
        files.forFile(fileId);
}

void ConversionOutbox::hurry() {
    for (auto &entry : m_turns)
        entry.second = {entry.second.inFlight};
    wake();
}

// Queued, so no step runs inside the dispatch that caused it.
void ConversionOutbox::wake() { QMetaObject::invokeMethod(this, &ConversionOutbox::advance, Qt::QueuedConnection); }

std::vector<ConversionOutbox::Owed> ConversionOutbox::owed() const {
    std::vector<Owed> owed;
    for (const auto &entry : m_ink.state().edits)
        if (const auto *applying = std::get_if<Applying>(&entry.second.state))
            owed.push_back(applying->requestId ? Owed(*applying->requestId) : Owed(applying->proposalId));
    for (const Submission &submission : m_ink.state().outbox)
        owed.emplace_back(submission.requestId);
    return owed;
}

void ConversionOutbox::advance() {
    for (const Apply &apply : unreviewed(m_ink.state()))
        m_ink.dispatch(apply);
    std::map<Owed, Turn> turns;
    for (const Owed &each : owed())
        turns[each] = m_turns[each];
    m_turns = std::move(turns);
    m_timer.stop();
    std::vector<Owed> due;
    for (const auto &[each, turn] : m_turns) {
        if (turn.inFlight) continue;
        const int left = int(turn.next.remainingTime());
        if (left <= 0) due.push_back(each);
        else if (!m_timer.isActive() || left < m_timer.remainingTime()) m_timer.start(left);
    }
    for (const Owed &each : due)
        std::visit([this](const auto &id) { send(id); }, each);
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

// Core applies a proposal at most once, so a repeat returns the same receipt.
void ConversionOutbox::send(const ProposalId &proposal) { apply(proposal, {proposal}, "/" + proposal.value, {}); }

// Sends the edits still applying under one request.
void ConversionOutbox::send(const ApplicationId &request) {
    api::ApplyRequest list{name(request), {}, {}};
    std::vector<ProposalId> proposals;
    for (const auto &[id, edit] : m_ink.state().edits) {
        const auto *applying = std::get_if<Applying>(&edit.state);
        if (!applying || applying->requestId != request) continue;
        list.notePath = edit.notePath;
        list.proposalIds.push_back(applying->proposalId.value);
        proposals.push_back(applying->proposalId);
    }
    apply(request, proposals, {}, api::encode(list));
}

void ConversionOutbox::apply(const Owed &owed, const std::vector<ProposalId> &proposals, const QString &path,
                             const QByteArray &body) {
    m_turns[owed].inFlight = true;
    qInfo().noquote() << "Application" << name(owed) << "sent:" << proposals.size() << "edits";
    m_http.postJson("v1/conversions/applications" + path, body, this,
                    [this, owed, proposals](const HttpResponse &response) { receive(owed, proposals, response); });
}

void ConversionOutbox::receive(const SubmissionId &request, const HttpResponse &response) {
    QString error = response.error;
    const auto job = response.ok() ? readJob(response.body, &error) : std::nullopt;
    if (job) {
        m_ink.dispatch(Accept{request, job->id, response.body});
        m_ink.dispatch(Deliver{request, job->finished});
    } else {
        qWarning().noquote() << "Conversion" << name(request) << "got HTTP" << response.status << message(response)
                             << error;
    }
    if (refused(response)) {
        m_ink.dispatch(Refuse{request, {response.status, message(response)}});
        m_ink.dispatch(lost(m_ink.state(), request));
    }
    // An answer that could not be saved is asked for again.
    wait(request, job && !m_ink.unsaved());
}

void ConversionOutbox::receive(const Owed &owed, const std::vector<ProposalId> &proposals,
                               const HttpResponse &response) {
    QString error = response.error;
    const auto receipts = response.ok() ? readReceipts(proposals, response.body, &error) : std::nullopt;
    if (receipts) {
        std::vector<InkAction> actions(receipts->begin(), receipts->end());
        for (const Receipt &receipt : *receipts)
            for (const InkAction &action : overtaken(m_ink.state(), receipt))
                actions.push_back(action);
        m_ink.dispatch(actions);
    } else {
        qWarning().noquote() << "Application" << name(owed) << "got HTTP" << response.status << message(response)
                             << error;
    }
    if (refused(response)) {
        if (const auto *list = std::get_if<ApplicationId>(&owed)) m_ink.dispatch(ApplyEach{*list});
        // Core no longer holds the proposal or its note, so only a new reading helps.
        else m_ink.dispatch(Receipt{proposals.front(), ProposalState::Stale, {}});
    }
    // Still owed only when no receipt was saved.
    wait(owed, false);
}

void ConversionOutbox::wait(const Owed &owed, bool answered) {
    Turn &turn = m_turns[owed];
    turn.inFlight = false;
    turn.next = QDeadlineTimer(answered ? pollMs : turn.retryMs);
    turn.retryMs = answered ? Turn().retryMs : std::min(turn.retryMs * 2, maxRetryMs);
    wake();
}
