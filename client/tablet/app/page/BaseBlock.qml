pragma ComponentBehavior: Bound
import QtQuick
import Ink.Design
import Ink.Markdown
import Ink.Query

// A Base embed's live table; the views index gives its view id by host page and raw text.
Item {
    id: base
    required property var block
    required property MarkdownView view
    required property QueryClient client
    required property string host
    readonly property string viewId: viewsIndex.data?.[base.host]?.[base.block.raw] ?? ""
    readonly property var table: viewQuery.data
    // loading, failed, missing, error, empty or shown.
    readonly property string status: {
        const unreachable = query => query.status === Query.Status.Error
                                     || query.fetchStatus === Query.FetchStatus.Paused
        if (!base.viewId) {
            if (viewsIndex.data === undefined) return unreachable(viewsIndex) ? "failed" : "loading"
            if (unreachable(viewsIndex)) return "failed"
            return viewsIndex.fetchStatus === Query.FetchStatus.Fetching ? "loading" : "missing"
        }
        if (viewQuery.status === Query.Status.Error && viewQuery.httpStatus === 404) return "missing"
        if (base.table === undefined) return unreachable(viewQuery) ? "failed" : "loading"
        if (base.table.error) return "error"
        return base.table.groups.length > 0 ? "shown" : "empty"
    }
    readonly property var columns: base.table?.columns ?? []
    readonly property real cellWidth: base.width / Math.max(1, base.columns.length)
    // A tapped row's file path.
    signal rowOpened(string path)
    implicitHeight: content.implicitHeight
    onTableChanged: {
        if (base.table === undefined) return
        const rows = base.table.groups.reduce((count, group) => count + group.rows.length, 0)
        console.info("Base view shown:", base.host, base.block.raw, rows, "rows")
    }

    component Cells: Row {
        id: cells
        required property var cells
        property string variant: "body"
        Repeater {
            model: cells.cells
            InkText {
                required property string modelData
                width: base.cellWidth
                padding: Tokens.space8
                variant: cells.variant
                wrapMode: Text.Wrap
                text: modelData
            }
        }
    }

    Query {
        id: viewsIndex
        client: base.client
        key: ["views"]
    }
    Query {
        id: viewQuery
        client: base.client
        key: base.viewId ? ["view", base.viewId] : []
    }
    Column {
        id: content
        width: base.width
        topPadding: Tokens.space8
        bottomPadding: Tokens.space8
        spacing: Tokens.space4
        InkText {
            width: content.width
            variant: "meta"
            color: Tokens.ink3
            text: base.block.raw
        }
        Text {
            visible: base.status !== "shown"
            width: content.width
            color: Tokens.ink2
            font: Tokens.font("body")
            wrapMode: Text.Wrap
            textFormat: Text.PlainText
            text: ({
                loading: "Loading…",
                failed: "Couldn't load this view.",
                missing: "This view is no longer in the vault.",
                empty: "No results.",
                error: base.table?.error ?? ""
            })[base.status] ?? ""
        }
        Column {
            id: rows
            visible: base.status === "shown"
            width: content.width
            Cells {
                cells: base.columns
                variant: "bodyStrong"
            }
            Rule {
                width: rows.width
                color: Tokens.ink
            }
            Repeater {
                model: base.table?.groups ?? []
                Column {
                    id: group
                    required property var modelData
                    width: rows.width
                    SectionHeading {
                        visible: base.table.grouped
                        topPadding: Tokens.space16
                        bottomPadding: Tokens.space4
                        text: group.modelData.title || "No value"
                        count: group.modelData.rows.length
                    }
                    Repeater {
                        model: group.modelData.rows
                        Rectangle {
                            id: row
                            required property var modelData
                            required property int index
                            width: rows.width
                            height: Math.max(Tokens.target, rowCells.implicitHeight)
                            color: area.pressed ? Tokens.wash : Tokens.paper
                            Rule {
                                visible: row.index > 0
                                width: row.width
                            }
                            Cells {
                                id: rowCells
                                anchors.verticalCenter: row.verticalCenter
                                cells: row.modelData.cells
                            }
                            MouseArea {
                                id: area
                                anchors.fill: row
                                onClicked: base.rowOpened(row.modelData.path)
                            }
                        }
                    }
                }
            }
        }
    }
}
