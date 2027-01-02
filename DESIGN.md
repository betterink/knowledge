---
name: knowledge
description: An Obsidian vault read like a well-set index on reMarkable Paper Pro colour e-ink.
colors:
  paper: "#ffffff"
  ink: "#000000"
  ink-secondary: "#4a4a4a"
  ink-meta: "#6b6b6b"
  rule: "#c4c4c4"
  wash: "#ebebeb"
  accent: "#2b4fd6"
  removed: "#cf222e"
  added: "#00571b"
  scrim: "#ffffffb3"
typography:
  h1:
    fontFamily: "Geist"
    fontSize: "28px"
    fontWeight: 600
    lineHeight: "36px"
    letterSpacing: "0em"
  title:
    fontFamily: "OpenMono"
    fontSize: "24px"
    fontWeight: 600
    letterSpacing: "0em"
  body:
    fontFamily: "OpenMono"
    fontSize: "16px"
    fontWeight: 400
    letterSpacing: "0em"
  body-strong:
    fontFamily: "OpenMono"
    fontSize: "16px"
    fontWeight: 500
    letterSpacing: "0em"
  nav:
    fontFamily: "OpenMono"
    fontSize: "15px"
    fontWeight: 400
    letterSpacing: "0em"
  nav-strong:
    fontFamily: "OpenMono"
    fontSize: "15px"
    fontWeight: 500
    letterSpacing: "0em"
  small:
    fontFamily: "OpenMono"
    fontSize: "14px"
    fontWeight: 400
    letterSpacing: "0em"
  meta:
    fontFamily: "OpenMono"
    fontSize: "12px"
    fontWeight: 400
    letterSpacing: "0em"
  label:
    fontFamily: "OpenMono"
    fontSize: "11px"
    fontWeight: 400
    letterSpacing: "0.08em"
rounded:
  none: "0px"
spacing:
  space4: "4px"
  space8: "8px"
  space12: "12px"
  space16: "16px"
  space24: "24px"
  space32: "32px"
  target: "40px"
  icon: "20px"
components:
  button-primary:
    backgroundColor: "{colors.ink}"
    textColor: "{colors.paper}"
    typography: "{typography.body-strong}"
    rounded: "{rounded.none}"
    padding: "0 16px"
    height: "40px"
  button-primary-pressed:
    backgroundColor: "{colors.ink-secondary}"
  button-secondary:
    backgroundColor: "{colors.paper}"
    textColor: "{colors.ink}"
    typography: "{typography.body-strong}"
    rounded: "{rounded.none}"
    padding: "0 16px"
    height: "40px"
  button-secondary-pressed:
    backgroundColor: "{colors.wash}"
  button-ghost:
    textColor: "{colors.ink}"
    typography: "{typography.body-strong}"
    rounded: "{rounded.none}"
    padding: "0 16px"
    height: "40px"
  button-ghost-pressed:
    backgroundColor: "{colors.wash}"
  icon-button:
    textColor: "{colors.ink}"
    rounded: "{rounded.none}"
    padding: "10px"
    size: "40px"
  icon-button-checked:
    backgroundColor: "{colors.wash}"
  keyboard-key:
    backgroundColor: "{colors.paper}"
    textColor: "{colors.ink}"
    typography: "{typography.body-strong}"
    rounded: "{rounded.none}"
    height: "56px"
  keyboard-key-pressed:
    backgroundColor: "{colors.ink}"
    textColor: "{colors.paper}"
  keyboard-key-checked:
    backgroundColor: "{colors.wash}"
  text-entry:
    backgroundColor: "{colors.paper}"
    textColor: "{colors.ink}"
    typography: "{typography.body}"
    rounded: "{rounded.none}"
    padding: "8px"
  tree-row:
    textColor: "{colors.ink}"
    typography: "{typography.nav}"
    height: "36px"
  tree-row-selected:
    backgroundColor: "{colors.wash}"
    typography: "{typography.nav-strong}"
  folder-tile:
    backgroundColor: "{colors.paper}"
    textColor: "{colors.ink}"
    typography: "{typography.body}"
    rounded: "{rounded.none}"
    padding: "0 12px"
    height: "48px"
  page-row:
    textColor: "{colors.ink}"
    typography: "{typography.body}"
    padding: "0 24px"
    height: "48px"
  page-cover:
    backgroundColor: "{colors.paper}"
    textColor: "{colors.ink}"
    typography: "{typography.body-strong}"
    rounded: "{rounded.none}"
    padding: "12px"
  location-mark:
    backgroundColor: "{colors.accent}"
    rounded: "{rounded.none}"
    size: "8px"
  menu-item:
    backgroundColor: "{colors.paper}"
    textColor: "{colors.ink}"
    typography: "{typography.body}"
    padding: "0 16px"
    height: "40px"
    width: "200px"
  dialog:
    backgroundColor: "{colors.paper}"
    textColor: "{colors.ink}"
    rounded: "{rounded.none}"
    padding: "24px"
    width: "480px"
  toast:
    backgroundColor: "{colors.paper}"
    textColor: "{colors.ink}"
    typography: "{typography.body}"
    rounded: "{rounded.none}"
    padding: "4px 16px"
  rail:
    backgroundColor: "{colors.paper}"
    width: "56px"
    padding: "12px 0"
  page-header:
    textColor: "{colors.ink-meta}"
    typography: "{typography.small}"
    height: "48px"
    padding: "0 8px 0 40px"
  page:
    backgroundColor: "{colors.paper}"
    padding: "16px 0 0 40px"
  tree-panel:
    backgroundColor: "{colors.paper}"
    width: "320px"
  context-panel-overlay:
    backgroundColor: "{colors.paper}"
    width: "380px"
  context-panel-docked:
    backgroundColor: "{colors.paper}"
    width: "300px"
---

# Design System: knowledge

## Overview

**Creative North Star: "The Well-Set Index"**

The vault reads like the index of a carefully typeset book: black OpenMono on pure white, quiet density, hierarchy carried by weight, size and grey rather than by boxes or colour. The panel is reMarkable Paper Pro colour e-ink (1620x2160, 229 ppi), so every decision is made for a reflective, slow-refreshing surface: flat ink, hairlines, no motion, no soft edges.

One blue square says "you are here". It marks the current tree row, the last breadcrumb segment and a live sync state, and it is the only chromatic element of the shell. Beyond the pen and drawing palettes, the only other colour is on the text of an edit, red where it is removed and green where it is added. Registration ticks where panel rules meet are the print-shop signature that makes the shell feel set rather than rendered.

All dimensions are in design units (dp). 1dp = short side / 900, so `Tokens.scale = max(0.65, min(w, h) / 900)`; on the Paper Pro, 1dp is 1.8 device px. Frontmatter `px` values are dp.

**Key Characteristics:**
- Pure white ground, black text, four greys, one accent, and a red and green for diff text.
- Square corners everywhere; borders are hairlines.
- Geist for document prose and headings. OpenMono for interface text, data, and code.
- Lucide line icons drawn as vector Shapes at one stroke weight.
- No shadows, gradients, blur, transitions or animation.
- Every control is at least 40dp for fingertip and pen.

## Colors

A printed page: paper, ink, a short grey ladder, one register blue, and a corrector's red and green.

### Primary
- **Register Blue** (accent): the location marker only. Mapped to ink when `Tokens.monochrome` is set, so it degrades to a black square on monochrome panels.

### Diff
- **Strike Red** (removed): text an edit removes. As dark as Pencil, 5.36:1 on Paper. Mapped to Pencil when `Tokens.monochrome` is set.
- **Insert Green** (added): text an edit adds. Near Graphite, 8.83:1 on Paper. Mapped to Ink when `Tokens.monochrome` is set.

**Open item:** both are unverified on the physical Paper Pro panel, where they will look darker and less saturated than on an LCD.

### Neutral
- **Paper** (paper): every background, including popups, tiles and cards.
- **Ink** (ink): primary text, icons on controls, primary button fill, popup borders, registration ticks.
- **Graphite** (ink-secondary): breadcrumb parents, section heading text, dialog message, sync status, content-pane icons, primary button pressed fill.
- **Pencil** (ink-meta): meta data (counts, kinds, dates, `/` separators, `+N` cues, empty-state text), tree chevrons, unselected segment icons.
- **Hairline Grey** (rule): dividers, column rules, tree indent guides, tile and card borders, segmented-control frame, folder-note underline.
- **Wash** (wash): selected tree row, checked segment, and every pressed state.
- **Scrim** (scrim): 70% paper over the screen behind a modal dialog, and over the page behind an overlay panel.

### Named Rules
**The Four Greys Rule.** Greys are exactly Graphite, Pencil, Hairline Grey and Wash. No new grey, no opacity tint that produces one.

**The One Square Rule.** Register Blue is the only accent, and it appears only as a square location mark: one per location indicator (current tree row, current breadcrumb segment, sync state), plus the vault-row square while the vault root is open. It never fills a button, a text run, an icon or a border.

**The Diff Pair Rule.** Strike Red and Insert Green colour text only, and only where an edit shows what it removes and adds. Removed text is always struck through and added text always underlined, so the diff reads without colour. Neither one is an accent: no background tint, mark, icon, border or button takes it.

**The Pure Ground Rule.** The ground is #ffffff. No off-white, cream or tinted surface.

## Typography

**Body Font:** OpenMono (Regular 400, Medium 500, SemiBold 600), bundled.
**Label/Mono Font:** OpenMono (Regular 400), bundled.

**Character:** A neutral grotesk for names and titles, a monospace for anything that is data. The pairing reads like an index: words in the column, numbers in the margin.

### Hierarchy
- **H1** (600, 28dp on a 36dp line): the open page's title, first in the page.
- **Title** (600, 24dp): the open folder's name in the content pane; dialog titles.
- **Body** (400, 16dp): page names in lists, folder tile names, menu items, toast text, dialog message.
- **Body Strong** (500, 16dp): button labels, vault name, page-cover titles.
- **Nav** (400, 15dp): tree rows, breadcrumb parents and separators.
- **Nav Strong** (500, 15dp): the selected tree row and the current breadcrumb segment.
- **Small** (400, 14dp): the page header path.
- **Meta** (Mono 400, 12dp): counts, file kinds (NOTE, DRAWING, PDF), dates (NOV 28; NOV 28, 2025), sync status (SYNCED hh:mm), `+N` overflow.
- **Label** (Mono 400, 11dp, uppercase, 0.08em tracking): section headings (FOLDERS, PAGES) and their counts.

**Open item:** Label (11dp) and Meta (12dp) text in Pencil (#6b6b6b) is unverified on the physical Paper Pro panel. Until it is checked on device, do not set smaller or lighter text than these.

Font size is rounded to whole device px at render time. Text is plain, single-line and elided at the right unless the role wraps (titles, dialog text, cover titles).

### Named Rules
**The Bracket Count Rule.** Counts are set in OpenMono, zero-padded to two digits, in square brackets: `[06]`, `[12]`. Context panel tab counts appear beside their icons without brackets or zero padding.

**Data Roles.** Use the meta and label typography roles for counts, kinds, dates, sync state and section labels.

## Layout

Folder browsing is two panes under a single toolbar rule.

1. **Sidebar:** 260dp wide in portrait, 300dp in landscape, separated by a vertical hairline. Top: a 56dp vault row (12dp square, vault name). Middle: the folder tree. Bottom: a hairline, a 36dp sync-status line, and a row of 40dp icon buttons (refresh, rotate, more).
2. **Toolbar:** 56dp high across the content pane, holding only the list/grid segmented control at the right, 16dp from the edge. A full-width hairline sits at 56dp.
3. **Content pane:** 24dp gutters. Breadcrumb first, directly above the folder title. Then FOLDERS [nn] with 48dp tiles in columns of at least 180dp, 8dp gaps. Then PAGES [nn] as a 48dp-row list or as square covers in columns of at least 160dp, 16dp gaps.
4. **Registration ticks** sit where the sidebar rule crosses the toolbar rule and the footer rule.

An open page replaces both panes with the page workarea.

1. **Rail:** 56dp wide at the left edge with a Hairline Grey right rule, 12dp top and bottom padding and 8dp between 40dp icon buttons. Top: Files, a 16dp space, then the Pen and Select tools, the chosen one Wash. Then a 16dp space and Convert, with the count of ink groups it would send below it in Meta Pencil; with none it is disabled, its icon Pencil and its count hidden. Then a 16dp space and Review, with the count of edits marked on the page and waiting for a decision below it in Meta Ink, disabled in the same way with none; it opens the Edit Menu at the first of them, scrolled into view, or closes the open menu. Bottom: the sync location mark above More (Refresh, Rotate, About, Exit).
2. **Header:** 48dp high over the page with a hairline below. Back and Forward sit 8dp from its left edge in fixed slots, each shown only while the history has a page that way. The page's folder path and name in Small Pencil follow 8dp after Forward's slot, or sit 40dp from the left edge when neither arrow shows; the context panel button sits 8dp from its right edge, Wash while the panel is open. While an Edit Menu is open and three or more edits wait for a decision, a secondary Accept all button sits 8dp left of it; the path gives up the room.
3. **Page:** the H1 title then the blocks in a text column 40dp from the left and 16dp below the header. A gutter and a writing margin follow the column, with a Hairline Grey rule down the middle of the gutter. The margin is page space: it scrolls with the text and never collapses. An edit waiting for a decision has a dotted one-hairline Ink underline on the text it changes and a 4dp Ink bar on the gutter's rule beside those lines; both scroll with the text and move none of it. While its Edit Menu is open, its bars are 10dp wide, and the underline of the range the menu is at is solid and two hairlines thick. An accepted edit keeps its underline until it is written, and its bar turns Pencil; an Ink bar on the same line covers it. Column, gutter and margin are 540, 32 and 232dp in portrait, 540, 32 and 240dp in landscape, and 520, 32 and 220dp in landscape beside a docked panel.
4. **Tree panel:** 320dp of the sidebar's vault row, tree and footer, opened by Files.
5. **Context panel:** 380dp as an overlay and 300dp docked, opened by the header button. Its 48dp header row shares the width left of a Close button, 4dp from the right edge, among four tabs: Backlinks, Outgoing links, Outline and Changes. Each tab is an 18dp icon and its bare count in Meta Pencil, 6dp apart; the chosen tab is Wash and stays chosen across pages and rotation. Below the header's hairline the chosen tab lists 40dp Nav rows inset 20dp with Wash rules between them, or says it has nothing in Pencil. Outline lists the page's drawn headings, the outermost level at the inset and each deeper level 16dp further in. Backlinks lists each page that links to or embeds this one, by name, with its number of mentions in Meta Pencil at the right inset, under a Linked mentions heading that counts them all. Outgoing lists each other file the page's wikilinks reach, once. Tapping a row scrolls to that heading or opens that page, and closes the panel when it lies over the page. Changes counts the edits waiting for a decision. It lists each edit's removed lines in Strike Red, struck through, over its added lines in Insert Green, underlined, with Hairline Grey rules between edits. An edit is decided on the page: tapping its row opens the Edit Menu there, and closes the panel when it lies over the page, but the row of an edit with no mark on the page has a 40dp ghost Reject button instead. Below are the ink to convert again with the reason in Graphite, and counts of the ink converting and not converted.
6. **Panel modes:** a docked panel sits beside the page behind a Hairline Grey rule. An overlay panel lies over the page behind a one-hairline Ink rule, with the Scrim over the rest of the page and any docked panel; tapping the Scrim closes it. In portrait every open panel is an overlay and opening one closes the other. In landscape a panel open alone docks; with both open, the one opened later is an overlay beside the docked one. Choosing a file closes the tree overlay. Rotating to portrait with both open closes the tree.

Spacing steps are 4, 8, 12, 16, 24, 32dp. Section gaps: 24dp before FOLDERS, 32dp before PAGES, 12dp from a heading to its content.

Rotation is software quarter turns. The tree and content are long scroll views with no bounce; a static `+N` cue with a hairline marks rows hidden below the fold.

### Named Rules
**The Breadcrumb Above Title Rule.** The breadcrumb lives in the content pane, immediately above the folder title, never in the top bar. Parents read Graphite in Nav; the current segment reads Ink in Nav Strong with a location mark. Long paths collapse the middle to `…`, then elide the root, then the current segment.

**The Obsidian Tree Rule.** The sidebar tree is text only: no file or folder icons. Folders come before files and carry a 14dp Pencil chevron; files have none. Rows are 36dp, indented 16dp per level from a 20dp inset, with Hairline Grey indent guides. Selection is a Wash row in Nav Strong with a location mark at the right. A folder with a folder note gets a Hairline Grey underline under its name, and its note is not listed separately. Tapping left of the name toggles; tapping the name opens.

## Elevation & Depth

The system is flat. There are no shadows, gradients or blur. Depth is stated by borders: popups (menu, dialog, toast) and overlay panels are Paper with a one-hairline Ink border; in-page containers (tiles, covers, segmented control) use a Hairline Grey border. A modal dialog lays the Scrim over the screen behind it.

### Named Rules
**The Flat Ink Rule.** Nothing casts a shadow and nothing animates. State changes are a single redraw: pressed is Wash, selected is Wash plus weight. A pressed on-screen key is Ink.

## Shapes

Every corner is square (0dp). Lines are hairlines: `max(1, round(scale))` device px, 2 device px on the Paper Pro. Icons are Lucide line paths drawn as vector Shapes on a 24-unit grid at 20dp, 1.5dp stroke, round caps and joins, never filled. The location mark is an 8dp square; hollow (one-hairline Ink outline, no fill) when the state it marks is stale, such as offline. The registration tick is a 6dp-arm Ink cross.

## Components

### Buttons
Square, 40dp tall, 16dp side padding, Body Strong.
- **Primary:** Ink fill, Paper text; pressed fill Graphite. Used once per dialog for the accept action.
- **Secondary:** Paper fill, one-hairline Ink border, Ink text; pressed Wash.
- **Ghost:** no fill, Ink text; pressed Wash. Used for the toast action.
- **Disabled:** not settled. The build fades to 40% opacity, which yields an off-ladder grey; no disabled button ships on a current screen.

### Icon Button
40dp square, 20dp icon centred, no border. Pressed or checked: Wash. The button's text is its accessible name.

### Segmented Control
Icon segments inside a one-hairline Hairline Grey frame. The chosen segment is Wash with an Ink icon; others have Pencil icons.

### Keyboard
56dp keys on a 12-column grid, 8dp apart, Paper with a Hairline Grey border and a Body Strong label. Command keys are labelled with words. Pressed: Ink fill, Paper text. Shift is Wash while it holds and reads Caps when locked. The second layer changes the labels and moves no key.

### Text Entry
Paper panel across the bottom of the screen under a one-hairline Ink rule: a field that shows four lines and scrolls, a secondary Cancel button beside it and the Keyboard below. The field has a one-hairline Ink border, 12dp padding, Body text and a Pencil placeholder. Its caret is Ink and does not blink.

### Folder Tile
48dp, Paper, Hairline Grey border, square. Graphite folder icon, Body name, Meta `[nn]` child count in Pencil at the right. Pressed Wash.

### Page Row and Page Cover
- **Row:** 48dp, Graphite kind icon, Body name, Meta kind (64dp column) and date (96dp, right-aligned) in Pencil; Hairline Grey dividers between rows, inset to the gutters. Pressed Wash.
- **Cover:** square card, Hairline Grey border, Body Strong title wrapped from the top-left at 12dp, Graphite kind icon at the bottom-left. `KIND · DATE` in Meta Pencil below the card.

### Drawing Embed
The scene on Paper with no frame, no wider than the column until it is zoomed. Selected: a one-hairline Ink border, with zoom out, zoom in, fit to width and open as Icon Buttons at the top right, on Paper in a one-hairline Ink border. Other states are one line of Graphite Body text. Open lays the drawing workspace over the whole window, and Done returns to the page.

### Edit Menu
Paper with a one-hairline Ink border, 12dp around its text and 4dp under its buttons, open at one edit at a time. It opens at the range that was tapped; Review, a row in Changes and the step from the edit before open it at the edit's first range. It starts 6dp under that range's first line, at the start of the range, or above the line when there is no room below. It stays inside the column and margin, scrolls with the text and moves no block.
- **Label:** the edit's place among those waiting and its kind, such as `04 / 08 · REPLACE`, in Label Ink. Kinds are INSERT, DELETE and REPLACE, or the number of readings. An accepted edit has no place, so its label is `ACCEPTED`.
- **Diff:** one line for each range, in Body wrapped at 320dp: the text it removes in Strike Red struck through, then the text it adds in Insert Green underlined. Four lines at most, two for each side when both show.
- **Decisions:** Accept and Reject as Icon Buttons at the right. An edit with several readings asks which was meant in Graphite, over a 40dp row for each with its label in Meta Pencil and its added text in Insert Green underlined, then Reject. Tapping a row accepts that reading. An accepted edit has a single Undo, which makes it wait again.

A finger or pen tap on an edit's underline, or within 20dp to either side of its bar's middle and 8dp above or below the bar, opens the menu. A decision moves it to the next edit waiting, and the last one closes it. So does a tap elsewhere on the page or a second one on the same marks. A pen stroke still writes over marked text, and closes the menu.

Accepted edits are written together when the menu closes, so the text changes once, after the review; leaving the page or erasing all strokes closes it too. Reject changes no file and takes effect at once. Accept all in the header accepts every waiting edit with one reading, then closes the menu or moves it to the first edit with several.

### Navigation
The sidebar tree and breadcrumb are covered by the Obsidian Tree and Breadcrumb Above Title rules. The vault row holds a 12dp square: Register Blue while the vault root is open, Ink otherwise.

### Section Heading
Label role: Graphite text, then a Pencil bracket count, 8dp apart.

### Menu, Dialog, Toast
- **Menu:** 200dp, Paper, one-hairline Ink border, 40dp Body rows; closes on choice.
- **Dialog:** up to 480dp, 24dp padding, Title, Graphite Body message, actions right-aligned (primary rightmost, secondary reject).
- **Image picker:** up to 640dp by 720dp, Title and Cancel, one line of Graphite Body state, then 64dp rows: 48dp thumbnail, Body name, Meta path in Pencil. Tapping a row loads that picture and closes.
- **Toast:** bottom-centred, 32dp above the pane edge, Paper with one-hairline Ink border, Body text, optional ghost action. Shown for failures with a Retry action; closes after 6 s.

### Sync Status
Meta Graphite text: NOT SYNCED, CACHED hh:mm, SYNCING, SYNCED hh:mm, OFFLINE · CACHED hh:mm (a date as MMM DD when not today). A solid location mark when synced, hollow when offline, an empty slot otherwise.

## Do's and Don'ts

### Do:
- **Do** keep every interactive target at least 40dp (Tokens.target). The 36dp tree row is the owner-approved exception.
- **Do** draw every divider and border as a hairline (Tokens.hairline) in Hairline Grey, and every popup border in Ink.
- **Do** format counts as `[nn]` using the meta typography role.
- **Do** use one location mark per location indicator, square, 8dp, Register Blue.
- **Do** show pressed and selected state with Wash only. The pressed on-screen key is the exception.
- **Do** route every colour, size and font through Tokens; no literal values in screens.

### Don't:
- **Don't** use rounded corners, shadows, gradients, blur, transitions or animation.
- **Don't** introduce a fifth grey or a tinted background.
- **Don't** use the accent for text, icons, fills, borders or buttons.
- **Don't** put icons in the sidebar tree, or put the breadcrumb in the top bar.
- **Don't** use solid black badges or slabs to carry counts or kinds.
- **Don't** set names or titles using the meta or label typography roles.
