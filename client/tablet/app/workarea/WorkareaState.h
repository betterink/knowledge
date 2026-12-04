#pragma once
#include <QtCore/QObject>
#include <QtQml/qqmlregistration.h>

// Open panels and tool of the page workarea.
class WorkareaState : public QObject {
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(bool landscape READ landscape WRITE setLandscape NOTIFY changed)
    Q_PROPERTY(bool treeOpen READ treeOpen NOTIFY changed)
    Q_PROPERTY(bool contextOpen READ contextOpen NOTIFY changed)
    Q_PROPERTY(Tool tool READ tool WRITE setTool NOTIFY changed)
    Q_PROPERTY(PanelMode treeMode READ treeMode NOTIFY changed)
    Q_PROPERTY(PanelMode contextMode READ contextMode NOTIFY changed)
    // A panel lies over the page.
    Q_PROPERTY(bool scrim READ scrim NOTIFY changed)
    Q_PROPERTY(Columns columns READ columns NOTIFY changed)
public:
    enum class PanelMode { Hidden, Docked, Overlay };
    Q_ENUM(PanelMode)
    enum class Tool { Pen, Select };
    Q_ENUM(Tool)
    // Tokens.columns sets; Narrow sits beside a docked panel.
    enum class Columns { Portrait, Landscape, Narrow };
    Q_ENUM(Columns)
    explicit WorkareaState(QObject *parent = nullptr) : QObject(parent) {}
    bool landscape() const { return m_landscape; }
    void setLandscape(bool landscape);
    bool treeOpen() const { return m_treeOpen; }
    bool contextOpen() const { return m_contextOpen; }
    Tool tool() const { return m_tool; }
    void setTool(Tool tool);
    PanelMode treeMode() const;
    PanelMode contextMode() const;
    bool scrim() const { return treeMode() == PanelMode::Overlay || contextMode() == PanelMode::Overlay; }
    Columns columns() const;
    Q_INVOKABLE void toggleTree();
    Q_INVOKABLE void toggleContext();
    Q_INVOKABLE void closeOverlays();
    // Closes the tree when it lies over the page.
    Q_INVOKABLE void fileChosen();
signals:
    void changed();
private:
    void setOpen(bool tree, bool context);
    bool m_landscape = false;
    bool m_treeOpen = false;
    bool m_contextOpen = false;
    // The later-opened panel lies over the earlier.
    bool m_contextLast = false;
    Tool m_tool = Tool::Pen;
};
