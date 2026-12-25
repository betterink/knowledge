#include "FileInkStates.h"
#include "InkDatabase.h"
#include "TestSupport.h"
#include <QtCore/QCoreApplication>
#include <QtCore/QJsonArray>
#include <QtCore/QJsonObject>
#include <QtCore/QProcess>
#include <QtCore/QTemporaryDir>
#include <csignal>

namespace {

const QString note = "note-id";

template <class T> T id(const char *name) { return T{QUuid::createUuidV5(QUuid(), QString(name))}; }
const GroupId G = id<GroupId>("g"), H = id<GroupId>("h");
const StrokeId A = id<StrokeId>("a"), B = id<StrokeId>("b"), C = id<StrokeId>("c");
const SubmissionId S = id<SubmissionId>("s");

Draw draw(const StrokeId &stroke, const GroupId &group = G) {
    const QJsonObject sample{{"x", 0.1}, {"y", 12.0}, {"pressure", 0.5}, {"elapsedMs", 3}};
    return {
        {stroke, group, "s1", {{"points", QJsonArray{sample}}}, {TextAnchor{4, TextAnchor::Affinity::After, 1, 2}}}};
}

// Two groups drawn, sent, answered and applied.
std::vector<InkAction> sending() {
    const Recognised result{{"r"}, {{{"e"}, {{{"p"}, {A}, {}, {QJsonObject{{"startLine", 2}}}}}}}, {B}};
    return {StartClock{5},
            draw(A),
            draw(B),
            draw(C, H),
            Queue{S, "a.md", "s1", {{G, 2}, {H, 1}}, QByteArray("\0png\xff", 5)},
            Attempt{S},
            Accept{S, {"job"}, "{\"state\":\"RUNNING\"}"},
            Deliver{S, {{G, 2, result}, {H, 1, Rejected{"unsupported_target"}}}},
            Apply{{"e"}, {"p"}},
            Receipt{{"p"}, ProposalState::Applied, {A}}};
}

std::unique_ptr<Database> open(const QString &path, const QString &instance = "aa11") {
    QString error;
    auto db = openInkDatabase(path, instance, &error);
    if (!db) qFatal("%s", qPrintable(error));
    return db;
}

// Saves the first steps, then dies without closing anything.
[[noreturn]] void crashAfter(const QString &path, int steps) {
    const auto db = open(path);
    FileInkStates files(*db);
    const std::vector<InkAction> actions = sending();
    for (int i = 0; i < steps; ++i)
        files.forFile(note)->dispatch(actions[i]);
    std::raise(SIGKILL);
    std::abort();
}

void resumesAfterACrash() {
    const std::vector<InkAction> actions = sending();
    InkState expected, finished;
    for (const InkAction &action : actions)
        finished = reduce(finished, action);
    check(finished.strokes.size() == 2 && finished.edits.empty() && finished.outbox.empty(),
          "the whole send leaves the two strokes no edit covered");
    for (int steps = 1; steps <= int(actions.size()); ++steps) {
        expected = reduce(expected, actions[steps - 1]);
        const QString step = QString("step %1").arg(steps);
        const QTemporaryDir directory;
        QProcess crashing;
        crashing.start(QCoreApplication::applicationFilePath(), {directory.path(), QString::number(steps)});
        check(crashing.waitForFinished() && crashing.exitStatus() == QProcess::CrashExit, step + " crashes");
        const auto db = open(directory.path());
        FileInkStates files(*db);
        const bool waiting = !expected.outbox.empty() || std::holds_alternative<Apply>(actions[steps - 1]);
        check(files.unsettled() == (waiting ? QStringList{note} : QStringList{}), step + " lists work to resume");
        InkStore *store = files.forFile(note);
        check(store->state() == expected, step + " is on disk with every ID, revision, phase, byte and edit");
        // The caller repeats what it had not seen finish.
        for (size_t i = steps - 1; i < actions.size(); ++i)
            store->dispatch(actions[i]);
        check(store->state() == finished, step + " resumes with nothing lost or repeated");
    }
}

void keepsFilesAndInstancesApart() {
    const QTemporaryDir directory;
    {
        const auto db = open(directory.path());
        FileInkStates files(*db);
        QStringList opened;
        QObject::connect(&files, &FileInkStates::opened, [&](const QString &fileId) { opened << fileId; });
        files.forFile(note)->dispatch(draw(A));
        check(files.forFile("other-id")->state() == InkState{}, "another file starts without ink");
        check(files.forFile(note) == files.forFile(note) && opened == QStringList{note, "other-id"},
              "each file has one store, announced once");
        InkStore *unknown = files.forFile("");
        unknown->dispatch(draw(A));
        check(!unknown->writable() && unknown->state() == InkState{} && opened.size() == 2,
              "a file with no ID takes no ink");
        check(db->query("PRAGMA synchronous")->first().first() == 2, "a save reaches the disk before it returns");
    }
    const auto office = open(directory.path(), "bb22"), home = open(directory.path());
    check(FileInkStates(*office).forFile(note)->state() == InkState{}, "another instance has none of this ink");
    check(FileInkStates(*home).forFile(note)->state().strokes.size() == 1, "the first instance keeps its ink");
}

void reportsAFullDisk() {
    const QTemporaryDir directory;
    const auto db = open(directory.path());
    FileInkStates files(*db);
    InkStore *store = files.forFile(note);
    store->dispatch(draw(A));
    int settled = 0;
    QObject::connect(&files, &FileInkStates::savesSettled, [&] { ++settled; });

    db->exec("PRAGMA max_page_count=1");
    Draw large = draw(B);
    large.stroke.capture["points"] = QString(100'000, 'x');
    const InkState before = store->state();
    store->dispatch(large);
    check(store->state() == before && !store->writable() && files.unsaved() && settled == 1,
          "a full disk refuses the stroke, stops the pen and says so");
    check(files.forFile("other-id")->writable(), "other files keep their pen until they fail too");
    files.resave();
    check(files.unsaved() && settled == 2, "saving again on a full disk fails again");

    db->exec("PRAGMA max_page_count=1000000");
    files.resave();
    check(store->state().strokes.size() == 2 && store->writable() && !files.unsaved(),
          "once there is room the refused stroke is saved");
    check(FileInkStates(*open(directory.path())).forFile(note)->state() == store->state(), "and is on disk");
}

void leavesUnreadableInkAlone() {
    for (const QByteArray &damage : {QByteArray::fromHex("820280"), QByteArray("junk")}) {
        const QTemporaryDir directory;
        const auto db = open(directory.path());
        FileInkStates(*db).forFile(note)->dispatch(draw(A));
        db->exec("UPDATE ink SET value = ? WHERE key LIKE 'group/%'", {damage});
        const auto rows = [&] { return *db->query("SELECT * FROM ink ORDER BY position"); };
        const auto before = rows();
        FileInkStates files(*db);
        QStringList unreadable;
        QObject::connect(&files, &FileInkStates::unreadable, [&](const QString &fileId) { unreadable << fileId; });
        InkStore *store = files.forFile(note);
        store->dispatch(draw(B));
        store->dispatch(StartClock{5});
        check(unreadable == QStringList{note} && !store->writable() && store->state() == InkState{},
              "newer or damaged ink is reported and takes no pen");
        check(rows() == before, "newer or damaged ink is never overwritten");
    }
}

} // namespace

int main(int argc, char **argv) {
    QCoreApplication app(argc, argv);
    if (argc == 3) crashAfter(app.arguments().at(1), app.arguments().at(2).toInt());
    resumesAfterACrash();
    keepsFilesAndInstancesApart();
    reportsAFullDisk();
    leavesUnreadableInkAlone();
    return failures ? 1 : 0;
}
