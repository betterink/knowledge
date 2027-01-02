#pragma once
#include <QtCore/QByteArray>
#include <QtCore/QJsonArray>
#include <QtCore/QJsonObject>
#include <QtCore/QString>
#include <QtCore/QUuid>
#include <map>
#include <optional>
#include <set>
#include <variant>
#include <vector>

// A UUID branded by what it names.
template <class Tag> struct Id {
    QUuid uuid;
    friend bool operator==(const Id &a, const Id &b) { return a.uuid == b.uuid; }
    friend bool operator!=(const Id &a, const Id &b) { return a.uuid != b.uuid; }
    friend bool operator<(const Id &a, const Id &b) { return a.uuid < b.uuid; }
};
// A server-issued string ID branded by what it names.
template <class Tag> struct Key {
    QString value;
    friend bool operator==(const Key &a, const Key &b) { return a.value == b.value; }
    friend bool operator!=(const Key &a, const Key &b) { return a.value != b.value; }
    friend bool operator<(const Key &a, const Key &b) { return a.value < b.value; }
};
using StrokeId = Id<struct StrokeTag>;
using GroupId = Id<struct GroupTag>;
using EditId = Key<struct EditTag>;
using ProposalId = Key<struct ProposalTag>;
using ResultId = Key<struct ResultTag>;
using JobId = Key<struct JobTag>;
using SubmissionId = Id<struct SubmissionTag>;
using ApplicationId = Id<struct ApplicationTag>;
using StrokeIds = std::set<StrokeId>;

// A UTF-16 caret in the full source, plus displacement.
struct TextAnchor {
    // Which neighbouring character the caret belongs to.
    enum class Affinity { Before, After };
    qsizetype offset;
    Affinity affinity;
    qreal dx, dy;
    friend bool operator==(const TextAnchor &a, const TextAnchor &b) {
        return a.offset == b.offset && a.affinity == b.affinity && a.dx == b.dx && a.dy == b.dy;
    }
};
// A painted line's start offset, plus displacement.
struct MarginAnchor {
    qsizetype lineOffset;
    qreal dx, dy;
    friend bool operator==(const MarginAnchor &a, const MarginAnchor &b) {
        return a.lineOffset == b.lineOffset && a.dx == b.dx && a.dy == b.dy;
    }
};
using Anchor = std::variant<TextAnchor, MarginAnchor>;

struct InkStroke {
    StrokeId id;
    GroupId groupId;
    // The source revision the ink was captured on.
    QString drawnOn;
    QJsonObject capture;
    // anchors[i] places sample i when present.
    std::vector<std::optional<Anchor>> anchors;
    // The source revision the anchors refer to.
    QString placedOn = drawnOn;
    friend bool operator==(const InkStroke &a, const InkStroke &b) {
        return a.id == b.id && a.groupId == b.groupId && a.drawnOn == b.drawnOn && a.capture == b.capture
               && a.anchors == b.anchors && a.placedOn == b.placedOn;
    }
};

// Erased source text, kept until a revision drops it.
struct Strike {
    GroupId groupId;
    // UTF-16 offsets in the full source; end is exclusive.
    qsizetype start, end;
    // The source revision the range refers to.
    QString placedOn;
    friend bool operator==(const Strike &a, const Strike &b) {
        return a.groupId == b.groupId && a.start == b.start && a.end == b.end && a.placedOn == b.placedOn;
    }
};

// A block to move or delete, kept until it lands.
struct BlockEdit {
    GroupId groupId;
    // UTF-16 offsets in the full source; end is exclusive.
    qsizetype start, end;
    // The line start it moves to; none deletes it.
    std::optional<qsizetype> destination;
    // The source revision the offsets refer to.
    QString placedOn;
    friend bool operator==(const BlockEdit &a, const BlockEdit &b) {
        return a.groupId == b.groupId && a.start == b.start && a.end == b.end && a.destination == b.destination
               && a.placedOn == b.placedOn;
    }
};

// Why core refused the last submission.
struct Refusal {
    int status;
    QString message;
    friend bool operator==(const Refusal &a, const Refusal &b) {
        return a.status == b.status && a.message == b.message;
    }
};
struct Drafting {
    std::optional<Refusal> refusal;
    friend bool operator==(const Drafting &a, const Drafting &b) { return a.refusal == b.refusal; }
};
// Awaiting the result of the submission it is a member of.
struct Queued {
    SubmissionId submissionId;
    friend bool operator==(const Queued &a, const Queued &b) { return a.submissionId == b.submissionId; }
};
// Core answered with an edit this group contributes to.
struct Delivered {
    friend bool operator==(Delivered, Delivered) { return true; }
};
// Core answered, and no edit covers the group.
struct Unresolved {
    friend bool operator==(Unresolved, Unresolved) { return true; }
};
struct Rejected {
    QString reason;
    friend bool operator==(const Rejected &a, const Rejected &b) { return a.reason == b.reason; }
};
struct Stale {
    enum class Reason { TextDeleted, TextRewritten };
    Reason reason;
    friend bool operator==(const Stale &a, const Stale &b) { return a.reason == b.reason; }
};
struct LocalOnly {
    friend bool operator==(LocalOnly, LocalOnly) { return true; }
};
// Core wrote the change, which its revision does not show.
struct Applied {
    friend bool operator==(Applied, Applied) { return true; }
};
using Phase = std::variant<Drafting, Queued, Delivered, Unresolved, Rejected, Stale, LocalOnly, Applied>;

// The strokes, strike or block edit that name its id.
struct Change {
    GroupId id;
    int revision = 1;
    Phase phase;
    friend bool operator==(const Change &a, const Change &b) {
        return a.id == b.id && a.revision == b.revision && a.phase == b.phase;
    }
};

struct Member {
    GroupId groupId;
    int revision;
    friend bool operator==(const Member &a, const Member &b) {
        return a.groupId == b.groupId && a.revision == b.revision;
    }
};

// Saved, never handed to the network.
struct Pending {
    friend bool operator==(Pending, Pending) { return true; }
};
// Possibly sent: resend the same body and request ID.
struct Attempted {
    friend bool operator==(Attempted, Attempted) { return true; }
};
// The latest job snapshot core returned.
struct Accepted {
    JobId jobId;
    QByteArray job;
    friend bool operator==(const Accepted &a, const Accepted &b) { return a.jobId == b.jobId && a.job == b.job; }
};
using Dispatch = std::variant<Pending, Attempted, Accepted>;

// One conversion request; retired once no group is Queued on it.
struct Submission {
    SubmissionId requestId;
    QString notePath;
    QString baseSourceHash;
    std::vector<Member> members;
    QByteArray body;
    Dispatch dispatch;
    friend bool operator==(const Submission &a, const Submission &b) {
        return a.requestId == b.requestId && a.notePath == b.notePath && a.baseSourceHash == b.baseSourceHash
               && a.members == b.members && a.body == b.body && a.dispatch == b.dispatch;
    }
};

// source[start, end) replaced by text, in UTF-16 units.
struct Replacement {
    qsizetype start, end;
    QString text;
    friend bool operator==(const Replacement &a, const Replacement &b) {
        return a.start == b.start && a.end == b.end && a.text == b.text;
    }
};

// One reading of an edit, applied by its ID.
struct Proposal {
    ProposalId id;
    StrokeIds strokeIds;
    // Names a choice; empty when the edit has one proposal.
    QString label;
    // Core's preview, shown as is.
    QJsonArray hunks;
    std::vector<Replacement> replacements = {};
    friend bool operator==(const Proposal &a, const Proposal &b) {
        return a.id == b.id && a.strokeIds == b.strokeIds && a.label == b.label && a.hunks == b.hunks
               && a.replacements == b.replacements;
    }
};

struct Open {
    friend bool operator==(Open, Open) { return true; }
};
// Possibly sent: only its receipt settles it.
struct Applying {
    ProposalId proposalId;
    // The list it is sent in; none when sent alone.
    std::optional<ApplicationId> requestId = {};
    friend bool operator==(const Applying &a, const Applying &b) {
        return a.proposalId == b.proposalId && a.requestId == b.requestId;
    }
};
struct Dismissed {
    friend bool operator==(Dismissed, Dismissed) { return true; }
};
// Core can no longer apply it.
struct Outdated {
    enum class Reason { Spent, Stale, Conflict, Dismissed, Superseded };
    Reason reason;
    friend bool operator==(const Outdated &a, const Outdated &b) { return a.reason == b.reason; }
};
using EditState = std::variant<Open, Applying, Dismissed, Outdated>;

// A change core proposes; dropped once any contributor changes, unless Applying.
struct Edit {
    EditId id;
    QString notePath;
    QString baseSourceHash;
    std::vector<Member> contributors;
    // Several proposals are choices of which one applies.
    std::vector<Proposal> proposals;
    EditState state;
    // The source revision the replacements refer to.
    QString placedOn = baseSourceHash;
    friend bool operator==(const Edit &a, const Edit &b) {
        return a.id == b.id && a.notePath == b.notePath && a.baseSourceHash == b.baseSourceHash
               && a.contributors == b.contributors && a.proposals == b.proposals && a.state == b.state
               && a.placedOn == b.placedOn;
    }
};

// Strokes the writer added at once.
struct Drawn {
    std::vector<InkStroke> strokes;
    friend bool operator==(const Drawn &a, const Drawn &b) { return a.strokes == b.strokes; }
};
// Strokes an eraser took, and what it left of them.
struct Erased {
    std::vector<InkStroke> taken, kept;
    friend bool operator==(const Erased &a, const Erased &b) { return a.taken == b.taken && a.kept == b.kept; }
};
using InkChange = std::variant<Drawn, Erased>;

// One change of the writer's, to undo or redo.
struct InkStep {
    InkChange change;
    // Groups it left empty, put back on the way back.
    std::vector<Change> withdrawn;
    friend bool operator==(const InkStep &a, const InkStep &b) {
        return a.change == b.change && a.withdrawn == b.withdrawn;
    }
};
// The next step to cross is last; never saved.
struct InkHistory {
    std::vector<InkStep> undo, redo;
    friend bool operator==(const InkHistory &a, const InkHistory &b) { return a.undo == b.undo && a.redo == b.redo; }
};

struct InkState {
    std::optional<qint64> originMs;
    std::map<StrokeId, InkStroke> strokes;
    std::map<GroupId, Strike> strikes;
    std::map<GroupId, BlockEdit> blockEdits;
    std::map<GroupId, Change> groups;
    std::vector<Submission> outbox;
    std::map<EditId, Edit> edits;
    InkHistory history;
    friend bool operator==(const InkState &a, const InkState &b) {
        return a.originMs == b.originMs && a.strokes == b.strokes && a.strikes == b.strikes
               && a.blockEdits == b.blockEdits && a.groups == b.groups && a.outbox == b.outbox && a.edits == b.edits
               && a.history == b.history;
    }
};

// The new strokes a group takes.
enum class Accepts { Nothing, Convertible, LocalOnly };
Accepts accepts(const InkState &ink, const GroupId &group);
// Whether Retry reopens the group.
bool retryable(const InkState &ink, const Change &change);
// The revisions shown and undoable ink is placed on.
std::set<QString> placements(const InkState &ink);

struct Draw {
    InkStroke stroke;
    bool localOnly = false;
    // The clock origin its times count from.
    std::optional<qint64> originMs = {};
};
// Draws every stroke as one change to undo.
struct DrawMany {
    std::vector<InkStroke> strokes;
    bool localOnly = false;
    std::optional<qint64> originMs = {};
};
struct Erase {
    StrokeIds strokeIds;
    // What is left of them, in the groups they were in.
    std::vector<InkStroke> kept = {};
};
// Reverses the writer's last change that still fits the ink.
struct Undo {};
struct Redo {};
// Strikes, unstrikes or trims; each strike added starts its own group.
struct Restrike {
    std::set<GroupId> removed;
    std::vector<Strike> added = {};
};
// Starts its own group unless the edit changes nothing.
struct EditBlock {
    BlockEdit edit;
};
// Takes back a block edit core cannot have written yet.
struct Withdraw {
    GroupId groupId;
};
// The first capture fixes the clock origin.
struct StartClock {
    qint64 ms;
};
// Queues Drafting members under one request, all or none.
struct Queue {
    SubmissionId requestId;
    QString notePath;
    QString baseSourceHash;
    std::vector<Member> members;
    QByteArray body;
};
// Recorded before the request goes to the network.
struct Attempt {
    SubmissionId requestId;
};
struct Accept {
    SubmissionId requestId;
    JobId jobId;
    QByteArray job;
};
// Core rejected the request before creating a job.
struct Refuse {
    SubmissionId requestId;
    Refusal refusal;
};
// Edits this group carries; a lone proposal's ID is its edit ID.
struct Recognised {
    ResultId recognitionId;
    std::map<EditId, std::vector<Proposal>> edits;
    StrokeIds unresolvedStrokeIds;
};
// The group's strokes joined an edit another group carries.
struct Merged {};
// Core holds a newer revision of the group.
struct Superseded {};
using Outcome = std::variant<Recognised, Merged, Unresolved, Rejected, Superseded>;
struct GroupResult {
    GroupId groupId;
    int revision;
    Outcome outcome;
};
// One job's finished groups, all in one transition.
struct Deliver {
    SubmissionId requestId;
    std::vector<GroupResult> results;
};
// Reopens a group with nothing left to review at a new revision.
struct Retry {
    GroupId groupId;
    int revision;
};
// Closes an edit unapplied and keeps its ink.
struct Dismiss {
    EditId editId;
};
// Recorded before the application goes to the network.
struct Apply {
    EditId editId;
    ProposalId proposalId;
    std::optional<ApplicationId> requestId = {};
};
// Core refused the list unwritten, so its edits go alone.
struct ApplyEach {
    ApplicationId requestId;
};
// Core's states of a proposal after an apply request.
enum class ProposalState { Pending, Confirmed, Applied, Spent, Stale, Conflict, Dismissed, Superseded };
struct Receipt {
    ProposalId proposalId;
    ProposalState state;
    StrokeIds retiredStrokeIds;
};
// source[start, end) replaced by length UTF-16 units.
struct Splice {
    qsizetype start, end, length;
};
// Sorted, disjoint splices in from-source coordinates.
struct Rebase {
    QString from, to;
    std::vector<Splice> splices;
    // Proposals whose application these splices include.
    std::set<ProposalId> applied;
};
// A revision the page left, with no splices onward.
struct Strand {
    QString from;
};
using InkAction =
    std::variant<Draw, DrawMany, Erase, Undo, Redo, Restrike, EditBlock, Withdraw, StartClock, Queue, Attempt, Accept,
                 Refuse, Deliver, Retry, Dismiss, Apply, ApplyEach, Receipt, Rebase, Strand>;

InkState reduce(InkState ink, const InkAction &action);
