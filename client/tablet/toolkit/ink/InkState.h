#pragma once
#include <QtCore/QJsonObject>
#include <QtCore/QStringList>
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
using StrokeId = Id<struct StrokeTag>;
using GroupId = Id<struct GroupTag>;
using ResultId = Id<struct ResultTag>;
using SubmissionId = Id<struct SubmissionTag>;
using StrokeIds = std::set<StrokeId>;

// Core's name for a proposal, compared as text.
struct ProposalId {
    QString text;
    friend bool operator==(const ProposalId &a, const ProposalId &b) { return a.text == b.text; }
    friend bool operator!=(const ProposalId &a, const ProposalId &b) { return a.text != b.text; }
    friend bool operator<(const ProposalId &a, const ProposalId &b) { return a.text < b.text; }
};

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

struct Drafting {
    friend bool operator==(Drafting, Drafting) { return true; }
};
struct Queued {
    SubmissionId submissionId;
    friend bool operator==(const Queued &a, const Queued &b) { return a.submissionId == b.submissionId; }
};
struct Sent {
    SubmissionId submissionId;
    int revision;
    friend bool operator==(const Sent &a, const Sent &b) {
        return a.submissionId == b.submissionId && a.revision == b.revision;
    }
};
struct Choosing {
    ResultId resultId;
    QStringList choices;
    friend bool operator==(const Choosing &a, const Choosing &b) {
        return a.resultId == b.resultId && a.choices == b.choices;
    }
};
struct Compiling {
    ResultId resultId;
    QString choice;
    friend bool operator==(const Compiling &a, const Compiling &b) {
        return a.resultId == b.resultId && a.choice == b.choice;
    }
};
struct Proposed {
    ProposalId proposalId;
    StrokeIds coveredStrokeIds;
    friend bool operator==(const Proposed &a, const Proposed &b) {
        return a.proposalId == b.proposalId && a.coveredStrokeIds == b.coveredStrokeIds;
    }
};
struct Committing {
    ProposalId proposalId;
    friend bool operator==(const Committing &a, const Committing &b) { return a.proposalId == b.proposalId; }
};
struct Unresolved {
    friend bool operator==(Unresolved, Unresolved) { return true; }
};
struct Stale {
    enum class Reason { TextDeleted, TextRewritten, LayoutSplit, SourceReplaced };
    Reason reason;
    friend bool operator==(const Stale &a, const Stale &b) { return a.reason == b.reason; }
};
struct LocalOnly {
    friend bool operator==(LocalOnly, LocalOnly) { return true; }
};
using Phase =
    std::variant<Drafting, Queued, Sent, Choosing, Compiling, Proposed, Committing, Unresolved, Stale, LocalOnly>;

// A stroke group; its strokes are those naming its id.
struct Change {
    GroupId id;
    int revision = 1;
    Phase phase;
    friend bool operator==(const Change &a, const Change &b) {
        return a.id == b.id && a.revision == b.revision && a.phase == b.phase;
    }
};

struct Submission {
    SubmissionId id;
    GroupId groupId;
    int revision;
    friend bool operator==(const Submission &a, const Submission &b) {
        return a.id == b.id && a.groupId == b.groupId && a.revision == b.revision;
    }
};

struct Confirmation {
    GroupId groupId;
    int revision;
    StrokeIds coveredStrokeIds;
    bool retired = false;
    friend bool operator==(const Confirmation &a, const Confirmation &b) {
        return a.groupId == b.groupId && a.revision == b.revision && a.coveredStrokeIds == b.coveredStrokeIds
               && a.retired == b.retired;
    }
};

struct InkState {
    std::optional<qint64> originMs;
    std::map<StrokeId, InkStroke> strokes;
    std::map<GroupId, Change> groups;
    std::vector<Submission> outbox;
    std::map<ProposalId, Confirmation> confirmations;
    friend bool operator==(const InkState &a, const InkState &b) {
        return a.originMs == b.originMs && a.strokes == b.strokes && a.groups == b.groups && a.outbox == b.outbox
               && a.confirmations == b.confirmations;
    }
};

struct Draw {
    InkStroke stroke;
    bool localOnly = false;
};
struct Erase {
    StrokeIds strokeIds;
};
// The first capture fixes the clock origin.
struct StartClock {
    qint64 ms;
};
struct Queue {
    GroupId groupId;
    int revision;
    SubmissionId submissionId;
};
struct MarkSent {
    SubmissionId submissionId;
};
struct DeliverResult {
    GroupId groupId;
    int revision;
    ResultId resultId;
    std::optional<Proposed> proposal;
    QStringList choices;
    StrokeIds unresolvedStrokeIds;
};
struct Choose {
    GroupId groupId;
    ResultId resultId;
    QString choice;
};
struct Confirm {
    GroupId groupId;
    int revision;
    ProposalId proposalId;
};
struct Receipt {
    ProposalId proposalId;
    StrokeIds acknowledgedStrokeIds;
    bool sourceLoaded = true;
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
struct MarkStale {
    GroupId groupId;
    Stale::Reason reason;
};
using InkAction =
    std::variant<Draw, Erase, StartClock, Queue, MarkSent, DeliverResult, Choose, Confirm, Receipt, Rebase, MarkStale>;

InkState reduce(InkState ink, const InkAction &action);
