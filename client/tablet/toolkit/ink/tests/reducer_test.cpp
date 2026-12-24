#include "InkState.h"
#include "TestSupport.h"
#include <QtCore/QCryptographicHash>

template <class T> static T id(const char *name) { return T{QUuid::createUuidV5(QUuid(), QString(name))}; }
namespace {
// Core issues SHA-256 hex IDs.
template <class T> T key(const char *name) {
    return T{QCryptographicHash::hash(name, QCryptographicHash::Sha256).toHex()};
}
} // namespace

const GroupId G = id<GroupId>("g");
const StrokeId A = id<StrokeId>("a"), B = id<StrokeId>("b"), C = id<StrokeId>("c");
const SubmissionId S = id<SubmissionId>("s");
const ResultId R = key<ResultId>("r");
const ProposalId P = key<ProposalId>("p");
const JobId J = key<JobId>("j");
using Slots = std::vector<std::optional<Anchor>>;

static Draw draw(const char *name, GroupId group = G, const QString &source = "s1", bool localOnly = false,
                 const Slots &anchors = {}) {
    return {{id<StrokeId>(name), group, source, {}, anchors}, localOnly};
}

namespace {
Queue queue(const std::vector<Member> &members, SubmissionId request = S) {
    return {request, "note.md", "s1", members, "body"};
}
} // namespace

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

namespace {
// Accepts a queued submission, as a send that reached core.
InkState send(const InkState &ink, SubmissionId request = S) {
    return apply(apply(ink, Attempt{request}), Accept{request, J, "job"});
}
} // namespace

// Strokes a and b in group G, sent at revision 2.
static InkState sentAB(const Slots &anchors = {}) {
    InkState ink = apply(apply({}, draw("a", G, "s1", false, anchors)), draw("b", G, "s1", false, anchors));
    ink = send(apply(ink, queue({{G, 2}})));
    check(in<Queued>(ink) && ink.outbox.size() == 1, "a sent submission stays in the outbox");
    return ink;
}

// Group G proposed over a and b, then confirmed.
static InkState committingAB(const Slots &anchors = {}) {
    return apply(apply(sentAB(anchors), DeliverResult{G, 2, R, Proposed{P, {A, B}}, {}, {}}), Confirm{G, 2, P});
}

static void drawing() {
    InkState ink = apply({}, draw("a"));
    check(in<Drafting>(ink) && revision(ink) == 1, "an unknown group starts Drafting at revision 1");
    ink = apply(apply(ink, queue({{G, 1}})), draw("b"));
    check(in<Drafting>(ink) && revision(ink) == 2 && ink.outbox.empty(), "drawing into a queued group cancels it");
    check(reduce(ink, queue({{G, 1}})) == ink, "queueing an old revision is rejected");
    check(apply(ink, StartClock{5}).originMs == 5 && reduce(apply(ink, StartClock{5}), StartClock{9}).originMs == 5,
          "the first clock start fixes the origin");
}

static void erasing() {
    InkState ink = apply(sentAB(), Erase{{A}});
    check(in<Drafting>(ink) && revision(ink) == 3 && ink.strokes.size() == 1,
          "erasing a sent stroke bumps to Drafting");
    ink = apply(apply(ink, queue({{G, 3}})), Erase{{B}});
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
    const DeliverResult another{G, 2, key<ResultId>("other"), Proposed{P, {A}}, {}, {B}};
    check(apply(sent, another).strokes.at(B).groupId != child, "each result derives its own child");
    const SubmissionId again = id<SubmissionId>("again");
    const InkState resent = send(apply(apply(sent, draw("c")), queue({{G, 3}}, again)), again);
    check(reduce(resent, result) == resent, "a result for a superseded revision is suppressed");
    check(in<Unresolved>(apply(sent, DeliverResult{G, 2, R, {}, {}, {A, B}})),
          "a result offering nothing is Unresolved");

    const InkState choosing = apply(sent, DeliverResult{G, 2, R, {}, {"heading", "list"}, {}});
    check(reduce(choosing, Choose{G, key<ResultId>("other"), "list"}) == choosing,
          "a choice for another result is ignored");
    check(in<Compiling>(apply(choosing, Choose{G, R, "list"})), "a choice for the current result compiles");
    check(reduce(ink, Confirm{G, 2, key<ProposalId>("other")}) == ink, "confirming another proposal is ignored");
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

namespace {

const Dispatch &dispatch(const InkState &ink) { return ink.outbox.at(0).dispatch; }

// Groups G and H, one stroke each, queued together.
void outbox() {
    const GroupId H = id<GroupId>("h");
    const Queue both = queue({{G, 1}, {H, 1}});
    const InkState pending = apply(apply(apply({}, draw("a")), draw("b", H)), both);
    check(in<Queued>(pending) && in<Queued>(pending, H) && pending.outbox.size() == 1
              && std::holds_alternative<Pending>(dispatch(pending)),
          "queueing two groups adds one Pending submission naming both");
    check(reduce(pending, queue({{G, 1}}, id<SubmissionId>("other"))) == pending,
          "a group already queued cannot join another submission");
    check(reduce(apply(apply({}, draw("a")), draw("b", H)), queue({{G, 1}, {H, 2}})).outbox.empty(),
          "a submission with one outdated member queues nothing");

    const InkState attempted = apply(pending, Attempt{S});
    const Submission &sent = attempted.outbox.at(0);
    check(attempted.outbox.size() == 1 && sent.requestId == S && sent.body == both.body
              && std::holds_alternative<Attempted>(sent.dispatch) && in<Queued>(attempted, H),
          "an attempted submission keeps its request ID and body");

    const InkState accepted = apply(attempted, Accept{S, J, "job 1"});
    check(dispatch(accepted) == Dispatch(Accepted{J, "job 1"}), "accepting stores the job ID and snapshot");
    check(dispatch(apply(accepted, Accept{S, J, "job 2"})) == Dispatch(Accepted{J, "job 2"}),
          "a later poll replaces the snapshot");
    check(reduce(accepted, Accept{S, key<JobId>("other"), "job 2"}) == accepted, "another job ID is ignored");
    check(reduce(pending, Accept{S, J, "job 1"}) == pending, "an unattempted submission cannot be accepted");

    const Refusal cause{409, "Source changed since capture"};
    const InkState refused = apply(attempted, Refuse{S, cause});
    check(in<Drafting>(refused) && in<Drafting>(refused, H) && refused.outbox.empty() && revision(refused) == 1,
          "a refusal returns every member to Drafting at its revision");
    check(refused.groups.at(G).phase == Phase(Drafting{cause}) && refused.groups.at(H).phase == Phase(Drafting{cause}),
          "every refused member keeps the cause");
    check(apply(refused, draw("c")).groups.at(G).phase == Phase(Drafting{}),
          "editing a refused group clears the cause");
    check(reduce(pending, Refuse{S, cause}) == pending && reduce(accepted, Refuse{S, cause}) == accepted,
          "only an attempted submission can be refused");

    const InkState voided = apply(pending, draw("c"));
    check(in<Drafting>(voided) && revision(voided) == 2 && in<Drafting>(voided, H) && voided.outbox.empty(),
          "editing a Pending member voids the submission and returns the other member");

    const InkState edited = apply(attempted, draw("c"));
    check(in<Drafting>(edited) && in<Queued>(edited, H) && edited.outbox == attempted.outbox,
          "editing an attempted member keeps the submission for the other");
    const InkState delivered = apply(apply(edited, Accept{S, J, "job"}), DeliverResult{H, 1, R, {}, {"list"}, {}});
    check(in<Choosing>(delivered, H) && delivered.outbox.empty(),
          "the other member's result applies and retires the submission");
    check(reduce(attempted, DeliverResult{H, 1, R, {}, {"list"}, {}}) == attempted,
          "a result before acceptance is ignored");

    const InkState half = apply(accepted, DeliverResult{G, 1, R, {}, {"list"}, {}});
    check(in<Choosing>(half) && half.outbox.size() == 1, "a submission stays while any member waits");
    check(apply(half, Erase{{B}}).outbox.empty(), "erasing the last waiting member retires the submission");
}

} // namespace

static void localOnly() {
    const InkState ink = apply(apply({}, draw("a", G, "s1", true)), draw("b"));
    check(in<LocalOnly>(ink) && reduce(ink, queue({{G, 2}})) == ink, "base-cell ink is LocalOnly and never queued");
}

namespace {

void accepting() {
    const InkState one = apply({}, draw("a"));
    for (const Phase &phase : {Phase(Drafting{}), Phase(Queued{S}), Phase(Choosing{R, {"list"}}),
                               Phase(Compiling{R, "list"}), Phase(Proposed{P, {A}}), Phase(Unresolved{})}) {
        InkState ink = one;
        ink.groups.at(G).phase = phase;
        check(accepts(phase) == Accepts::Convertible && in<Drafting>(apply(ink, draw("b"))),
              "an open group takes a stroke and returns to Drafting");
    }
    check(accepts(Committing{P}) == Accepts::Nothing && accepts(Stale{}) == Accepts::Nothing,
          "a group being confirmed or stale takes no stroke");
    check(accepts(LocalOnly{}) == Accepts::LocalOnly, "a local-only group takes only local-only strokes");
}

constexpr auto Before = TextAnchor::Affinity::Before, After = TextAnchor::Affinity::After;
const std::vector<Splice> replacement{{3, 7, 1}};

std::optional<Anchor> text(qsizetype offset, TextAnchor::Affinity affinity = After) {
    return TextAnchor{offset, affinity, 1, 2};
}

std::optional<Anchor> margin(qsizetype lineOffset) { return MarginAnchor{lineOffset, -3, 4}; }

const Phase deleted{Stale{Stale::Reason::TextDeleted}}, rewritten{Stale{Stale::Reason::TextRewritten}};

// Group G holding stroke a, rebased from s1 to s2.
InkState rebaseA(const Slots &anchors, const std::vector<Splice> &splices = replacement) {
    return apply(apply({}, draw("a", G, "s1", false, anchors)), Rebase{"s1", "s2", splices});
}

Slots rebased(const Slots &anchors, const std::vector<Splice> &splices = replacement) {
    return rebaseA(anchors, splices).strokes.at(A).anchors;
}

void rebasing() {
    check(rebased({text(2)}) == Slots{text(2)}, "an offset before a splice is unchanged");
    check(rebased({text(9)}) == Slots{text(6)}, "an offset after a splice shifts by its change in length");
    check(rebased({margin(9)}) == Slots{margin(6)}, "margin anchors rebase like text anchors");
    check(rebased({text(3, Before), text(7, After)}) == Slots{text(3, Before), text(4, After)},
          "a replacement's outer edges stay with the text outside it");
    check(rebased({text(5, Before), text(5, After), margin(5)}, {{5, 5, 2}})
              == Slots{text(5, Before), text(7, After), margin(7)},
          "an insertion at an anchor keeps Before in place and moves After and margins past it");
    check(rebased({text(4), text(9)}, {{0, 0, 2}, {5, 6, 0}}) == Slots{text(6), text(10)},
          "every splice uses original-source offsets");
    check(rebased({text(5, Before), text(5)}, {{5, 5, 2}, {5, 5, 3}}) == Slots{text(5, Before), text(10)},
          "inserts at one offset add their lengths");
    check(rebased({std::nullopt, text(9)}) == Slots{std::nullopt, text(6)}, "unanchored slots survive a rebase");

    const InkState word = rebaseA({text(5), text(6, Before)}, {{5, 6, 0}});
    check(word.strokes.at(A).anchors == Slots{text(5), text(5, Before)} && word.groups.at(G).phase == deleted,
          "deleting a one-character word loses both its edge anchors");
    check(rebaseA({text(3), text(7, Before)}).groups.at(G).phase == rewritten,
          "a replacement's inner edges sit on rewritten text");
    check(rebaseA({text(1), text(5)}, {{0, 2, 0}, {4, 6, 1}}).groups.at(G).phase == rewritten,
          "a group losing deleted and rewritten text is TextRewritten");

    const InkState queued = apply(apply({}, draw("a", G, "s1", false, {text(20)})), queue({{G, 1}}));
    const InkState distant = apply(queued, Rebase{"s1", "s2", {{2, 4, 0}, {50, 60, 5}}});
    check(distant.strokes.at(A).anchors == Slots{text(18)} && distant.groups == queued.groups
              && distant.outbox == queued.outbox,
          "ink between two distant edits keeps its phase and moves by the first edit only");

    const GroupId other = id<GroupId>("other"), base = id<GroupId>("base");
    InkState ink =
        apply(apply({}, draw("a", G, "s1", false, {text(2), text(5)})), draw("b", other, "s0", false, {text(5)}));
    ink = apply(apply(ink, draw("e", base, "s1", true, {text(5)})), queue({{G, 1}}));
    check(reduce(ink, Rebase{"unknown", "s2", replacement}) == ink, "a rebase from an unknown source is a no-op");
    check(reduce(ink, Rebase{"s1", "s1", replacement}) == ink, "a rebase onto its own source is a no-op");
    const InkState next = apply(ink, Rebase{"s1", "s2", replacement});
    check(next.strokes.at(A).placedOn == "s2" && next.strokes.at(A).anchors == Slots{text(2), text(3)},
          "a rebased stroke names the new source and a removed anchor moves to the splice start");
    check(next.groups.at(G).phase == rewritten && next.outbox.empty(),
          "an anchor inside rewritten text stales its queued group and leaves the outbox");
    check(next.strokes.at(B) == ink.strokes.at(B) && in<Drafting>(next, other),
          "ink drawn on another source is untouched");
    check(in<LocalOnly>(next, base), "removing LocalOnly ink's text keeps it LocalOnly");
}

// Ink on s1 and on s2 carried to s3.
void revisions() {
    const GroupId other = id<GroupId>("other");
    const InkState ink =
        apply(apply({}, draw("a", G, "s1", false, {text(20)})), draw("b", other, "s2", false, {text(20)}));
    const Rebase ab{"s1", "s2", {{0, 0, 3}}}, bc{"s2", "s3", {{0, 5, 0}}}, ac{"s1", "s3", {{0, 2, 0}}};
    const InkState chained = apply(apply(ink, ab), bc);
    check(chained.strokes.at(A).anchors == Slots{text(18)} && chained.strokes.at(B).anchors == Slots{text(15)},
          "A to B then B to C carries ink on A and on B to C");
    check(chained.strokes.at(A).drawnOn == "s1" && chained.strokes.at(A).placedOn == "s3",
          "two rebases keep the revision the ink was drawn on");
    check(reduce(chained, ab) == chained, "a duplicate transformation is a no-op");
    check(apply(ink, bc).strokes.at(A) == ink.strokes.at(A), "a transformation from another revision skips ink");
    check(apply(apply(ink, ac), bc) == chained && apply(apply(ink, bc), ac) == chained,
          "A to C and B to C reach C in either order");
}

// Group G committing proposal P while other ink stays queued.
void applications() {
    const GroupId other = id<GroupId>("other");
    const StrokeId D = id<StrokeId>("d");
    InkState ink = apply(committingAB({text(10)}), draw("d", other, "s1", false, {text(30)}));
    ink = apply(ink, queue({{other, 1}}, id<SubmissionId>("other")));
    const std::vector<Splice> edit{{8, 14, 3}};
    const Rebase applied{"s1", "s2", edit, {P}};

    const InkState rebasedFirst = apply(ink, applied);
    check(in<Committing>(rebasedFirst) && in<Queued>(rebasedFirst, other),
          "a rebase naming the applied proposal stales neither its strokes nor other ink");
    const InkState receiptFirst = apply(ink, Receipt{P, {A, B}});
    const InkState done = apply(rebasedFirst, Receipt{P, {A, B}});
    check(in<Queued>(receiptFirst, other) && done == apply(receiptFirst, applied) && done.strokes.size() == 1
              && done.strokes.at(D).anchors == Slots{text(27)} && in<Queued>(done, other),
          "a receipt and its rebase reach one state in either order");

    const InkState partial = apply(rebasedFirst, Receipt{P, {A}});
    check(partial == apply(apply(ink, Receipt{P, {A}}), applied) && in<Drafting>(partial) && partial.strokes.count(B),
          "a partial receipt keeps the unretired stroke in either order");
    check(reduce(partial, Receipt{P, {A, B}}) == partial, "a repeated receipt retires nothing more");
    const GroupId later = id<GroupId>("later");
    const InkState unloaded = apply(apply(rebasedFirst, draw("f", later)), Receipt{P, {A, B}, false});
    check(in<Stale>(unloaded, other) && in<Drafting>(unloaded, later), "an unloaded source stales ink placed on it");

    check(apply(ink, Rebase{"s1", "s2", edit}).groups.at(G).phase == rewritten,
          "an external edit to the same text stales a committing group");
    check(apply(ink, Rebase{"s1", "s2", edit, {key<ProposalId>("unknown")}}).groups.at(G).phase == rewritten,
          "an applied proposal with no confirmation is ignored");
    // Core names proposals by SHA-256, which is no UUID.
    const auto named = [](char digit) { return ProposalId{QString(64, digit)}; };
    const InkState hashed =
        apply(apply(sentAB({text(10)}), DeliverResult{G, 2, R, Proposed{named('a'), {A, B}}, {}, {}}),
              Confirm{G, 2, named('a')});
    check(apply(hashed, Rebase{"s1", "s2", edit, {named('b')}}).groups.at(G).phase == rewritten
              && in<Committing>(apply(hashed, Rebase{"s1", "s2", edit, {named('a')}})),
          "proposals named by different hashes stay apart");
    const InkState some =
        apply(apply(sentAB({text(10)}), DeliverResult{G, 2, R, Proposed{P, {A}}, {}, {}}), Confirm{G, 2, P});
    check(apply(some, applied).groups.at(G).phase == rewritten,
          "a stroke the confirmation does not cover still stales its group");
    const InkState proposed = apply(sentAB({text(10)}), DeliverResult{G, 2, R, Proposed{P, {A, B}}, {}, {}});
    check(apply(proposed, Rebase{"s1", "s2", {{8, 14, 0}}}).groups.at(G).phase == deleted,
          "an external deletion stales a pending proposal");
}

} // namespace

int main() {
    drawing();
    erasing();
    results();
    receipts();
    outbox();
    localOnly();
    accepting();
    rebasing();
    revisions();
    applications();
    if (failures) return 1;
    qInfo()
        << "PASS: drawing, erasing, results, choices, confirmations, receipts, stale sources, outbox, local-only ink,"
        << "accepted strokes, rebases, revisions, applications";
    return 0;
}
