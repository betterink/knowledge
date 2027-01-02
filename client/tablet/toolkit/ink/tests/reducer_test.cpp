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

namespace {

// Strokes c and d drawn together, as one change.
void drawingMany() {
    const InkStroke c = draw("c").stroke, d = draw("d").stroke;
    const InkState opened = apply({}, DrawMany{{c, d}, false, 7});
    check(in<Drafting>(opened) && revision(opened) == 1 && opened.strokes.size() == 2 && opened.originMs == 7,
          "strokes drawn together open one Drafting group and set the clock");
    check(in<LocalOnly>(apply({}, DrawMany{{c, d}, true})), "strokes drawn together can open a local-only group");

    InkState stale = apply({}, draw("a"));
    stale.groups.at(G).phase = Stale{};
    const InkState sent = sentAB();
    for (const InkState &before :
         {InkState{}, apply({}, draw("a", G, "s1", true)), stale, sent, apply(sent, deliver(recognised({A})))})
        for (const bool localOnly : {false, true}) {
            const InkState together = apply(before, DrawMany{{c, d}, localOnly});
            InkState inTurn = reduce(reduce(before, Draw{c, localOnly}), Draw{d, localOnly});
            check(revision(inTurn) == revision(together) + 1
                      && inTurn.history.undo.size() == together.history.undo.size() + 1,
                  "strokes drawn together are one change, not one each");
            --inTurn.groups.at(G).revision;
            inTurn.history = together.history;
            check(together == inTurn, "strokes drawn together leave the ink as drawing each in turn does");
            const InkState undone = reduce(together, Undo{}), redone = reduce(undone, Redo{});
            check(undone.strokes == before.strokes && undone.groups.size() == before.groups.size(),
                  "one undo takes back every stroke drawn together");
            check(redone.strokes == together.strokes && redone.groups.at(G).phase == together.groups.at(G).phase,
                  "one redo draws them all again");
        }

    InkStroke moved = c;
    moved.drawnOn = "s2";
    check(reduce(opened, DrawMany{{moved, d}, false, 9}) == opened, "strokes already drawn change nothing");
    const InkState joined = apply(opened, DrawMany{{moved, draw("e").stroke}, false, 9});
    check(joined.strokes.at(C) == c && joined.strokes.size() == 3 && revision(joined) == 2,
          "a new stroke joins without the one already drawn");
    check(reduce(joined, Undo{}).strokes == opened.strokes, "and is the only one the next undo takes back");
}

void restartedClock() {
    Draw stroke = draw("a");
    stroke.stroke.capture["points"] = QJsonArray{QJsonObject{{"elapsedMs", 3000}}, QJsonObject{{"elapsedMs", 4000}}};
    const InkState ink = apply(apply({}, StartClock{100'000}), stroke);
    const auto elapsed = [](const InkState &ink, qint64 ms) { return ms - *ink.originMs; };
    const auto relaunched = [](InkState ink) {
        ink.originMs.reset();
        return ink;
    };
    check(apply(ink, StartClock{104'000}) == ink, "a clock that runs on leaves the ink as it was");
    const InkState restarted = apply(relaunched(ink), StartClock{2000});
    check(elapsed(restarted, 2000) > 4000 && restarted.strokes == ink.strokes,
          "a restarted clock puts new ink after saved ink, which keeps its times");
    check(apply(restarted, StartClock{2400}) == restarted, "a restarted clock moves the origin once");
    check(elapsed(apply(relaunched(apply(ink, Erase{{A}})), StartClock{2000}), 2000) >= 0,
          "ink on an emptied page never starts before its origin");
    stroke.stroke.capture["points"] = QJsonArray{QJsonObject{{"elapsedMs", -6000}}, QJsonObject{{"elapsedMs", -5000}}};
    const InkState early = apply(apply({}, StartClock{100'000}), stroke);
    check(apply(early, StartClock{95'500}) == early, "a clock that runs on keeps its origin beside negative times");
}

} // namespace

static void erasing() {
    InkState ink = apply(sentAB(), Erase{{A}});
    check(in<Drafting>(ink) && revision(ink) == 3 && ink.strokes.size() == 1,
          "erasing a sent stroke bumps to Drafting");
    InkStroke rest = ink.strokes.at(B);
    rest.id = A;
    const InkState cut = apply(ink, Erase{{B}, {rest}});
    check(revision(cut) == 4 && cut.strokes.size() == 1 && cut.strokes.count(A) && cut.groups.count(G),
          "the rest of an erased stroke stays in its group at one new revision");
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

const Phase &phase(const InkState &ink) { return ink.groups.at(G).phase; }

// Edit E over group G's strokes a and b, applying proposal P.
InkState applyingAB(const Slots &anchors = {}) {
    return apply(apply(sentAB(anchors), deliver(recognised({A, B}))), Apply{E, P});
}

Receipt applied(const StrokeIds &retired) { return {P, ProposalState::Applied, retired}; }

// Edit E choosing between P over stroke a and Q over stroke b.
void reviews() {
    const ProposalId Q = key<ProposalId>("q");
    const Recognised choice{R, {{E, {proposal("p", {A}, "x"), proposal("q", {B}, "y")}}}, {}};
    const InkState ink = apply(sentAB(), deliver(choice));
    check(ink.edits.at(E).state == EditState(Open{}) && reduce(ink, Retry{G, 2}) == ink,
          "a delivered edit is open and blocks a retry");

    const InkState dismissed = apply(ink, Dismiss{E});
    check(dismissed.edits.at(E).state == EditState(Dismissed{}) && dismissed.strokes == ink.strokes,
          "dismissing an edit keeps its ink");
    check(reduce(dismissed, Apply{E, P}) == dismissed, "a dismissed edit cannot be applied");
    const InkState retried = apply(dismissed, Retry{G, 2});
    check(in<Drafting>(retried) && revision(retried) == 3 && retried.edits.empty(),
          "a group with only dismissed edits can be retried");

    const InkState applying = apply(ink, Apply{E, Q});
    check(applying.edits.at(E).state == EditState(Applying{Q}), "applying records the chosen proposal");
    check(reduce(ink, Apply{E, key<ProposalId>("other")}) == ink, "a proposal of another edit cannot be applied");
    check(reduce(applying, Apply{E, P}) == applying && reduce(applying, Dismiss{E}) == applying
              && reduce(applying, Retry{G, 2}) == applying,
          "an applying edit takes no other choice, dismissal or retry");
    const InkState chosen = apply(applying, Receipt{Q, ProposalState::Applied, {B}});
    check(chosen.strokes.size() == 1 && chosen.strokes.count(A) && revision(apply(chosen, Retry{G, 2})) == 3,
          "applying one choice keeps the other's ink for a retry");
}

void receipts() {
    const InkState ink = applyingAB();
    const InkState done = apply(ink, applied({A, B}));
    check(done.groups.empty() && done.strokes.empty() && done.edits.empty(),
          "an applied receipt retires its strokes and edit");
    check(apply(ink, applied({A})).strokes.count(B), "a stroke the receipt does not name stays");
    const InkState open = apply(sentAB(), deliver(recognised({A, B})));
    check(reduce(open, applied({A, B})) == open, "a receipt for an edit not being applied is ignored");
    check(reduce(ink, Receipt{key<ProposalId>("q"), ProposalState::Applied, {A, B}}) == ink,
          "a receipt for another proposal is ignored");
    for (const ProposalState state : {ProposalState::Pending, ProposalState::Confirmed})
        check(apply(ink, Receipt{P, state, {}}) == open, "a receipt with nothing applied reopens the edit");
    using Reason = Outdated::Reason;
    for (const auto &[state, reason] :
         std::map<ProposalState, Reason>{{ProposalState::Spent, Reason::Spent},
                                         {ProposalState::Stale, Reason::Stale},
                                         {ProposalState::Conflict, Reason::Conflict},
                                         {ProposalState::Dismissed, Reason::Dismissed},
                                         {ProposalState::Superseded, Reason::Superseded}}) {
        const InkState refused = apply(ink, Receipt{P, state, {}});
        check(refused.edits.at(E).state == EditState(Outdated{reason}) && refused.strokes == ink.strokes,
              "a refused application keeps the ink and the reason");
        check(apply(refused, Retry{G, 2}).edits.empty(), "an outdated edit gives way to a retry");
    }
    for (const ProposalState state :
         {ProposalState::Pending, ProposalState::Confirmed, ProposalState::Spent, ProposalState::Stale,
          ProposalState::Conflict, ProposalState::Dismissed, ProposalState::Superseded}) {
        const InkState kept = apply(ink, Receipt{P, state, {A, B}});
        check(kept.strokes == ink.strokes && kept.groups == ink.groups,
              "a receipt with nothing applied retires no stroke it names");
        check(reduce(open, Receipt{P, state, {A, B}}) == open, "an edit not being applied ignores every receipt");
    }
}

// Edits E and F accepted in one list, and edit L alone.
void lists() {
    const EditId L = key<EditId>("l");
    const ProposalId Q = key<ProposalId>("q"), M = key<ProposalId>("m");
    const ApplicationId list = id<ApplicationId>("list"), other = id<ApplicationId>("other");
    const Recognised result{
        R, {{E, {proposal("p", {A}, {})}}, {F, {proposal("q", {B}, {})}}, {L, {proposal("m", {A, B}, {})}}}, {}};
    InkState ink = apply(apply(sentAB(), deliver(result)), Apply{E, P, list});
    ink = apply(apply(ink, Apply{F, Q, list}), Apply{L, M});
    check(ink.edits.at(F).state == EditState(Applying{Q, list}) && ink.edits.at(L).state == EditState(Applying{M}),
          "an edit records the list it was accepted in");
    check(apply(ink, Receipt{Q, ProposalState::Conflict, {}}).edits.at(F).state
              == EditState(Outdated{Outdated::Reason::Conflict}),
          "a receipt settles an edit of a list by its proposal");
    const InkState split = apply(ink, ApplyEach{list});
    check(split.edits.at(E).state == EditState(Applying{P}) && split.edits.at(F).state == EditState(Applying{Q}),
          "a refused list leaves its edits applying alone");
    check(reduce(ink, ApplyEach{other}) == ink, "refusing another list changes nothing");
}

// Group G's strokes a, b and c; proposal P covers a and b.
void mixed() {
    InkState ink = apply(apply(apply(apply({}, draw("a")), draw("b")), draw("c")), queue({{G, 3}}));
    ink = apply(apply(send(ink), Deliver{S, {{G, 3, recognised({A, B})}}}), Apply{E, P});
    const InkState done = apply(ink, applied({A, C}));
    check(done.strokes.size() == 2 && done.strokes.count(B) && done.strokes.count(C),
          "a receipt retires only strokes both it and its proposal name");
    check(in<Delivered>(done) && revision(done) == 3 && done.edits.empty() && done.outbox.empty(),
          "a partly applied group stays Delivered at the revision core read");
    check(reduce(done, applied({B, C})) == done, "a later receipt for the settled proposal retires nothing");
    check(accepts(done, G) == Accepts::Convertible && revision(apply(done, Retry{G, 3})) == 4,
          "the rest of a partly applied group takes strokes and a retry");
}

// The writer changes group G while its edit E is applying.
void changesWhileApplying() {
    const InkState ink = apply(applyingAB(), draw("c"));
    check(ink.edits.count(E) && in<Drafting>(ink) && revision(ink) == 3, "ink drawn while applying keeps the edit");
    const InkState landed = apply(ink, applied({A, B, C}));
    check(landed.strokes.size() == 1 && landed.strokes.count(C) && in<Drafting>(landed),
          "a receipt retires only strokes its proposal covers");
    for (const ProposalState state : {ProposalState::Pending, ProposalState::Conflict})
        check(apply(ink, Receipt{P, state, {}}).edits.empty(), "a changed edit that did not land is dropped");

    const SubmissionId again = id<SubmissionId>("again");
    const InkState resent = apply(send(apply(ink, queue({{G, 3}}, again)), again), applied({A, B}));
    check(in<Drafting>(resent) && revision(resent) == 4 && resent.outbox.empty(),
          "retiring strokes from a resent group withdraws its request");
    InkState newer = apply(apply(applyingAB(), Erase{{B}}), queue({{G, 3}}, again));
    newer = apply(send(newer, again), Deliver{again, {{G, 3, Recognised{R, {{F, {proposal("q", {A})}}}, {}}}}});
    check(newer.edits.size() == 2 && apply(newer, applied({A, B})).edits.empty(),
          "a newer edit over retired strokes is dropped");
}

// Edits E and F applied one after the other.
void siblings() {
    const Recognised two{R, {{E, {proposal("p", {A})}}, {F, {proposal("q", {B})}}}, {}};
    const Receipt second{key<ProposalId>("q"), ProposalState::Applied, {A, B, C}};
    InkState ink = apply(apply(apply(sentAB(), deliver(two)), Apply{E, P}), applied({A}));
    check(revision(ink) == 2 && in<Delivered>(ink) && ink.edits.size() == 1 && !ink.strokes.count(A),
          "applying one edit of a group keeps the other open");
    check(apply(apply(ink, Apply{F, second.proposalId}), second).strokes.empty(), "both edits of one group apply");

    // Stroke b is group H's only ink and serves both edits.
    const GroupId K = id<GroupId>("k");
    ink = apply(apply(apply({}, draw("a")), draw("b", H)), draw("c", K));
    ink = send(apply(ink, queue({{G, 1}, {H, 1}, {K, 1}})));
    const Recognised shared{key<ResultId>("h"), {{F, {proposal("q", {B, C})}}}, {}};
    ink = apply(ink, Deliver{S, {{G, 1, recognised({A, B})}, {H, 1, shared}, {K, 1, Merged{}}}});
    ink = apply(apply(ink, Apply{E, P}), applied({A, B}));
    check(ink.edits.count(F) && ink.edits.at(F).contributors == std::vector<Member>{{K, 1}} && ink.groups.size() == 1,
          "an edit outlives a shared stroke that was applied");
    check(apply(apply(ink, Apply{F, second.proposalId}), second).strokes.empty(), "its own receipt retires the rest");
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
    const auto taken = [&](const Phase &phase) {
        InkState ink = one;
        ink.groups.at(G).phase = phase;
        return accepts(ink, G);
    };
    for (const Phase &phase : {Phase(Drafting{}), Phase(Queued{S}), Phase(Delivered{}), Phase(Unresolved{}),
                               Phase(Rejected{"unsupported_target"})}) {
        InkState ink = one;
        ink.groups.at(G).phase = phase;
        check(taken(phase) == Accepts::Convertible && in<Drafting>(apply(ink, draw("b"))),
              "an open group takes a stroke and returns to Drafting");
    }
    check(taken(Stale{}) == Accepts::Nothing, "a stale group takes no stroke");
    check(accepts(applyingAB(), G) == Accepts::Nothing, "a group being applied takes no stroke");
    check(accepts(apply(applyingAB(), draw("c")), G) == Accepts::Convertible, "once changed, it takes strokes again");
    check(taken(LocalOnly{}) == Accepts::LocalOnly, "a local-only group takes only local-only strokes");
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

// Edit E applying over group G's strokes while other ink stays queued.
void applications() {
    const GroupId other = id<GroupId>("other");
    const StrokeId D = id<StrokeId>("d");
    InkState ink = apply(applyingAB({text(10)}), draw("d", other, "s1", false, {text(30)}));
    ink = apply(ink, queue({{other, 1}}, id<SubmissionId>("other")));
    const std::vector<Splice> edit{{8, 14, 3}};
    const Rebase landed{"s1", "s2", edit, {P}};

    const InkState rebasedFirst = apply(ink, landed);
    check(in<Delivered>(rebasedFirst) && rebasedFirst.edits == ink.edits && in<Queued>(rebasedFirst, other),
          "a rebase naming the applied proposal stales neither its strokes nor other ink");
    const InkState done = apply(rebasedFirst, applied({A, B}));
    check(done == apply(apply(ink, applied({A, B})), landed) && done.strokes.size() == 1
              && done.strokes.at(D).anchors == Slots{text(27)} && in<Queued>(done, other),
          "a receipt and its rebase reach one state in either order");

    const InkState external = apply(ink, Rebase{"s1", "s2", edit});
    check(phase(external) == rewritten && external.edits.count(E) && apply(external, applied({A, B})) == done,
          "an external edit to the same text stales the group and still awaits its receipt");
    check(in<Stale>(apply(external, draw("e"))), "editing Stale ink keeps it Stale");
    check(phase(apply(ink, Rebase{"s1", "s2", edit, {key<ProposalId>("unknown")}})) == rewritten,
          "applying another proposal stales the ink");
    const InkState some = apply(sentAB({text(10)}), deliver(recognised({A})));
    check(phase(apply(some, landed)) == rewritten,
          "a stroke the applied proposal does not cover still stales its group");
    const InkState deletion = apply(some, Rebase{"s1", "s2", {{8, 14, 0}}});
    check(phase(deletion) == deleted && deletion.edits.empty(), "an external deletion drops an open edit");
}

// Edit E, open over group G on s1, replacing these ranges.
InkState proposing(const std::vector<Replacement> &replacements) {
    Proposal change = proposal("p", {A, B});
    change.replacements = replacements;
    return apply(sentAB(), deliver(Recognised{R, {{E, {change}}}, {}}));
}

// Edits carried from s1 to s2 with the text they replace.
void carrying() {
    const auto moved = [](const std::vector<Replacement> &replacements, const std::vector<Splice> &splices) {
        return apply(proposing(replacements), Rebase{"s1", "s2", splices}).edits.at(E);
    };
    const InkState ink = proposing({{3, 7, "new"}, {9, 9, "more"}});
    const Edit open = ink.edits.at(E);
    check(open.placedOn == "s1", "a delivered edit is placed on its base");
    Edit shifted = open;
    shifted.placedOn = "s2";
    shifted.proposals.at(0).replacements = {{5, 9, "new"}, {11, 11, "more"}};
    check(apply(ink, Rebase{"s1", "s2", {{0, 1, 3}}}).edits.at(E) == shifted,
          "a change before an edit moves its ranges and keeps its base");
    using Ranges = std::vector<Replacement>;
    const auto ranges = [](const Edit &edit) { return edit.proposals.at(0).replacements; };
    check(ranges(moved({{3, 7, {}}}, {{8, 9, 0}})) == Ranges{{3, 7, {}}}, "a change after a range leaves it in place");
    check(ranges(moved({{3, 7, {}}}, {{3, 3, 2}, {7, 7, 2}})) == Ranges{{5, 9, {}}},
          "text inserted at a range's edges stays outside it");
    check(ranges(moved({{5, 5, "a"}}, {{5, 5, 2}})) == Ranges{{7, 7, "a"}},
          "an insertion moves past one at its offset");
    check(ranges(moved({{5, 5, "a"}}, {{2, 5, 1}, {5, 8, 0}})) == Ranges{{3, 3, "a"}},
          "an insertion survives changes on either side of it");

    const EditState outdated = Outdated{Outdated::Reason::Stale};
    for (const Splice &splice :
         {Splice{4, 6, 1}, Splice{5, 5, 2}, Splice{1, 4, 0}, Splice{6, 9, 3}, Splice{0, 20, 0}}) {
        const Edit rewritten = moved({{3, 7, "new"}}, {splice});
        check(rewritten.state == outdated && rewritten.placedOn == "s1"
                  && rewritten.proposals.at(0).replacements == Ranges{{3, 7, "new"}},
              "a change inside a range outdates the edit where it stood");
    }
    check(moved({{5, 5, "a"}}, {{3, 7, 1}}).state == outdated, "rewriting around an insertion outdates it");
    check(moved({{1, 2, {}}, {3, 7, {}}}, {{0, 0, 4}, {4, 6, 1}}).state == outdated,
          "one rewritten range outdates its edit");

    const Edit landed = apply(ink, Rebase{"s1", "s2", {{3, 7, 3}, {9, 9, 4}}, {P}}).edits.at(E);
    check(landed.state == EditState(Open{}) && landed.placedOn == "s2",
          "an edit's own application does not outdate it");
    check(apply(ink, Rebase{"s1", "s2", {{3, 7, 3}}, {key<ProposalId>("other")}}).edits.at(E).state == outdated,
          "another edit's application over its text does");
    const InkState applying = apply(ink, Apply{E, P});
    check(apply(applying, Rebase{"s1", "s2", {{4, 6, 1}}}).edits == applying.edits,
          "an applying edit stays as it was sent");
    check(apply(ink, Rebase{"s0", "s2", {{4, 6, 1}}}).edits == ink.edits,
          "an edit placed on another source is untouched");
}

// Group G's sketch stroke b crosses text its applied edit E rewrites.
void residue() {
    const InkState ink = apply(apply(sentAB({text(10), text(30)}), deliver(recognised({A}))), Apply{E, P});
    const Rebase landed{"s1", "s2", {{8, 14, 3}}, {P}};
    const InkState done = apply(apply(ink, landed), applied({A, B}));
    check(done.strokes.size() == 1 && done.strokes.at(B).anchors == Slots{text(8), text(27)}
              && done.strokes.at(B).placedOn == "s2",
          "a sketch over rewritten text survives its group's applied edit");
    check(phase(done) == rewritten && revision(done) == 2 && done.edits.empty(),
          "the surviving sketch is Stale at the revision core read");
    check(done == apply(apply(ink, applied({A, B})), landed), "the sketch is left the same in either order");
    check(accepts(done, G) == Accepts::Nothing && !retryable(done, done.groups.at(G)),
          "a stale sketch takes no stroke and no retry");
}

// Group G's strokes a and b over text that is then deleted.
void recovering() {
    InkState ink =
        apply(apply({}, draw("a", G, "s1", false, {text(5), text(9)})), draw("b", G, "s1", false, {text(6)}));
    ink = apply(ink, Rebase{"s1", "s2", {{4, 8, 0}}});
    check(ink.strokes.at(A).anchors == Slots{text(4), text(5)} && ink.strokes.at(B).anchors == Slots{text(4)}
              && phase(ink) == deleted && revision(ink) == 2,
          "ink over deleted text stays, anchored where the text was");
    const InkState one = apply(ink, Erase{{A}});
    check(one.strokes.size() == 1 && one.strokes.count(B) && phase(one) == deleted && revision(one) == 3,
          "erasing one stroke over deleted text keeps the rest Stale");
    InkState none = apply(one, Erase{{B}});
    none.history = {};
    check(none == InkState{}, "erasing the last stroke over deleted text withdraws its group");
}

InkState undo(const InkState &ink) { return reduce(ink, Undo{}); }
InkState redo(const InkState &ink) { return reduce(ink, Redo{}); }

void undoing() {
    check(undo({}) == InkState{} && redo({}) == InkState{}, "ink without a history has nothing to undo or redo");
    const InkState one = apply({}, draw("a")), two = apply(one, draw("b"));
    const InkState undone = undo(two);
    check(undone.strokes == one.strokes && in<Drafting>(undone) && revision(undone) == 3,
          "undoing a stroke takes it off the page and revises its group");
    check(undo(undone).strokes.empty() && undo(undone).groups.empty() && undo(undone).history.undo.empty(),
          "undoing a group's first stroke withdraws the group");
    const InkState redone = redo(redo(undo(undone)));
    check(redone.strokes == two.strokes && revision(redone) == 5 && redone.history.redo.empty(),
          "redo draws every stroke again, in order and at new revisions");
    check(apply(undone, draw("c")).history.redo.empty() && apply(undone, Erase{{A}}).history.redo.empty(),
          "a new change leaves nothing to redo");
    check(!apply(undone, queue({{G, 3}})).history.redo.empty(), "a conversion keeps what can be redone");

    InkState many;
    for (int i = 0; i <= 100; ++i)
        many = reduce(many, draw(QByteArray::number(i).constData()));
    while (!many.history.undo.empty())
        many = undo(many);
    check(many.strokes.size() == 1 && many.strokes.count(id<StrokeId>("0")) && many.history.redo.size() == 100,
          "the last hundred changes can be undone");
}

void undoingErasure() {
    const InkState drawn = apply(apply({}, draw("a")), draw("b", H));
    const InkStroke &whole = drawn.strokes.at(A);
    InkStroke left = whole, right = whole;
    left.id = C;
    right.id = id<StrokeId>("d");
    const InkState cut = apply(drawn, Erase{{A}, {left, right}}), back = undo(cut);
    check(back.strokes == drawn.strokes && revision(back) == 3, "undoing a cut swaps the pieces for the whole stroke");
    check(redo(back).strokes == cut.strokes && undo(redo(back)).strokes == drawn.strokes, "redo cuts it again");

    InkStroke shorter = whole;
    shorter.capture["points"] = QJsonArray{1};
    const InkState cropped = reduce(drawn, Erase{{A}, {shorter}});
    check(cropped.strokes.at(A) == shorter && undo(cropped).strokes == drawn.strokes && revision(undo(cropped)) == 3
              && redo(undo(cropped)).strokes == cropped.strokes,
          "a stroke that kept its ID changes back and forth, revising its group once each way");
    const InkState two = apply(apply({}, draw("a")), draw("b"));
    InkStroke other = two.strokes.at(B);
    other.capture["points"] = QJsonArray{1};
    check(undo(reduce(two, Erase{{A}, {other}})).strokes == two.strokes, "a piece of a stroke not erased is not kept");

    const InkState sent = sentAB(), returned = undo(apply(sent, Erase{{A, B}}));
    check(returned.strokes == sent.strokes && in<Drafting>(returned) && revision(returned) == 3,
          "a withdrawn group returns to Drafting past the revision core read");
    const InkState local = apply({}, draw("a", G, "s1", true));
    check(in<LocalOnly>(undo(apply(local, Erase{{A}}))) && in<LocalOnly>(redo(undo(local))),
          "LocalOnly ink returns LocalOnly");
}

// The writer travels while core answers and the note changes.
void undoingAroundCore() {
    const InkState landed = apply(applyingAB(), applied({A, B}));
    check(landed.history.undo.empty(), "strokes that were applied cannot be undone");
    const InkState rest = apply(apply(applyingAB(), Erase{{A}}), applied({A, B}));
    check(rest.groups.empty() && rest.history.undo.empty(), "erased ink does not return to a group that was applied");
    check(apply(undo(applyingAB()), applied({A})).history.redo.empty(), "nor does an undone stroke");
    const InkState shared = apply(apply(apply(applyingAB(), draw("c")), Erase{{A}}), applied({A, B}));
    check(shared.history.undo.size() == 1 && undo(shared).strokes.empty(), "nor to a group that other ink keeps open");
    const InkState gone = apply(apply(applyingAB(), Erase{{A}}), applied({B}));
    check(gone.history.undo.empty() && undo(gone) == gone, "a step whose ink was applied is nothing to undo");
    const InkState kept = apply(undo(applyingAB()), applied({B}));
    check(kept.strokes.count(A) && kept.history.redo.empty(), "an undone stroke that was applied cannot be redrawn");

    const InkState child = apply(sentAB(), deliver(recognised({A}, {B})));
    check(redo(undo(child)).strokes == child.strokes, "redo returns a stroke to the group it was moved to");

    const InkState applying = apply(applyingAB(), draw("c", H));
    const InkState waiting = apply(applying, queue({{H, 1}}, id<SubmissionId>("again")));
    const InkState busy = apply(waiting, draw("d", id<GroupId>("k")));
    for (const InkState &ink : {undo(busy), redo(undo(busy))})
        check(ink.outbox == waiting.outbox && ink.edits == waiting.edits && in<Queued>(ink, H),
              "undo and redo leave requests and applying edits as they are");
    check(undo(undo(undo(busy))).edits == applying.edits, "undoing ink being applied still awaits its receipt");

    const InkState erased = apply(apply({}, draw("a", G, "s1", false, {text(9)})), Erase{{A}});
    const InkState moved = apply(erased, Rebase{"s1", "s2", replacement});
    check(placements(erased) == std::set<QString>{"s1"} && placements(moved) == std::set<QString>{"s2"},
          "erased ink still asks for the way to the next revision");
    check(undo(moved).strokes.at(A).placedOn == "s2" && undo(moved).strokes.at(A).anchors == Slots{text(6)},
          "erased ink returns on the revision the page moved to");
    check(apply(erased, Rebase{"s1", "s2", {{8, 10, 0}}}).history.undo.empty(),
          "erased ink does not return once its text is gone");
    const InkState undone = undo(apply({}, draw("a", G, "s1", false, {text(9)})));
    const InkState later = redo(apply(undone, Rebase{"s1", "s2", replacement}));
    check(placements(undone) == std::set<QString>{"s1"} && later.strokes.at(A).placedOn == "s2"
              && later.strokes.at(A).anchors == Slots{text(6)},
          "an undone stroke follows the note and is redrawn where it moved");
    const InkState behind =
        apply(apply(apply({}, draw("b", H)), draw("a", G, "s1", false, {text(9)})), Rebase{"s1", "s2", {{8, 10, 0}}});
    check(in<Stale>(behind) && undo(behind).strokes.count(B) && !undo(behind).strokes.count(A),
          "ink left on text that is gone is still the first undone");
}

Strike strike(GroupId group, qsizetype start, qsizetype end, const QString &placedOn = "s1") {
    return {group, start, end, placedOn};
}

// Group G striking source characters 3 to 7.
InkState struck() { return apply({}, Restrike{{}, {strike(G, 3, 7)}}); }

void striking() {
    const GroupId K = id<GroupId>("k");
    const InkState ink = struck();
    check(in<Drafting>(ink) && revision(ink) == 1 && ink.strikes == std::map<GroupId, Strike>{{G, strike(G, 3, 7)}},
          "a strike starts its own group Drafting at revision 1");
    check(reduce(ink, Restrike{{}, {strike(G, 1, 2)}}) == ink, "a strike naming a known group is ignored");
    check(reduce(ink, draw("a")) == ink, "a strike's group takes no stroke");
    const InkState drawn = apply({}, draw("a"));
    check(reduce(drawn, Restrike{{G}, {strike(G, 1, 2)}}) == drawn, "a stroke's group is neither struck nor unstruck");
    check(apply(ink, Restrike{{G}}) == InkState{}, "unstriking withdraws the group");

    const Restrike trim{{G}, {strike(H, 3, 4), strike(K, 6, 7)}};
    const InkState trimmed = apply(ink, trim);
    check(trimmed.strikes == std::map<GroupId, Strike>{{H, trim.added[0]}, {K, trim.added[1]}}
              && trimmed.groups.size() == 2 && in<Drafting>(trimmed, H) && in<Drafting>(trimmed, K),
          "trimming replaces a strike with what is left of it");
    const InkState pending = apply(trimmed, queue({{H, 1}, {K, 1}}));
    const InkState voided = apply(pending, Restrike{{H}});
    check(in<Queued>(pending, K) && in<Drafting>(voided, K) && voided.outbox.empty(),
          "unstriking a Pending member voids the submission and returns the other member");
}

// Strike G and stroke b in group H, answered with edits E and F.
InkState struckAndDrawn() {
    const InkState sent = send(apply(apply(struck(), draw("b", H)), queue({{G, 1}, {H, 1}})));
    const Recognised inked{key<ResultId>("h"), {{F, {proposal("q", {B})}}}, {}};
    return apply(sent, Deliver{S, {{G, 1, recognised({})}, {H, 1, inked}}});
}

void strikesConverted() {
    const InkState ink = struckAndDrawn();
    check(in<Delivered>(ink) && ink.edits.at(E) == Edit{E, "note.md", "s1", {{G, 1}}, {proposal("p", {})}, Open{}}
              && ink.edits.at(F).contributors == std::vector<Member>{{H, 1}} && ink.outbox.empty(),
          "a strike's result opens an edit that its group alone contributes to");
    check(!apply(ink, Restrike{{G}}).edits.count(E), "unstriking drops the strike's edit");
    const InkState sent = send(apply(struck(), queue({{G, 1}})));
    const Deliver result{S, {{G, 1, recognised({})}}};
    check(apply(apply(sent, Restrike{{G}}), result) == InkState{}, "a result for a withdrawn strike is ignored");

    const InkState applying = apply(ink, Apply{E, P});
    check(reduce(applying, Retry{G, 1}) == applying, "a strike being applied cannot be retried");
    const InkState landed = apply(applying, applied({}));
    check(in<Applied>(landed) && landed.strikes == ink.strikes && !landed.edits.count(E)
              && landed.strokes == ink.strokes && in<Delivered>(landed, H) && landed.edits.count(F),
          "an applied receipt keeps the strike, ends its edit and leaves other edits");
    const InkState other =
        apply(apply(ink, Apply{F, key<ProposalId>("q")}), Receipt{key<ProposalId>("q"), ProposalState::Applied, {B}});
    check(other.strikes == ink.strikes && in<Delivered>(other) && other.edits.count(E),
          "applying another edit keeps the strike");

    const InkState dismissed = apply(ink, Dismiss{E});
    const InkState conflicted = apply(applying, Receipt{P, ProposalState::Conflict, {}});
    const InkState rejected = apply(sent, Deliver{S, {{G, 1, Rejected{"unsupported_target"}}}});
    for (const InkState &closed : {dismissed, conflicted, rejected}) {
        const InkState retried = apply(closed, Retry{G, 1});
        check(closed.strikes == ink.strikes && retried.strikes == ink.strikes && !retried.edits.count(E)
                  && in<Queued>(apply(retried, queue({{G, 2}}, id<SubmissionId>("again")))),
              "a strike that did not land stays and can be queued at the next revision");
    }
}

void strikesRebased() {
    const auto rebased = [](const std::vector<Splice> &splices) {
        return apply(struck(), Rebase{"s1", "s2", splices});
    };
    const auto kept = [&](const std::vector<Splice> &splices, qsizetype start, qsizetype end) {
        const InkState ink = rebased(splices);
        return in<Drafting>(ink) && ink.strikes.at(G) == strike(G, start, end, "s2");
    };
    check(kept({{0, 0, 2}, {1, 2, 0}, {9, 12, 5}}, 4, 8), "a strike moves with the text before it only");
    check(kept({{1, 3, 0}, {7, 9, 4}}, 1, 5), "a change up to either edge leaves the struck text alone");
    check(kept({{3, 3, 2}}, 5, 9) && kept({{7, 7, 2}}, 3, 7), "an insertion at either edge is not struck");
    check(reduce(struck(), Rebase{"unknown", "s2", replacement}) == struck(),
          "a strike on another source is untouched");

    const auto left = [&](const std::vector<Splice> &splices, const Phase &phase, qsizetype start, qsizetype end) {
        const InkState ink = rebased(splices);
        return ink.groups.at(G).phase == phase && ink.strikes.at(G) == strike(G, start, end, "s2");
    };
    check(left({{4, 6, 0}}, deleted, 3, 5) && left({{6, 9, 0}}, deleted, 3, 6),
          "deleting some struck text stales the strike over what is left");
    check(left({{4, 6, 1}}, rewritten, 3, 6) && left({{3, 4, 2}, {5, 6, 0}}, rewritten, 3, 7),
          "rewriting any struck text makes the strike TextRewritten");
    check(left({{5, 5, 1}}, rewritten, 3, 8), "text inserted between struck characters stales the strike");
    check(apply(rebased({{4, 6, 0}}), Restrike{{G}}) == InkState{}, "a stale strike can be unstruck");
    check(rebased({{2, 8, 0}}) == InkState{} && rebased({{3, 7, 2}}) == InkState{}
              && rebased({{3, 5, 0}, {5, 7, 1}}) == InkState{} && rebased({{3, 5, 2}, {5, 7, 1}}) == InkState{}
              && apply(rebased({{4, 6, 0}}), Rebase{"s2", "s3", {{3, 5, 0}}}) == InkState{},
          "a strike whose whole text goes is withdrawn");
    const InkState pending = apply(apply(struck(), draw("b", H)), queue({{G, 1}, {H, 1}}));
    const InkState voided = apply(pending, Rebase{"s1", "s2", {{2, 8, 0}}});
    check(!voided.groups.count(G) && in<Drafting>(voided, H) && voided.outbox.empty(),
          "withdrawing a Pending strike voids the submission and returns the other member");
}

// Strike G alone, its deletion on the way to core.
InkState strikeApplying() {
    const InkState sent = send(apply(struck(), queue({{G, 1}})));
    return apply(apply(sent, Deliver{S, {{G, 1, recognised({})}}}), Apply{E, P});
}

// Strike G's deletion takes the space before it too.
void strikesLanding() {
    const InkState ink = strikeApplying();
    const Rebase landed{"s1", "s2", {{2, 7, 0}}, {P}}, external{"s1", "s2", {{2, 7, 0}}};
    const Receipt pending{P, ProposalState::Pending, {}};
    for (const Rebase &gone : {landed, external}) {
        const InkState rebasedFirst = apply(ink, gone);
        check(rebasedFirst.strikes.empty() && rebasedFirst.groups.empty() && rebasedFirst.edits == ink.edits,
              "a strike goes with its text while its edit awaits the receipt");
        check(apply(rebasedFirst, applied({})) == InkState{} && apply(rebasedFirst, pending) == InkState{},
              "a receipt after the rebase leaves nothing");
        check(apply(apply(ink, applied({})), gone) == InkState{}, "a rebase after the receipt leaves nothing");
        const InkState again = apply(apply(ink, pending), Apply{E, P});
        check(apply(apply(again, applied({})), gone) == InkState{}, "a repeated application leaves nothing");
    }
    const InkState cut = apply(ink, Rebase{"s1", "s2", {{5, 7, 0}}, {key<ProposalId>("q")}});
    check(phase(cut) == deleted && in<Applied>(apply(cut, applied({}))),
          "another applied proposal stales the strike it cuts until the receipt");
    const InkState open = apply(struckAndDrawn(), Rebase{"s1", "s2", {{5, 7, 0}}});
    check(phase(open) == deleted && !open.edits.count(E) && open.edits.count(F), "a stale strike drops its open edit");
    const InkState gone = apply(struckAndDrawn(), external);
    check(!gone.groups.count(G) && !gone.edits.count(E) && gone.edits.count(F),
          "a withdrawn strike drops its open edit");
}

// Strike G after its receipt, before its rebase.
void strikesLanded() {
    const InkState ink = apply(strikeApplying(), applied({}));
    check(!retryable(ink, ink.groups.at(G)) && ink.edits.empty(), "an applied strike has nothing to review or retry");
    const std::vector<InkAction> ignored{Retry{G, 1}, Dismiss{E}, queue({{G, 1}}), Restrike{{G}},
                                         Restrike{{G}, {strike(H, 3, 4)}}};
    for (const InkAction &action : ignored)
        check(reduce(ink, action) == ink, QString("an applied strike ignores action %1").arg(action.index()));
    const InkState moved = apply(ink, Rebase{"s1", "s2", {{0, 0, 2}, {6, 7, 0}}});
    check(in<Applied>(moved) && moved.strikes.at(G) == strike(G, 5, 8, "s2"),
          "an applied strike moves and never goes Stale");
    check(apply(moved, Rebase{"s2", "s3", {{5, 8, 0}}, {P}}) == InkState{},
          "an applied strike goes with its last text");
    check(apply(ink, Strand{"s1"}) == InkState{} && reduce(ink, Strand{"s2"}) == ink,
          "an applied strike goes with a revision that leads nowhere");
    const InkState other = apply(struck(), draw("b", H));
    check(reduce(other, Strand{"s1"}) == other, "other ink outlives a revision that leads nowhere");
}

// Group G's block at 10 to 20, moved or deleted.
const BlockEdit moved{G, 10, 20, 40, "s1"}, removed{G, 10, 20, std::nullopt, "s1"};

// Group G's edit beside group H's strike.
InkState edited(const BlockEdit &edit) { return apply(apply({}, EditBlock{edit}), Restrike{{}, {strike(H, 3, 7)}}); }

void blockEditing() {
    const GroupId K = id<GroupId>("k");
    for (const BlockEdit &edit : {moved, removed}) {
        const InkState alone = apply({}, EditBlock{edit}), ink = edited(edit);
        check(in<Drafting>(alone) && revision(alone) == 1 && alone.groups.size() == 1 && alone.strikes.empty()
                  && alone.blockEdits == std::map<GroupId, BlockEdit>{{G, edit}},
              "a block edit starts its own group Drafting at revision 1 and strikes nothing");
        check(reduce(alone, EditBlock{{G, 50, 60, {}, "s1"}}) == alone && reduce(alone, draw("a")) == alone
                  && reduce(alone, Restrike{{}, {strike(G, 1, 2)}}) == alone,
              "a block edit's group takes no other edit, stroke or strike");
        check(reduce(ink, Restrike{{G}}) == ink, "the eraser leaves a block edit");
        const InkState trimmed = apply(ink, Restrike{{G, H}, {strike(K, 3, 4)}});
        check(trimmed.blockEdits == ink.blockEdits && in<Drafting>(trimmed) && !trimmed.strikes.count(H)
                  && trimmed.strikes.count(K),
              "erasing strikes beside a block edit changes only the strikes");
        check(apply(alone, Withdraw{G}) == InkState{} && reduce(ink, Withdraw{H}) == ink,
              "withdrawing takes back a block edit and never a strike");
        const InkState pending = apply(ink, queue({{G, 1}, {H, 1}}));
        check(apply(pending, Withdraw{G}) == apply({}, Restrike{{}, {strike(H, 3, 7)}}),
              "withdrawing a Pending block edit voids the submission and returns the other member");
    }
    const InkState drawn = apply({}, draw("a"));
    check(reduce(drawn, EditBlock{moved}) == drawn && reduce(drawn, Withdraw{G}) == drawn,
          "a stroke's group is neither a block edit nor withdrawn");
    const InkState undone = undo(drawn), later = apply(undone, EditBlock{{H, 10, 20, 40, "s1"}});
    check(later.history == undone.history && redo(later).blockEdits == later.blockEdits
              && apply(later, Withdraw{H}) == undone,
          "a block edit is no step to undo and keeps what can be redone");
    for (const BlockEdit &nothing :
         {BlockEdit{G, 10, 10, {}, "s1"}, {G, 10, 20, 10, "s1"}, {G, 10, 20, 15, "s1"}, {G, 10, 20, 20, "s1"}})
        check(reduce({}, EditBlock{nothing}) == InkState{}, "an empty block or a move onto itself is refused");
}

// Block edit G and strike H after core's answer.
InkState editedAndStruck(const BlockEdit &edit) {
    const InkState sent = send(apply(edited(edit), queue({{G, 1}, {H, 1}})));
    const Recognised struck{key<ResultId>("h"), {{F, {proposal("q", {})}}}, {}};
    return apply(sent, Deliver{S, {{G, 1, recognised({})}, {H, 1, struck}}});
}

void blockEditsConverted() {
    for (const BlockEdit &edit : {moved, removed}) {
        const InkState ink = editedAndStruck(edit);
        check(in<Delivered>(ink) && ink.edits.at(E) == Edit{E, "note.md", "s1", {{G, 1}}, {proposal("p", {})}, Open{}},
              "a block edit's result opens an edit that its group alone contributes to");
        const InkState sent = send(apply(apply({}, EditBlock{edit}), queue({{G, 1}})));
        check(apply(apply(sent, Withdraw{G}), Deliver{S, {{G, 1, recognised({})}}}) == InkState{}
                  && !apply(ink, Withdraw{G}).edits.count(E),
              "a block edit can be withdrawn until it is applied");

        const InkState applying = apply(ink, Apply{E, P}), landed = apply(applying, applied({}));
        check(in<Applied>(landed) && landed.blockEdits == ink.blockEdits && !landed.edits.count(E)
                  && landed.strikes == ink.strikes && in<Delivered>(landed, H) && landed.edits.count(F),
              "an applied receipt keeps the block edit, ends its edit and leaves the strike");
        check(reduce(applying, Withdraw{G}) == applying, "a block edit core may be writing cannot be withdrawn");
        const std::vector<InkAction> ignored{Withdraw{G}, Retry{G, 1}, queue({{G, 1}}), Restrike{{G}}};
        for (const InkAction &action : ignored)
            check(reduce(landed, action) == landed,
                  QString("an applied block edit ignores action %1").arg(action.index()));
        const InkState other = apply(apply(ink, Apply{F, key<ProposalId>("q")}),
                                     Receipt{key<ProposalId>("q"), ProposalState::Applied, {}});
        check(in<Applied>(other, H) && in<Delivered>(other) && other.blockEdits == ink.blockEdits,
              "applying a strike leaves the block edit");

        const InkState attempted = apply(apply(apply({}, EditBlock{edit}), queue({{G, 1}})), Attempt{S});
        const InkState refused = apply(attempted, Refuse{S, {409, "Source changed"}});
        check(refused.groups.at(G).phase == Phase(Drafting{Refusal{409, "Source changed"}})
                  && refused.blockEdits == attempted.blockEdits,
              "a refused block edit waits with the cause");
        for (const InkState &closed : {apply(ink, Dismiss{E}), apply(applying, Receipt{P, ProposalState::Conflict, {}}),
                                       apply(sent, Deliver{S, {{G, 1, Rejected{"unsupported_target"}}}})}) {
            const InkState again = apply(apply(closed, Retry{G, 1}), queue({{G, 2}}, id<SubmissionId>("again")));
            check(in<Queued>(again) && again.blockEdits.at(G) == edit && !apply(closed, Withdraw{G}).groups.count(G),
                  "a block edit that did not land can be queued again or withdrawn");
        }
    }
}

void blockEditsRebased() {
    const auto rebased = [](const BlockEdit &edit, const std::vector<Splice> &splices) {
        return apply(apply({}, EditBlock{edit}), Rebase{"s1", "s2", splices});
    };
    const auto left = [&](const std::vector<Splice> &splices, const Phase &phase, qsizetype start, qsizetype end,
                          qsizetype destination) {
        const InkState move = rebased(moved, splices);
        return move.groups.at(G).phase == phase && move.blockEdits.at(G) == BlockEdit{G, start, end, destination, "s2"};
    };
    const Phase drafting = Drafting{};
    check(left({{0, 0, 2}, {25, 30, 0}, {50, 60, 1}}, drafting, 12, 22, 37),
          "a move and its destination follow the text before each");
    check(left({{10, 10, 2}}, drafting, 12, 22, 42) && left({{20, 20, 2}}, drafting, 10, 20, 42),
          "an insertion at either edge does not join the block");
    check(left({{40, 40, 3}}, drafting, 10, 20, 43) && left({{30, 40, 0}}, drafting, 10, 20, 30)
              && left({{40, 45, 1}}, drafting, 10, 20, 40),
          "a destination stays with the line below it");
    check(left({{12, 14, 0}}, deleted, 10, 18, 38) && left({{12, 14, 1}}, rewritten, 10, 19, 39),
          "a change inside the block stales its move");
    check(left({{35, 45, 0}}, deleted, 10, 20, 35) && left({{35, 45, 4}}, rewritten, 10, 20, 35),
          "a change across the destination stales the move");
    check(phase(rebased(removed, {{12, 14, 1}})) == rewritten && in<Drafting>(rebased(removed, {{35, 45, 4}})),
          "only a change inside the block stales its deletion");
    check(apply(rebased(moved, {{12, 14, 0}}), Withdraw{G}) == InkState{}, "a stale block edit can be withdrawn");
    check(rebased(moved, {{8, 22, 0}}) == InkState{} && rebased(removed, {{10, 20, 3}}) == InkState{}
              && rebased(moved, {{10, 15, 2}, {15, 20, 1}}) == InkState{}
              && rebased(moved, {{20, 40, 0}}) == InkState{},
          "a block edit with nothing left to do is withdrawn");

    const InkState ink = edited(moved), cut = apply(ink, Rebase{"s1", "s2", {{4, 5, 0}}});
    check(reduce(ink, Rebase{"unknown", "s2", replacement}) == ink && reduce(ink, Strand{"s1"}) == ink,
          "a block edit waits on a revision that leads nowhere");
    check(in<Stale>(cut, H) && in<Drafting>(cut), "a change to struck text leaves the block edit");
    check(in<Queued>(apply(apply(ink, queue({{G, 1}, {H, 1}})), Rebase{"s1", "s2", {{0, 0, 2}}})),
          "a queued block edit stays queued as it moves");
}

void blockEditsLanding() {
    // Core describes a move by the block or its surroundings.
    const std::vector<Splice> taken{{10, 21, 0}}, carried{{10, 21, 0}, {40, 40, 11}}, passed{{10, 10, 19}, {21, 40, 0}};
    const std::vector<std::pair<BlockEdit, std::vector<Splice>>> results{
        {removed, taken}, {moved, carried}, {moved, passed}};
    for (const auto &[edit, splices] : results) {
        const InkState sent = send(apply(apply({}, EditBlock{edit}), queue({{G, 1}})));
        const InkState ink = apply(apply(sent, Deliver{S, {{G, 1, recognised({})}}}), Apply{E, P});
        const Rebase landed{"s1", "s2", splices, {P}};
        const InkState rebasedFirst = apply(ink, landed);
        check(rebasedFirst.blockEdits.empty() && rebasedFirst.groups.empty() && rebasedFirst.edits == ink.edits,
              "a block edit goes with its result while its edit awaits the receipt");
        check(apply(rebasedFirst, applied({})) == InkState{} && apply(apply(ink, applied({})), landed) == InkState{},
              "a receipt and its rebase leave nothing in either order");

        const InkState early = apply(ink, Rebase{"s1", "s2", {{0, 0, 2}}, {key<ProposalId>("q")}});
        check(in<Delivered>(early) && early.blockEdits.at(G).start == 12 && early.edits == ink.edits,
              "another applied proposal only moves the block edit");
        check(apply(apply(early, applied({})), Rebase{"s2", "s3", {{0, 0, 1}}}) == InkState{},
              "an applied block edit ends at the next revision");
        const InkState done = apply(ink, applied({}));
        check(apply(done, Strand{"s1"}) == InkState{} && reduce(done, Strand{"s2"}) == done
                  && reduce(done, Rebase{"s2", "s3", splices}) == done,
              "an applied block edit goes only with the revision it is placed on");
    }
}

} // namespace

int main() {
    drawing();
    drawingMany();
    restartedClock();
    erasing();
    results();
    retries();
    merges();
    reviews();
    receipts();
    lists();
    mixed();
    changesWhileApplying();
    siblings();
    outbox();
    localOnly();
    accepting();
    rebasing();
    revisions();
    applications();
    carrying();
    residue();
    recovering();
    striking();
    strikesConverted();
    strikesRebased();
    strikesLanding();
    strikesLanded();
    blockEditing();
    blockEditsConverted();
    blockEditsRebased();
    blockEditsLanding();
    undoing();
    undoingErasure();
    undoingAroundCore();
    if (failures) return 1;
    qInfo()
        << "PASS: drawing, erasing, results, retries, merges, reviews, receipts, mixed groups, siblings, outbox, "
           "local-only ink, accepted strokes, rebases,"
        << "revisions, applications, carried edits, residue, recovery, clock restarts, lists, strikes, undo and redo, "
           "strokes drawn together, block edits";
    return 0;
}
