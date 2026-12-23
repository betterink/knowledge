#include "InkState.h"
#include <algorithm>
#include <utility>

namespace {

bool hasStrokes(const InkState &ink, const GroupId &group) {
    return std::any_of(ink.strokes.begin(), ink.strokes.end(),
                       [&](const auto &entry) { return entry.second.groupId == group; });
}

Submission *submission(InkState &ink, const SubmissionId &request) {
    const auto entry = std::find_if(ink.outbox.begin(), ink.outbox.end(),
                                    [&](const Submission &each) { return each.requestId == request; });
    return entry != ink.outbox.end() ? &*entry : nullptr;
}

// Leaving a Pending submission voids it; others retire once unwaited.
void release(InkState &ink, const Phase &left) {
    const auto *queued = std::get_if<Queued>(&left);
    const Submission *entry = queued ? submission(ink, queued->submissionId) : nullptr;
    if (!entry) return;
    const auto waiting = [&](const auto &group) { return group.second.phase == left; };
    if (std::holds_alternative<Pending>(entry->dispatch))
        for (auto &group : ink.groups)
            if (waiting(group)) group.second.phase = Drafting{};
    if (std::any_of(ink.groups.begin(), ink.groups.end(), waiting)) return;
    const auto retired = [&](const Submission &each) { return each.requestId == queued->submissionId; };
    ink.outbox.erase(std::remove_if(ink.outbox.begin(), ink.outbox.end(), retired), ink.outbox.end());
}

void setPhase(InkState &ink, Change &change, Phase phase) {
    const Phase left = std::exchange(change.phase, std::move(phase));
    if (!(left == change.phase)) release(ink, left);
}

// LocalOnly and Stale ink keep their phase when edited.
void edit(InkState &ink, Change &change) {
    ++change.revision;
    if (!std::holds_alternative<LocalOnly>(change.phase) && !std::holds_alternative<Stale>(change.phase))
        setPhase(ink, change, Drafting{});
}

// LocalOnly ink never goes Stale.
void stale(InkState &ink, Change &change, Stale::Reason reason) {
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
            const Phase left = ink.groups.at(group).phase;
            ink.groups.erase(group);
            release(ink, left);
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

bool queueable(InkState &ink, const Queue &queue) {
    std::set<GroupId> seen;
    return !queue.members.empty() && !submission(ink, queue.requestId)
           && std::all_of(queue.members.begin(), queue.members.end(), [&](const Member &member) {
                  const Change *change = current(ink, member.groupId, member.revision);
                  return change && std::holds_alternative<Drafting>(change->phase)
                         && seen.insert(member.groupId).second;
              });
}

void apply(InkState &ink, const Queue &queue) {
    if (!queueable(ink, queue)) return;
    for (const Member &member : queue.members)
        ink.groups.at(member.groupId).phase = Queued{queue.requestId};
    ink.outbox.push_back({queue.requestId, queue.notePath, queue.baseSourceHash, queue.members, queue.body, Pending{}});
}

void apply(InkState &ink, const Attempt &attempt) {
    Submission *entry = submission(ink, attempt.requestId);
    if (entry && std::holds_alternative<Pending>(entry->dispatch)) entry->dispatch = Attempted{};
}

// Later polls of the same job replace its snapshot.
void apply(InkState &ink, const Accept &accept) {
    Submission *entry = submission(ink, accept.requestId);
    if (!entry || std::holds_alternative<Pending>(entry->dispatch)) return;
    const auto *accepted = std::get_if<Accepted>(&entry->dispatch);
    if (!accepted || accepted->jobId == accept.jobId) entry->dispatch = Accepted{accept.jobId, accept.job};
}

// Members still waiting return to Drafting with the cause, retiring the submission.
void apply(InkState &ink, const Refuse &refuse) {
    const Submission *entry = submission(ink, refuse.requestId);
    if (!entry || !std::holds_alternative<Attempted>(entry->dispatch)) return;
    const Phase queued = Queued{refuse.requestId};
    for (auto &group : ink.groups)
        if (group.second.phase == queued) setPhase(ink, group.second, Drafting{refuse.refusal});
}

// Unresolved strokes move to a child derived from the result.
void apply(InkState &ink, const DeliverResult &result) {
    Change *change = current(ink, result.groupId, result.revision);
    const auto *queued = change ? std::get_if<Queued>(&change->phase) : nullptr;
    const Submission *entry = queued ? submission(ink, queued->submissionId) : nullptr;
    if (!entry || !std::holds_alternative<Accepted>(entry->dispatch)) return;
    if (!result.proposal && result.choices.isEmpty()) return setPhase(ink, *change, Unresolved{});
    const GroupId child{QUuid::createUuidV5(QUuid(), "unresolved:" + result.resultId.value)};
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
        sources.insert(stroke->second.placedOn);
    }
    removeStrokes(ink, retired);
    if (receipt.sourceLoaded) return;
    for (const auto &entry : ink.strokes)
        if (sources.count(entry.second.placedOn))
            stale(ink, ink.groups.at(entry.second.groupId), Stale::Reason::SourceReplaced);
}

// Moves offset with its unit; returns the splice removing that unit.
const Splice *move(qsizetype &offset, qsizetype unit, const std::vector<Splice> &splices) {
    qsizetype shift = 0;
    for (const Splice &splice : splices) {
        if (unit < splice.start) break;
        if (unit < splice.end) {
            offset = splice.start + shift;
            return &splice;
        }
        shift += splice.length - (splice.end - splice.start);
    }
    offset += shift;
    return nullptr;
}

// Before belongs to the unit left of its offset.
const Splice *move(Anchor &anchor, const std::vector<Splice> &splices) {
    if (auto *text = std::get_if<TextAnchor>(&anchor))
        return move(text->offset, text->affinity == TextAnchor::Affinity::Before ? text->offset - 1 : text->offset,
                    splices);
    auto &margin = std::get<MarginAnchor>(anchor);
    return move(margin.lineOffset, margin.lineOffset, splices);
}

// Whether an applied proposal covered the stroke.
bool covered(const InkState &ink, const std::set<ProposalId> &applied, const StrokeId &id) {
    return std::any_of(applied.begin(), applied.end(), [&](const ProposalId &proposal) {
        const auto confirmation = ink.confirmations.find(proposal);
        return confirmation != ink.confirmations.end() && confirmation->second.coveredStrokeIds.count(id);
    });
}

void apply(InkState &ink, const Rebase &rebase) {
    if (rebase.from == rebase.to) return;
    // Groups losing anchors; true when any text was rewritten.
    std::map<GroupId, bool> lost;
    for (auto &[id, stroke] : ink.strokes) {
        if (stroke.placedOn != rebase.from) continue;
        stroke.placedOn = rebase.to;
        for (std::optional<Anchor> &anchor : stroke.anchors) {
            const Splice *removing = anchor ? move(*anchor, rebase.splices) : nullptr;
            if (removing && !covered(ink, rebase.applied, id)) lost[stroke.groupId] |= removing->length > 0;
        }
    }
    for (const auto &[group, rewritten] : lost)
        stale(ink, ink.groups.at(group), rewritten ? Stale::Reason::TextRewritten : Stale::Reason::TextDeleted);
}

} // namespace

Accepts accepts(const Phase &phase) {
    if (std::holds_alternative<LocalOnly>(phase)) return Accepts::LocalOnly;
    const bool closed = std::holds_alternative<Committing>(phase) || std::holds_alternative<Stale>(phase);
    return closed ? Accepts::Nothing : Accepts::Convertible;
}

InkState reduce(InkState ink, const InkAction &action) {
    std::visit([&](const auto &each) { apply(ink, each); }, action);
    return ink;
}
