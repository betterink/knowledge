import QtQuick
import "lucide.js" as Lucide

// Lucide line icon by name, drawn at size with one stroke weight.
VectorPath {
    property string name
    property real size: Tokens.iconSize
    width: size
    height: size
    path: Lucide.paths[name] ?? ""
}
