#include "ConflictStore.h"
#include "InkDesign.h"
#include "InkMarkdown.h"
#include "InkStore.h"
#include "InstanceCache.h"
#include "TestApplication.h"
#include "TestSupport.h"
#include "WorkspaceStore.h"
#include <QtCore/QRegularExpression>
#include <QtCore/QTemporaryDir>
#include <QtGui/QMouseEvent>
#include <QtQml/QQmlComponent>
#include <QtQml/QQmlEngine>
#include <QtQml/QQmlExtensionPlugin>
#include <QtQuick/QQuickItem>
#include <QtQuick/QQuickWindow>
#include <algorithm>
#include <memory>

Q_IMPORT_QML_PLUGIN(Ink_QueryPlugin)
Q_IMPORT_QML_PLUGIN(Ink_StrokesPlugin)
Q_IMPORT_QML_PLUGIN(KnowledgeAppPlugin)

namespace {

void collect(QtMsgType type, const QMessageLogContext &context, const QString &message) {
    check(type == QtInfoMsg || type == QtDebugMsg || QByteArray(context.category).startsWith("qt."), message);
}

template <class T> T id(const QString &name) { return T{QUuid::createUuidV5(QUuid(), name)}; }

QString text(const QUuid &uuid) { return uuid.toString(QUuid::WithoutBraces); }

QJsonObject hunk(const QStringList &before, const QStringList &after, int startLine = 0) {
    return {{"startLine", startLine},
            {"before", QJsonArray::fromStringList(before)},
            {"after", QJsonArray::fromStringList(after)},
            {"blocks", QJsonArray()}};
}

// A proposal over the strokes named after its groups.
Proposal proposal(const QString &name, const QStringList &groups, const QJsonArray &hunks, const QString &label = {}) {
    StrokeIds strokes;
    for (const QString &group : groups)
        strokes.insert(id<StrokeId>(group));
    return {{name}, strokes, label, hunks};
}

Recognised edit(const QString &name, const std::vector<Proposal> &proposals) {
    return {{"recognition " + name}, {{{name}, proposals}}, {}};
}

// One line replaced by one stroke, proposed as the group's name.
Recognised rewrite(const QString &group) {
    return edit(group, {proposal(group, {group}, {hunk({group + " before\n"}, {group + " after\n"})})});
}

QList<QQuickItem *> descendants(QQuickItem *item) {
    QList<QQuickItem *> all;
    for (QQuickItem *child : item->childItems())
        all << child << descendants(child);
    return all;
}

// The Changes tab over one note's ink.
struct Tab {
    InkStore ink;
    QQuickWindow window;
    std::unique_ptr<QQuickItem> panel;
    quint64 clock = 1000;

    Tab(QQmlEngine &engine, WorkspaceStore &workspace, int width = 380) {
        QQmlComponent component(&engine);
        component.setData("import KnowledgeApp\nContextPanel { tab: ContextPanel.Tab.Changes; property string chosen\n"
                          "onEditChosen: edit => chosen = edit; property var unmarked: []\n"
                          "queue: inkStore.edits.filter(edit => edit.state === 'open' && !unmarked.includes(edit.id))"
                          ".map(edit => edit.id) }",
                          QUrl());
        panel.reset(qobject_cast<QQuickItem *>(
            component.createWithInitialProperties({{"store", QVariant::fromValue(&workspace)},
                                                   {"client", QVariant::fromValue<QueryClient *>(nullptr)},
                                                   {"conflictStore", QVariant::fromValue<ConflictStore *>(nullptr)},
                                                   {"path", "Notes/Plan.md"},
                                                   {"blocks", QVariantList()},
                                                   {"inkStore", QVariant::fromValue(&ink)},
                                                   {"held", QVariantMap()},
                                                   {"drawing", false}})));
        if (!panel) qFatal() << component.errors();
        window.resize(width, 900);
        panel->setParentItem(window.contentItem());
        panel->setSize({qreal(width), 900});
        window.show();
    }

    void draw(const QString &group, const QString &stroke, const QJsonArray &anchors = {}) {
        ink.draw({{"id", text(id<StrokeId>(stroke).uuid)}, {"sourceHash", "s1"}, {"anchors", anchors}},
                 text(id<GroupId>(group).uuid));
    }
    // Queues groups drawn with one stroke each, as Convert does.
    SubmissionId convert(const QStringList &groups) {
        std::vector<Member> members;
        for (const QString &group : groups) {
            if (!ink.state().groups.count(id<GroupId>(group))) draw(group, group);
            members.push_back({id<GroupId>(group), ink.state().groups.at(id<GroupId>(group)).revision});
        }
        const auto request = id<SubmissionId>("request " + groups.join(' '));
        ink.dispatch(Queue{request, "Notes/Plan.md", "s1", members, "body"});
        ink.dispatch(Attempt{request});
        return request;
    }
    // Converts the groups and delivers their outcomes.
    void answer(const std::vector<std::pair<QString, Outcome>> &outcomes) {
        QStringList groups;
        std::vector<GroupResult> results;
        for (const auto &[group, outcome] : outcomes) {
            groups << group;
            results.push_back({id<GroupId>(group), 1, outcome});
        }
        const SubmissionId request = convert(groups);
        ink.dispatch(Accept{request, {"job"}, "{}"});
        ink.dispatch(Deliver{request, results});
    }

    QList<QQuickItem *> visible(const char *type) const {
        QList<QQuickItem *> found;
        for (QQuickItem *item : descendants(panel.get()))
            if (item->isVisible() && item->inherits(type)) found << item;
        std::sort(found.begin(), found.end(), [](const QQuickItem *a, const QQuickItem *b) {
            const QPointF p = a->mapToScene({}), q = b->mapToScene({});
            return std::pair(p.y(), p.x()) < std::pair(q.y(), q.x());
        });
        return found;
    }
    // The tab's name, then the text in the list, top to bottom.
    QStringList reads() {
        window.grabWindow();
        QStringList texts{visible("QQuickAbstractButton").value(3)->property("text").toString()};
        for (const QQuickItem *item : visible("QQuickText"))
            if (item->mapToItem(panel.get(), QPointF()).y() > 56) texts << item->property("text").toString();
        return texts;
    }
    void shows(const QStringList &expected, const QString &what) {
        const QStringList texts = reads();
        check(texts == expected, what + "; it reads: " + texts.join(" | "));
    }
    QList<QQuickItem *> buttons(const QString &name) const {
        QList<QQuickItem *> found = visible("QQuickAbstractButton");
        found.removeIf([&](const QQuickItem *item) { return item->property("text") != name; });
        return found;
    }

    void send(QEvent::Type type, QPointF at) {
        QMouseEvent event(type, at, at, type == QEvent::MouseMove ? Qt::NoButton : Qt::LeftButton,
                          type == QEvent::MouseButtonRelease ? Qt::NoButton : Qt::LeftButton, Qt::NoModifier);
        event.setTimestamp(clock += 10);
        QCoreApplication::sendEvent(&window, &event);
    }
    void tapAt(QPointF at) {
        send(QEvent::MouseButtonPress, at);
        send(QEvent::MouseButtonRelease, at);
    }
    // The centre of the nth button once a moved list takes taps again.
    QPointF settled(const QString &name, int index = 0) {
        waitUntil([&] {
            const auto shields = visible("QQuickMouseArea");
            return std::none_of(shields.begin(), shields.end(),
                                [](const QQuickItem *area) { return area->property("enabled").toBool(); });
        });
        window.grabWindow();
        const QQuickItem *button = buttons(name).value(index);
        check(button, QString("button %1 %2 is shown").arg(name).arg(index));
        return button ? button->mapToScene({button->width() / 2, button->height() / 2}) : QPointF();
    }
    // Whether tapping the nth button does exactly the actions.
    bool does(const QString &name, int index, const std::vector<InkAction> &actions) {
        InkState expected = ink.state();
        for (const InkAction &action : actions)
            expected = reduce(expected, action);
        const bool acts = !(expected == ink.state());
        tapAt(settled(name, index));
        return acts && ink.state() == expected;
    }
    // The edit the last tap on a row asked the page to show.
    QString chosen() const { return panel->property("chosen").toString(); }
    // Whether tapping the nth waiting edit's row asks for that edit and decides nothing.
    bool opens(int index, const QString &edit) {
        const InkState before = ink.state();
        panel->setProperty("chosen", "");
        tapAt(settled("Show on page", index));
        return chosen() == edit && ink.state() == before;
    }
};

struct Setup {
    QQmlEngine &engine;
    WorkspaceStore &workspace;
};

void waiting(const Setup &setup) {
    Tab tab(setup.engine, setup.workspace);
    tab.shows({"Changes, 0", "No changes on this page."}, "a page without ink has no changes");
    tab.draw("a", "a");
    tab.shows({"Changes, 0", "Not converted", "[01]", "Tap Convert to send this ink."},
              "ink that was never sent says how to send it");
    tab.convert({"a"});
    tab.shows({"Changes, 0", "Converting", "[01]"}, "sent ink shows as converting");
}

void appliedStrike(const Setup &setup) {
    Tab tab(setup.engine, setup.workspace);
    const GroupId struck{QUuid::createUuid()};
    const SubmissionId request{QUuid::createUuid()};
    tab.ink.dispatch(Restrike{{}, {{struck, 3, 7, "s1"}}});
    tab.ink.dispatch(Queue{request, "note.md", "s1", {{struck, 1}}, "body"});
    tab.ink.dispatch(Attempt{request});
    tab.ink.dispatch(Accept{request, {"job"}, "job"});
    tab.ink.dispatch(Deliver{request, {{struck, 1, Recognised{{"r"}, {{{"e"}, {proposal("p", {}, {})}}}, {}}}}});
    tab.ink.dispatch(Apply{{"e"}, {"p"}});
    tab.ink.dispatch(Receipt{{"p"}, ProposalState::Applied, {}});
    check(tab.ink.state().strikes.count(struck), "the page still holds the deleted text");
    tab.shows({"Changes, 0", "No changes on this page."}, "a strike core applied leaves nothing to do");
}

void direct(const Setup &setup) {
    Tab tab(setup.engine, setup.workspace);
    tab.answer(
        {{"a", edit("e", {proposal("p", {"a"},
                                   {hunk({"Call Ana\n", "on Monday\n"}, {"Call Ana\n"}), hunk({}, {"Buy milk"})})})}});
    const QStringList lines{"Changes, 1", "To review", "[01]", "Call Ana\non Monday", "Call Ana", "Buy milk"};
    tab.shows(lines, "a direct edit shows every hunk's lines");
    check(tab.buttons("Accept").isEmpty() && tab.buttons("Reject").isEmpty() && tab.opens(0, "e"),
          "it is decided on the page, where a tap on its row leads");
    auto *tokens = setup.engine.singletonInstance<QObject *>("Ink.Design", "Tokens");
    const auto looks = [&](const QString &line, const char *token, bool struck, bool underlined) {
        QFont font;
        if (!QMetaObject::invokeMethod(tokens, "font", qReturnArg(font), QString("nav"))) return false;
        font.setStrikeOut(struck);
        font.setUnderline(underlined);
        for (const QQuickItem *item : tab.visible("QQuickText"))
            if (item->property("text") == line)
                return item->property("color").value<QColor>() == tokens->property(token).value<QColor>()
                       && item->property("font").value<QFont>() == font;
        return false;
    };
    for (const qreal scale : {1.8, 1.0}) {
        tokens->setProperty("scale", scale);
        const QString at = QString(", in the panel's font at scale %1").arg(scale);
        check(looks("Call Ana\non Monday", "removed", true, false), "removed lines are red and struck through" + at);
        check(looks("Call Ana", "added", false, true) && looks("Buy milk", "added", false, true),
              "added lines are green and underlined" + at);
    }
    tab.panel->setProperty("held", QVariantMap{{"e", "p"}});
    tab.shows({"Changes, 0", "To review", "[00]", "Call Ana\non Monday", "Call Ana", "Buy milk"},
              "an edit accepted on the page leaves the count and keeps its row");
    check(tab.opens(0, "e"), "which still leads to it");
    tab.panel->setProperty("held", QVariantMap());
    tab.ink.apply("e", "p");
    tab.shows({"Changes, 0", "To review", "[00]", "Call Ana\non Monday", "Call Ana", "Buy milk", "Applying…"},
              "an applying edit keeps its preview");
    check(!tab.buttons("Show on page").value(0)->isEnabled(), "and leads nowhere");
    tab.ink.dispatch(Receipt{{"p"}, ProposalState::Pending, {}});
    tab.shows(lines, "an edit core did not apply waits again");
    check(tab.opens(0, "e"), "and leads to the page again");
}

void doubleTaps(const Setup &setup) {
    Tab tab(setup.engine, setup.workspace);
    tab.answer({{"a", Unresolved{}}, {"b", Unresolved{}}});
    const QPointF first = tab.settled("Convert again");
    const InkState waiting = tab.ink.state();
    tab.tapAt(first);
    const InkState once = tab.ink.state();
    check(!(once == waiting), "a tap reopens the first ink");
    tab.tapAt(first);
    tab.window.grabWindow();
    tab.tapAt(first);
    check(tab.ink.state() == once, "a double tap spares the ink that moved under it");
    check(tab.settled("Convert again") == first, "the next ink takes its place");
    tab.tapAt(first);
    check(!(tab.ink.state() == once), "and can then be reopened");
}

void choices(const Setup &setup) {
    const QJsonArray tuesday{hunk({"Meet Mon\n"}, {"Meet Tue\n"})}, friday{hunk({"Meet Mon\n"}, {"Meet Fri\n"})};
    const Recognised choice = edit("e", {proposal("p", {"a"}, tuesday, "Tue"), proposal("q", {"a"}, friday, "Fri")});
    Tab tab(setup.engine, setup.workspace);
    tab.answer({{"a", choice}});
    tab.shows({"Changes, 1", "To review", "[01]", "Which edit did you mean?", "Tue", "Meet Mon", "Meet Tue", "Fri",
               "Meet Mon", "Meet Fri"},
              "an edit with choices counts once and shows each label with its preview");
    check(tab.buttons("None of these").isEmpty() && tab.opens(0, "e"), "its one row leads to the choice on the page");
    tab.ink.apply("e", "q");
    tab.shows({"Changes, 0", "To review", "[00]", "Fri", "Meet Mon", "Meet Fri", "Applying…"},
              "the chosen reading alone stays while it applies");
    Tab unmarked(setup.engine, setup.workspace);
    unmarked.answer({{"a", choice}});
    unmarked.panel->setProperty("unmarked", QVariantList{"e"});
    unmarked.shows(
        {"Changes, 1", "To review", "[01]", "Tue", "Meet Mon", "Meet Tue", "Fri", "Meet Mon", "Meet Fri", "Reject"},
        "without a mark it asks for no choice and has one Reject");
    check(unmarked.does("Reject", 0, {Dismiss{{"e"}}}), "which declines every choice");
}

void withoutAMark(const Setup &setup) {
    Tab tab(setup.engine, setup.workspace);
    tab.answer({{"a", rewrite("a")}, {"b", rewrite("b")}, {"c", rewrite("c")}});
    tab.panel->setProperty("unmarked", QVariantList{"a", "b"});
    tab.shows({"Changes, 3", "To review", "[03]", "a before", "a after", "Reject", "b before", "b after", "Reject",
               "c before", "c after"},
              "only the rows of edits without a mark have Reject");
    check(tab.opens(0, "") && tab.opens(2, "c"), "and a tap on one opens nothing");
    const QPointF first = tab.settled("Reject");
    check(tab.does("Reject", 0, {Dismiss{{"a"}}}), "Reject dismisses its edit");
    const InkState once = tab.ink.state();
    tab.window.grabWindow();
    tab.tapAt(first);
    check(tab.ink.state() == once, "a double tap spares the edit that moved under it");
    check(tab.settled("Reject") == first, "the next edit takes its place");
    tab.panel->setProperty("unmarked", QVariantList());
    tab.window.grabWindow();
    check(tab.buttons("Reject").isEmpty() && tab.opens(0, "b"), "an edit that gets its mark back opens again");
}

void duringAStroke(const Setup &setup) {
    Tab tab(setup.engine, setup.workspace);
    tab.answer({{"a", rewrite("a")}, {"b", Unresolved{}}});
    tab.panel->setProperty("unmarked", QVariantList{"a"});
    tab.panel->setProperty("drawing", true);
    const InkState before = tab.ink.state();
    tab.tapAt(tab.settled("Reject"));
    check(tab.ink.state() == before, "a palm on Reject during a stroke does nothing");
    tab.tapAt(tab.settled("Convert again"));
    check(tab.ink.state() == before, "nor does one on Convert again");
    tab.panel->setProperty("drawing", false);
    check(tab.does("Convert again", 0, {Retry{id<GroupId>("b"), 1}}) && tab.does("Reject", 0, {Dismiss{{"a"}}}),
          "after the stroke both take a tap");
}

void noteOrder(const Setup &setup) {
    Tab tab(setup.engine, setup.workspace);
    std::vector<std::pair<QString, Outcome>> outcomes;
    for (const auto &[name, line] : {std::pair("a", 9), std::pair("b", 2), std::pair("c", 10), std::pair("d", 2)})
        outcomes.emplace_back(name, edit(name, {proposal(name, {name}, {hunk({}, {name}, line)})}));
    tab.answer(outcomes);
    const auto order = [&] { return tab.reads().filter(QRegularExpression("^[abcd]$")).join(' '); };
    check(order() == "b d a c", "edits are listed in note order, not by ID: " + order());
    check(tab.opens(2, "a"), "each row leads to its own edit");
    tab.ink.apply("a", "a");
    check(order() == "b d a c", "an applying edit keeps its place");
}

// Two edits reading one stroke, the first applied.
void sharedInk(const Setup &setup) {
    Tab tab(setup.engine, setup.workspace);
    const Proposal first = proposal("p", {"a"}, {hunk({}, {"One"})}),
                   second = proposal("q", {"a"}, {hunk({}, {"Two"}, 1)});
    tab.answer({{"a", Recognised{{"r"}, {{{"e"}, {first}}, {{"f"}, {second}}}, {}}}});
    check(tab.reads().value(0) == "Changes, 2", "edits sharing ink count apart");
    tab.ink.apply("e", "p");
    tab.ink.dispatch(Receipt{{"p"}, ProposalState::Applied, {id<StrokeId>("a")}});
    tab.shows({"Changes, 1", "To review", "[01]", "Two"}, "applying one leaves the other to decide");
    check(tab.opens(0, "f"), "the edit that is left leads to the page");
    tab.ink.apply("f", "q");
    tab.ink.dispatch(Receipt{{"q"}, ProposalState::Stale, {}});
    tab.shows({"Changes, 0", "Convert again", "[01]", "Two", "The note changed after this ink was read."},
              "an outdated edit with no ink left offers nothing to convert");
}

void outdated(const Setup &setup) {
    const std::pair<ProposalState, QString> reasons[]{
        {ProposalState::Spent, "Another choice for this ink is already in the note."},
        {ProposalState::Stale, "The note changed after this ink was read."},
        {ProposalState::Conflict, "This text was also changed somewhere else, so the edit was not applied."},
        {ProposalState::Dismissed, "The note's own text was kept instead of this edit."},
        {ProposalState::Superseded, "This ink changed after it was read."}};
    for (const auto &[state, reason] : reasons) {
        Tab tab(setup.engine, setup.workspace);
        tab.answer({{"a", edit("e", {proposal("p", {"a", "b"}, {hunk({"Old\n"}, {"New\n"})})})}, {"b", Merged{}}});
        tab.ink.apply("e", "p");
        tab.ink.dispatch(Receipt{{"p"}, state, {}});
        tab.shows({"Changes, 0", "Convert again", "[01]", "Old", "New", reason, "Convert again"},
                  "an outdated edit says why: " + reason);
        check(tab.does("Convert again", 0, {Retry{id<GroupId>("a"), 1}, Retry{id<GroupId>("b"), 1}})
                  && tab.reads() == QStringList{"Changes, 0", "Not converted", "[02]", "Tap Convert to send this ink."},
              "converting an outdated edit again reopens all its ink");
    }
    Tab tab(setup.engine, setup.workspace);
    tab.draw("a", "a");
    tab.draw("a", "b");
    const SubmissionId request = tab.convert({"a"});
    const Proposal first = proposal("p", {"a"}, {}), second = proposal("q", {"b"}, {});
    tab.ink.dispatch(Accept{request, {"job"}, "{}"});
    tab.ink.dispatch(
        Deliver{request, {{id<GroupId>("a"), 2, Recognised{{"r"}, {{{"e"}, {first}}, {{"f"}, {second}}}, {}}}}});
    tab.ink.apply("e", "p");
    tab.ink.dispatch(Receipt{{"p"}, ProposalState::Stale, {}});
    check(tab.reads().contains("The note changed after this ink was read.") && tab.buttons("Convert again").isEmpty(),
          "ink still under review elsewhere cannot be converted again yet");
}

void again(const Setup &setup) {
    Tab tab(setup.engine, setup.workspace);
    const QJsonObject anchor{{"kind", "text"}, {"affinity", "after"}, {"offset", 4}, {"dx", 0}, {"dy", 0}};
    tab.draw("deleted", "deleted", {anchor});
    tab.ink.rebase("s1", "s2", {QJsonObject{{"start", 0}, {"end", 8}, {"length", 0}}}, {});
    tab.answer({{"unread", Unresolved{}}});
    tab.answer({{"unfit", Rejected{"incompatible_operation"}}});
    tab.answer({{"unknown", Rejected{"Too many strokes."}}});
    tab.answer({{"dismissed", rewrite("dismissed")}});
    tab.ink.dismiss("dismissed");
    tab.ink.dispatch(Refuse{tab.convert({"refused"}), {409, "Source changed since capture"}});
    const std::pair<QString, QString> reasons[]{
        {"deleted", "The text under this ink was deleted. Draw it again to convert it."},
        {"refused", "The server refused this ink (Source changed since capture). Tap Convert to send it again."},
        {"unread", "This ink couldn't be read as an edit."},
        {"unfit", "This mark doesn't fit the text it was drawn on."},
        {"unknown", "Too many strokes."},
        {"dismissed", "You rejected the edit for this ink."}};
    const QStringList reads = tab.reads();
    check(reads.mid(0, 3) == QStringList{"Changes, 0", "Convert again", "[06]"}, "ink without an edit is not counted");
    const auto strokes = tab.ink.state().strokes;
    for (const auto &[group, reason] : reasons) {
        const qsizetype at = tab.reads().indexOf(reason);
        const bool offered = at >= 0 && tab.reads().value(at + 1) == "Convert again";
        check(at >= 0 && offered == (group != "deleted" && group != "refused"),
              "ink says why and what is next: " + reason);
        if (!offered) continue;
        const int index = int(tab.reads().mid(3, at - 2).count("Convert again"));
        check(tab.does("Convert again", index, {Retry{id<GroupId>(group), 1}}), "only its own ink reopens: " + reason);
    }
    check(tab.ink.state().strokes == strokes, "converting again keeps every stroke");
}

void changesUnderATap(const Setup &setup) {
    Tab busy(setup.engine, setup.workspace);
    busy.answer({{"a", rewrite("a")}});
    const QPointF pressed = busy.settled("Show on page");
    busy.draw("before", "before");
    busy.send(QEvent::MouseButtonPress, pressed);
    busy.draw("elsewhere", "elsewhere");
    busy.send(QEvent::MouseButtonRelease, pressed);
    check(busy.chosen() == "a", "ink drawn elsewhere neither holds up nor interrupts a tap");

    Tab tab(setup.engine, setup.workspace);
    tab.answer({{"a", edit("e", {proposal("p", {"a", "b"}, {hunk({"Old\n"}, {"New\n"})})})}, {"b", Merged{}}});
    const QPointF row = tab.settled("Show on page");
    tab.send(QEvent::MouseButtonPress, row);
    tab.draw("a", "added");
    tab.send(QEvent::MouseButtonRelease, row);
    tab.settled("Convert again");
    check(tab.ink.state().edits.empty(), "an edit whose ink changed under a tap is gone");
    tab.shows({"Changes, 0", "Convert again", "[01]", "No edit is left for this ink.", "Convert again", "Not converted",
               "[01]", "Tap Convert to send this ink."},
              "the changed ink waits for Convert and the rest can be converted again");
    check(tab.does("Convert again", 0, {Retry{id<GroupId>("b"), 1}}), "the unchanged ink reopens");
}

void longLists(const Setup &setup, int width) {
    const QString at = QString(" at %1 wide").arg(width);
    InkStore blank;
    Tab tab(setup.engine, setup.workspace, width);
    QStringList lines{QString(200, 'x') + "\n"};
    while (lines.size() < 40)
        lines << QString("A line that is wide enough to wrap in the panel, number %1.\n").arg(lines.size());
    std::vector<std::pair<QString, Outcome>> outcomes;
    for (int i = 10; i < 22; ++i) {
        const QString name = QString::number(i);
        outcomes.emplace_back(name, edit(name, {proposal(name, {name}, {hunk(lines, lines)})}));
    }
    tab.answer(outcomes);
    tab.window.grabWindow();
    const QList<QQuickItem *> rows = tab.buttons("Show on page"), texts = tab.visible("QQuickText");
    check(rows.size() == 12 && rows[0]->height() > 900, "twelve edits have rows as tall as their lines" + at);
    check(std::all_of(texts.begin(), texts.end(),
                      [&](const QQuickItem *item) {
                          const QPointF end(item->property("contentWidth").toReal(), 0);
                          return item->mapToItem(tab.panel.get(), end).x() <= width;
                      }),
          "long lines wrap inside the panel" + at);

    QQuickItem *list = tab.visible("QQuickFlickable").value(0);
    const auto scrolled = [&] { return list->property("contentY").toReal(); };
    // Scrolls until the nth row starts halfway down, and returns a point on it.
    const auto bring = [&](int index) {
        QMetaObject::invokeMethod(list, "cancelFlick");
        tab.settled("Show on page", index);
        const QQuickItem *row = tab.buttons("Show on page").value(index);
        const qreal end = list->property("contentHeight").toReal() - list->height();
        list->setProperty("contentY", std::clamp(scrolled() + row->mapToItem(list, QPointF()).y() - 400, 0.0, end));
        tab.window.grabWindow();
        return row->mapToScene({row->width() / 2, 20});
    };
    const QPointF finger = bring(1);
    const qreal start = scrolled();
    tab.send(QEvent::MouseButtonPress, finger);
    for (int moved = 0; moved <= 300; moved += 20)
        tab.send(QEvent::MouseMove, finger - QPointF(0, moved));
    tab.send(QEvent::MouseButtonRelease, finger - QPointF(0, 300));
    check(scrolled() > start + 200 && tab.chosen().isEmpty(), "a drag from a row scrolls and opens nothing" + at);
    for (const int index : {11, 5, 0}) {
        const QPointF row = bring(index);
        const qreal place = scrolled();
        const QString name = QString::number(10 + index);
        tab.tapAt(row);
        check(tab.chosen() == name, "the row of edit " + name + " leads to it" + at);
        tab.ink.apply(name, name);
        tab.window.grabWindow();
        check(scrolled() == place, "deciding it keeps the scroll position" + at);
    }
    Tab other(setup.engine, setup.workspace, width);
    other.answer(outcomes);
    bring(3);
    tab.panel->setProperty("inkStore", QVariant::fromValue(&other.ink));
    tab.window.grabWindow();
    check(scrolled() == 0, "another note's list starts at its top" + at);
    tab.panel->setProperty("inkStore", QVariant::fromValue(&blank));
    tab.shows({"Changes, 0", "No changes on this page."}, "another note without ink has no changes");
}

} // namespace

int main(int argc, char **argv) {
    TestApplication app(argc, argv);
    qInstallMessageHandler(collect);
    InkDesign::install(app);
    InkMarkdown::install();
    const QTemporaryDir directory;
    QString error;
    const auto cache = openInstanceCache(directory.path(), "aa11", &error);
    if (!cache) qFatal() << error;
    QueryClient queries(nullptr, *cache, 1 << 20);
    WorkspaceStore workspace(queries);
    QQmlEngine engine;
    const Setup setup{engine, workspace};
    waiting(setup);
    appliedStrike(setup);
    direct(setup);
    doubleTaps(setup);
    choices(setup);
    withoutAMark(setup);
    duringAStroke(setup);
    noteOrder(setup);
    sharedInk(setup);
    outdated(setup);
    again(setup);
    changesUnderATap(setup);
    longLists(setup, 380);
    longLists(setup, 300);
    return failures ? 1 : 0;
}
