#include "WorkareaState.h"
#include <QtCore/QMetaEnum>
#include <cstdio>
#include <functional>

using Mode = WorkareaState::PanelMode;
using Columns = WorkareaState::Columns;
using Tool = WorkareaState::Tool;
using Action = std::function<void(WorkareaState &)>;

static constexpr Mode Hidden = Mode::Hidden, Docked = Mode::Docked, Overlay = Mode::Overlay;
static int failures = 0;

static void check(bool ok, const QString &what) {
    if (ok) return;
    std::fprintf(stderr, "FAIL: %s\n", qPrintable(what));
    ++failures;
}

// What the page shows: panel modes, scrim and column set.
struct Shown {
    Mode tree;
    Mode context;
    bool scrim;
    Columns columns;
    bool operator==(const Shown &other) const {
        return tree == other.tree && context == other.context && scrim == other.scrim && columns == other.columns;
    }
};

template <class Enum> static QString key(Enum value) {
    return QMetaEnum::fromType<Enum>().valueToKey(static_cast<int>(value));
}

static Shown shown(const WorkareaState &state) {
    return {state.property("treeMode").value<Mode>(), state.property("contextMode").value<Mode>(),
            state.property("scrim").toBool(), state.property("columns").value<Columns>()};
}

static QString describe(const Shown &shown) {
    return QString("tree %1, context %2, scrim %3, columns %4")
        .arg(key(shown.tree), key(shown.context), shown.scrim ? "on" : "off", key(shown.columns));
}

struct Step {
    const char *what;
    Action action;
    Shown expected;
};

// Runs steps on a fresh state, checking layout and notification.
static void run(const char *scenario, const QList<Step> &steps) {
    const int before = failures;
    WorkareaState state;
    for (const Step &step : steps) {
        const Shown was = shown(state);
        int notified = 0;
        const auto connection = QObject::connect(&state, &WorkareaState::changed, [&] { ++notified; });
        step.action(state);
        QObject::disconnect(connection);
        const Shown now = shown(state);
        check(now == step.expected, QString("%1, %2: %3").arg(scenario, step.what, describe(now)));
        check(now == was || notified > 0, QString("%1, %2 notifies").arg(scenario, step.what));
    }
    if (failures == before) std::fprintf(stderr, "PASS: %s\n", scenario);
}

int main() {
    const Action start = [](WorkareaState &) {};
    const Action landscape = [](WorkareaState &state) { state.setProperty("landscape", true); };
    const Action portrait = [](WorkareaState &state) { state.setProperty("landscape", false); };
    const Action tree = &WorkareaState::toggleTree;
    const Action context = &WorkareaState::toggleContext;
    const Action scrimTap = &WorkareaState::closeOverlays;
    const Columns P = Columns::Portrait, L = Columns::Landscape, N = Columns::Narrow;

    run("the explorer docks first and context opens above it",
        {
            {"start", start, {Docked, Hidden, false, N}},
            {"open context", context, {Docked, Overlay, true, N}},
            {"tap scrim", scrimTap, {Docked, Hidden, false, N}},
            {"close tree", tree, {Hidden, Hidden, false, P}},
        });
    run("context docks first and the explorer opens above it",
        {
            {"close tree", tree, {Hidden, Hidden, false, P}},
            {"open context", context, {Hidden, Docked, false, N}},
            {"open tree", tree, {Overlay, Docked, true, N}},
            {"rotate", landscape, {Overlay, Docked, true, N}},
            {"rotate back", portrait, {Overlay, Docked, true, N}},
            {"tap scrim", scrimTap, {Hidden, Docked, false, N}},
            {"tap outside", scrimTap, {Hidden, Docked, false, N}},
            {"rotate", landscape, {Hidden, Docked, false, N}},
            {"close context", context, {Hidden, Hidden, false, L}},
        });
    run("closing the docked panel promotes the remaining panel",
        {
            {"open context", context, {Docked, Overlay, true, N}},
            {"close tree", tree, {Hidden, Docked, false, N}},
            {"open tree", tree, {Overlay, Docked, true, N}},
            {"close context", context, {Docked, Hidden, false, N}},
        });

    {
        const int before = failures;
        WorkareaState state;
        int notified = 0;
        QObject::connect(&state, &WorkareaState::changed, [&] { ++notified; });
        check(state.property("tool").value<Tool>() == Tool::Pointer, "the tool starts as the pointer");
        for (const Tool tool : {Tool::Pen, Tool::Select, Tool::Eraser, Tool::Pointer}) {
            notified = 0;
            state.setProperty("tool", QVariant::fromValue(tool));
            check(state.property("tool").value<Tool>() == tool && notified == 1,
                  QString("choosing %1 notifies once").arg(key(tool)));
            state.setProperty("tool", QVariant::fromValue(tool));
            check(notified == 1, QString("choosing %1 again keeps the same tool").arg(key(tool)));
        }
        check(shown(state) == Shown{Docked, Hidden, false, N}, "the tool leaves the panels alone");
        if (failures == before) std::fprintf(stderr, "PASS: the tool starts as the pointer and switches modes\n");
    }
    return failures ? 1 : 0;
}
