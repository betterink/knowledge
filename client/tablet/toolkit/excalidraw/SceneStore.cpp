#include "SceneStore.h"
#include "SceneCrop.h"
#include <QtCore/QDateTime>
#include <QtCore/QRandomGenerator>

namespace excalidraw {

SceneAction dateNow(const Edit &edit) {
    return {edit, QDateTime::currentMSecsSinceEpoch(), QRandomGenerator::global()->generate()};
}

void SceneStore::dispatch(const Edit &edit) { settle(reduce(m_unsaved.value_or(m_state), m_date(edit))); }

std::optional<Edit> SceneStore::writing(const TextTarget &target, const QString &text, const Style &style) const {
    if (contains(target.textId)) return SetText{target.textId, text};
    // Deleted elsewhere meanwhile, what the writer typed still counts.
    if (text == target.text) return std::nullopt;
    const QPointF at = target.box.topLeft() + QPointF(anchorOf(style.textAlign) * target.box.width(), 0);
    return AddText{at, text, style, target.containerId};
}

void SceneStore::write(const TextTarget &target, const QString &text, const Style &style) {
    if (const std::optional<Edit> edit = writing(target, text, style)) dispatch(*edit);
}

TextDraft SceneStore::draft(const TextTarget &target, const QString &text, const Style &style) const {
    const std::optional<Edit> edit = writing(target, text, style);
    TextDraft draft{edit ? reduce(m_state, {*edit, 0, 0}).scene : scene(), target.box};
    const bool isAdded = draft.scene.elements.size() > scene().elements.size();
    // A text of its own is added last.
    const QString framed = contains(target.textId)        ? target.textId
                           : contains(target.containerId) ? target.containerId
                           : isAdded                      ? draft.scene.elements.last().id()
                                                          : QString();
    for (const Element &element : draft.scene.visible())
        if (element.id() == framed)
            draft.box |= (element.type() == ElementType::Frame ? nameOf(element) : element).bounds();
    return draft;
}

QSizeF SceneStore::originalSize(const Pictures &pictures) const {
    const std::optional<Element> image = m_state.image();
    return image ? excalidraw::originalSize(*image, pictures) : QSizeF();
}

Library SceneStore::collectSelection(const Library &library) const {
    const SceneAction now = m_date({});
    return collected(library, m_state.copied(), now.epochMs, now.seed);
}

void SceneStore::resave() {
    if (m_unsaved) settle(*m_unsaved);
}

void SceneStore::settle(SceneState next) {
    if (next.scene != m_state.scene && !m_save(next.scene)) {
        m_unsaved = std::move(next);
        emit saveSettled();
        return;
    }
    const bool recovered = m_unsaved.has_value();
    m_unsaved.reset();
    if (!(next == m_state)) {
        m_state = std::move(next);
        emit changed();
    }
    if (recovered) emit saveSettled();
}

} // namespace excalidraw
