pragma ComponentBehavior: Bound
import QtQuick
import Ink.Design

// Wire-schema blocks drawn one component per kind. Hosts set blocks, or source to parse markdown text.
BlockView {
    id: markdown
    // Maps with kind, id, start and end plus the kind's fields. A new list keeps the first visible block on top.
    property var blocks: []
    // Whether the right margin has room for footnotes; without it they follow the last block.
    readonly property bool roomy: margin.width >= Tokens.dp(160)
    // Empty space to scroll into after the last block.
    property real room: 0
    // Markdown text; setting it replaces blocks, whose offsets index into it.
    property string source
    // Source ranges to underline: maps with id, start and end.
    property var marks: []
    // The ID of the mark in focus.
    property string focusedMark
    // Loaded marks by ID: the first line's rect, and all lines' top and bottom.
    readonly property alias markPlaces: overlay.places
    signal markTapped(string id)
    builtins: ({
        heading: heading,
        paragraph: paragraph,
        listItem: listItem,
        task: task,
        quote: quote,
        callout: callout,
        codeBlock: codeBlock,
        table: table,
        thematicBreak: thematicBreak,
        embed: embed,
        footnote: footnote,
        unsupported: unsupported
    })

    leftMargin: Tokens.space24
    rightMargin: Tokens.space24
    topMargin: Tokens.space16
    bottomMargin: Math.max(Tokens.space24 + margin.overhang, markdown.room)
    clip: true
    boundsBehavior: Flickable.StopAtBounds
    boundsMovement: Flickable.StopAtBounds
    pixelAligned: true
    delegate: BlockLoader {
        required property var modelData
        width: markdown.width - markdown.leftMargin - markdown.rightMargin
        block: modelData
        view: markdown
    }
    onSourceChanged: markdown.blocks = MarkdownParser.parse(markdown.source)
    onBlocksChanged: markdown.lay()
    onRoomyChanged: if (markdown.blocks.some(block => block.kind === "footnote")) markdown.lay()

    function lay() {
        const column = markdown.roomy ? markdown.blocks.filter(block => block.kind !== "footnote") : markdown.blocks
        const end = markdown.originY + markdown.contentHeight
        const past = markdown.contentY > end
        const top = past ? markdown.count - 1 : markdown.indexAt(0, Math.max(markdown.contentY, markdown.originY))
        const item = top >= 0 ? markdown.itemAtIndex(top) : null
        const anchor = item ? { id: markdown.model[top].id, index: top, offset: markdown.contentY - item.y }
                            : past ? { index: 0, offset: markdown.contentY - end } : null
        markdown.model = column
        notes.model = markdown.roomy ? markdown.blocks.filter(block => block.kind === "footnote") : []
        if (!anchor || markdown.count === 0) return
        const found = column.findIndex(block => block.id === anchor.id)
        const index = found >= 0 ? found : Math.min(anchor.index, markdown.count - 1)
        markdown.positionViewAtIndex(index, ListView.Beginning)
        markdown.contentY = markdown.itemAtIndex(index).y + anchor.offset
        markdown.returnToBounds()
    }
    // The ID of the underlined mark a tap at this point means, or empty.
    function markAt(at: point): string {
        return overlay.markAt(at)
    }

    RangeMarks {
        id: overlay
        parent: markdown.parent
        x: markdown.x
        y: markdown.y
        z: markdown.z
        width: markdown.width
        height: markdown.height
        visible: markdown.visible && markdown.marks.length > 0
        page: markdown.contentItem
        starts: markdown.model?.map(block => block.start ?? 0) ?? []
        // Where a paragraph's text is when it comes first.
        firstLine: Qt.rect(0, markdown.originY + (markdown.headerItem?.height ?? 0) + Tokens.space8,
                           markdown.width - markdown.leftMargin - markdown.rightMargin,
                           Tokens.dp(Tokens.type.documentBody.leading))
        marks: markdown.marks
        focused: markdown.focusedMark
        color: Tokens.ink
        thickness: Tokens.hairline
        target: Tokens.target
    }
    // Inside the page, so a drag from a mark still scrolls.
    MouseArea {
        property string mark
        parent: markdown.contentItem
        x: markdown.contentX
        y: markdown.contentY
        // Over the blocks, which ListView puts at 1.
        z: 2
        width: markdown.width
        height: markdown.height
        visible: markdown.marks.length > 0
        onPressed: mouse => {
            mark = markdown.markAt(Qt.point(mouse.x, mouse.y))
            mouse.accepted = mark !== ""
        }
        onClicked: mouse => {
            if (markdown.markAt(Qt.point(mouse.x, mouse.y)) === mark) markdown.markTapped(mark)
        }
    }
    FootnoteMargin {
        id: margin
        parent: markdown.contentItem
        x: markdown.width - markdown.leftMargin - markdown.rightMargin + Tokens.space32
        width: markdown.rightMargin - Tokens.space32 - Tokens.space16
        page: markdown.contentItem
        spacing: Tokens.space8
        Repeater {
            id: notes
            Item {
                id: note
                required property var modelData
                readonly property int reference: note.modelData.reference
                width: margin.width
                height: entry.height
                baselineOffset: entry.baselineOffset
                Rule {
                    vertical: true
                    height: note.height
                }
                FootnoteBlock {
                    id: entry
                    x: Tokens.space12
                    width: note.width - x
                    block: note.modelData
                    view: markdown
                }
            }
        }
    }
    Component {
        id: heading
        HeadingBlock {}
    }
    Component {
        id: paragraph
        ParagraphBlock {}
    }
    Component {
        id: listItem
        ListItemBlock {}
    }
    Component {
        id: task
        TaskBlock {}
    }
    Component {
        id: quote
        QuoteBlock {}
    }
    Component {
        id: callout
        CalloutBlock {}
    }
    Component {
        id: codeBlock
        CodeBlock {}
    }
    Component {
        id: table
        TableBlock {}
    }
    Component {
        id: thematicBreak
        ThematicBreakBlock {}
    }
    Component {
        id: embed
        EmbedBlock {}
    }
    Component {
        id: footnote
        FootnoteBlock {}
    }
    Component {
        id: unsupported
        UnsupportedBlock {}
    }
}
