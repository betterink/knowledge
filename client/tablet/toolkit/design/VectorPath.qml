import QtQuick

// SVG path data on a 24-unit grid, stroked; the e-paper renderer does not draw Shape items.
Image {
    id: image
    property string path
    property color color: Tokens.ink
    sourceSize: Qt.size(width, height)
    source: image.path && image.width > 0 ? "data:image/svg+xml;utf8," + encodeURIComponent(
        `<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 24 24"><path d="${image.path}" fill="none" stroke="${image.color}" stroke-width="${Tokens.stroke * 24 / image.width}" stroke-linecap="round" stroke-linejoin="round"/></svg>`) : ""
}
