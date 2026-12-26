#include "PageDrawings.h"
#include "SceneView.h"

namespace {

using Status = PageDrawing::Status;

Status absent(const Query &query) {
    if (query.fetchStatus() == Query::FetchStatus::Paused) return Status::Failed;
    if (query.status() != Query::Status::Error) return Status::Loading;
    if (query.httpStatus() == 404) return Status::Missing;
    return query.httpStatus() / 100 == 4 ? Status::Refused : Status::Failed;
}

QRectF extentOf(const excalidraw::Scene &scene) {
    constexpr qreal padding = excalidraw::SceneView::padding;
    if (scene.visible().isEmpty()) return {};
    return scene.bounds().adjusted(-padding, -padding, padding, padding);
}

} // namespace

PageDrawing::PageDrawing(QueryClient *client, DrawingStore *saves, const QString &path, QObject *parent)
    : QObject(parent), m_saves(saves), m_path(path),
      m_query(client, path.isEmpty() ? QStringList() : QStringList{"drawing", path}) {
    connect(&m_query, &Query::stateChanged, this, &PageDrawing::read);
    connect(m_saves, &DrawingStore::savesChanged, this, &PageDrawing::read);
    read();
}

PageDrawing::Status PageDrawing::status() const {
    const auto *shown = std::get_if<Shown>(&m_state);
    if (!shown) return std::get<Status>(m_state);
    return shown->extent.isNull() ? Status::Empty : Status::Shown;
}

excalidraw::Scene PageDrawing::scene() const {
    const auto *shown = std::get_if<Shown>(&m_state);
    return shown ? shown->scene : excalidraw::Scene();
}

QRectF PageDrawing::extent() const {
    const auto *shown = std::get_if<Shown>(&m_state);
    return shown ? shown->extent : QRectF();
}

void PageDrawing::read() {
    const QVariantMap save = m_saves->saves()[m_path].toMap();
    const Status why = absent(m_query);
    const QVariantMap drawing = save.contains("scene")   ? save
                                : why == Status::Missing ? QVariantMap()
                                                         : m_query.data().toMap();
    const QString json = drawing["scene"].toString();
    if (const auto *shown = std::get_if<Shown>(&m_state); shown && shown->json == json) return;
    std::variant<Status, Shown> next = drawing.isEmpty() ? why : Status::Missing;
    if (const auto scene = excalidraw::parseScene(json)) next = Shown{json, *scene, extentOf(*scene)};
    m_state = std::move(next);
    emit changed();
}

PageDrawing *PageDrawings::at(const QString &path) {
    PageDrawing *&drawing = m_drawings[path];
    if (!drawing) drawing = new PageDrawing(m_client, m_saves, path, this);
    return drawing;
}
