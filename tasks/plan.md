# Ink.State design

ENG-88 adds a reusable QML store to the tablet toolkit. An app defines its own stores and optionally exposes one through a QML singleton. Consumers import the app module, bind to state, and invoke named actions. Qt reevaluates affected bindings in the same engine, and Qt Quick presents visual changes on its normal render cycle.

The handoff at `state-management-handoff-20261204-133004.md` identifies workspace folder navigation as the first integration. The branch is based on the same commit, `b2a15c0`.

## Module and ownership

1. Add `client/tablet/toolkit/state` as the static QML module `Ink.State` and CMake target `rm::state`. Follow `toolkit/query/CMakeLists.txt` for plugin registration, import resolution, and consumption by `rm::toolkit`. Give the toolkit example an explicit plugin import and exercise the same static-link path in tests.
2. Export an instantiable `StateStore`. The app owns each store with the same lifetime as its state. An engine-wide store can sit behind an app-defined QML singleton. Session and window state use instances created and passed by their lifetime owner. A QML singleton has at most one instance per engine. [Qt QML singletons](https://doc.qt.io/qt-6/qml-singleton.html)
3. Two shapes were considered. A singleton registry with `get(key)` and `set(key, value)` gives every caller a common address and requires runtime keys and explicit reset rules. An instantiable store behind an app-owned interface gives each domain one owner and lets apps choose import-wide or scoped access. Use the second shape. The library supplies the storage and observation contract. App actions supply domain invariants.
4. Leave fetch, cache, and workspace tree ownership with `QueryClient` and `WorkspaceStore`. Keep folder layout in `WorkspaceScreen`. Keep history and retained page views in `Main.qml` until their lifecycle has a separate design.

## Store contract

| API | Contract |
| --- | --- |
| `readonly property var snapshot` | A detached JSON object. The C++ property returns a `QVariantMap` by value from a private `QJsonObject`. Nested arrays and objects are values. Initial state is an empty object. |
| `replace(next)` | Accept a JSON object through the Qt `QJsonObject` boundary. The owner supplies a complete, validated next snapshot. Return whether a change was committed. |
| `snapshotChanged()` | Emit once after committing a distinct snapshot. A structurally equal replacement emits zero notifications. Qt owns binding dependency tracking and lifetime. |

The JSON contract supports objects, arrays, strings, booleans, null, and finite JSON numbers. Use explicit serialization for richer values. Verify value conversion and alias isolation on the supported Qt build before stabilizing the API. The app exposes named actions and read-only value properties through its facade. Keep the writable store private inside the app facade, for example as a private C++ member. A generic store consumer that holds the store instance has write access through `replace`. [Qt C++ properties and invokable methods](https://doc.qt.io/qt-6/qtqml-cppintegration-exposecppattributes.html)

An action reads current state on the store's engine thread, validates input, computes all changes, and replaces the snapshot once. Guard against a nested replacement during synchronous notification and return false for that attempt. Consumers that need to issue a follow-up action schedule it after the current notification. Queue worker results to the owner thread and derive their updates from the current state there. The contract borrows Zustand's instance-based store, explicit actions, and observation. [Zustand createStore](https://zustand.docs.pmnd.rs/reference/apis/create-store)

A binding can read the snapshot directly or depend on a typed derived property. A snapshot change can reevaluate every projection that reads it. Consumers of an unchanged typed scalar projection receive no property change. Expose typed properties with dedicated notify signals for domains that need finer invalidation. For an observer that needs a coherent pair of values during a signal callback, read one committed snapshot or compute the pair from it. Separate QML derived properties can notify in sequence.

## Consumer sketch

An app with engine-wide preferences declares its own singleton and exposes only properties and actions.

```qml
import QtQuick
import Example.App

Text {
	text: AppState.compactMode ? "Compact" : "Comfortable"
	TapHandler { onTapped: AppState.toggleCompactMode() }
}
```

Another component can use the same binding without an explicit subscription. Register the app singleton in the app module. Keep the supported Qt version and static plugin conventions from the toolkit.

## Tablet integration

Define `FolderNavigation` as a window-owned state object with a read-only selected path, read-only expanded paths, and named actions `openFolder(path)` and `toggleFolder(path)`. Use the workspace's canonical folder identifiers and represent expansion as a collection of paths. Adapt that collection to the sidebar's existing expansion lookup at the presentation boundary. Both screens receive the same object through typed required properties. Give `WorkareaScreen` direct dependencies for any remaining workspace data and shared sidebar dimensions it currently reads from `WorkspaceScreen`.

1. Open a valid folder by selecting it and expanding it and its ancestors in one commit. Treat the empty path as the workspace root. Reject unknown paths at the navigation boundary. Keep explicit folder-open intent at the call site so reopening the current folder can still clear page history even if the store suppresses an equal update.
2. Toggle expansion without changing selection. Derive the folder node and breadcrumbs from the selected path and workspace tree.
3. On a successful workspace tree replacement, prune vanished expansion paths and reset a missing selection to the root in one commit. Keep this reconciliation separate from the user action that clears page history. Verify behavior across initial loading and offline reuse of the saved tree.
4. Preserve `WorkareaState.fileChosen()` on overlay selections. Keep the page-history clearing action in `Main.qml`.

Sources in the worktree are `toolkit/query/CMakeLists.txt`, `app/workarea/WorkareaState.h`, `app/workspace/screens/WorkspaceScreen.qml`, `app/workarea/WorkareaScreen.qml`, and `app/ui/Main.qml` under `client/tablet`.

## Delivery

The [implementation checklist](todo.md) puts the toolkit API and its executable consumer in the first PR and the tablet integration in a second PR. Target the repository's review budget for each PR and check the diff before requesting review. The second PR depends on the first.

The QML runtime scratch check demonstrated that assigning a fresh snapshot updated two independently bound consumers and emitted no change for an unaffected scalar projection. That check used a QML-only singleton. The toolkit's C++ data conversion, mutation rules, engine isolation, and static import remain implementation acceptance checks.
