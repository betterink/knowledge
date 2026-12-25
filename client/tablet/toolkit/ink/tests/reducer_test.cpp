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

const GroupId G = id<GroupId>("g"), H = id<GroupId>("h");
const StrokeId A = id<StrokeId>("a"), B = id<StrokeId>("b"), C = id<StrokeId>("c");
const SubmissionId S = id<SubmissionId>("s");
const ResultId R = key<ResultId>("r");
const EditId E = key<EditId>("e"), F = key<EditId>("f");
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

Proposal proposal(const char *name, const StrokeIds &strokes, const QString &label = {}) {
    return {key<ProposalId>(name), strokes, label, {}};
}

// Group G's edit E over these strokes, proposed as P.
Recognised recognised(const StrokeIds &strokes, const StrokeIds &unresolved = {}) {
    return {R, {{E, {proposal("p", strokes)}}}, unresolved};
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

namespace {
// Group G's result at revision 2.
Deliver deliver(const Outcome &outcome) { return {S, {{G, 2, outcome}}}; }
} // namespace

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
    const Deliver result = deliver(recognised({A}, {B}));
    const InkState ink = apply(sent, result);
    const GroupId child = ink.strokes.at(B).groupId;
    check(in<Delivered>(ink) && revision(ink) == 2 && ink.outbox.empty(),
          "a result with an edit delivers its group and retires the submission");
    check(ink.edits == std::map<EditId, Edit>{{E, {E, "note.md", "s1", {{G, 2}}, {proposal("p", {A})}}}},
          "a delivered edit names its note, base and contributor");
    check(child != G && in<Drafting>(ink, child) && ink.strokes.at(A).groupId == G && ink.groups.size() == 2,
          "unresolved strokes split into one Drafting child");
    check(reduce(sent, result) == ink, "a result replayed after a restart derives the same child");
    const Recognised another{key<ResultId>("other"), {{E, {proposal("p", {A})}}}, {B}};
    check(apply(sent, deliver(another)).strokes.at(B).groupId != child, "each result derives its own child");

    const SubmissionId again = id<SubmissionId>("again");
    const InkState resent = send(apply(apply(sent, draw("c")), queue({{G, 3}}, again)), again);
    check(reduce(resent, result) == resent, "a result for a superseded submission is suppressed");
    check(reduce(sent, Deliver{S, {{G, 1, recognised({A})}}}) == sent, "a result for another revision is ignored");
    const InkState choice =
        apply(sent, deliver(Recognised{R, {{E, {proposal("p", {A}, "x"), proposal("q", {B}, "y")}}}, {}}));
    check(choice.edits.at(E).proposals.at(1) == proposal("q", {B}, "y") && in<Delivered>(choice),
          "an ambiguous edit keeps every labelled choice");
}

namespace {

void retries() {
    const InkState sent = sentAB();
    check(reduce(sent, Retry{G, 2}) == sent, "a queued group cannot be retried");
    const InkState unresolved = apply(sent, deliver(Unresolved{}));
    check(in<Unresolved>(unresolved) && unresolved.edits.empty() && in<Unresolved>(apply(sent, deliver(Merged{}))),
          "a group no edit covers is Unresolved");
    const InkState rejected = apply(sent, deliver(Rejected{"unsupported_target"}));
    check(rejected.groups.at(G).phase == Phase(Rejected{"unsupported_target"}), "a rejected group keeps the reason");
    for (const InkState &finished : {unresolved, rejected}) {
        const InkState retried = apply(finished, Retry{G, 2});
        check(in<Drafting>(retried) && revision(retried) == 3 && in<Queued>(apply(retried, queue({{G, 3}}))),
              "a retry queues the next revision");
        check(reduce(finished, Retry{G, 1}) == finished, "retrying another revision is ignored");
    }
    const InkState superseded = apply(sent, deliver(Superseded{}));
    check(in<Drafting>(superseded) && revision(superseded) == 3 && superseded.outbox.empty(),
          "a superseded group returns to Drafting past the revision core holds");
}

// Groups G, H and K, one stroke each, sent together.
void merges() {
    const GroupId K = id<GroupId>("k");
    InkState sent = apply(apply(apply({}, draw("a")), draw("b", H)), draw("c", K));
    sent = send(apply(sent, queue({{G, 1}, {H, 1}, {K, 1}})));
    const Recognised apart{key<ResultId>("k"), {{F, {proposal("q", {C})}}}, {}};
    const Deliver job{S, {{G, 1, recognised({A, B})}, {H, 1, Merged{}}, {K, 1, apart}}};

    const InkState ink = apply(sent, job);
    const std::vector<Member> &joined = ink.edits.at(E).contributors;
    check(ink.edits.size() == 2 && joined.size() == 2 && std::count(joined.begin(), joined.end(), Member{G, 1})
              && std::count(joined.begin(), joined.end(), Member{H, 1}),
          "two groups merging into one edit both contribute to it");
    check(in<Delivered>(ink) && in<Delivered>(ink, H) && in<Delivered>(ink, K) && ink.outbox.empty(),
          "one delivery finishes every group of the job");
    check(reduce(ink, Retry{G, 1}) == ink, "a group under review cannot be retried");

    const InkState changed = apply(ink, draw("d", H));
    check(!changed.edits.count(E) && changed.edits.count(F) && in<Drafting>(changed, H),
          "editing one contributor drops only its edit");
    check(in<Delivered>(changed) && revision(apply(changed, Retry{G, 1})) == 2, "the other contributor can be retried");
    check(!apply(ink, Erase{{B}}).edits.count(E), "erasing a contributor drops its edit");

    for (const InkState &moved : {apply(sent, draw("d", H)), apply(sent, Erase{{B}})}) {
        const InkState late = apply(moved, job);
        check(!late.edits.count(E) && in<Unresolved>(late),
              "an edit is not added once a contributor changed in flight");
        check(late.edits.count(F) && in<Delivered>(late, K), "an independent edit of the same job is still added");
    }
    InkState stale = sent;
    stale.groups.at(H).phase = Stale{};
    check(in<Stale>(apply(stale, job), H) && !apply(stale, job).edits.count(E), "a result leaves stale ink stale");
}

const Dispatch &dispatch(const InkState &ink) { return ink.outbox.at(0).dispatch; }

// Groups G and H, one stroke each, queued together.
void outbox() {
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
    const Deliver other{S, {{H, 1, recognised({B})}}};
    const InkState delivered = apply(apply(edited, Accept{S, J, "job"}), other);
    check(in<Delivered>(delivered, H) && delivered.outbox.empty(),
          "the other member's result applies and retires the submission");
    check(reduce(attempted, other) == attempted, "a result before acceptance is ignored");

    const InkState half = apply(accepted, other);
    check(in<Delivered>(half, H) && half.outbox.size() == 1, "a submission stays while any member waits");
    check(apply(half, Erase{{A}}).outbox.empty(), "erasing the last waiting member retires the submission");
}

} // namespace

static void localOnly() {
    const InkState ink = apply(apply({}, draw("a", G, "s1", true)), draw("b"));
    check(in<LocalOnly>(ink) && reduce(ink, queue({{G, 2}})) == ink, "base-cell ink is LocalOnly and never queued");
}

namespace {

void accepting() {
    const InkState one = apply({}, draw("a"));
    for (const Phase &phase : {Phase(Drafting{}), Phase(Queued{S}), Phase(Delivered{}), Phase(Unresolved{}),
                               Phase(Rejected{"unsupported_target"})}) {
        InkState ink = one;
        ink.groups.at(G).phase = phase;
        check(accepts(phase) == Accepts::Convertible && in<Drafting>(apply(ink, draw("b"))),
              "an open group takes a stroke and returns to Drafting");
    }
    check(accepts(Stale{}) == Accepts::Nothing, "a stale group takes no stroke");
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

// Edit E over group G's strokes while other ink stays queued.
void applications() {
    const GroupId other = id<GroupId>("other");
    const StrokeId D = id<StrokeId>("d");
    const InkState delivered = apply(sentAB({text(10)}), deliver(recognised({A, B})));
    InkState ink = apply(delivered, draw("d", other, "s1", false, {text(30)}));
    ink = apply(ink, queue({{other, 1}}, id<SubmissionId>("other")));
    const std::vector<Splice> edit{{8, 14, 3}};

    const InkState applied = apply(ink, Rebase{"s1", "s2", edit, {P}});
    check(in<Delivered>(applied) && applied.edits == ink.edits && in<Queued>(applied, other)
              && applied.strokes.at(D).anchors == Slots{text(27)},
          "a rebase naming the applied proposal stales neither its strokes nor other ink");
    const InkState external = apply(ink, Rebase{"s1", "s2", edit});
    check(external.groups.at(G).phase == rewritten && external.edits.empty(),
          "an external edit to the same text stales the group and drops its edit");
    check(in<Stale>(apply(external, draw("c"))), "editing Stale ink keeps it Stale");
    check(apply(ink, Rebase{"s1", "s2", {{8, 14, 0}}}).groups.at(G).phase == deleted,
          "an external deletion stales a group under review");
    check(apply(ink, Rebase{"s1", "s2", edit, {key<ProposalId>("unknown")}}).groups.at(G).phase == rewritten,
          "applying another proposal stales the ink");
    const InkState some = apply(sentAB({text(10)}), deliver(recognised({A})));
    check(apply(some, Rebase{"s1", "s2", edit, {P}}).groups.at(G).phase == rewritten,
          "a stroke the applied proposal does not cover still stales its group");
}

} // namespace

int main() {
    drawing();
    erasing();
    results();
    retries();
    merges();
    outbox();
    localOnly();
    accepting();
    rebasing();
    revisions();
    applications();
    if (failures) return 1;
    qInfo() << "PASS: drawing, erasing, results, retries, merges, outbox, local-only ink, accepted strokes, rebases,"
            << "revisions, applications";
    return 0;
}
