#pragma once
#include "PenStroke.h"
#include <QtCore/QObject>
#include <QtQml/qqmlregistration.h>

// Open panels, tool, pen and eraser of the page workarea.
class WorkareaState : public QObject {
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(bool landscape READ landscape WRITE setLandscape NOTIFY changed)
    Q_PROPERTY(bool treeOpen READ treeOpen NOTIFY changed)
    Q_PROPERTY(bool contextOpen READ contextOpen NOTIFY changed)
    Q_PROPERTY(Tool tool READ tool WRITE setTool NOTIFY changed)
    Q_PROPERTY(InkPen::Style pen MEMBER m_pen NOTIFY changed)
    Q_PROPERTY(InkPen::EraserStyle eraser MEMBER m_eraser NOTIFY changed)
    Q_PROPERTY(PanelMode treeMode READ treeMode NOTIFY changed)
    Q_PROPERTY(PanelMode contextMode READ contextMode NOTIFY changed)
    // A panel lies over the page.
    Q_PROPERTY(bool scrim READ scrim NOTIFY changed)
    Q_PROPERTY(Columns columns READ columns NOTIFY changed)
public:
    enum class PanelMode { Hidden, Docked, Overlay };
    Q_ENUM(PanelMode)
    enum class Tool { Pointer, Pen, Select, Eraser };
    Q_ENUM(Tool)
    // Tokens.columns sets; Narrow sits beside a docked panel.
    enum class Columns { Portrait, Landscape, Narrow };
    Q_ENUM(Columns)
    explicit WorkareaState(QObject *parent = nullptr) : QObject(parent) {}
    bool landscape() const { return m_landscape; }
    void setLandscape(bool landscape);
    bool treeOpen() const { return treeMode() != PanelMode::Hidden; }
    bool contextOpen() const { return contextMode() != PanelMode::Hidden; }
    Tool tool() const { return m_tool; }
    void setTool(Tool tool);
    PanelMode treeMode() const;
    PanelMode contextMode() const;
    bool scrim() const { return m_overlay != Panel::None; }
    Columns columns() const;
    Q_INVOKABLE void toggleTree();
    Q_INVOKABLE void toggleContext();
    Q_INVOKABLE void closeOverlays();
signals:
    void changed();
    // The shown page erases its ink.
    void eraseAllRequested();
private:
    enum class Panel { None, Tree, Context };
    PanelMode mode(Panel panel) const;
    void toggle(Panel panel);
    Panel m_docked = Panel::Tree;
    Panel m_overlay = Panel::None;
    bool m_landscape = false;
    Tool m_tool = Tool::Pointer;
    InkPen::Style m_pen;
    InkPen::EraserStyle m_eraser{InkPen::Eraser::Rubber, 1};
};
