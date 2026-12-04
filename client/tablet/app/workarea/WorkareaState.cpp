#include "WorkareaState.h"

WorkareaState::PanelMode WorkareaState::treeMode() const {
    if (!m_treeOpen) return PanelMode::Hidden;
    return m_landscape && !(m_contextOpen && !m_contextLast) ? PanelMode::Docked : PanelMode::Overlay;
}

WorkareaState::PanelMode WorkareaState::contextMode() const {
    if (!m_contextOpen) return PanelMode::Hidden;
    return m_landscape && !(m_treeOpen && m_contextLast) ? PanelMode::Docked : PanelMode::Overlay;
}

WorkareaState::Columns WorkareaState::columns() const {
    if (!m_landscape) return Columns::Portrait;
    const bool docked = treeMode() == PanelMode::Docked || contextMode() == PanelMode::Docked;
    return docked ? Columns::Narrow : Columns::Landscape;
}

void WorkareaState::setLandscape(bool landscape) {
    if (m_landscape == landscape) return;
    m_landscape = landscape;
    // Portrait keeps the context panel; the tree was a trip.
    if (!landscape && m_contextOpen) m_treeOpen = false;
    emit changed();
}

void WorkareaState::setTool(Tool tool) {
    if (m_tool == tool) return;
    m_tool = tool;
    emit changed();
}

// Portrait shows one panel; opening one closes the other.
void WorkareaState::toggleTree() {
    const bool tree = !m_treeOpen;
    setOpen(tree, m_contextOpen && (m_landscape || !tree));
}

void WorkareaState::toggleContext() {
    const bool context = !m_contextOpen;
    setOpen(m_treeOpen && (m_landscape || !context), context);
}

void WorkareaState::closeOverlays() { setOpen(treeMode() == PanelMode::Docked, contextMode() == PanelMode::Docked); }

void WorkareaState::fileChosen() { setOpen(treeMode() == PanelMode::Docked, m_contextOpen); }

void WorkareaState::setOpen(bool tree, bool context) {
    if (m_treeOpen == tree && m_contextOpen == context) return;
    if (tree && !m_treeOpen) m_contextLast = false;
    if (context && !m_contextOpen) m_contextLast = true;
    m_treeOpen = tree;
    m_contextOpen = context;
    emit changed();
}
