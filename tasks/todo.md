# ENG-86 implementation checklist

## PR 1. Stabilize the explorer layout

1. [ ] Capture portrait and landscape baselines using `just demo` with a fixture vault. Record the tree and control positions before opening a note and after opening it.
2. [ ] Align the tree and rail. Give the Back and Forward controls a common position and reserve both slots. Start in `Main.qml`, `WorkareaScreen.qml`, `WorkspaceScreen.qml`, and `PageScreen.qml`.
3. [ ] Verify the tree’s left edge and width match across screens when shown. Verify the controls keep their position, the overlay dismisses, and Files, Pen, Select, context, and More still work. Include portrait rotation with the context panel open. Run `just tablet-test` and capture both orientations.

## PR 2. Route breadcrumbs through the explorer

1. [ ] Reuse `Breadcrumb.qml` for note and folder paths. Cover the empty folder branch in `FolderView.qml`. Bind ancestor actions to the existing folder-open path.
2. [ ] Verify root, parent, and nested ancestors from a note, a populated folder, and an empty folder. Test duplicate folder names at different depths. Check the current segment has no action and a deep path exposes each hidden ancestor in portrait with pen and touch.
3. [ ] Run `just tablet-test` and repeat a deep-path check in `just demo`.

## PR 3. Connect workspace history

1. [ ] Add a fixture-based app test that starts at root and opens Folder A, Note A, Folder B, and Note B. Confirm the existing implementation fails mixed replay. Keep the current note scroll assertion.
2. [ ] Store explicit folder and note destinations. Route user opens and history replay through the shell. Update the folder-note tree action so one tap adds one destination. Start in `Main.qml`, `WorkspaceScreen.qml`, `FolderTree.qml`, and `page_screen_test.cpp`. Keep history independent of panel state.
3. [ ] Verify that Back and Forward replay all entries and keep the breadcrumb, selected folder, and button states in sync. Also cover a wikilink, a Base row, a breadcrumb open, a folder note, a same-note heading, a repeat open after Back, a fresh open after Back, and the 21st entry evicting root. Exercise a deletion event that removes the active note and a folder ahead of it. Check that a failed refresh preserves the history.
4. [ ] Run `just tablet-test`. In `just demo`, replay the mixed route in both orientations and compare note scroll to its saved position. Inspect the active note view and query count after 21 distinct opens. Fail the check if a discarded entry keeps a live view or if opening a folder starts a Markdown query.

## Final checkpoint

1. [ ] Review recordings or screenshots for both orientations. Confirm pen and touch on the target device where available.
2. [ ] Record the formatter, QML lint, native test, and runtime results. Report any gap in device verification.
