#include "InkDesign.h"
#include "InkMarkdown.h"
#include "InkStore.h"
#include "InstanceCache.h"
#include "TestApplication.h"
#include "TestSupport.h"
#include "WorkspaceStore.h"
#include <QtCore/QTemporaryDir>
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

    Tab(QQmlEngine &engine, WorkspaceStore &workspace) {
        QQmlComponent component(&engine);
        component.setData("import KnowledgeApp\nContextPanel { tab: ContextPanel.Tab.Changes }", QUrl());
        panel.reset(qobject_cast<QQuickItem *>(
            component.createWithInitialProperties({{"store", QVariant::fromValue(&workspace)},
                                                   {"path", "Notes/Plan.md"},
                                                   {"blocks", QVariantList()},
                                                   {"inkStore", QVariant::fromValue(&ink)}})));
        if (!panel) qFatal() << component.errors();
        window.resize(380, 900);
        panel->setParentItem(window.contentItem());
        panel->setSize({380, 900});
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
    return failures ? 1 : 0;
}
