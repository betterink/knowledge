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

// LocalOnly ink keeps its phase when edited.
void edit(InkState &ink, Change &change) {
    ++change.revision;
    if (!std::holds_alternative<LocalOnly>(change.phase)) setPhase(ink, change, Drafting{});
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

} // namespace

InkState reduce(InkState ink, const InkAction &action) {
    std::visit([&](const auto &each) { apply(ink, each); }, action);
    return ink;
}
