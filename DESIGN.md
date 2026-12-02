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
  scrim: "#ffffffb3"
typography:
  title:
    fontFamily: "Geist"
    fontSize: "24px"
    fontWeight: 600
    letterSpacing: "0em"
  body:
    fontFamily: "Geist"
    fontSize: "16px"
    fontWeight: 400
    letterSpacing: "0em"
  body-strong:
    fontFamily: "Geist"
    fontSize: "16px"
    fontWeight: 500
    letterSpacing: "0em"
  nav:
    fontFamily: "Geist"
    fontSize: "15px"
    fontWeight: 400
    letterSpacing: "0em"
  nav-strong:
    fontFamily: "Geist"
    fontSize: "15px"
    fontWeight: 500
    letterSpacing: "0em"
  meta:
    fontFamily: "Geist Mono"
    fontSize: "12px"
    fontWeight: 400
    letterSpacing: "0em"
  label:
    fontFamily: "Geist Mono"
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
---

# Design System: knowledge

## Overview

**Creative North Star: "The Well-Set Index"**

The vault reads like the index of a carefully typeset book: black Geist on pure white, quiet density, hierarchy carried by weight, size and grey rather than by boxes or colour. The panel is reMarkable Paper Pro colour e-ink (1620x2160, 229 ppi), so every decision is made for a reflective, slow-refreshing surface: flat ink, hairlines, no motion, no soft edges.

One blue square says "you are here". It marks the current tree row, the last breadcrumb segment and a live sync state, and it is the only chromatic element in the system. Registration ticks where panel rules meet are the print-shop signature that makes the shell feel set rather than rendered.

All dimensions are in design units (dp). 1dp = short side / 900, so `Tokens.scale = max(0.65, min(w, h) / 900)`; on the Paper Pro, 1dp is 1.8 device px. Frontmatter `px` values are dp.

**Key Characteristics:**
- Pure white ground, black text, four greys, one accent.
- Square corners everywhere; borders are hairlines.
- Geist for words, Geist Mono for data.
- Lucide line icons drawn as vector Shapes at one stroke weight.
- No shadows, gradients, blur, transitions or animation.
- Every control is at least 40dp for fingertip and pen.

## Colors

A printed page: paper, ink, a short grey ladder, and one register blue.

### Primary
- **Register Blue** (accent): the location marker only. Mapped to ink when `Tokens.monochrome` is set, so it degrades to a black square on monochrome panels.

### Neutral
- **Paper** (paper): every background, including popups, tiles and cards.
- **Ink** (ink): primary text, icons on controls, primary button fill, popup borders, registration ticks.
- **Graphite** (ink-secondary): breadcrumb parents, section heading text, dialog message, sync status, content-pane icons, primary button pressed fill.
- **Pencil** (ink-meta): meta data (counts, kinds, dates, `/` separators, `+N` cues, empty-state text), tree chevrons, unselected segment icons.
- **Hairline Grey** (rule): dividers, column rules, tree indent guides, tile and card borders, segmented-control frame, folder-note underline.
- **Wash** (wash): selected tree row, checked segment, and every pressed state.
- **Scrim** (scrim): 70% paper over the screen behind a modal dialog.

### Named Rules
**The Four Greys Rule.** Greys are exactly Graphite, Pencil, Hairline Grey and Wash. No new grey, no opacity tint that produces one.

**The One Square Rule.** The accent appears only as a square location mark: one per location indicator (current tree row, current breadcrumb segment, sync state), plus the vault-row square while the vault root is open. It never fills a button, a text run, an icon or a border.

**The Pure Ground Rule.** The ground is #ffffff. No off-white, cream or tinted surface.

## Typography

**Body Font:** Geist (Regular 400, Medium 500, SemiBold 600), bundled.
**Label/Mono Font:** Geist Mono (Regular 400), bundled.

**Character:** A neutral grotesk for names and titles, a monospace for anything that is data. The pairing reads like an index: words in the column, numbers in the margin.

### Hierarchy
- **Title** (600, 24dp): the open folder's name in the content pane; dialog titles.
- **Body** (400, 16dp): page names in lists, folder tile names, menu items, toast text, dialog message.
- **Body Strong** (500, 16dp): button labels, vault name, page-cover titles.
- **Nav** (400, 15dp): tree rows, breadcrumb parents and separators.
- **Nav Strong** (500, 15dp): the selected tree row and the current breadcrumb segment.
- **Meta** (Mono 400, 12dp): counts, file kinds (NOTE, DRAWING, PDF), dates (NOV 28; NOV 28, 2025), sync status (SYNCED hh:mm), `+N` overflow.
- **Label** (Mono 400, 11dp, uppercase, 0.08em tracking): section headings (FOLDERS, PAGES) and their counts.

**Open item:** Label (11dp) and Meta (12dp) text in Pencil (#6b6b6b) is unverified on the physical Paper Pro panel. Until it is checked on device, do not set smaller or lighter text than these.

Font size is rounded to whole device px at render time. Text is plain, single-line and elided at the right unless the role wraps (titles, dialog text, cover titles).

### Named Rules
**The Bracket Count Rule.** Counts are Geist Mono, zero-padded to two digits, in square brackets: `[06]`, `[12]`.

**The Mono Is Data Rule.** Geist Mono sets only data: counts, kinds, dates, sync state, section labels. Names and titles are always Geist.

## Layout

Two panes under a single toolbar rule.

1. **Sidebar:** 260dp wide in portrait, 300dp in landscape, separated by a vertical hairline. Top: a 56dp vault row (12dp square, vault name). Middle: the folder tree. Bottom: a hairline, a 36dp sync-status line, and a row of 40dp icon buttons (refresh, rotate, more).
2. **Toolbar:** 56dp high across the content pane, holding only the list/grid segmented control at the right, 16dp from the edge. A full-width hairline sits at 56dp.
3. **Content pane:** 24dp gutters. Breadcrumb first, directly above the folder title. Then FOLDERS [nn] with 48dp tiles in columns of at least 180dp, 8dp gaps. Then PAGES [nn] as a 48dp-row list or as square covers in columns of at least 160dp, 16dp gaps.
4. **Registration ticks** sit where the sidebar rule crosses the toolbar rule and the footer rule.

Spacing steps are 4, 8, 12, 16, 24, 32dp. Section gaps: 24dp before FOLDERS, 32dp before PAGES, 12dp from a heading to its content.

Rotation is software quarter turns. The tree and content are long scroll views with no bounce; a static `+N` cue with a hairline marks rows hidden below the fold.

### Named Rules
**The Breadcrumb Above Title Rule.** The breadcrumb lives in the content pane, immediately above the folder title, never in the top bar. Parents read Graphite in Nav; the current segment reads Ink in Nav Strong with a location mark. Long paths collapse the middle to `…`, then elide the root, then the current segment.

**The Obsidian Tree Rule.** The sidebar tree is text only: no file or folder icons. Folders come before files and carry a 14dp Pencil chevron; files have none. Rows are 36dp, indented 16dp per level from a 20dp inset, with Hairline Grey indent guides. Selection is a Wash row in Nav Strong with a location mark at the right. A folder with a folder note gets a Hairline Grey underline under its name, and its note is not listed separately. Tapping left of the name toggles; tapping the name opens.

## Elevation & Depth

The system is flat. There are no shadows, gradients or blur. Depth is stated by borders: popups (menu, dialog, toast) are Paper with a one-hairline Ink border; in-page containers (tiles, covers, segmented control) use a Hairline Grey border. A modal dialog lays the Scrim over the screen behind it.

### Named Rules
**The Flat Ink Rule.** Nothing casts a shadow and nothing animates. State changes are a single redraw: pressed is Wash, selected is Wash plus weight.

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

### Folder Tile
48dp, Paper, Hairline Grey border, square. Graphite folder icon, Body name, Meta `[nn]` child count in Pencil at the right. Pressed Wash.

### Page Row and Page Cover
- **Row:** 48dp, Graphite kind icon, Body name, Meta kind (64dp column) and date (96dp, right-aligned) in Pencil; Hairline Grey dividers between rows, inset to the gutters. Pressed Wash.
- **Cover:** square card, Hairline Grey border, Body Strong title wrapped from the top-left at 12dp, Graphite kind icon at the bottom-left. `KIND · DATE` in Meta Pencil below the card.

### Navigation
The sidebar tree and breadcrumb are covered by the Obsidian Tree and Breadcrumb Above Title rules. The vault row holds a 12dp square: Register Blue while the vault root is open, Ink otherwise.

### Section Heading
Label role: Graphite text, then a Pencil bracket count, 8dp apart.

### Menu, Dialog, Toast
- **Menu:** 200dp, Paper, one-hairline Ink border, 40dp Body rows; closes on choice.
- **Dialog:** up to 480dp, 24dp padding, Title, Graphite Body message, actions right-aligned (primary rightmost, secondary reject).
- **Toast:** bottom-centred, 32dp above the pane edge, Paper with one-hairline Ink border, Body text, optional ghost action. Shown for failures with a Retry action; closes after 6 s.

### Sync Status
Meta Graphite text: NOT SYNCED, CACHED hh:mm, SYNCING, SYNCED hh:mm, OFFLINE · CACHED hh:mm (a date as MMM DD when not today). A solid location mark when synced, hollow when offline, an empty slot otherwise.

## Do's and Don'ts

### Do:
- **Do** keep every interactive target at least 40dp (Tokens.target). The 36dp tree row is the owner-approved exception.
- **Do** draw every divider and border as a hairline (Tokens.hairline) in Hairline Grey, and every popup border in Ink.
- **Do** format counts as `[nn]` in Geist Mono.
- **Do** use one location mark per location indicator, square, 8dp, Register Blue.
- **Do** show pressed and selected state with Wash only.
- **Do** route every colour, size and font through Tokens; no literal values in screens.

### Don't:
- **Don't** use rounded corners, shadows, gradients, blur, transitions or animation.
- **Don't** introduce a fifth grey or a tinted background.
- **Don't** use the accent for text, icons, fills, borders or buttons.
- **Don't** put icons in the sidebar tree, or put the breadcrumb in the top bar.
- **Don't** use solid black badges or slabs to carry counts or kinds.
- **Don't** set names or titles in Geist Mono.
