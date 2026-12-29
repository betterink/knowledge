#include "PageDrawings.h"
#include "SceneView.h"
#include "VaultMedia.h"
#include <algorithm>
#include <utility>

namespace {

using Status = PageDrawing::Status;

Status absent(const Query &query) {
    if (query.fetchStatus() == Query::FetchStatus::Paused) return Status::Failed;
    if (query.status() != Query::Status::Error) return Status::Loading;
    if (query.httpStatus() == 404) return Status::Missing;
    return query.httpStatus() / 100 == 4 ? Status::Refused : Status::Failed;
}

// Grows only when the scene leaves it.
QRectF grown(const QRectF &extent, const excalidraw::Scene &scene) {
    constexpr qreal padding = excalidraw::SceneView::padding;
    const QRectF bounds = scene.bounds();
    if (scene.visible().isEmpty() || extent.contains(bounds)) return extent;
    return extent | bounds.adjusted(-padding, -padding, padding, padding);
}

// An empty scene gets room for its first stroke.
QRectF fitted(const excalidraw::Scene &scene) {
    return grown(scene.visible().isEmpty() ? QRectF(0, 0, 400, 200) : QRectF(), scene);
}

// Core refuses a save that lists any other.
bool isFileId(const QString &id) {
    return std::all_of(id.begin(), id.end(),
                       [](QChar each) { return each == '_' || (each.unicode() < 128 && each.isLetterOrNumber()); });
}

} // namespace

PageDrawing::PageDrawing(QueryClient *client, DrawingStore *saves, const WorkspaceStore *workspace, const QString &path,
                         QObject *parent)
    : QObject(parent), m_saves(saves), m_workspace(workspace), m_path(path),
      m_query(client, path.isEmpty() ? QStringList() : QStringList{"drawing", path}) {
    connect(&m_query, &Query::stateChanged, this, &PageDrawing::read);
    connect(m_saves, &DrawingStore::savesChanged, this, &PageDrawing::read);
    connect(m_saves, &DrawingStore::moved, this, [this](const QHash<QString, QString> &paths) {
        if (!paths.contains(m_path)) return;
        m_path = paths[m_path];
        m_query.setKey({"drawing", m_path});
    });
    connect(m_workspace, &WorkspaceStore::changed, this, &PageDrawing::changed);
    read();
}

PageDrawing::Status PageDrawing::status() const {
    const auto *shown = std::get_if<Shown>(&m_state);
    if (!shown) return std::get<Status>(m_state);
    return scene().visible().isEmpty() ? Status::Empty : Status::Shown;
}

excalidraw::SceneStore *PageDrawing::store() const {
    const auto *shown = std::get_if<Shown>(&m_state);
    return shown ? shown->store.get() : nullptr;
}

excalidraw::Scene PageDrawing::scene() const { return store() ? store()->scene() : excalidraw::Scene(); }

QVariantMap PageDrawing::images() const {
    QVariantMap images;
    const auto *shown = std::get_if<Shown>(&m_state);
    const QVariantMap paths = shown ? shown->images : QVariantMap();
    for (const auto &[fileId, path] : paths.asKeyValueRange())
        if (const QVariant picture = m_workspace->file(path.toString()).value("picture"); picture.isValid())
            images.insert(fileId, picture);
    for (const auto &[fileId, page] : m_pdfPages.asKeyValueRange())
        if (const QVariantMap pdf = m_workspace->file(page.toMap()["path"].toString()); !pdf.isEmpty())
            images.insert(fileId, VaultMedia::urlOf(pdf, page.toMap()["query"].toString()));
    return images;
}

QVariantMap PageDrawing::files() const {
    const auto *shown = std::get_if<Shown>(&m_state);
    return shown ? shown->images : QVariantMap();
}

QString PageDrawing::pathOf(const excalidraw::Element &image) const {
    if (m_olderImages.contains(image.fileId())) return m_olderImages[image.fileId()].toString();
    // One from the library names its own.
    const QString path = excalidraw::vaultPath(image);
    const QVariantList files = path.isEmpty() || !isFileId(image.fileId()) ? QVariantList() : m_workspace->images();
    const bool isLinkable =
        std::any_of(files.begin(), files.end(), [&](const QVariant &file) { return file.toMap()["path"] == path; });
    return isLinkable ? path : QString();
}

QRectF PageDrawing::extent() const {
    const auto *shown = std::get_if<Shown>(&m_state);
    return shown ? shown->extent : QRectF();
}

void PageDrawing::keepMine() {
    const QVariantMap theirs = m_answer.value("theirs").toMap();
    // Core drops those of theirs that mine does not show.
    QVariantMap images = theirs.value("images").toMap();
    images.insert(m_save.value("images").toMap());
    m_saves->save(m_path, theirs.value("hash", m_save.value("hash")).toString(), m_save.value("scene").toString(),
                  images);
}

void PageDrawing::read() {
    const QVariantMap save = m_saves->saves()[m_path].toMap();
    const QVariantMap before = std::exchange(m_save, save);
    const QVariantMap pdfPages = std::exchange(m_pdfPages, m_query.data().toMap()["pdfPages"].toMap());
    const auto state = save["state"].value<DrawingStore::State>();
    if (state != DrawingStore::State::Saving) m_answer = save;
    const bool discarded = save.isEmpty() && !before.isEmpty();
    const Status why = absent(m_query);
    const bool unfetched = save.contains("scene");
    const QVariantMap drawing = unfetched ? save : why == Status::Missing ? QVariantMap() : m_query.data().toMap();
    const QString hash = drawing["hash"].toString();
    const QString json = drawing["scene"].toString();
    auto *shown = std::get_if<Shown>(&m_state);
    // Core saves the same scene as different text.
    const bool ours =
        shown && !drawing.isEmpty() && !discarded
        && (json == shown->json || (unfetched ? state == DrawingStore::State::Saved : hash == shown->hash));
    if (ours) {
        shown->hash = hash;
        shown->json = json;
        const QVariantMap known = shown->images;
        shown->images.insert(drawing["images"].toMap());
        if (save != before || shown->images != known || m_pdfPages != pdfPages) emit changed();
        return;
    }
    const auto scene = excalidraw::parseScene(json);
    if (shown && !scene) emit lost();
    if (shown) m_olderImages.insert(shown->images);
    std::variant<Status, Shown> next = drawing.isEmpty() ? why : Status::Missing;
    if (scene) next = show(drawing, *scene);
    // Outlives changed(), when its users let go of the old store.
    const auto old = std::exchange(m_state, std::move(next));
    emit changed();
}

PageDrawing::Shown PageDrawing::show(const QVariantMap &drawing, const excalidraw::Scene &scene) {
    const auto save = [this](const excalidraw::Scene &edited) {
        // First, as save() calls read() before it returns.
        auto &shown = std::get<Shown>(m_state);
        for (const excalidraw::Element &element : edited.visible())
            if (const QString id = element.fileId(); !id.isEmpty() && !shown.images.contains(id))
                if (const QString path = pathOf(element); !path.isEmpty()) shown.images[id] = path;
        shown.json = excalidraw::toJson(edited);
        m_saves->save(m_path, shown.hash, shown.json, shown.images);
        return true;
    };
    auto store = std::make_unique<excalidraw::SceneStore>(scene, save, this);
    connect(store.get(), &excalidraw::SceneStore::changed, this, [this] {
        auto &shown = std::get<Shown>(m_state);
        shown.extent = grown(shown.extent, shown.store->scene());
        emit changed();
    });
    return {drawing["hash"].toString(), drawing["scene"].toString(), drawing["images"].toMap(), std::move(store),
            fitted(scene)};
}

void PageDrawing::addImage(const QVariantMap &file, const QPointF &center, const QSizeF &size, int opacity) {
    auto &shown = std::get<Shown>(m_state);
    const QString path = file["path"].toString();
    // The images of one file share its file ID.
    const QString fileId = shown.images.key(path, file["id"].toString().remove('-'));
    shown.images[fileId] = path;
    shown.store->addImage(fileId, center, size, opacity);
}

void PageDrawing::refit() {
    auto *shown = std::get_if<Shown>(&m_state);
    if (!shown) return;
    shown->extent = fitted(shown->store->scene());
    emit changed();
}

PageDrawing *PageDrawings::at(const QString &path) {
    for (auto *drawing : findChildren<PageDrawing *>())
        if (drawing->path() == path) return drawing;
    return new PageDrawing(m_client, m_saves, m_workspace, path, this);
}

void PageDrawings::refit(PageDrawing *drawing) {
    drawing->refit();
    for (QVariant &each : m_views) {
        const QVariantMap view = each.toMap();
        if (view["held"].value<PageDrawing *>() != drawing) continue;
        each = view["fill"].toBool() ? QVariantMap{{"fill", true}} : QVariantMap();
    }
    emit viewsChanged();
}
