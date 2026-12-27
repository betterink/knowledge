pragma ComponentBehavior: Bound
import QtQuick
import Ink.Design

// Wire-schema blocks drawn one component per kind. Hosts set blocks, or source to parse markdown text.
BlockView {
    id: markdown
    // Maps with kind, id, start and end plus the kind's fields. A new list keeps the first visible block on top.
    property var blocks: []
    // Markdown text; setting it replaces blocks, whose offsets index into it.
    property string source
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
    bottomMargin: Tokens.space24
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
    onBlocksChanged: {
        const top = markdown.indexAt(0, Math.max(markdown.contentY, markdown.originY))
        const item = top >= 0 ? markdown.itemAtIndex(top) : null
        const anchor = item ? { id: markdown.model[top].id, index: top, offset: markdown.contentY - item.y } : null
        markdown.model = markdown.blocks
        if (!anchor || markdown.count === 0) return
        const found = markdown.blocks.findIndex(block => block.id === anchor.id)
        const index = found >= 0 ? found : Math.min(anchor.index, markdown.count - 1)
        markdown.positionViewAtIndex(index, ListView.Beginning)
        markdown.contentY = markdown.itemAtIndex(index).y + anchor.offset
        markdown.returnToBounds()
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
