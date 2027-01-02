#include "InkState.h"
#include <algorithm>
#include <utility>

namespace {

constexpr size_t undoLimit = 100;

bool hasStrokes(const InkState &ink, const GroupId &group) {
    return std::any_of(ink.strokes.begin(), ink.strokes.end(),
                       [&](const auto &entry) { return entry.second.groupId == group; });
}

bool holdsCommand(const InkState &ink, const GroupId &group) {
    return ink.strikes.count(group) || ink.blockEdits.count(group);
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

// LocalOnly and Stale ink keep their phase when revised.
void revise(InkState &ink, Change &change) {
    ++change.revision;
    if (!std::holds_alternative<LocalOnly>(change.phase) && !std::holds_alternative<Stale>(change.phase))
        setPhase(ink, change, Drafting{});
}

// LocalOnly ink and Applied changes never go Stale.
void stale(InkState &ink, Change &change, Stale::Reason reason) {
    if (!std::holds_alternative<LocalOnly>(change.phase) && !std::holds_alternative<Applied>(change.phase))
        setPhase(ink, change, Stale{reason});
}

// Removes strokes and names the groups that held them.
std::set<GroupId> take(InkState &ink, const StrokeIds &ids) {
    std::set<GroupId> touched;
    for (const StrokeId &id : ids) {
        const auto stroke = ink.strokes.find(id);
        if (stroke == ink.strokes.end()) continue;
        touched.insert(stroke->second.groupId);
        ink.strokes.erase(stroke);
    }
    return touched;
}

void withdraw(InkState &ink, const GroupId &group) {
    const Phase left = ink.groups.at(group).phase;
    ink.groups.erase(group);
    release(ink, left);
}

Change *current(InkState &ink, const GroupId &group, int revision) {
    const auto change = ink.groups.find(group);
    return change != ink.groups.end() && change->second.revision == revision ? &change->second : nullptr;
}

// Strokes a change swaps; one ID may be in both.
struct Swap {
    std::vector<InkStroke *> before, after;
};

std::vector<InkStroke *> pointers(std::vector<InkStroke> &strokes) {
    std::vector<InkStroke *> result;
    for (InkStroke &stroke : strokes)
        result.push_back(&stroke);
    return result;
}

Swap swapOf(Drawn &drawn) { return {{}, pointers(drawn.strokes)}; }
Swap swapOf(Erased &erased) { return {pointers(erased.taken), pointers(erased.kept)}; }

Swap forward(InkStep &step) {
    return std::visit([](auto &change) { return swapOf(change); }, step.change);
}

Swap backward(InkStep &step) {
    const Swap swap = forward(step);
    return {swap.after, swap.before};
}

// Every stroke the step holds.
std::vector<InkStroke *> strokesOf(InkStep &step) {
    Swap swap = forward(step);
    swap.before.insert(swap.before.end(), swap.after.begin(), swap.after.end());
    return swap.before;
}

// Which way a step is crossed.
using Way = Swap (*)(InkStep &);

// Swaps the step's strokes and settles their groups.
void cross(InkState &ink, InkStep &step, Way way) {
    const Swap swap = way(step);
    for (const Change &group : std::exchange(step.withdrawn, {}))
        ink.groups.emplace(group.id, group);
    StrokeIds leaving;
    for (InkStroke *stroke : swap.before) {
        // It may have moved or changed groups since.
        *stroke = ink.strokes.at(stroke->id);
        leaving.insert(stroke->id);
    }
    std::set<GroupId> touched = take(ink, leaving);
    for (const InkStroke *stroke : swap.after) {
        ink.strokes.emplace(stroke->id, *stroke);
        touched.insert(stroke->groupId);
    }
    for (const GroupId &group : touched) {
        if (hasStrokes(ink, group)) {
            revise(ink, ink.groups.at(group));
            continue;
        }
        step.withdrawn.push_back(ink.groups.at(group));
        withdraw(ink, group);
    }
}

// Whether crossing the step would swap exactly its strokes.
bool fits(const InkState &ink, InkStep &step, Way way) {
    const Swap swap = way(step);
    StrokeIds leaving;
    for (const InkStroke *stroke : swap.before)
        leaving.insert(stroke->id);
    const auto shown = [&](const StrokeId &id) { return ink.strokes.count(id) > 0; };
    return std::all_of(leaving.begin(), leaving.end(), shown)
           && std::all_of(swap.after.begin(), swap.after.end(), [&](const InkStroke *stroke) {
                  const auto its = [&](const Change &group) { return group.id == stroke->groupId; };
                  return (!shown(stroke->id) || leaving.count(stroke->id))
                         && (ink.groups.count(stroke->groupId)
                             || std::any_of(step.withdrawn.begin(), step.withdrawn.end(), its));
              });
}

void dropVoidSteps(InkState &ink, std::vector<InkStep> &steps, Way way) {
    while (!steps.empty() && !fits(ink, steps.back(), way))
        steps.pop_back();
}

void travel(InkState &ink, std::vector<InkStep> &from, std::vector<InkStep> &to, Way way) {
    if (from.empty()) return;
    InkStep step = std::move(from.back());
    from.pop_back();
    cross(ink, step, way);
    to.push_back(std::move(step));
}

void apply(InkState &ink, const Undo &) { travel(ink, ink.history.undo, ink.history.redo, backward); }

void apply(InkState &ink, const Redo &) { travel(ink, ink.history.redo, ink.history.undo, forward); }

// Makes the writer's change the next step to undo.
void record(InkState &ink, InkChange change) {
    InkStep step{std::move(change), {}};
    cross(ink, step, forward);
    ink.history.redo.clear();
    std::vector<InkStep> &undo = ink.history.undo;
    undo.push_back(std::move(step));
    if (undo.size() > undoLimit) undo.erase(undo.begin());
}

void apply(InkState &ink, const DrawMany &draw) {
    Drawn drawn;
    for (const InkStroke &stroke : draw.strokes)
        if (!holdsCommand(ink, stroke.groupId) && !ink.strokes.count(stroke.id)) drawn.strokes.push_back(stroke);
    if (drawn.strokes.empty()) return;
    if (draw.originMs) ink.originMs = draw.originMs;
    const Phase phase = draw.localOnly ? Phase(LocalOnly{}) : Phase(Drafting{});
    // Its first strokes make this revision 1.
    for (const InkStroke &stroke : drawn.strokes)
        ink.groups.emplace(stroke.groupId, Change{stroke.groupId, 0, phase});
    record(ink, std::move(drawn));
}

void apply(InkState &ink, const Draw &draw) { apply(ink, DrawMany{{draw.stroke}, draw.localOnly, draw.originMs}); }

void apply(InkState &ink, const Erase &erase) {
    Erased erased;
    std::set<GroupId> touched;
    for (const StrokeId &id : erase.strokeIds)
        if (const auto stroke = ink.strokes.find(id); stroke != ink.strokes.end()) {
            erased.taken.push_back(stroke->second);
            touched.insert(stroke->second.groupId);
        }
    for (const InkStroke &stroke : erase.kept)
        if (touched.count(stroke.groupId) && (!ink.strokes.count(stroke.id) || erase.strokeIds.count(stroke.id)))
            erased.kept.push_back(stroke);
    if (!erased.taken.empty()) record(ink, std::move(erased));
}

// Starts the command's group; a known group refuses it.
template <class Command> void add(InkState &ink, std::map<GroupId, Command> &commands, const Command &command) {
    if (ink.groups.emplace(command.groupId, Change{command.groupId, 1, Drafting{}}).second)
        commands.emplace(command.groupId, command);
}

// Withdraws the commands that pass test.
template <class Command, class Test> void withdrawIf(InkState &ink, std::map<GroupId, Command> &commands, Test test) {
    for (auto entry = commands.begin(); entry != commands.end();) {
        const GroupId group = entry->first;
        const bool goes = test(entry->second);
        entry = goes ? commands.erase(entry) : std::next(entry);
        if (goes) withdraw(ink, group);
    }
}

bool landed(const InkState &ink, const GroupId &group) {
    const auto change = ink.groups.find(group);
    return change != ink.groups.end() && std::holds_alternative<Applied>(change->second.phase);
}

// An Applied strike refuses the whole change.
void apply(InkState &ink, const Restrike &restrike) {
    const std::set<GroupId> &removed = restrike.removed;
    const auto struck = [&](const GroupId &group) { return ink.strikes.count(group) && landed(ink, group); };
    if (std::any_of(removed.begin(), removed.end(), struck)) return;
    withdrawIf(ink, ink.strikes, [&](const Strike &strike) { return removed.count(strike.groupId); });
    for (const Strike &strike : restrike.added)
        add(ink, ink.strikes, strike);
}

// Whether no block is left, or it is already there.
bool moot(const BlockEdit &edit) {
    return edit.start >= edit.end
           || (edit.destination && edit.start <= *edit.destination && *edit.destination <= edit.end);
}

void apply(InkState &ink, const EditBlock &made) {
    if (!moot(made.edit)) add(ink, ink.blockEdits, made.edit);
}

// Longer than any pause within one burst of strokes.
constexpr qint64 restartGapMs = 60'000;

// Saved ink ends at least the gap before this pen-down.
void apply(InkState &ink, const StartClock &start) {
    if (ink.originMs) return;
    ink.originMs = start.ms;
    for (const auto &[id, stroke] : ink.strokes) {
        const QJsonArray points = stroke.capture["points"].toArray();
        if (points.isEmpty()) continue;
        ink.originMs = std::min(*ink.originMs, start.ms - points.last()["elapsedMs"].toInteger() - restartGapMs);
    }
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

// The groups behind these proposals, or none if any no longer waits.
std::vector<Member> contributors(const InkState &ink, const Change &carrier, const std::vector<Proposal> &proposals,
                                 const Phase &queued) {
    if (holdsCommand(ink, carrier.id)) return {{carrier.id, carrier.revision}};
    std::map<GroupId, int> revisions;
    for (const Proposal &proposal : proposals)
        for (const StrokeId &id : proposal.strokeIds) {
            const auto stroke = ink.strokes.find(id);
            if (stroke == ink.strokes.end()) return {};
            const Change &change = ink.groups.at(stroke->second.groupId);
            if (!(change.phase == queued)) return {};
            revisions[change.id] = change.revision;
        }
    std::vector<Member> members;
    for (const auto &[group, revision] : revisions)
        members.push_back({group, revision});
    return members;
}

// Unresolved strokes move to a child derived from the recognition.
void separate(InkState &ink, const GroupId &group, const Recognised &recognised) {
    const GroupId child{QUuid::createUuidV5(QUuid(), "unresolved:" + recognised.recognitionId.value)};
    for (auto &[id, stroke] : ink.strokes) {
        if (stroke.groupId != group || !recognised.unresolvedStrokeIds.count(id)) continue;
        stroke.groupId = child;
        ink.groups.emplace(child, Change{child, 1, Drafting{}});
    }
}

bool contributes(const Change &change, const Edit &edit) {
    const std::vector<Member> &members = edit.contributors;
    return std::find(members.begin(), members.end(), Member{change.id, change.revision}) != members.end();
}

bool applying(const Edit &edit) { return std::holds_alternative<Applying>(edit.state); }

// Whether core may be writing one of the group's edits.
bool beingApplied(const InkState &ink, const Change &change) {
    return std::any_of(ink.edits.begin(), ink.edits.end(),
                       [&](const auto &entry) { return applying(entry.second) && contributes(change, entry.second); });
}

void apply(InkState &ink, const Withdraw &taken) {
    withdrawIf(ink, ink.blockEdits, [&](const BlockEdit &edit) {
        return edit.groupId == taken.groupId && !landed(ink, edit.groupId)
               && !beingApplied(ink, ink.groups.at(edit.groupId));
    });
}

bool underReview(const InkState &ink, const Change &change) {
    return std::any_of(ink.edits.begin(), ink.edits.end(), [&](const auto &entry) {
        const Edit &edit = entry.second;
        return (std::holds_alternative<Open>(edit.state) || applying(edit)) && contributes(change, edit);
    });
}

void apply(InkState &ink, const Deliver &deliver) {
    const Submission *entry = submission(ink, deliver.requestId);
    if (!entry || !std::holds_alternative<Accepted>(entry->dispatch)) return;
    const QString notePath = entry->notePath, baseSourceHash = entry->baseSourceHash;
    const Phase queued = Queued{deliver.requestId};
    std::vector<std::pair<Change *, const Outcome *>> waiting;
    for (const GroupResult &result : deliver.results) {
        Change *change = current(ink, result.groupId, result.revision);
        if (!change || !(change->phase == queued)) continue;
        if (std::holds_alternative<Superseded>(result.outcome)) revise(ink, *change);
        else waiting.emplace_back(change, &result.outcome);
    }
    for (const auto &[change, outcome] : waiting)
        if (const auto *recognised = std::get_if<Recognised>(outcome))
            for (const auto &[id, proposals] : recognised->edits)
                if (const std::vector<Member> members = contributors(ink, *change, proposals, queued); !members.empty())
                    ink.edits.emplace(id, Edit{id, notePath, baseSourceHash, members, proposals, Open{}});
    for (const auto &[change, outcome] : waiting) {
        if (const auto *recognised = std::get_if<Recognised>(outcome)) separate(ink, change->id, *recognised);
        const auto *rejected = std::get_if<Rejected>(outcome);
        const Phase uncovered = rejected ? Phase(*rejected) : Phase(Unresolved{});
        setPhase(ink, *change, underReview(ink, *change) ? Phase(Delivered{}) : uncovered);
    }
}

// Core never reads one revision twice, so a retry takes the next.
void apply(InkState &ink, const Retry &retry) {
    Change *change = current(ink, retry.groupId, retry.revision);
    if (change && retryable(ink, *change)) revise(ink, *change);
}

Edit *openEdit(InkState &ink, const EditId &id) {
    const auto edit = ink.edits.find(id);
    return edit != ink.edits.end() && std::holds_alternative<Open>(edit->second.state) ? &edit->second : nullptr;
}

const Proposal *proposalOf(const Edit &edit, const ProposalId &id) {
    const auto proposal =
        std::find_if(edit.proposals.begin(), edit.proposals.end(), [&](const Proposal &each) { return each.id == id; });
    return proposal != edit.proposals.end() ? &*proposal : nullptr;
}

void apply(InkState &ink, const Dismiss &dismiss) {
    if (Edit *edit = openEdit(ink, dismiss.editId)) edit->state = Dismissed{};
}

void apply(InkState &ink, const Apply &apply) {
    Edit *edit = openEdit(ink, apply.editId);
    if (edit && proposalOf(*edit, apply.proposalId)) edit->state = Applying{apply.proposalId, apply.requestId};
}

void apply(InkState &ink, const ApplyEach &refused) {
    for (auto &[id, edit] : ink.edits)
        if (auto *sent = std::get_if<Applying>(&edit.state); sent && sent->requestId == refused.requestId)
            sent->requestId.reset();
}

// Other edits outlive a contributor whose last stroke was applied.
void retireContributor(InkState &ink, const Change &change) {
    const Member retired{change.id, change.revision};
    for (auto &entry : ink.edits) {
        std::vector<Member> &members = entry.second.contributors;
        members.erase(std::remove(members.begin(), members.end(), retired), members.end());
    }
}

// Unchanged contributors keep the revision core read, so their other edits stand.
void retire(InkState &ink, const Edit &applied, const StrokeIds &ids) {
    for (const Member &member : applied.contributors)
        if (holdsCommand(ink, member.groupId)) setPhase(ink, ink.groups.at(member.groupId), Applied{});
    for (const GroupId &group : take(ink, ids)) {
        Change &change = ink.groups.at(group);
        const bool unchanged = contributes(change, applied);
        if (!hasStrokes(ink, group)) {
            if (unchanged) retireContributor(ink, change);
            withdraw(ink, group);
        } else if (!unchanged) {
            revise(ink, change);
        }
    }
}

// Why core will never apply the proposal, if it said so.
std::optional<Outdated::Reason> outdated(ProposalState state) {
    switch (state) {
    case ProposalState::Pending:
    case ProposalState::Confirmed:
    case ProposalState::Applied: return std::nullopt;
    case ProposalState::Spent: return Outdated::Reason::Spent;
    case ProposalState::Stale: return Outdated::Reason::Stale;
    case ProposalState::Conflict: return Outdated::Reason::Conflict;
    case ProposalState::Dismissed: return Outdated::Reason::Dismissed;
    case ProposalState::Superseded: return Outdated::Reason::Superseded;
    }
    Q_UNREACHABLE_RETURN(std::nullopt);
}

// Only an applied proposal takes ink, and only what it covers.
void apply(InkState &ink, const Receipt &receipt) {
    const auto entry = std::find_if(ink.edits.begin(), ink.edits.end(), [&](const auto &each) {
        const auto *awaiting = std::get_if<Applying>(&each.second.state);
        return awaiting && awaiting->proposalId == receipt.proposalId;
    });
    if (entry == ink.edits.end()) return;
    if (receipt.state != ProposalState::Applied) {
        const std::optional<Outdated::Reason> reason = outdated(receipt.state);
        entry->second.state = reason ? EditState(Outdated{*reason}) : EditState(Open{});
        return;
    }
    const Edit applied = entry->second;
    ink.edits.erase(entry);
    StrokeIds retired;
    for (const StrokeId &id : proposalOf(applied, receipt.proposalId)->strokeIds)
        if (receipt.retiredStrokeIds.count(id)) retired.insert(id);
    retire(ink, applied, retired);
    // Applied ink never returns.
    const auto spent = [&](InkStep &step) {
        const std::vector<InkStroke *> held = strokesOf(step);
        return std::any_of(held.begin(), held.end(),
                           [&](const InkStroke *stroke) { return retired.count(stroke->id); });
    };
    for (std::vector<InkStep> *steps : {&ink.history.undo, &ink.history.redo})
        steps->erase(std::remove_if(steps->begin(), steps->end(), spent), steps->end());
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

// Moves a range with its text; false if a splice rewrites any.
bool move(Replacement &range, const std::vector<Splice> &splices) {
    const bool insertion = range.start == range.end;
    const bool kept = std::none_of(splices.begin(), splices.end(), [&](const Splice &splice) {
        return splice.start < range.end && range.start < splice.end;
    });
    move(range.start, range.start, splices);
    if (insertion) range.end = range.start;
    else move(range.end, range.end - 1, splices);
    return kept;
}

// An outdated edit keeps the ranges and revision it had.
void carry(Edit &edit, const Rebase &rebase) {
    std::vector<Proposal> moved = edit.proposals;
    bool kept = true, landed = false;
    for (Proposal &proposal : moved) {
        landed |= rebase.applied.count(proposal.id) > 0;
        for (Replacement &range : proposal.replacements)
            kept &= move(range, rebase.splices);
    }
    if (!kept && !landed) {
        edit.state = Outdated{Outdated::Reason::Stale};
        return;
    }
    edit.proposals = std::move(moved);
    edit.placedOn = rebase.to;
}

// Whether an applied proposal covered the stroke.
bool covered(const InkState &ink, const std::set<ProposalId> &applied, const StrokeId &id) {
    return std::any_of(ink.edits.begin(), ink.edits.end(), [&](const auto &entry) {
        const std::vector<Proposal> &proposals = entry.second.proposals;
        return std::any_of(proposals.begin(), proposals.end(), [&](const Proposal &proposal) {
            return applied.count(proposal.id) && proposal.strokeIds.count(id);
        });
    });
}

// Text inserted at either edge stays outside the command.
template <class Command> void moveRange(Command &command, const std::vector<Splice> &splices) {
    qsizetype kept = command.end - command.start;
    for (const Splice &splice : splices)
        kept -= std::max<qsizetype>(0, std::min(splice.end, command.end) - std::max(splice.start, command.start));
    move(command.start, command.start, splices);
    move(command.end, command.end - 1, splices);
    if (kept == 0) command.end = command.start;
}

void move(Strike &strike, const std::vector<Splice> &splices) { moveRange(strike, splices); }

// The gap stays with the line below it.
void move(BlockEdit &edit, const std::vector<Splice> &splices) {
    moveRange(edit, splices);
    if (edit.destination) move(*edit.destination, *edit.destination, splices);
}

bool cuts(const Splice &splice, qsizetype start, qsizetype end) { return splice.start < end && splice.end > start; }
bool cuts(const Splice &splice, const Strike &strike) { return cuts(splice, strike.start, strike.end); }

// A change across the gap leaves no certain destination.
bool cuts(const Splice &splice, const BlockEdit &edit) {
    return cuts(splice, edit.start, edit.end)
           || (edit.destination && cuts(splice, *edit.destination, *edit.destination));
}

// Moves the commands; lost gains each group losing text.
template <class Command>
void moveCommands(std::map<GroupId, Command> &commands, const Rebase &rebase, std::map<GroupId, bool> &lost) {
    for (auto &[group, command] : commands) {
        if (command.placedOn != rebase.from) continue;
        command.placedOn = rebase.to;
        for (const Splice &splice : rebase.splices)
            if (cuts(splice, command)) lost[group] |= splice.length > 0;
        move(command, rebase.splices);
    }
}

// Whether an applied proposal was made for the group.
bool wrote(const InkState &ink, const std::set<ProposalId> &applied, const Change &change) {
    return std::any_of(ink.edits.begin(), ink.edits.end(), [&](const auto &entry) {
        const std::vector<Proposal> &proposals = entry.second.proposals;
        return contributes(change, entry.second)
               && std::any_of(proposals.begin(), proposals.end(),
                              [&](const Proposal &proposal) { return applied.count(proposal.id); });
    });
}

// Whether lost anchors' text was rewritten, if any.
std::optional<bool> move(InkStroke &stroke, const Rebase &rebase) {
    if (stroke.placedOn != rebase.from) return std::nullopt;
    stroke.placedOn = rebase.to;
    std::optional<bool> rewritten;
    for (std::optional<Anchor> &anchor : stroke.anchors)
        if (const Splice *removing = anchor ? move(*anchor, rebase.splices) : nullptr)
            rewritten = rewritten.value_or(false) || removing->length > 0;
    return rewritten;
}

// Whether a stroke the step would bring back lost an anchor.
bool move(InkStep &step, const Rebase &rebase, Way way) {
    const Swap swap = way(step);
    for (InkStroke *stroke : swap.before)
        move(*stroke, rebase);
    bool lost = false;
    for (InkStroke *stroke : swap.after)
        lost |= move(*stroke, rebase).has_value();
    return lost;
}

void apply(InkState &ink, const Rebase &rebase) {
    if (rebase.from == rebase.to) return;
    // Core may describe a move by the text around it.
    withdrawIf(ink, ink.blockEdits, [&](const BlockEdit &edit) {
        return edit.placedOn == rebase.from
               && (landed(ink, edit.groupId) || wrote(ink, rebase.applied, ink.groups.at(edit.groupId)));
    });
    // Groups losing text; true when any was rewritten.
    std::map<GroupId, bool> lost;
    moveCommands(ink.strikes, rebase, lost);
    moveCommands(ink.blockEdits, rebase, lost);
    for (auto &[id, stroke] : ink.strokes)
        if (const auto rewritten = move(stroke, rebase); rewritten && !covered(ink, rebase.applied, id))
            lost[stroke.groupId] |= *rewritten;
    for (const auto &[group, rewritten] : lost)
        stale(ink, ink.groups.at(group), rewritten ? Stale::Reason::TextRewritten : Stale::Reason::TextDeleted);
    const auto follow = [&](std::vector<InkStep> &steps, Way way) {
        steps.erase(std::remove_if(steps.begin(), steps.end(), [&](InkStep &step) { return move(step, rebase, way); }),
                    steps.end());
    };
    follow(ink.history.undo, backward);
    follow(ink.history.redo, forward);
    for (auto &[id, edit] : ink.edits)
        if (std::holds_alternative<Open>(edit.state) && edit.placedOn == rebase.from) carry(edit, rebase);
    withdrawIf(ink, ink.strikes, [](const Strike &strike) { return strike.start == strike.end; });
    withdrawIf(ink, ink.blockEdits, moot);
}

void apply(InkState &ink, const Strand &strand) {
    const auto ended = [&](const auto &command) {
        return command.placedOn == strand.from && landed(ink, command.groupId);
    };
    withdrawIf(ink, ink.strikes, ended);
    withdrawIf(ink, ink.blockEdits, ended);
}

// Whether every contributor is as core read it.
bool intact(InkState &ink, const Edit &edit) {
    return std::all_of(edit.contributors.begin(), edit.contributors.end(), [&](const Member &member) {
        const Change *change = current(ink, member.groupId, member.revision);
        return change && std::holds_alternative<Delivered>(change->phase);
    });
}

// An Applying edit may have landed, so it waits for its receipt.
void dropChangedEdits(InkState &ink) {
    for (auto entry = ink.edits.begin(); entry != ink.edits.end();)
        entry = applying(entry->second) || intact(ink, entry->second) ? std::next(entry) : ink.edits.erase(entry);
}

} // namespace

Accepts accepts(const InkState &ink, const GroupId &group) {
    const Change &change = ink.groups.at(group);
    if (std::holds_alternative<LocalOnly>(change.phase)) return Accepts::LocalOnly;
    const bool closed = std::holds_alternative<Stale>(change.phase) || beingApplied(ink, change);
    return closed ? Accepts::Nothing : Accepts::Convertible;
}

bool retryable(const InkState &ink, const Change &change) {
    const Phase &phase = change.phase;
    return std::holds_alternative<Unresolved>(phase) || std::holds_alternative<Rejected>(phase)
           || (std::holds_alternative<Delivered>(phase) && !underReview(ink, change));
}

std::set<QString> placements(const InkState &ink) {
    std::set<QString> revisions;
    for (const auto &[id, stroke] : ink.strokes)
        revisions.insert(stroke.placedOn);
    for (const std::vector<InkStep> *steps : {&ink.history.undo, &ink.history.redo})
        for (InkStep step : *steps)
            for (const InkStroke *stroke : strokesOf(step))
                revisions.insert(stroke->placedOn);
    return revisions;
}

InkState reduce(InkState ink, const InkAction &action) {
    std::visit([&](const auto &each) { apply(ink, each); }, action);
    dropChangedEdits(ink);
    dropVoidSteps(ink, ink.history.undo, backward);
    dropVoidSteps(ink, ink.history.redo, forward);
    return ink;
}
