pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Templates as T

// Tappable path, root first. Parents read ink2, the current segment ink with a LocationMark.
// segments: [{text, value}]; a path too long collapses its middle into "…", then elides the root, then the current.
Item {
    id: crumb
    property var segments: []
    signal activated(var value)
    implicitHeight: Tokens.target
    readonly property real separatorWidth: Tokens.space16
    // The segments that fit, each with its label width.
    readonly property var shown: {
        const n = measure.count
        if (n === 0 || n !== crumb.segments.length) return []
        const all = crumb.segments.map((segment, i) => ({
            text: segment.text,
            value: segment.value,
            current: i === n - 1,
            labelWidth: measure.itemAt(i).labelWidth,
            width: measure.itemAt(i).implicitWidth
        }))
        const span = list => list.reduce((total, item) => total + item.width, 0) + crumb.separatorWidth * (list.length - 1)
        const shrink = (item, over, floor) => {
            const cut = Math.max(0, Math.min(over, item.labelWidth - floor, item.width - Tokens.target))
            item.labelWidth -= cut
            item.width -= cut
            return over - cut
        }
        const fit = list => {
            let over = span(list) - crumb.width
            if (over > 0 && list.length > 1) over = shrink(list[0], over, ellipsis.labelWidth)
            if (over > 0) shrink(list[list.length - 1], over, 0)
            return list
        }
        if (n < 3 || span(all) <= crumb.width) return fit(all)
        const collapsed = {
            text: ellipsis.text,
            current: false,
            labelWidth: ellipsis.labelWidth,
            width: ellipsis.implicitWidth,
            hidden: []
        }
        let first = n - 1
        while (first > 2 && span([all[0], collapsed].concat(all.slice(first - 1))) <= crumb.width) --first
        collapsed.hidden = all.slice(1, first)
        return fit([all[0], collapsed].concat(all.slice(first)))
    }

    component Segment: T.AbstractButton {
        id: segment
        property bool current
        // Natural label width unless the path must shrink.
        property real labelWidth: label.implicitWidth
        implicitWidth: Math.max(Tokens.target, leftPadding + label.x + labelWidth + rightPadding)
        implicitHeight: Tokens.target
        leftPadding: Tokens.space8
        rightPadding: Tokens.space8
        contentItem: Item {
            LocationMark {
                id: mark
                visible: segment.current
                anchors.verticalCenter: parent.verticalCenter
            }
            InkText {
                id: label
                x: segment.current ? mark.width + Tokens.space8 : 0
                width: segment.labelWidth
                anchors.verticalCenter: parent.verticalCenter
                variant: segment.current ? "navStrong" : "nav"
                color: segment.current ? Tokens.ink : Tokens.ink2
                text: segment.text
            }
        }
        background: Rectangle {
            color: segment.down ? Tokens.wash : "transparent"
        }
    }

    Row {
        height: crumb.height
        Repeater {
            model: crumb.shown
            Row {
                id: entry
                required property var modelData
                required property int index
                height: crumb.height
                InkText {
                    visible: entry.index > 0
                    width: crumb.separatorWidth
                    height: entry.height
                    horizontalAlignment: Text.AlignHCenter
                    verticalAlignment: Text.AlignVCenter
                    variant: "nav"
                    color: Tokens.ink3
                    text: "/"
                }
                Segment {
                    id: button
                    enabled: !entry.modelData.current
                    labelWidth: entry.modelData.labelWidth
                    text: entry.modelData.text
                    current: entry.modelData.current
                    Accessible.name: entry.modelData.hidden ? "Show ancestor folders" : text
                    onClicked: {
                        if (entry.modelData.hidden) ancestors.open()
                        else crumb.activated(entry.modelData.value)
                    }
                    T.Popup {
                        id: ancestors
                        y: button.height
                        width: Tokens.dp(240)
                        height: Math.min(6, entry.modelData.hidden?.length ?? 0) * Tokens.target + 2 * padding
                        padding: Tokens.hairline
                        focus: true
                        background: Rectangle {
                            color: Tokens.paper
                            border.color: Tokens.ink
                            border.width: Tokens.hairline
                        }
                        contentItem: ListView {
                            clip: true
                            model: entry.modelData.hidden ?? []
                            delegate: Segment {
                                required property var modelData
                                width: ancestors.availableWidth
                                text: modelData.text
                                onClicked: {
                                    ancestors.close()
                                    crumb.activated(modelData.value)
                                }
                            }
                        }
                    }
                }
            }
        }
    }
    // Measures each segment's natural width off screen.
    Item {
        visible: false
        Repeater {
            id: measure
            model: crumb.segments
            Segment {
                required property var modelData
                required property int index
                text: modelData.text
                current: index === crumb.segments.length - 1
            }
        }
        Segment {
            id: ellipsis
            text: "…"
        }
    }
}
