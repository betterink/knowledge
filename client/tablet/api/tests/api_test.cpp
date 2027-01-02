#include "ApiModels.h"
#include <QtCore/QDebug>
#include <QtCore/QFile>
#include <QtCore/QJsonDocument>
#include <QtCore/QMap>

using namespace api;

static QByteArray fixture(const char *name) {
    QFile file(QString(FIXTURES) + "/" + name);
    return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
}

template <class... Visitors> struct Overloaded : Visitors... {
    using Visitors::operator()...;
};
template <class... Visitors> Overloaded(Visitors...) -> Overloaded<Visitors...>;

// Counts each subtype the parser selected, by its "kind" name.
static void count(const Folder &folder, QMap<QString, int> &kinds) {
    for (const Node &node : folder.children)
        std::visit(Overloaded{
                       [&](const Folder &child) {
                           ++kinds["folder"];
                           count(child, kinds);
                       },
                       [&](const Page &) { ++kinds["page"]; },
                       [&](const Diagram &) { ++kinds["diagram"]; },
                       [&](const Base &) { ++kinds["base"]; },
                       [&](const Attachment &) { ++kinds["attachment"]; },
                   },
                   node);
}

static const Page *page(const Folder &folder, const QString &path) {
    for (const Node &node : folder.children) {
        if (const auto *found = std::get_if<Page>(&node); found && found->path == path) return found;
        if (const auto *child = std::get_if<Folder>(&node))
            if (const Page *found = page(*child, path)) return found;
    }
    return nullptr;
}

static QString failure(const QByteArray &json) {
    QString error;
    return parse<Workspace>(json, &error) ? QString("parsed") : error;
}

namespace {
int checkMergeContracts() {
    const auto receipt = parse<ApplicationReceipt>(
        R"({"applicationId":"r","proposals":[{"proposalId":"p1","state":"applied","retiredStrokeIds":["s"]},)"
        R"({"proposalId":"p2","state":"conflict","retiredStrokeIds":[],"conflictId":"c"}],"resultingSourceHash":"b"})");
    if (!receipt || receipt->resultingSourceHash != "b" || receipt->proposals.size() != 2
        || receipt->proposals[0].retiredStrokeIds != std::vector<QString>{"s"}
        || receipt->proposals[1].state != ProposalState::conflict || receipt->proposals[1].conflictId != "c")
        return 11;
    const auto legacy = parse<ApplicationReceipt>(
        R"({"applicationId":"r","proposals":[{"proposalId":"p","state":"pending","retiredStrokeIds":[]}]})");
    if (!legacy || legacy->resultingSourceHash || legacy->proposals.size() != 1 || legacy->proposals[0].conflictId)
        return 12;
    const auto changes = parse<NoteChanges>(
        R"({"sourceHash":"b","transformations":[{"fromSourceHash":"a","toSourceHash":"b",)"
        R"("splices":[{"start":1,"end":1,"length":1}],"appliedProposalIds":["p"]}],"unavailableHashes":[],"openConflictIds":["c"]})");
    if (!changes || changes->transformations.size() != 1 || changes->transformations[0].splices.size() != 1
        || changes->transformations[0].splices[0].length != 1)
        return 13;
    const auto resolution = encode(ConflictResolution{"r", "b", ResolutionChoice::edit, QString("combined")});
    if (QJsonDocument::fromJson(resolution)
        != QJsonDocument::fromJson(
            R"({"requestId":"r","reviewedHash":"b","choice":"edit","editedReplacement":"combined"})"))
        return 15;
    const auto conflict = parse<MergeConflict>(
        R"({"id":"c","notePath":"Task.md","currentHash":"b","baseExcerpt":"base","currentExcerpt":"desk","proposedExcerpt":"pen"})");
    if (!conflict || conflict->currentExcerpt != "desk" || conflict->proposedExcerpt != "pen") return 16;
    if (QJsonDocument::fromJson(encode(ApplyRequest{"r", "Task.md", {"p1", "p2"}}))
        != QJsonDocument::fromJson(R"({"requestId":"r","notePath":"Task.md","proposalIds":["p1","p2"]})"))
        return 30;
    return 0;
}

int checkDrawingContracts() {
    const auto cached = parse<DrawingScene>(R"({"path":"D.excalidraw.md","hash":"h","scene":"{}"})");
    if (!cached || !cached->images.empty() || !cached->entries.empty() || !cached->pdfPages.empty()) return 17;
    const auto drawing = parse<DrawingScene>(
        R"({"path":"D.excalidraw.md","hash":"h","scene":"{}","images":{"a1":"A/b.png"},"entries":{"e1":"$$x$$"}})");
    if (!drawing || drawing->images != std::map<QString, QString>{{"a1", "A/b.png"}}) return 18;
    if (drawing->entries != std::map<QString, QString>{{"e1", "$$x$$"}}) return 26;
    if (QJsonDocument::fromJson(encode(DrawingSave{"r", "h", "{}", drawing->images, drawing->entries}))
        != QJsonDocument::fromJson(
            R"({"requestId":"r","baseHash":"h","scene":"{}","images":{"a1":"A/b.png"},"entries":{"e1":"$$x$$"}})"))
        return 19;
    const auto pages = parse<DrawingScene>(R"({"path":"D.excalidraw.md","hash":"h","scene":"{}","pdfPages":{)"
                                           R"("p1":{"path":"A/b.pdf","page":2},)"
                                           R"("p2":{"path":"A/b.pdf","page":3,"rect":[1,2,30,40]}}})");
    if (!pages || pages->pdfPages.size() != 2) return 27;
    const PdfPage &whole = pages->pdfPages.at("p1"), &part = pages->pdfPages.at("p2");
    if (whole.path != "A/b.pdf" || whole.page != 2 || !whole.rect.empty()) return 28;
    return part.page == 3 && part.rect == std::vector<int>{1, 2, 30, 40} ? 0 : 29;
}

int checkLibraryContracts() {
    const auto library = parse<LibraryFile>(R"({"path":"L.excalidrawlib","hash":"h","library":"{}"})");
    if (!library || library->path != "L.excalidrawlib" || library->hash != "h" || library->library != "{}") return 20;
    if (QJsonDocument::fromJson(encode(LibrarySave{"h", "{}"}))
        != QJsonDocument::fromJson(R"({"baseHash":"h","library":"{}"})"))
        return 21;
    if (encode(LibrarySave{std::nullopt, "{}"}) != R"({"baseHash":null,"library":"{}"})") return 25;
    const auto workspace = parse<Workspace>(
        R"({"name":"V","root":{"path":"","name":"V","format":"FOLDER","children":[{"kind":"attachment",)"
        R"("path":"L.excalidrawlib","name":"L","parent":"","format":"EXCALIDRAW_LIBRARY","metadata":{"kind":"plain"},)"
        R"("version":{"id":"i","hash":"h","size":2,"modified":1}}]}})");
    if (!workspace || std::get<Attachment>(workspace->root.children[0]).format != FileFormat::EXCALIDRAW_LIBRARY)
        return 22;
    return 0;
}

int checkDrawingCreation() {
    const QByteArray creates = encode(DrawingSave{"r", std::nullopt, "{}"});
    if (creates != R"({"baseHash":null,"entries":{},"images":{},"requestId":"r","scene":"{}"})") return 23;
    const auto create = parse<DrawingSave>(creates), replace = parse<DrawingSave>(encode(DrawingSave{"r", "h", "{}"}));
    return create && !create->baseHash && replace && replace->baseHash == "h" ? 0 : 24;
}
} // namespace

int main() {
    QString error;
    const auto workspace = parse<Workspace>(fixture("workspace.json"), &error);
    if (!workspace) {
        qWarning() << error;
        return 1;
    }
    QMap<QString, int> kinds;
    count(workspace->root, kinds);
    const QMap<QString, int> expected{{"attachment", 1}, {"base", 1}, {"diagram", 1}, {"folder", 4}, {"page", 5}};
    if (kinds != expected) {
        qWarning() << kinds;
        return 2;
    }

    const Page *home = page(workspace->root, "Home.md");
    if (!home || home->title != "Home Page" || home->format != FileFormat::MARKDOWN || home->parent != QString())
        return 3;
    const Page *projects = page(workspace->root, "Projects/Projects.md");
    if (!projects || projects->links.size() != 4) return 4;
    const Link &image = projects->links[2];
    if (image.kind != LinkKind::EMBED || image.alias != QString("300") || image.subpath || image.start >= image.end)
        return 5;

    const auto index = parse<VaultIndex>(fixture("manifest.json"), &error);
    if (!index || index->folders.size() != 4 || index->files.size() != 8
        || index->files.at("A/Same.md").hash != "ca978112ca1bbdcafac231b39a23dc4da786eff8147c4e72b9807785afee48bb"
        || index->files.at("A/Same.md").size != 1) {
        qWarning() << error;
        return 6;
    }

    // Invalid input names the exact location and never yields a value.
    const QByteArray root =
        R"({"name":"v","root":{"path":"","name":"v","parent":null,"folderNote":null,"format":"FOLDER","children":[%1]}})";
    const auto with = [&](const char *child) { return QString::fromUtf8(root).arg(child).toUtf8(); };
    const QList<QPair<QByteArray, QString>> cases{
        {with(R"({"kind":"shelf"})"), R"(root.children[0].kind: unknown value "shelf")"},
        {with(R"({"path":"x"})"), "root.children[0].kind: expected string"},
        {with(R"({"kind":"base","path":"x","name":"x","parent":null,"format":"BASE"})"),
         "root.children[0].version: missing"},
        {with(R"({"kind":"base","path":1})"), "root.children[0].path: expected string"},
        {with(
             R"({"kind":"base","path":"x","name":"x","parent":null,"format":"WAV","version":{"id":"i","hash":"h","size":1,"modified":2}})"),
         R"(root.children[0].format: unknown value "WAV")"},
        {with(
             R"({"kind":"base","path":"x","name":"x","parent":null,"format":"BASE","version":{"id":"i","hash":"h","size":1.5,"modified":2}})"),
         "root.children[0].version.size: expected integer"},
        {"{", "$: unterminated object"},
    };
    for (const auto &[json, message] : cases)
        if (failure(json) != message) {
            qWarning() << "expected" << message << "got" << failure(json);
            return 7;
        }
    if (failure(with(
            R"({"kind":"base","path":"x","name":"x","parent":null,"format":"BASE","version":{"id":"i","hash":"h","size":1,"modified":2}})"))
        != "parsed")
        return 8;
    const QByteArray conversion = fixture("conversion.json");
    const auto request = parse<ConversionRequest>(conversion, &error);
    if (!request || QJsonDocument::fromJson(encode(*request)) != QJsonDocument::fromJson(conversion)) {
        qWarning() << "Conversion request round trip failed" << error;
        return 9;
    }
    const auto media = parse<Workspace>(with(
        R"({"kind":"attachment","path":"a.gif","name":"a","parent":"","format":"IMAGE_GIF","version":{"id":"i","hash":"h","size":1,"modified":2},"metadata":{"kind":"animation","width":20,"height":10,"frames":3}})"));
    const auto *gif = media ? std::get_if<Attachment>(&media->root.children[0]) : nullptr;
    const auto *animation = gif ? std::get_if<Animation>(&gif->metadata) : nullptr;
    if (!animation || animation->width != 20 || animation->height != 10 || animation->frames != 3) return 10;
    if (const int failureCode = checkMergeContracts()) return failureCode;
    if (const int failureCode = checkDrawingContracts()) return failureCode;
    if (const int failureCode = checkLibraryContracts()) return failureCode;
    if (const int failureCode = checkDrawingCreation()) return failureCode;
    qInfo() << "PASS: every node kind selected by kind, links, enums, manifest map, located errors";
    return 0;
}
