#include "InkState.h"
#include <QtCore/QDebug>

static int failures = 0;

static void check(bool ok, const char *what) {
    if (ok) return;
    qWarning() << "FAIL:" << what;
    ++failures;
}

template <class T> static T id(const char *name) { return T{QUuid::createUuidV5(QUuid(), QString(name))}; }

const GroupId G = id<GroupId>("g");
const StrokeId A = id<StrokeId>("a"), B = id<StrokeId>("b");
const SubmissionId S = id<SubmissionId>("s");

static Draw draw(const char *name, GroupId group = G, const QString &source = "s1", bool localOnly = false) {
    return {{id<StrokeId>(name), group, source, {}}, localOnly};
}

// Reduces and checks that repeating the action changes nothing.
static InkState apply(const InkState &ink, const InkAction &action) {
    const InkState next = reduce(ink, action);
    check(reduce(next, action) == next, "every action is idempotent");
    return next;
}

template <class Phase> static bool in(const InkState &ink, GroupId group = G) {
    const auto change = ink.groups.find(group);
    return change != ink.groups.end() && std::holds_alternative<Phase>(change->second.phase);
}

static int revision(const InkState &ink) { return ink.groups.at(G).revision; }

// Strokes a and b in group G, sent at revision 2.
static InkState sentAB() {
    InkState ink = apply(apply({}, draw("a")), draw("b"));
    ink = apply(ink, Queue{G, 2, S});
    check(in<Queued>(ink) && ink.outbox.size() == 1, "queueing adds one submission");
    ink = apply(ink, MarkSent{S});
    check(in<Sent>(ink) && ink.outbox.empty(), "a sent submission leaves the outbox");
    return ink;
}

static void drawing() {
    InkState ink = apply({}, draw("a"));
    check(in<Drafting>(ink) && revision(ink) == 1, "an unknown group starts Drafting at revision 1");
    ink = apply(apply(ink, Queue{G, 1, S}), draw("b"));
    check(in<Drafting>(ink) && revision(ink) == 2 && ink.outbox.empty(), "drawing into a queued group cancels it");
    check(reduce(ink, Queue{G, 1, S}) == ink, "queueing an old revision is rejected");
    check(apply(ink, StartClock{5}).originMs == 5 && reduce(apply(ink, StartClock{5}), StartClock{9}).originMs == 5,
          "the first clock start fixes the origin");
}

static void erasing() {
    InkState ink = apply(sentAB(), Erase{{A}});
    check(in<Drafting>(ink) && revision(ink) == 3 && ink.strokes.size() == 1,
          "erasing a sent stroke bumps to Drafting");
    ink = apply(apply(ink, Queue{G, 3, S}), Erase{{B}});
    check(ink.groups.empty() && ink.strokes.empty() && ink.outbox.empty(),
          "erasing the last stroke withdraws the group");
}

static void localOnly() {
    const InkState ink = apply(apply({}, draw("a", G, "s1", true)), draw("b"));
    check(in<LocalOnly>(ink) && reduce(ink, Queue{G, 2, S}) == ink, "base-cell ink is LocalOnly and never queued");
}

int main() {
    drawing();
    erasing();
    localOnly();
    if (failures) return 1;
    qInfo() << "PASS: drawing, erasing, queueing, sending, local-only ink";
    return 0;
}
