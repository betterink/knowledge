#include "WorkareaState.h"

WorkareaState::PanelMode WorkareaState::treeMode() const { return mode(Panel::Tree); }

WorkareaState::PanelMode WorkareaState::contextMode() const { return mode(Panel::Context); }

WorkareaState::PanelMode WorkareaState::mode(Panel panel) const {
    if (panel == m_overlay) return PanelMode::Overlay;
    if (panel == m_docked) return PanelMode::Docked;
    return PanelMode::Hidden;
}

WorkareaState::Columns WorkareaState::columns() const {
    const bool docked = treeMode() == PanelMode::Docked || contextMode() == PanelMode::Docked;
    return docked ? Columns::Narrow : m_landscape ? Columns::Landscape : Columns::Portrait;
}

void WorkareaState::setLandscape(bool landscape) {
    if (m_landscape == landscape) return;
    m_landscape = landscape;
    emit changed();
}

void WorkareaState::setTool(Tool tool) {
    if (m_tool == tool) return;
    m_tool = tool;
    emit changed();
}

void WorkareaState::toggleTree() { toggle(Panel::Tree); }

void WorkareaState::toggleContext() { toggle(Panel::Context); }

void WorkareaState::toggle(Panel panel) {
    switch (mode(panel)) {
    case PanelMode::Hidden:
        if (m_docked == Panel::None) m_docked = panel;
        else m_overlay = panel;
        break;
    case PanelMode::Docked:
        m_docked = m_overlay;
        m_overlay = Panel::None;
        break;
    case PanelMode::Overlay: m_overlay = Panel::None; break;
    }
    emit changed();
}

void WorkareaState::closeOverlays() {
    if (scrim()) toggle(m_overlay);
}
