#include "NavigationHistory.h"
#include <cstdio>
#include <functional>

namespace {

using Kind = NavigationHistory::Kind;
using Action = std::function<void(NavigationHistory &)>;

int failures = 0;

void check(bool ok, const QString &what) {
    if (ok) return;
    std::fprintf(stderr, "FAIL: %s\n", qPrintable(what));
    ++failures;
}

// Entries as "f:path" or "n:path=label", then the current index.
struct Shown {
    QStringList entries;
    int current;
    bool operator==(const Shown &other) const { return entries == other.entries && current == other.current; }
};

QString key(Kind kind, const QString &path) { return (kind == Kind::Note ? "n:" : "f:") + path; }

// Reads the roles the shell's Repeater binds to.
Shown shown(const NavigationHistory &history) {
    const QHash<int, QByteArray> roles = history.roleNames();
    const auto value = [&](int row, const QByteArray &role) { return history.index(row).data(roles.key(role)); };
    QStringList entries;
    for (int row = 0; row < history.rowCount(); ++row) {
        const QString label = value(row, "entryLabel").toString();
        entries << key(value(row, "kind").value<Kind>(), value(row, "path").toString())
                       + (label.isEmpty() ? "" : "=" + label);
    }
    return {entries, history.property("current").toInt()};
}

Action openNote(const QString &path, const QString &label = {}) {
    return [=](NavigationHistory &history) { history.open(Kind::Note, path, label); };
}

Action openFolder(const QString &path) {
    return [=](NavigationHistory &history) { history.open(Kind::Folder, path, {}); };
}

const Action back = &NavigationHistory::back;
const Action forward = &NavigationHistory::forward;

// Reconciles against a vault holding only these destinations.
Action keep(const QStringList &existing) {
    return [=](NavigationHistory &history) {
        history.reconcile([&](Kind kind, const QString &path) { return existing.contains(key(kind, path)); });
    };
}

Action openNotes(int count) {
    return [=](NavigationHistory &history) {
        for (int i = 1; i <= count; ++i)
            history.open(Kind::Note, QString::number(i), {});
    };
}

QStringList notes(int first, int last) {
    QStringList entries;
    for (int i = first; i <= last; ++i)
        entries << "n:" + QString::number(i);
    return entries;
}

struct Case {
    const char *what;
    QList<Action> steps;
    Shown expected;
};

QList<Case> openCases() {
    return {
        {"history starts at the vault root", {}, {{"f:"}, 0}},
        {"opening appends a destination and selects it",
         {openNote("a", "A"), openFolder("b")},
         {{"f:", "n:a=A", "f:b"}, 2}},
        {"opening the current destination again adds nothing",
         {openNote("a", "A"), openNote("a", "B")},
         {{"f:", "n:a=A"}, 1}},
        {"the same path as another kind is a new destination",
         {openFolder("a"), openNote("a")},
         {{"f:", "f:a", "n:a"}, 2}},
        {"an earlier destination opens again as a new entry",
         {openFolder("a"), openFolder("")},
         {{"f:", "f:a", "f:"}, 2}},
        {"back and forward move along history",
         {openNote("a"), openNote("b"), back, back, forward},
         {{"f:", "n:a", "n:b"}, 1}},
        {"back stops at the oldest entry", {openNote("a"), back, back}, {{"f:", "n:a"}, 0}},
        {"forward stops at the newest entry", {openNote("a"), forward}, {{"f:", "n:a"}, 1}},
        {"opening after back drops the entries ahead",
         {openNote("a"), openNote("b"), back, back, openNote("c")},
         {{"f:", "n:c"}, 1}},
        {"opening the current destination after back keeps the entries ahead",
         {openNote("a"), openNote("b"), back, openNote("a")},
         {{"f:", "n:a", "n:b"}, 1}},
        {"history keeps twenty entries", {openNotes(19)}, {QStringList{"f:"} + notes(1, 19), 19}},
        {"a twenty-first entry evicts the oldest", {openNotes(20)}, {notes(1, 20), 19}},
        {"each later entry evicts the next oldest", {openNotes(22)}, {notes(3, 22), 19}},
    };
}

QList<Case> reconcileCases() {
    return {
        {"reconciling with every destination present changes nothing",
         {openNote("a"), back, keep({"f:", "n:a"})},
         {{"f:", "n:a"}, 0}},
        {"a missing entry behind the current one shifts the index",
         {openNote("a"), openNote("b"), keep({"f:", "n:b"})},
         {{"f:", "n:b"}, 1}},
        {"a missing entry ahead keeps the index",
         {openNote("a"), openNote("b"), back, keep({"f:", "n:a"})},
         {{"f:", "n:a"}, 1}},
        {"a missing current entry selects the one before it",
         {openNote("a"), openNote("b"), back, keep({"f:", "n:b"})},
         {{"f:", "n:b"}, 0}},
        {"a missing current entry with nothing before it selects the first survivor",
         {openNote("a"), openNote("b"), back, back, keep({"n:a", "n:b"})},
         {{"n:a", "n:b"}, 0}},
        {"every entry missing leaves the vault root", {openNote("a"), keep({})}, {{"f:"}, 0}},
        {"adjacent duplicates merge into the current entry",
         {openNote("a", "Old"), openNote("b"), openNote("a", "New"), keep({"f:", "n:a"})},
         {{"f:", "n:a=New"}, 1}},
        {"adjacent duplicates ahead merge into the earlier entry",
         {openNote("a", "Old"), openNote("b"), openNote("a", "New"), back, back, keep({"f:", "n:a"})},
         {{"f:", "n:a=Old"}, 1}},
        {"merging duplicates behind the current entry shifts the index",
         {openNote("a"), openNote("b"), openNote("a"), openNote("c"), keep({"f:", "n:a", "n:c"})},
         {{"f:", "n:a", "n:c"}, 2}},
        {"a run of duplicates merges into one entry",
         {openNote("a"), openNote("b"), openNote("a"), openNote("c"), openNote("a"), keep({"f:", "n:a"})},
         {{"f:", "n:a"}, 1}},
    };
}

QString describe(const Shown &shown) { return QString("[%1] at %2").arg(shown.entries.join(", ")).arg(shown.current); }

// Runs steps on a fresh history; each step notifies exactly when it changes the history.
void run(const Case &scenario) {
    const int before = failures;
    NavigationHistory history;
    for (const Action &step : scenario.steps) {
        const Shown was = shown(history);
        int notified = 0;
        const auto connection = QObject::connect(&history, &NavigationHistory::changed, [&] { ++notified; });
        step(history);
        QObject::disconnect(connection);
        check((shown(history) == was) == (notified == 0), QString("%1 notifies on change").arg(scenario.what));
    }
    const Shown now = shown(history);
    check(now == scenario.expected, QString("%1: %2").arg(scenario.what, describe(now)));
    if (failures == before) std::fprintf(stderr, "PASS: %s\n", scenario.what);
}

} // namespace

int main() {
    for (const Case &scenario : openCases() + reconcileCases())
        run(scenario);
    return failures ? 1 : 0;
}
