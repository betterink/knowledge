#pragma once
#include <QtCore/QJsonObject>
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
    friend bool operator<(const Id &a, const Id &b) { return a.uuid < b.uuid; }
};
using StrokeId = Id<struct StrokeTag>;
using GroupId = Id<struct GroupTag>;
using SubmissionId = Id<struct SubmissionTag>;
using StrokeIds = std::set<StrokeId>;

struct InkStroke {
    StrokeId id;
    GroupId groupId;
    QString drawnOn;
    QJsonObject capture;
    friend bool operator==(const InkStroke &a, const InkStroke &b) {
        return a.id == b.id && a.groupId == b.groupId && a.drawnOn == b.drawnOn && a.capture == b.capture;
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
struct LocalOnly {
    friend bool operator==(LocalOnly, LocalOnly) { return true; }
};
using Phase = std::variant<Drafting, Queued, Sent, LocalOnly>;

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

struct NoteInk {
    std::optional<qint64> originMs;
    std::map<StrokeId, InkStroke> strokes;
    std::map<GroupId, Change> groups;
    std::vector<Submission> outbox;
    friend bool operator==(const NoteInk &a, const NoteInk &b) {
        return a.originMs == b.originMs && a.strokes == b.strokes && a.groups == b.groups && a.outbox == b.outbox;
    }
};

struct Draw {
    InkStroke stroke;
    bool localOnly = false;
};
struct Erase {
    StrokeIds strokeIds;
};
// The first capture fixes the note's clock origin.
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
using InkAction = std::variant<Draw, Erase, StartClock, Queue, MarkSent>;

NoteInk reduce(NoteInk ink, const InkAction &action);
