#pragma once
#include <QtGui/QPainterPath>
#include <QtQuick/QQuickPaintedItem>

// A drawing tool on a 24-unit grid: its outline, and the part that is solid.
// Painted, because reMarkable's scene graph leaves out Qt Quick Shapes.
class ToolIcon : public QQuickPaintedItem {
    Q_OBJECT
    QML_ELEMENT
    // Absolute M, L, H, V, C and Z commands of SVG path data, separated by spaces.
    Q_PROPERTY(QString outline MEMBER m_outline NOTIFY changed)
    Q_PROPERTY(QString solid MEMBER m_solid NOTIFY changed)
    Q_PROPERTY(QColor color MEMBER m_color NOTIFY changed)
    Q_PROPERTY(qreal weight MEMBER m_weight NOTIFY changed)
public:
    explicit ToolIcon(QQuickItem *parent = nullptr);
    void paint(QPainter *painter) override;
signals:
    void changed();
private:
    QString m_outline, m_solid;
    QColor m_color = Qt::black;
    qreal m_weight = 1.3;
};
