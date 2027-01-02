#include "ConversionFixtures.h"
#include "ConversionResults.h"
#include "TestSupport.h"
#include <QtCore/QJsonDocument>

namespace {

const QByteArray hunks = R"([{"startLine":2,"before":["Move to Tue.\n"],"after":["Move.\n"],)"
                         R"("blocks":[{"type":"Paragraph","start":10,"end":34}]}])";

QByteArray proposed(const QByteArray &proposalId, const StrokeId &stroke, const QByteArray &kind = "") {
    return "{" + kind + R"("proposalId":")" + proposalId + R"(","baseSourceHash":"5ad9","strokeIds":[")"
           + text(stroke.uuid).toUtf8() + R"("],"splices":[{"start":10,"end":14,"text":")" + proposalId
           + R"("},{"start":30,"end":30,"text":"more"}],"resultHash":"r","hunks":)" + hunks + R"(,"position":0})";
}
const QByteArray direct = proposed("p", A, R"("kind":"proposed",)");
const QByteArray choice = R"({"kind":"ambiguous","editId":"e","choices":[{"label":"first","proposal":)"
                          + proposed("q", A) + R"(},{"label":"second","proposal":)" + proposed("r", B) + "}]}";

std::vector<GroupResult> results(const QByteArray &outcome) {
    QString error;
    const auto job = readJob(R"({"jobId":"job","requestId":"r","groups":[{"groupId":")" + text(G.uuid).toUtf8()
                                 + R"(","revision":2,"outcome":)" + outcome + "}]}",
                             &error);
    check(job && job->id == JobId{"job"}, "a job reads: " + error);
    return job ? job->finished : std::vector<GroupResult>{};
}

template <class T> std::optional<T> outcome(const QByteArray &json) {
    const auto finished = results(json);
    const bool named = finished.size() == 1 && finished[0].groupId == G && finished[0].revision == 2;
    const auto *found = named ? std::get_if<T>(&finished[0].outcome) : nullptr;
    return found ? std::optional(*found) : std::nullopt;
}

void outcomes() {
    check(results(R"({"kind":"queued"})").empty(), "a queued group has no result yet");
    check(outcome<Merged>(R"({"kind":"merged","groupId":"g"})").has_value(), "merged is read");
    check(outcome<Superseded>(R"({"kind":"superseded"})").has_value(), "superseded is read");
    check(outcome<Unresolved>(R"({"kind":"unresolved","strokeIds":["s"]})").has_value(), "unresolved is read");
    check(outcome<Rejected>(R"({"kind":"rejected","reason":"unsupported_target"})") == Rejected{"unsupported_target"},
          "rejected keeps core's reason");

    const auto recognised =
        outcome<Recognised>(R"({"kind":"recognised","recognitionId":"n","edits":[)" + direct + "," + choice
                            + R"(],"unresolvedStrokeIds":[")" + text(C.uuid).toUtf8() + R"("]})");
    const QJsonArray shown = QJsonDocument::fromJson(hunks).array();
    const std::map<EditId, std::vector<Proposal>> edits{
        {EditId{"p"}, {{ProposalId{"p"}, {A}, {}, shown, {{10, 14, "p"}, {30, 30, "more"}}}}},
        {EditId{"e"},
         {{ProposalId{"q"}, {A}, "first", shown, {{10, 14, "q"}, {30, 30, "more"}}},
          {ProposalId{"r"}, {B}, "second", shown, {{10, 14, "r"}, {30, 30, "more"}}}}}};
    check(recognised && recognised->recognitionId == ResultId{"n"} && recognised->unresolvedStrokeIds == StrokeIds{C},
          "a recognition names itself and its unread strokes");
    check(recognised && recognised->edits == edits,
          "each edit keeps its proposals, labels, strokes, hunks and replacements");
    check(outcome<Recognised>(direct).value_or(Recognised{}).edits.count(EditId{"p"}) == 1
              && outcome<Recognised>(choice).value_or(Recognised{}).edits.at(EditId{"e"}).size() == 2,
          "an edit alone is the whole recognition");
    QString error;
    check(!readJob(R"({"jobId":"job"})", &error) && !error.isEmpty(), "a malformed job is refused with the reason");
}

void receipts() {
    const std::vector<std::pair<QByteArray, ProposalState>> states{
        {"pending", ProposalState::Pending},     {"confirmed", ProposalState::Confirmed},
        {"applied", ProposalState::Applied},     {"spent", ProposalState::Spent},
        {"stale", ProposalState::Stale},         {"conflict", ProposalState::Conflict},
        {"dismissed", ProposalState::Dismissed}, {"superseded", ProposalState::Superseded}};
    QString error;
    for (const auto &[wire, state] : states) {
        const QByteArray json = R"({"applicationId":"p","proposals":[{"proposalId":"p","state":")" + wire
                                + R"(","retiredStrokeIds":[")" + text(A.uuid).toUtf8() + R"("]}]})";
        const auto receipts = readReceipts({ProposalId{"p"}}, json, &error);
        check(receipts && receipts->size() == 1 && receipts->front().proposalId == ProposalId{"p"}
                  && receipts->front().state == state && receipts->front().retiredStrokeIds == StrokeIds{A},
              "receipt state " + wire);
        check(!readReceipts({ProposalId{"other"}}, json, &error) && !error.isEmpty(),
              "a receipt for another proposal says nothing");
        check(!readReceipts({ProposalId{"p"}, ProposalId{"other"}}, json, &error),
              "a receipt without every proposal says nothing");
    }
}

} // namespace

int main() {
    outcomes();
    receipts();
    if (failures == 0) std::puts("PASS: every job outcome and receipt state is read");
    return failures;
}
