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
        component.setData("import KnowledgeApp\nContextPanel { tab: ContextPanel.Tab.Changes }", QUrl());
        panel.reset(qobject_cast<QQuickItem *>(
            component.createWithInitialProperties({{"store", QVariant::fromValue(&workspace)},
                                                   {"path", "Notes/Plan.md"},
                                                   {"blocks", QVariantList()},
                                                   {"inkStore", QVariant::fromValue(&ink)}})));
        if (!panel) qFatal() << component.errors();
        window.resize(width, 900);
        panel->setParentItem(window.contentItem());
        panel->setSize({qreal(width), 900});
        window.show();
    }

    void draw(const QString &group, const QString &stroke) {
        ink.draw({{"id", text(id<StrokeId>(stroke).uuid)}, {"sourceHash", "s1"}}, text(id<GroupId>(group).uuid));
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
        QStringList texts{visible("QQuickAbstractButton").value(4)->property("text").toString()};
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

void direct(const Setup &setup) {
    Tab tab(setup.engine, setup.workspace);
    tab.answer(
        {{"a", edit("e", {proposal("p", {"a"},
                                   {hunk({"Call Ana\n", "on Monday\n"}, {"Call Ana\n"}), hunk({}, {"Buy milk"})})})}});
    tab.shows({"Changes, 1", "To review", "[01]", "Call Ana\non Monday", "Call Ana", "Buy milk", "Accept", "Reject"},
              "a direct edit shows every hunk's lines and both decisions");
    const auto struck = [&](const QString &line) {
        for (const QQuickItem *item : tab.visible("QQuickText"))
            if (item->property("text") == line) return item->property("font").value<QFont>().strikeOut();
        return false;
    };
    check(struck("Call Ana\non Monday") && !struck("Call Ana"), "only removed lines are struck through");
    check(tab.does("Accept", 0, {Apply{{"e"}, {"p"}}}), "Accept applies the edit's proposal");
    tab.shows({"Changes, 0", "To review", "[00]", "Call Ana\non Monday", "Call Ana", "Buy milk", "Applying…"},
              "an applying edit keeps its preview and takes no decision");
    tab.ink.dispatch(Receipt{{"p"}, ProposalState::Pending, {}});
    check(tab.does("Reject", 0, {Dismiss{{"e"}}}) && tab.ink.state().strokes.size() == 1,
          "an edit core did not apply opens again, and Reject dismisses it and keeps its ink");
}

void doubleTaps(const Setup &setup) {
    for (const QString decision : {"Accept", "Reject"}) {
        Tab tab(setup.engine, setup.workspace);
        tab.answer({{"a", rewrite("a")}, {"b", rewrite("b")}});
        const QPointF first = tab.settled(decision);
        tab.tapAt(first);
        const InkState once = tab.ink.state();
        tab.tapAt(first);
        check(tab.ink.state() == once, "a double tap on " + decision + " decides once");
        if (decision == "Accept") tab.ink.dispatch(Receipt{{"a"}, ProposalState::Applied, {id<StrokeId>("a")}});
        const InkState moved = tab.ink.state();
        tab.window.grabWindow();
        tab.tapAt(first);
        check(tab.ink.state() == moved && tab.reads().contains("b after") && !tab.reads().contains("a after"),
              "a late second tap spares the edit that moved under it");
        check(tab.settled(decision) == first, "the next edit takes the decided one's place");
        tab.tapAt(first);
        check(!(tab.ink.state() == moved), "the next edit can then be decided");
    }
}

void choices(const Setup &setup) {
    const QJsonArray tuesday{hunk({"Meet Mon\n"}, {"Meet Tue\n"})}, friday{hunk({"Meet Mon\n"}, {"Meet Fri\n"})};
    const Recognised choice = edit("e", {proposal("p", {"a"}, tuesday, "Tue"), proposal("q", {"a"}, friday, "Fri")});
    Tab tab(setup.engine, setup.workspace);
    tab.answer({{"a", choice}});
    tab.shows({"Changes, 1", "To review", "[01]", "Which edit did you mean?", "Tue", "Meet Mon", "Meet Tue", "Accept",
               "Fri", "Meet Mon", "Meet Fri", "Accept", "None of these"},
              "an edit with choices counts once and shows each label with its preview");
    check(tab.does("Accept", 1, {Apply{{"e"}, {"q"}}}), "accepting a choice applies only that proposal");
    tab.shows({"Changes, 0", "To review", "[00]", "Fri", "Meet Mon", "Meet Fri", "Applying…"},
              "the chosen reading alone stays while it applies");
    Tab declined(setup.engine, setup.workspace);
    declined.answer({{"a", choice}});
    check(declined.does("None of these", 0, {Dismiss{{"e"}}}), "declining every choice dismisses the edit");
}

void noteOrder(const Setup &setup) {
    Tab tab(setup.engine, setup.workspace);
    std::vector<std::pair<QString, Outcome>> outcomes;
    for (const auto &[name, line] : {std::pair("a", 9), std::pair("b", 2), std::pair("c", 10), std::pair("d", 2)})
        outcomes.emplace_back(name, edit(name, {proposal(name, {name}, {hunk({}, {name}, line)})}));
    tab.answer(outcomes);
    const auto order = [&] { return tab.reads().filter(QRegularExpression("^[abcd]$")).join(' '); };
    check(order() == "b d a c", "edits are listed in note order, not by ID: " + order());
    check(tab.does("Accept", 2, {Apply{{"a"}, {"a"}}}) && order() == "b d a c", "an applying edit keeps its place");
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
    tab.shows({"Changes, 1", "To review", "[01]", "Two", "Accept", "Reject"},
              "applying one leaves the other to decide");
    check(tab.does("Accept", 0, {Apply{{"f"}, {"q"}}}), "the edit that is left can be accepted");
}

void changesUnderATap(const Setup &setup) {
    Tab busy(setup.engine, setup.workspace);
    busy.answer({{"a", rewrite("a")}});
    const QPointF pressed = busy.settled("Accept");
    busy.draw("before", "before");
    busy.send(QEvent::MouseButtonPress, pressed);
    busy.draw("elsewhere", "elsewhere");
    const InkState accepted = reduce(busy.ink.state(), Apply{{"a"}, {"a"}});
    busy.send(QEvent::MouseButtonRelease, pressed);
    check(busy.ink.state() == accepted, "ink drawn elsewhere neither holds up nor interrupts a tap");

    Tab tab(setup.engine, setup.workspace);
    tab.answer({{"a", edit("e", {proposal("p", {"a", "b"}, {hunk({"Old\n"}, {"New\n"})})})}, {"b", Merged{}}});
    const QPointF accept = tab.settled("Accept");
    tab.send(QEvent::MouseButtonPress, accept);
    tab.draw("a", "added");
    const InkState changed = tab.ink.state();
    tab.send(QEvent::MouseButtonRelease, accept);
    check(tab.ink.state() == changed && changed.edits.empty(), "an edit whose ink changed under a tap is not applied");
    tab.shows({"Changes, 0", "Not converted", "[01]", "Tap Convert to send this ink."},
              "the edit is gone and its changed ink waits for Convert");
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
    const QList<QQuickItem *> accepts = tab.buttons("Accept"), texts = tab.visible("QQuickText");
    check(accepts.size() == 12 && accepts[0]->width() >= 40 && accepts[0]->height() >= 40,
          "twelve edits keep full-size buttons" + at);
    check(std::all_of(texts.begin(), texts.end(),
                      [&](const QQuickItem *item) {
                          const QPointF end(item->property("contentWidth").toReal(), 0);
                          return item->mapToItem(tab.panel.get(), end).x() <= width;
                      }),
          "long lines wrap inside the panel" + at);

    QQuickItem *list = tab.visible("QQuickFlickable").value(0);
    const auto scrolled = [&] { return list->property("contentY").toReal(); };
    // Scrolls until the nth Accept is halfway down.
    const auto bring = [&](int index) {
        QMetaObject::invokeMethod(list, "cancelFlick");
        const qreal y = tab.buttons("Accept").value(index)->mapToItem(list, QPointF()).y();
        const qreal end = list->property("contentHeight").toReal() - list->height();
        list->setProperty("contentY", std::clamp(scrolled() + y - 400, 0.0, end));
    };
    bring(1);
    const InkState before = tab.ink.state();
    const QPointF finger = tab.settled("Accept", 1);
    const qreal start = scrolled();
    tab.send(QEvent::MouseButtonPress, finger);
    for (int moved = 0; moved <= 300; moved += 20)
        tab.send(QEvent::MouseMove, finger - QPointF(0, moved));
    tab.send(QEvent::MouseButtonRelease, finger - QPointF(0, 300));
    check(scrolled() > start + 200 && tab.ink.state() == before, "a drag from Accept scrolls and decides nothing" + at);
    for (const int index : {11, 5, 0}) {
        bring(index);
        const qreal place = scrolled();
        const QString name = QString::number(10 + index);
        check(tab.does("Accept", index, {Apply{{name}, {name}}}), "edit " + name + " is accepted" + at);
        tab.window.grabWindow();
        check(scrolled() == place, "deciding keeps the scroll position" + at);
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
    direct(setup);
    doubleTaps(setup);
    choices(setup);
    noteOrder(setup);
    sharedInk(setup);
    changesUnderATap(setup);
    longLists(setup, 380);
    longLists(setup, 300);
    return failures ? 1 : 0;
}
