import QtQuick

// One block, drawn by the component its view maps the block's kind to.
Item {
    id: slot
    required property var block
    required property MarkdownView view
    property Item content
    implicitHeight: slot.content ? slot.content.height : 0
    Component.onCompleted: slot.content = slot.view.componentFor(slot.block.kind).createObject(slot, {
        block: slot.block,
        view: slot.view,
        width: Qt.binding(() => slot.width)
    }) as Item
}
