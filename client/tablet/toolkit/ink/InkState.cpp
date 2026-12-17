#include "InkState.h"
#include <algorithm>

namespace {

bool hasStrokes(const InkState &ink, const GroupId &group) {
    return std::any_of(ink.strokes.begin(), ink.strokes.end(),
                       [&](const auto &entry) { return entry.second.groupId == group; });
}

void dropSubmission(InkState &ink, const GroupId &group) {
    const auto queued = [&](const Submission &submission) { return submission.groupId == group; };
    ink.outbox.erase(std::remove_if(ink.outbox.begin(), ink.outbox.end(), queued), ink.outbox.end());
}

// The outbox holds exactly the Queued groups.
void setPhase(InkState &ink, Change &change, Phase phase) {
    dropSubmission(ink, change.id);
    if (const auto *queued = std::get_if<Queued>(&phase))
        ink.outbox.push_back({queued->submissionId, change.id, change.revision});
    change.phase = std::move(phase);
}

// LocalOnly and Stale ink keep their phase when edited.
void edit(InkState &ink, Change &change) {
    ++change.revision;
    if (!std::holds_alternative<LocalOnly>(change.phase) && !std::holds_alternative<Stale>(change.phase))
        setPhase(ink, change, Drafting{});
}

// LocalOnly ink never goes Stale.
void stale(InkState &ink, Change &change, const QString &reason) {
    if (!std::holds_alternative<LocalOnly>(change.phase)) setPhase(ink, change, Stale{reason});
}

void removeStrokes(InkState &ink, const StrokeIds &ids) {
    std::set<GroupId> touched;
    for (const StrokeId &id : ids) {
        const auto stroke = ink.strokes.find(id);
        if (stroke == ink.strokes.end()) continue;
        touched.insert(stroke->second.groupId);
        ink.strokes.erase(stroke);
    }
    for (const GroupId &group : touched) {
        if (hasStrokes(ink, group)) {
            edit(ink, ink.groups.at(group));
        } else {
            dropSubmission(ink, group);
            ink.groups.erase(group);
        }
    }
}

Change *current(InkState &ink, const GroupId &group, int revision) {
    const auto change = ink.groups.find(group);
    return change != ink.groups.end() && change->second.revision == revision ? &change->second : nullptr;
}

void apply(InkState &ink, const Draw &draw) {
    const InkStroke &stroke = draw.stroke;
    if (!ink.strokes.emplace(stroke.id, stroke).second) return;
    if (const auto group = ink.groups.find(stroke.groupId); group != ink.groups.end()) return edit(ink, group->second);
    const Phase phase = draw.localOnly ? Phase(LocalOnly{}) : Phase(Drafting{});
    ink.groups.emplace(stroke.groupId, Change{stroke.groupId, 1, phase});
}

void apply(InkState &ink, const Erase &erase) { removeStrokes(ink, erase.strokeIds); }

void apply(InkState &ink, const StartClock &start) {
    if (!ink.originMs) ink.originMs = start.ms;
}

void apply(InkState &ink, const Queue &queue) {
    Change *change = current(ink, queue.groupId, queue.revision);
    if (change && std::holds_alternative<Drafting>(change->phase)) setPhase(ink, *change, Queued{queue.submissionId});
}

void apply(InkState &ink, const MarkSent &sent) {
    const auto submission = std::find_if(ink.outbox.begin(), ink.outbox.end(),
                                         [&](const Submission &queued) { return queued.id == sent.submissionId; });
    if (submission == ink.outbox.end()) return;
    const int revision = submission->revision;
    setPhase(ink, ink.groups.at(submission->groupId), Sent{sent.submissionId, revision});
}

// Unresolved strokes move to a child derived from the result.
void apply(InkState &ink, const DeliverResult &result) {
    Change *change = current(ink, result.groupId, result.revision);
    if (!change || !std::holds_alternative<Sent>(change->phase)) return;
    if (!result.proposal && result.choices.isEmpty()) return setPhase(ink, *change, Unresolved{});
    const GroupId child{QUuid::createUuidV5(result.resultId.uuid, QByteArrayLiteral("unresolved"))};
    for (const StrokeId &id : result.unresolvedStrokeIds) {
        const auto stroke = ink.strokes.find(id);
        if (stroke == ink.strokes.end() || stroke->second.groupId != change->id) continue;
        stroke->second.groupId = child;
        ink.groups.emplace(child, Change{child, 1, Drafting{}});
    }
    setPhase(ink, *change,
             result.proposal ? Phase(*result.proposal) : Phase(Choosing{result.resultId, result.choices}));
}

void apply(InkState &ink, const Choose &choose) {
    const auto group = ink.groups.find(choose.groupId);
    if (group == ink.groups.end()) return;
    const auto *choosing = std::get_if<Choosing>(&group->second.phase);
    if (choosing && choosing->resultId == choose.resultId)
        setPhase(ink, group->second, Compiling{choose.resultId, choose.choice});
}

void apply(InkState &ink, const Confirm &confirm) {
    Change *change = current(ink, confirm.groupId, confirm.revision);
    const auto *proposed = change ? std::get_if<Proposed>(&change->phase) : nullptr;
    if (!proposed || proposed->proposalId != confirm.proposalId) return;
    ink.confirmations[confirm.proposalId] = {change->id, change->revision, proposed->coveredStrokeIds};
    setPhase(ink, *change, Committing{confirm.proposalId});
}

// Retires acknowledged strokes the proposal covered, once.
void apply(InkState &ink, const Receipt &receipt) {
    const auto confirmation = ink.confirmations.find(receipt.proposalId);
    if (confirmation == ink.confirmations.end() || confirmation->second.retired) return;
    confirmation->second.retired = true;
    StrokeIds retired;
    std::set<QString> sources;
    for (const StrokeId &id : receipt.acknowledgedStrokeIds) {
        const auto stroke = ink.strokes.find(id);
        if (stroke == ink.strokes.end() || !confirmation->second.coveredStrokeIds.count(id)) continue;
        retired.insert(id);
        sources.insert(stroke->second.drawnOn);
    }
    removeStrokes(ink, retired);
    if (receipt.sourceLoaded) return;
    for (const auto &entry : ink.strokes)
        if (sources.count(entry.second.drawnOn))
            stale(ink, ink.groups.at(entry.second.groupId), QStringLiteral("source replaced"));
}

// Moves offset through splices; true when one removed its text.
bool moveOffset(qsizetype &offset, TextAnchor::Affinity affinity, const std::vector<Splice> &splices) {
    bool removed = false;
    for (const Splice &splice : splices) {
        if (offset > splice.start && offset < splice.end) {
            removed = true;
            offset = splice.start;
        } else if (offset >= splice.end && (offset > splice.start || affinity == TextAnchor::Affinity::After)) {
            offset += splice.length - (splice.end - splice.start);
        }
    }
    return removed;
}

void apply(InkState &ink, const Rebase &rebase) {
    std::set<GroupId> removed;
    for (auto &entry : ink.strokes) {
        InkStroke &stroke = entry.second;
        if (stroke.drawnOn != rebase.from) continue;
        stroke.drawnOn = rebase.to;
        for (std::optional<Anchor> &anchor : stroke.anchors) {
            auto *text = anchor ? std::get_if<TextAnchor>(&*anchor) : nullptr;
            auto *margin = anchor ? std::get_if<MarginAnchor>(&*anchor) : nullptr;
            // A line start keeps the text after it.
            const bool lost =
                text ? moveOffset(text->offset, text->affinity, rebase.splices)
                     : margin && moveOffset(margin->lineOffset, TextAnchor::Affinity::After, rebase.splices);
            if (lost) removed.insert(stroke.groupId);
        }
    }
    for (const GroupId &group : removed)
        stale(ink, ink.groups.at(group), QStringLiteral("anchored text deleted"));
}

void apply(InkState &ink, const MarkStale &mark) {
    if (const auto group = ink.groups.find(mark.groupId); group != ink.groups.end())
        stale(ink, group->second, mark.reason);
}

} // namespace

InkState reduce(InkState ink, const InkAction &action) {
    std::visit([&](const auto &each) { apply(ink, each); }, action);
    return ink;
}
