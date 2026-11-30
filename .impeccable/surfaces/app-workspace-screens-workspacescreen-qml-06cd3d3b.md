---
version: 1
slug: "app-workspace-screens-workspacescreen-qml-06cd3d3b"
primary_target: "client/tablet/app/workspace/screens/WorkspaceScreen.qml"
related_targets: ["client/tablet/app/ui/Main.qml"]
---

# Vault explorer

Scope: the tablet app shell and vault explorer (folder tree, breadcrumb, folder contents). Mode: Operate.
Audience and job: the vault owner, away from the desk, finding a note to read or write into. Fingertip and pen.
Constraints: Paper Pro colour e-ink (pure white ground, black text, few grey stops, no motion, shadow or gradient), offline-first, quarter-turn rotation, 900dp short side.
References (craft bar, not world): Linear and Notion; the owner's portfolio supplies the pinned accents.
Unresolved: search, pins and recents, file previews, write-back.

## Direction contract

THESIS: A vault read like a well-set index: Linear's quiet density and hierarchy on paper-white e-ink, with the owner's registration marks and a single blue square marking where you are. It refuses the Finder grid of oversized folder outlines and the black-slab badge.

OWN-WORLD: Pure white panel, black Geist text, two greys (#4a4a4a secondary, #6b6b6b meta, both above 4.5:1), #c4c4c4 hairlines at 2 device px, #ececec wash for selection, one accent #2b4fd6 that degrades to ink. Square corners. Geist Mono only for data: counts in [nn], kinds, dates, sync time, tracked uppercase section headings. Lucide line icons drawn as Shapes, one stroke weight. Registration ticks where the sidebar rule meets the toolbar rule.

STORY: The owner sees the vault name and sync state, scans folders in the tree, taps into one, reads the breadcrumb to know where they are, and opens a page from a list that shows kind and date.

FIRST VIEWPORT: Left 260dp sidebar (300dp landscape): vault row with accent square and name, FOLDERS [nn] tree in 40dp rows, footer with SYNCED hh:mm, refresh, rotate, more. Right: 56dp toolbar with tappable breadcrumb and list/grid segmented control. Body: FOLDERS [nn] as compact 48dp bordered tiles in columns, then PAGES [nn] as a list (icon, title, kind, modified). Grid mode shows page covers: title set inside a bordered portrait card, kind and date below.

FORM: pinned. seed: none (pinned) "Linear base, portfolio accents"; "Accent with mono fallback"; "closer to the designs we would see from notion and linear"; first surface "the base vault explorer that would allow a user to navigate through a vault with this sort of ui".

Signature move: the blue square is the location marker (current tree row, last breadcrumb segment, sync state), with registration ticks at panel joins.

FINISH: unreviewed and undocumented is unfinished; this build ends with the finish review, the verdict, DESIGN.md, and every shipping raster carrying its provenance
