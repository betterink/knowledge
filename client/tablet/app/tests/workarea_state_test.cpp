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
    const Action fileChosen = &WorkareaState::fileChosen;
    const Columns P = Columns::Portrait, L = Columns::Landscape, N = Columns::Narrow;

    run("portrait lays any open panel over the page, one at a time",
        {
            {"start", start, {Hidden, Hidden, false, P}},
            {"open tree", tree, {Overlay, Hidden, true, P}},
            {"open context", context, {Hidden, Overlay, true, P}},
            {"open tree", tree, {Overlay, Hidden, true, P}},
            {"close tree", tree, {Hidden, Hidden, false, P}},
            {"open context", context, {Hidden, Overlay, true, P}},
            {"close context", context, {Hidden, Hidden, false, P}},
        });
    run("portrait closes an overlay on a scrim tap, and the tree on a file choice",
        {
            {"open context", context, {Hidden, Overlay, true, P}},
            {"choose file", fileChosen, {Hidden, Overlay, true, P}},
            {"tap scrim", scrimTap, {Hidden, Hidden, false, P}},
            {"open tree", tree, {Overlay, Hidden, true, P}},
            {"choose file", fileChosen, {Hidden, Hidden, false, P}},
            {"open tree", tree, {Overlay, Hidden, true, P}},
            {"tap scrim", scrimTap, {Hidden, Hidden, false, P}},
        });
    run("landscape docks the tree alone beside narrow columns, and it stays on a file choice",
        {
            {"rotate", landscape, {Hidden, Hidden, false, L}},
            {"open tree", tree, {Docked, Hidden, false, N}},
            {"choose file", fileChosen, {Docked, Hidden, false, N}},
            {"tap outside", scrimTap, {Docked, Hidden, false, N}},
            {"close tree", tree, {Hidden, Hidden, false, L}},
        });
    run("landscape docks the context panel and lays the tree over the page",
        {
            {"rotate", landscape, {Hidden, Hidden, false, L}},
            {"open context", context, {Hidden, Docked, false, N}},
            {"open tree", tree, {Overlay, Docked, true, N}},
            {"choose file", fileChosen, {Hidden, Docked, false, N}},
            {"open tree", tree, {Overlay, Docked, true, N}},
            {"tap scrim", scrimTap, {Hidden, Docked, false, N}},
            {"open tree", tree, {Overlay, Docked, true, N}},
            {"close context", context, {Docked, Hidden, false, N}},
            {"open context", context, {Docked, Overlay, true, N}},
            {"close tree", tree, {Hidden, Docked, false, N}},
        });
    run("landscape lays the context panel over a tree that was open first",
        {
            {"rotate", landscape, {Hidden, Hidden, false, L}},
            {"open tree", tree, {Docked, Hidden, false, N}},
            {"open context", context, {Docked, Overlay, true, N}},
            {"choose file", fileChosen, {Docked, Overlay, true, N}},
            {"tap scrim", scrimTap, {Docked, Hidden, false, N}},
            {"open context", context, {Docked, Overlay, true, N}},
            {"rotate", portrait, {Hidden, Overlay, true, P}},
            {"rotate back", landscape, {Hidden, Docked, false, N}},
        });
    run("rotating to portrait with both open closes the tree",
        {
            {"rotate", landscape, {Hidden, Hidden, false, L}},
            {"open context", context, {Hidden, Docked, false, N}},
            {"open tree", tree, {Overlay, Docked, true, N}},
            {"rotate", portrait, {Hidden, Overlay, true, P}},
            {"rotate back", landscape, {Hidden, Docked, false, N}},
        });
    run("rotating keeps a single open panel and re-derives its mode",
        {
            {"open context", context, {Hidden, Overlay, true, P}},
            {"rotate", landscape, {Hidden, Docked, false, N}},
            {"rotate back", portrait, {Hidden, Overlay, true, P}},
            {"open tree", tree, {Overlay, Hidden, true, P}},
            {"rotate", landscape, {Docked, Hidden, false, N}},
            {"rotate back", portrait, {Overlay, Hidden, true, P}},
        });

    {
        const int before = failures;
        WorkareaState state;
        int notified = 0;
        QObject::connect(&state, &WorkareaState::changed, [&] { ++notified; });
        check(state.property("tool").value<Tool>() == Tool::Pen, "the tool starts as the pen");
        state.setProperty("tool", QVariant::fromValue(Tool::Select));
        check(state.property("tool").value<Tool>() == Tool::Select && notified == 1, "choosing select notifies once");
        check(shown(state) == Shown{Hidden, Hidden, false, P}, "the tool leaves the panels alone");
        if (failures == before) std::fprintf(stderr, "PASS: the tool starts as the pen and switches to select\n");
    }
    return failures ? 1 : 0;
}
