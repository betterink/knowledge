# Product

<!-- impeccable:product-schema 1 -->

## Platform

embedded: Qt Quick (QML + C++) on the reMarkable Paper Pro. Not web, iOS or Android.

## Users

One owner of an Obsidian vault, self-hosting the backend. Away from the desk, they pick up the tablet to find, read and handwrite into their own notes.

## Product Purpose

Brings an Obsidian vault onto e-ink with folders, titles and links intact. Reading and navigation ship first. Pen capture (handwritten notes, sketches, annotations synced back into the vault) follows.

## Positioning

The vault stays plain Obsidian on disk. The tablet reads it through a self-hosted backend rather than a separate cloud or note format.

## Operating Context

1. The backend indexes the vault and serves `/v1/workspace`, `/v1/manifest`, `/v1/events` and `/v1/files`.
2. The tablet caches the workspace in SQLite and shows it before the network answers.
3. The macOS preview is a development tool, not a target.

## Capabilities and Constraints

1. Target device: reMarkable Paper Pro, 11.8 in, 1620x2160, 229 ppi, colour e-ink. Fixed.
2. Offline-first: the vault stays usable from the local cache when the server is unreachable. Fixed.
3. Every control works with a fingertip and with the pen. Fixed.
4. Software rotation in quarter turns (`RotatedSurface`).
5. Undecided: write-back from the tablet, search, file previews.

## Product Principles

1. Reading first: navigation gets out of the way of the note.
2. The vault is the source of truth; the tablet never invents its own format.
3. Works offline the same as online, and says which one it is.
4. Built for the panel: what renders cleanly on e-ink wins over what looks good on an LCD.
