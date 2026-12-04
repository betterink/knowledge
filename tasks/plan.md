# ENG-86 navigation and history plan

Keep the explorer tree pinned to the left edge, put Markdown tools next to the note, and make folders and notes part of one Back and Forward history. Ship three stacked changes in order. See [implementation checklist](todo.md).

| PR | Scope | Depends on |
| --- | --- | --- |
| 1 | Tree, tool rail, and history control placement | Current ENG-86 baseline |
| 2 | Shared breadcrumb navigation | PR 1 |
| 3 | Mixed folder and note history | PR 2 |

Keep each PR near 400 changed lines. Review each interaction in the macOS preview before merge.

## Navigation layout

1. Use the folder explorer as the visual reference. When shown, the tree starts at x=0 in both screens and uses the same width at each orientation. Use the explorer’s 260 dp portrait and 300 dp landscape widths as the working default. The Markdown rail sits between the tree and the note. With the tree hidden, the rail sits at x=0. A portrait overlay occupies the left edge and places the rail beside it while open. The overlay keeps the note pane’s normal width. Preserve the existing tree toggle, overlay dismissal, landscape docking, and context panel behavior.
2. Reserve a pair of Back and Forward targets in a shared top row anchored to the rotated workspace, independent of the rail and content offsets. Place them at the trailing edge and reserve adjacent space for view-specific controls. Keep both slots visible and use the existing disabled treatment at history boundaries. Use the project’s 40 dp touch targets and accessible names. Check that the overlay, scrim, and menus leave the controls usable.
3. Keep the path inside the content pane. Reuse the shared breadcrumb for notes and folders, including empty folders. Every ancestor opens its exact vault-relative path and the vault label opens the root. The final segment is a label. Use the existing ellipsis slot to open a compact list of hidden ancestors only when needed. The current ellipsis links directly to one hidden ancestor, so it cannot expose every path segment today.

## History behavior

1. Use one session-scoped sequence of destinations and a cursor in the app shell. A destination has a kind, either folder or Markdown note, and a vault-relative path. The empty path represents the vault root for a folder. Keep the note label captured when the entry is opened. Keep the folder selection derived from the displayed destination. On a note, highlight its containing folder in the folder-only tree.
2. Start at the root. Back and Forward move the cursor and display that entry. A fresh open truncates the entries after the cursor, appends the destination, and evicts the oldest entry past 20 total. Opening the current kind and path preserves the cursor and its forward entries. The 20 mixed entries, including the current one, are the handoff’s working default. Start a fresh history on app restart.
3. Route tree, folder tiles, breadcrumbs, wikilinks, and Markdown Base rows through the same navigation entry point. Keep expanding a folder, toggling a panel, scrolling to a heading within the same note, and rejecting an unsupported file outside history. A tree row backed by a folder note should add one note destination per tap. Preserve the existing expansion and folder highlight.
4. Preserve note scroll on Back and Forward, as the existing app test requires. Keep note rendering state independent of history identity. Bound any retained views or scroll state to retained entries, and release them when entries are discarded or evicted. Validate the live-query cost before keeping one loaded note view per entry.
5. Reconcile the history when a fresh workspace index confirms deletions. Remove every matching entry and combine duplicates that become adjacent. Keep the current entry when it survives. If it was deleted, select the previous surviving entry, or the next one when there is no previous entry. Open the vault root only when no entries survive. Failed refreshes and unavailable note content keep their history entries.

## Evidence

1. The shell has note-only history and clears it on a folder-open signal. [Main.qml](../client/tablet/app/ui/Main.qml)
2. The note screen puts the rail first. The folder screen places the tree at the left edge. [WorkareaScreen.qml](../client/tablet/app/workarea/WorkareaScreen.qml), [WorkspaceScreen.qml](../client/tablet/app/workspace/screens/WorkspaceScreen.qml)
3. The tree can emit two opens for a folder note. The breadcrumb currently treats the final segment as clickable and collapses hidden ancestors to one destination. [FolderTree.qml](../client/tablet/app/workspace/screens/FolderTree.qml), [Breadcrumb.qml](../client/tablet/toolkit/design/Breadcrumb.qml)
4. The existing integration test checks note scroll restoration and expects a folder to clear history. Update the folder expectation while retaining the scroll check. [page_screen_test.cpp](../client/tablet/app/tests/page_screen_test.cpp)

## Design principles applied

1. Experience First keeps the tree and arrows in predictable positions, including when the rail appears.
2. Model the Domain makes root, folders, and notes explicit destinations in one history.
3. Sequence Work into Verifiable Units gives layout, breadcrumb routing, and history separate acceptance checks.
