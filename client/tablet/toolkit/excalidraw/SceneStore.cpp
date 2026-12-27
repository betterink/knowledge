#include "SceneStore.h"
#include <QtCore/QDateTime>
#include <QtCore/QRandomGenerator>

namespace excalidraw {

SceneAction dateNow(const Edit &edit) {
    return {edit, QDateTime::currentMSecsSinceEpoch(), QRandomGenerator::global()->generate()};
}

void SceneStore::dispatch(const Edit &edit) { settle(reduce(m_unsaved.value_or(m_state), m_date(edit))); }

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
