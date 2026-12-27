#include "PageDrawings.h"
#include "SceneView.h"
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

} // namespace

PageDrawing::PageDrawing(QueryClient *client, DrawingStore *saves, const QString &path, QObject *parent)
    : QObject(parent), m_saves(saves), m_path(path),
      m_query(client, path.isEmpty() ? QStringList() : QStringList{"drawing", path}) {
    connect(&m_query, &Query::stateChanged, this, &PageDrawing::read);
    connect(m_saves, &DrawingStore::savesChanged, this, &PageDrawing::read);
    connect(m_saves, &DrawingStore::moved, this, [this](const QHash<QString, QString> &paths) {
        if (!paths.contains(m_path)) return;
        m_path = paths[m_path];
        m_query.setKey({"drawing", m_path});
    });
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

QRectF PageDrawing::extent() const {
    const auto *shown = std::get_if<Shown>(&m_state);
    return shown ? shown->extent : QRectF();
}

void PageDrawing::keepMine() {
    const QVariantMap theirs = m_answer.value("theirs").toMap();
    m_saves->save(m_path, theirs.value("hash", m_save.value("hash")).toString(), m_save.value("scene").toString());
}

void PageDrawing::read() {
    const QVariantMap save = m_saves->saves()[m_path].toMap();
    const QVariantMap before = std::exchange(m_save, save);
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
        if (save != before) emit changed();
        return;
    }
    const auto scene = excalidraw::parseScene(json);
    if (scene) m_state = show(hash, json, *scene);
    else m_state = drawing.isEmpty() ? why : Status::Missing;
    emit changed();
}

PageDrawing::Shown PageDrawing::show(const QString &hash, const QString &json, const excalidraw::Scene &scene) {
    const auto save = [this](const excalidraw::Scene &edited) {
        // First, as save() calls read() before it returns.
        auto &shown = std::get<Shown>(m_state);
        shown.json = excalidraw::toJson(edited);
        m_saves->save(m_path, shown.hash, shown.json);
        return true;
    };
    auto store = std::make_unique<excalidraw::SceneStore>(scene, save, this);
    connect(store.get(), &excalidraw::SceneStore::changed, this, [this] {
        auto &shown = std::get<Shown>(m_state);
        shown.extent = grown(shown.extent, shown.store->scene());
        emit changed();
    });
    // Room for the first stroke of an empty drawing.
    const QRectF room = scene.visible().isEmpty() ? QRectF(0, 0, 400, 200) : QRectF();
    return {hash, json, std::move(store), grown(room, scene)};
}

PageDrawing *PageDrawings::at(const QString &path) {
    for (auto *drawing : findChildren<PageDrawing *>())
        if (drawing->path() == path) return drawing;
    return new PageDrawing(m_client, m_saves, path, this);
}
