import QtQuick
import QtQuick.Shapes
import "lucide.js" as Lucide

// Lucide line icon by name, drawn at size with one stroke weight.
Shape {
    id: icon
    property string name
    property color color: Tokens.ink
    property real size: Tokens.iconSize
    width: size
    height: size
    ShapePath {
        strokeColor: icon.color
        strokeWidth: Tokens.stroke
        fillColor: "transparent"
        capStyle: ShapePath.RoundCap
        joinStyle: ShapePath.RoundJoin
        scale: Qt.size(icon.size / 24, icon.size / 24)
        PathSvg {
            path: Lucide.paths[icon.name]
        }
    }
}
