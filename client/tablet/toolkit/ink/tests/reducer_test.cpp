#include "InkState.h"
#include "TestSupport.h"

template <class T> static T id(const char *name) { return T{QUuid::createUuidV5(QUuid(), QString(name))}; }

const GroupId G = id<GroupId>("g");
const StrokeId A = id<StrokeId>("a"), B = id<StrokeId>("b"), C = id<StrokeId>("c");
const SubmissionId S = id<SubmissionId>("s");
const ResultId R = id<ResultId>("r");
const ProposalId P = id<ProposalId>("p");
using Slots = std::vector<std::optional<Anchor>>;

static Draw draw(const char *name, GroupId group = G, const QString &source = "s1", bool localOnly = false,
                 const Slots &anchors = {}) {
    return {{id<StrokeId>(name), group, source, {}, anchors}, localOnly};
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

// Group G proposed over a and b, then confirmed.
static InkState committingAB() {
    return apply(apply(sentAB(), DeliverResult{G, 2, R, Proposed{P, {A, B}}, {}, {}}), Confirm{G, 2, P});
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

static void results() {
    const InkState sent = sentAB();
    const DeliverResult result{G, 2, R, Proposed{P, {A}}, {}, {B}};
    const InkState ink = apply(sent, result);
    const GroupId child = ink.strokes.at(B).groupId;
    check(in<Proposed>(ink) && child != G && in<Drafting>(ink, child),
          "unresolved strokes split into a Drafting child");
    check(reduce(sent, result) == ink && reduce(ink, result).groups.size() == 2,
          "a duplicate result creates one child");
    const InkState resent = apply(apply(apply(sent, draw("c")), Queue{G, 3, S}), MarkSent{S});
    check(reduce(resent, result) == resent, "a result for a superseded revision is suppressed");
    check(in<Unresolved>(apply(sent, DeliverResult{G, 2, R, {}, {}, {A, B}})),
          "a result offering nothing is Unresolved");

    const InkState choosing = apply(sent, DeliverResult{G, 2, R, {}, {"heading", "list"}, {}});
    check(reduce(choosing, Choose{G, id<ResultId>("other"), "list"}) == choosing,
          "a choice for another result is ignored");
    check(in<Compiling>(apply(choosing, Choose{G, R, "list"})), "a choice for the current result compiles");
    check(reduce(ink, Confirm{G, 2, id<ProposalId>("other")}) == ink, "confirming another proposal is ignored");
    check(reduce(ink, Confirm{G, 1, P}) == ink, "confirming another revision is ignored");
    check(in<Committing>(apply(ink, Confirm{G, 2, P})), "confirming the current proposal commits");
}

static void receipts() {
    const InkState done = apply(committingAB(), Receipt{P, {A, B}});
    check(done.groups.empty() && done.strokes.empty(), "a receipt retiring every stroke removes the group");

    const InkState edited = apply(committingAB(), draw("c"));
    const InkState ink = apply(edited, Receipt{P, {A, C}});
    check(ink.strokes.size() == 2 && !ink.strokes.count(A) && in<Drafting>(ink),
          "a receipt retires only acknowledged covered strokes");
    check(reduce(ink, Receipt{P, {A, B, C}}) == ink, "a second receipt for a proposal is a no-op");

    const GroupId other = id<GroupId>("other"), base = id<GroupId>("base"), elsewhere = id<GroupId>("elsewhere");
    InkState mixed = apply(apply(edited, draw("d", other)), draw("e", base, "s1", true));
    mixed = apply(apply(mixed, draw("f", elsewhere, "s2")), Receipt{P, {A, B}, false});
    check(!mixed.strokes.count(A) && in<Stale>(mixed) && in<Stale>(mixed, other), "an unloaded source stales its ink");
    check(in<LocalOnly>(mixed, base) && in<Drafting>(mixed, elsewhere),
          "other sources and base cells keep their phase");
    check(in<Stale>(apply(mixed, draw("g", other)), other), "editing Stale ink keeps it Stale");
}

static void localOnly() {
    const InkState ink = apply(apply({}, draw("a", G, "s1", true)), draw("b"));
    check(in<LocalOnly>(ink) && reduce(ink, Queue{G, 2, S}) == ink, "base-cell ink is LocalOnly and never queued");
}

namespace {

constexpr auto Before = TextAnchor::Affinity::Before, After = TextAnchor::Affinity::After;
const std::vector<Splice> replacement{{3, 7, 1}};

std::optional<Anchor> text(qsizetype offset, TextAnchor::Affinity affinity = After) {
    return TextAnchor{offset, affinity, 1, 2};
}

std::optional<Anchor> margin(qsizetype lineOffset) { return MarginAnchor{lineOffset, -3, 4}; }

// Stroke a's anchors after a rebase from s1 to s2.
Slots rebased(const Slots &anchors, const std::vector<Splice> &splices = replacement) {
    return apply(apply({}, draw("a", G, "s1", false, anchors)), Rebase{"s1", "s2", splices}).strokes.at(A).anchors;
}

void rebasing() {
    check(rebased({text(2)}) == Slots{text(2)}, "an offset before a splice is unchanged");
    check(rebased({text(9)}) == Slots{text(6)}, "an offset after a splice shifts by its change in length");
    check(rebased({margin(9)}) == Slots{margin(6)}, "margin anchors rebase like text anchors");
    check(rebased({text(3, After), text(7, Before)}) == Slots{text(3, After), text(4, Before)},
          "a replacement's edges stay with the text outside it");
    check(rebased({text(5, Before), text(5, After), margin(5)}, {{5, 5, 2}})
              == Slots{text(5, Before), text(7, After), margin(7)},
          "an insertion at an anchor keeps Before in place and moves After and margins past it");
    check(rebased({text(4)}, {{0, 0, 2}, {5, 6, 0}}) == Slots{text(5)}, "each splice applies to the previous result");
    check(rebased({std::nullopt, text(9)}) == Slots{std::nullopt, text(6)}, "unanchored slots survive a rebase");

    const GroupId other = id<GroupId>("other"), base = id<GroupId>("base");
    InkState ink =
        apply(apply({}, draw("a", G, "s1", false, {text(2), text(5)})), draw("b", other, "s0", false, {text(5)}));
    ink = apply(apply(ink, draw("e", base, "s1", true, {text(5)})), Queue{G, 1, S});
    check(reduce(ink, Rebase{"unknown", "s2", replacement}) == ink, "a rebase from an unknown source is a no-op");
    const InkState next = apply(ink, Rebase{"s1", "s2", replacement});
    check(next.strokes.at(A).drawnOn == "s2" && next.strokes.at(A).anchors == Slots{text(2), text(3)},
          "a rebased stroke names the new source and a removed anchor moves to the splice start");
    check(next.groups.at(G).phase == Phase(Stale{"anchored text deleted"}) && next.outbox.empty(),
          "an anchor inside removed text stales its queued group and leaves the outbox");
    check(next.strokes.at(B) == ink.strokes.at(B) && in<Drafting>(next, other),
          "ink drawn on another source is untouched");
    check(in<LocalOnly>(next, base), "removing LocalOnly ink's text keeps it LocalOnly");
}

void markingStale() {
    const InkState ink = apply(apply({}, draw("a")), Queue{G, 1, S});
    const InkState marked = apply(ink, MarkStale{G, "layout split the stroke"});
    check(marked.groups.at(G).phase == Phase(Stale{"layout split the stroke"}) && marked.outbox.empty(),
          "marking a queued group Stale records the reason and leaves the outbox");
    check(reduce(ink, MarkStale{id<GroupId>("unknown"), "x"}) == ink, "marking an unknown group Stale is a no-op");
    const InkState local = apply({}, draw("a", G, "s1", true));
    check(reduce(local, MarkStale{G, "x"}) == local, "marking LocalOnly ink Stale keeps it LocalOnly");
}

} // namespace

int main() {
    drawing();
    erasing();
    results();
    receipts();
    localOnly();
    rebasing();
    markingStale();
    if (failures) return 1;
    qInfo() << "PASS: drawing, erasing, results, choices, confirmations, receipts, stale sources, local-only ink,"
            << "rebases, stale marks";
    return 0;
}
