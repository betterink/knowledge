#include "SceneStore.h"
#include <QtCore/QDateTime>
#include <QtCore/QRandomGenerator>

namespace excalidraw {
namespace {

Edit writing(const TextTarget &target, const QString &text, const Style &style) {
    if (!target.textId.isEmpty()) return SetText{target.textId, text};
    return AddText{target.box.topLeft(), text, style, target.containerId};
}

} // namespace

SceneAction dateNow(const Edit &edit) {
    return {edit, QDateTime::currentMSecsSinceEpoch(), QRandomGenerator::global()->generate()};
}

void SceneStore::dispatch(const Edit &edit) { settle(reduce(m_unsaved.value_or(m_state), m_date(edit))); }

void SceneStore::write(const TextTarget &target, const QString &text, const Style &style) {
    dispatch(writing(target, text, style));
}

TextDraft SceneStore::draft(const TextTarget &target, const QString &text, const Style &style) const {
    TextDraft draft{reduce(m_state, {writing(target, text, style), 0, 0}).scene, target.box};
    const QString framed = target.textId.isEmpty() ? target.containerId : target.textId;
    for (const Element &element : draft.scene.visible())
        if (framed.isEmpty() ? !m_state.scene.elements.contains(element) : element.id() == framed)
            draft.box |= (element.type() == ElementType::Frame ? nameOf(element) : element).bounds();
    return draft;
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
