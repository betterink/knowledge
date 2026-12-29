<div align="center">

<h1><img src="docs/images/banner.webp" alt="Knowledge" width="100%"></h1>

**Your Obsidian vault, in your own handwriting.**

An Obsidian workspace for the reMarkable Paper Pro.<br>Write on a note with the pen, and the edit lands in its Markdown.

[Features](#features) · [How it works](#how-it-works) · [Quick start](#quick-start) · [Self-hosting](#self-hosting) · [Development](#development)

</div>

## Features

1. **Edit by hand.** Strike out a word and write its replacement, insert text, or tick a task. Tap Convert to turn the ink into a Markdown edit.
2. **Comment in the margin.** A handwritten remark becomes a highlight with a footnote.
3. **Stay in control.** When an edit has more than one reading, the tablet asks which one was meant.
4. **Draw.** Open and edit Excalidraw drawings and use the vault's shape libraries.
5. **Browse the vault.** Folders, links, embeds and linked mentions, updated as files change.
6. **Host it yourself.** The backend runs next to the vault, with OpenRouter, Anthropic or your own model. The vault is read-only until you [allow writes](#writing-to-the-vault).

### Example

<img src="docs/images/handwritten-edit.png" alt="A note reading Book the hall in March, with March struck out and May handwritten above it" width="560">

This ink, from the [`joined-month`](dataset/recognition/joined-month/expected.json) recognition case, stands for one edit:

```diff
-Book the hall in March.
+Book the hall in May.
```

## How it works

```mermaid
flowchart LR
    tablet["Tablet app<br>Qt Quick"] <-->|"HTTPS and events"| core["Core<br>Kotlin + Ktor"]
    core <--> vault[("Obsidian vault")]
    core -->|"ink to recognise"| model["AI model"]
    workspace["Workspace client<br>Next.js"] -->|"pairing and devices"| core
```

1. The tablet finds Core on the local network and pairs with it once.
2. Core indexes the vault, serves its files and streams every change.
3. Converted ink goes to the model. Core checks the answer against the note before anything is applied.

## Quick start

To try the tablet app in a Mac window, install the [requirements](#requirements) for the tablet and backend, then run:

```sh
just demo            # VAULT_PATH from .env, else a sample vault
just demo <vault>    # your own vault folder
```

Converting ink needs `AI_MULTIMODAL_MODEL` and the provider's API key, from the shell or `.env` (see step 2 of [Self-hosting](#self-hosting)). By default the demo keeps converted edits pending and does not change the vault.

To use it with a tablet, [self-host](#self-hosting) the backend, then [build and run](#tablet) the app on the device.

## Self-hosting

The backend runs in Docker Compose and serves a vault folder that the host already syncs. The vault is mounted read-only by default.

You need:

1. Docker with Compose. A Linux host is recommended, because automatic discovery needs one.
2. A host that stays on and keeps its LAN address, such as through a DHCP reservation in the router.
3. The published HTTPS port (default 8080) open to the local network, and UDP 5353 for discovery.
4. For AI features, an OpenRouter or Anthropic API key, or a self-hosted model.

To set it up:

1. `cp .env.example .env`
2. Set `VAULT_PATH` in `.env` to the vault folder. If the vault is not world-readable, also set `CONTAINER_USER` to its owner's `UID:GID`. Set `AI_MULTIMODAL_MODEL`, and optionally `AI_MULTIMODAL_PROVIDER` (`openrouter` by default, or `anthropic`). Set `OPENROUTER_API_KEY` and/or `ANTHROPIC_API_KEY` for every provider a role uses. The backend starts without them, logs which are missing, and AI calls for an unconfigured role fail with 503.
3. Choose the network binding. The default `BIND_ADDRESS=0.0.0.0` publishes HTTPS on **all IPv4 interfaces**, including public interfaces. Restrict access to trusted networks or set `BIND_ADDRESS` to a specific LAN address. Use `127.0.0.1` for local-only operation without discovery. Existing explicit bindings remain in effect.
4. Run `docker compose up -d --build --wait`.
5. Run `curl -kf https://127.0.0.1:8080/health` as a local check of the self-signed HTTPS endpoint. Substitute the configured address and port for a specific binding. The response includes `status` and `instance_id`.


### Pairing a tablet

The app connects to the default instance saved in its database, `/home/root/.local/share/knowledge/knowledge.db` on the tablet. With no saved instance it opens the Pairing Screen, which lists the instances found on the network and accepts a typed address. Approve the tablet in the workspace or run `pair` on the server, compare the fingerprints, then enter the code.

The tablet accepts only the certificate of the instance it is paired with. `just demo` hands the preview a ready-made connection to its own backend.

### Network and discovery

On Linux, Compose starts discovery alongside Core. The discovery container uses host networking and advertises `DISPLAY_NAME` (default `Knowledge`) and the published port over mDNS on private IPv4 networks. The name and certificate fingerprint are visible to nearby devices. Every `/v1` route requires a paired device token.

Check `docker compose logs discovery` and run `avahi-browse -r _knowledge._tcp` from another host on the same LAN. Allow multicast UDP 5353 and the published HTTPS port on the trusted network. Discovery checks Core every five seconds and withdraws the record if Core becomes unavailable.

Docker Desktop on macOS and Windows runs containers in a VM, so tablets usually do not find the server. Enter the host's LAN address and port on the tablet's pairing screen instead. Pairing then works the same way and is needed once per tablet.

### Managing devices

Core serves `/admin/*` without authentication on `ADMIN_PORT` (default 8081). The port listens on `ADMIN_HOST`, which is `127.0.0.1` outside Docker. The image listens on all container interfaces, and Compose does not publish the port. Run `docker compose exec backend pair` to issue a pairing code, `docker compose exec backend devices list` to list paired devices and `docker compose exec backend devices revoke <device_id>...` to revoke one or more. The Devices page of the workspace client approves or rejects tablets that ask to pair, shows the code and fingerprint of an approved one, and lists and revokes paired devices. Its server calls the admin port at `CORE_ADMIN_URL`, which defaults to `http://127.0.0.1:8081`.

Compose serves the workspace client on `http://127.0.0.1:3000` of the host only. Set `WORKSPACE_PORT` to change the port. From another machine, run `ssh -L 3000:127.0.0.1:3000 <host>` and open `http://127.0.0.1:3000`.

### Stored identity

Compose keeps the TLS key, certificate and SQLite database in the `backend-identity` volume, which survives `docker compose down`. Keep the same Compose project name across redeployments. Use a separate project name for each deployment on a shared Docker host. The `CONTAINER_USER` must stay consistent so it can read the private keystore.

### Writing to the vault

By default, applied conversions stay pending, drawing saves answer 409 and the vault is never changed. To allow writes:

1. Back up the vault and try a copy of it first. Publication needs a filesystem that can atomically exchange two files. Notes stay pending where it cannot.
2. Set `CONTAINER_USER` to the vault owner's `UID:GID`, `VAULT_READ_ONLY=false` and `CONVERSION_PUBLICATION_HELPER=/usr/local/bin/vault-exchange` in `.env`.
3. Run `docker compose up -d --build --wait`.

The backend keeps each replaced version in `.write-recovery` inside the vault, except that copies of drawing and library versions it wrote itself go after 10 minutes. It writes unresolved conflicts to `<note>.conflict-<id>.md`. Exclude `.write-recovery` from sync. Keep it while any conflict is open.

To return to read-only:

1. Run `docker compose restart backend` and check `docker compose logs backend` for `Publication stays unsettled`. The restart settles interrupted edits, which needs a writable vault.
2. Remove both settings from `.env` and run `docker compose up -d --wait`. Receipts and open conflicts are kept.

The index updates on file events and on a full rescan every `VAULT_RESCAN_SECONDS` (default 60). `GET /v1/events` streams each change as a server-sent event with consecutive revisions. A client that sees a revision gap has missed changes and reloads `/v1/manifest` or `/v1/workspace`.

## Development

`just` lists every recipe. `just check` runs the backend and tablet checks.

### Requirements

1. macOS with Homebrew `qt`, `cmake` and clang-format 23.x on `PATH`, plus Homebrew `llvm` 23.x for clang-tidy.
2. Docker Desktop (tablet build).
3. JDK 21 (backend).
4. SSH alias `rm` for the tablet.
5. Node 20 or later and pnpm (workspace client).
6. `uv` (`just dev`).
7. `just`, and `jq` (`just demo`).

### Repository layout

| Directory | Contents |
| --- | --- |
| `client/tablet/app/` | Qt Quick tablet application (QML module `KnowledgeApp`); `main.cpp` wires dependencies |
| `client/tablet/app/ui/` | `Main.qml` window shell and app-wide overlays |
| `client/tablet/app/<feature>/` | One domain: `screens/` QML views, `stores/` C++ state exposed to QML |
| `client/tablet/toolkit/` | Reusable tablet modules; `rm::toolkit` links all of them |
| `client/tablet/toolkit/interaction/` | Ink, pen navigation, pinch gesture and QML components (`rm::interaction`) |
| `client/tablet/toolkit/display/` | Panel drawing modes and ghost cleanup, tied to a verified vendor library (`rm::display`) |
| `client/tablet/toolkit/design/` | `Ink.Design` QML module (`rm::design`): tokens, Geist, OpenMono and Excalifont fonts, Lucide icons and controls; `InkDesign::install` registers it |
| `client/tablet/toolkit/network/` | HTTP(S) client over Qt Network (`rm::network`) |
| `client/tablet/toolkit/discovery/` | Core instances on the LAN, found over multicast DNS (`rm::discovery`) |
| `client/tablet/toolkit/storage/` | SQLite database with versioned migrations, statically linked (`rm::storage`) |
| `client/tablet/toolkit/ink/` | Stroke storage, pen and eraser tools (`rm::ink`) |
| `client/tablet/toolkit/markdown/` | Markdown block rendering (`rm::markdown`) |
| `client/tablet/toolkit/excalidraw/` | Excalidraw scenes, canvas and shape libraries (`rm::excalidraw`) |
| `client/tablet/toolkit/examples/interaction-benchmark/` | Scroll, drag, pen and typing test app for comparing display modes |
| `client/tablet/api/` | C++ API models generated from core's serializers (`rm::api`). Regenerate with `cd core && ./gradlew generateClientModels` |
| `client/tablet/deploy/` | SDK container, SDK candidate and on-device launcher |
| `client/workspace/` | Next.js workspace client for managing paired devices and inspecting recognition evaluation runs; `src/shared/ui/` holds its design system |
| `core/` | Kotlin + Ktor backend (Gradle) |
| `tools/` | Host-side build, test and deploy scripts |

### Tablet

```sh
python3 tools/tablet.py test                  # Mac build and native tests
python3 tools/tablet.py preview               # Mac preview window
python3 tools/tablet.py build                 # SDK container build -> dist/<app>.tar.gz
python3 tools/tablet.py deploy                # install to /home/root/knowledge
python3 tools/tablet.py run --pen-input evdevtablet
python3 tools/tablet.py stop
```

`just dev [vault]` runs the app with live QML through [theatre](https://github.com/betterink/theatre): on the tablet when it answers over ssh at `THEATRE_TABLET` (default: the USB address `root@10.11.99.1`), otherwise in a Mac window, with the viewer open in a browser. `theatre.toml` describes the project.

`preview`, `deploy`, `run`, `stop` and `logs` take `--app interaction-benchmark` to target the benchmark instead of `knowledge`.

`run` stops Xochitl for a 10-minute session and restores it on exit. See `client/tablet/toolkit/display/DISPLAY.md` for display-bridge limitations.

### Backend

```sh
cd core
./gradlew build   # compile, test, ktlint
export AI_MULTIMODAL_MODEL=... OPENROUTER_API_KEY=...
export AI_MULTIMODAL_PROVIDER=anthropic ANTHROPIC_API_KEY=...   # optional: call Anthropic directly
export AI_MULTIMODAL_PROVIDER=selfhosted SELF_HOSTED_BASE_URL=http://localhost:11434/v1   # optional: or call your own OpenAI-compatible server
./gradlew run     # https://localhost:8080/health
./gradlew ktlintFormat
```

The backend keeps its TLS identity and SQLite database (`knowledge.db`) in `secrets/identity` relative to its working directory. Set `IDENTITY_DIR` to override it.

Applied conversions stay pending unless `CONVERSION_PUBLICATION_HELPER` names the built `vault-exchange` helper.

<details>
<summary><b>Backend layout rules</b></summary>

`core/src/main/kotlin/ink/knowledge/` is split by role, then by domain. `ArchitectureTest` enforces these rules, and a failure names the broken rule and its fix.

| Folder | Holds |
| --- | --- |
| `controller/<domain>/` | Ktor routes. They call services and return models. |
| `service/<domain>/` | Services only. |
| `repository/<domain>/` | SQL for one domain: queries, row encoding, transactions. Services call it. |
| `util/<domain>/` | Pure helpers: parsers, evaluators, lookups built per call. |
| `models/<domain>/` | `@Serializable` types visible outside their file, and other domain types. |
| `configuration/properties/` | `@Serializable` config read from `application.conf`. |

A service is a long-lived class that the app builds once through DI. Every service:

1. Lives in `service/<domain>/<Name>Service.kt` as the file's only non-private top-level declaration.
2. Is provided in `DependencyConfig.kt`.
3. Has a `<Name>ServiceTest`.
4. Declares no `@Serializable` types.

Services and repositories keep their data, enum, sealed and value classes private; shared ones live in `models/<domain>/` or `enums/<domain>/`.

A class built per call is a util, not a service. `models/`, `util/` and `enums/` never import `service/`, `controller/` or `configuration/`.

</details>

### Recognition cases

Run `just evaluate-recognition` to replay the directories in `dataset/recognition/`. Scripted mode feeds the labels through verification and scoring. Use `just evaluate-recognition scripted corpus intent:may_ask` or `just evaluate-recognition scripted corpus style:cursive` to filter. Replace `scripted` with `live` for one model call per matching case. The seeded suite remains available through `just evaluate-recognition scripted 1 2`.

<details>
<summary><b>Add a recognition case</b></summary>

1. Create a scratch directory named for the case. Save a short Markdown note as UTF-8 `note.txt`. Use a single viewport with paragraphs, headings or tasks.
2. Run `just capture-recognition <directory>`. Inspect `layout.png` and the printed candidate IDs and bounds. Coordinates start at the top left. The desktop canvas offers words, gaps after words and checkboxes.
3. Write a JSON array of strokes for each group. Each stroke contains at least two points in `[x, y, elapsedMs, pressure]` order. Use one clock starting at zero across groups, integer milliseconds and pressure between zero and one. For example, `[[[40,93,0,0.2],[63,94,65,0.3],[92,92,130,0]]]` draws one stroke.
4. Run `just capture-recognition <directory> <paths.json> [more-paths.json ...]`. Each file becomes a group in order. Review `preview.png` and the IDs in `request.json`.
5. Write `expected.json` independently. See [a replacement](dataset/recognition/joined-month/expected.json) and [an ambiguous edit](dataset/recognition/halfway-line/expected.json). Account for every stroke in each reading. Include the complete resulting Markdown with its final newline when present.
6. Copy only `note.txt`, `request.json`, `preview.png` and `expected.json` into `dataset/recognition/<case-name>/`. Run `just backend-check` to verify every reading. Run `just evaluate-recognition` and open `just workspace` to inspect the trace.

</details>

## License

[`client/tablet/toolkit/`](client/tablet/toolkit/LICENSE) is licensed under Apache 2.0.
