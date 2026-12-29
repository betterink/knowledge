<div align="center">

<h1><img src="docs/images/banner.webp" alt="Knowledge" width="100%"></h1>

**Your Obsidian vault, in your own handwriting.**

An Obsidian workspace for the reMarkable Paper Pro.<br>Write on a note with the pen, and the edit lands in its Markdown.

[Features](#features) · [How it works](#how-it-works) · [Self-hosting](#self-hosting) · [Development](#development)

<img src="docs/images/convert.webp" alt="A word is replaced, a task ticked and a word struck out by pen; the three proposed edits are accepted and the note changes" width="100%">

</div>

## Features

1. **Edit by hand.** Strike out a word and write its replacement, insert text, or tick a task. Tap Convert to turn the ink into Markdown edits.
2. **Comment in the margin.** A handwritten remark becomes a highlight with a footnote.
3. **Stay in control.** You accept or reject each edit from handwriting. When one has more than one reading, the tablet asks which you meant.
4. **Draw.** Open and edit Excalidraw drawings and use the vault's shape libraries.
5. **Browse the vault.** Folders, links, embeds and linked mentions, updated as files change.
6. **Host it yourself.** The server runs next to your vault, with OpenRouter, Anthropic or your own model.

| Margin notes | Drawings |
| --- | --- |
| <img src="docs/images/footnote-margin.webp" alt="Remarks shown in the margin beside the words they are about"> | <img src="docs/images/drawing-workspace.webp" alt="An Excalidraw drawing open for editing on the tablet"> |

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

## Self-hosting

The server runs in Docker Compose beside a vault folder that the host already syncs. Use a Linux host if you can: tablets find it by themselves.

1. Run `cp .env.example .env` and set `VAULT_PATH`, `AI_MULTIMODAL_PROVIDER`, `AI_MULTIMODAL_MODEL` and that provider's API key. On Linux, also set `CONTAINER_USER` to the vault owner's `UID:GID`.
2. Run `docker compose up -d --build --wait`.
3. [Install the app](#installing-on-a-tablet) on the tablet and open it.
4. Pick the server on the Pairing Screen, or type its address. Approve the tablet at `http://127.0.0.1:3000` on the server, compare the fingerprints and enter the code.

> [!IMPORTANT]
> The server edits your notes, so back up the vault first. It also listens on **all IPv4 interfaces** by default. Keep it on a trusted network, or set `BIND_ADDRESS`.

### Installing on a tablet

The app needs a reMarkable Paper Pro with SSH access. [Vellum](https://github.com/vellum-dev/vellum), a community package manager, installs [AppLoad](https://github.com/asivery/rm-appload), which gives the app an icon on the tablet. Both are optional: without them, start the app [over SSH](#tablet). They are third-party software that reMarkable does not support.

1. Enable [developer mode](https://support.remarkable.com/s/article/Developer-mode). This **factory resets the tablet** and deletes files that are not synced, so sync first.
2. Connect the tablet over USB and [set up SSH](https://remarkable.guide/guide/access/ssh.html) with the alias `rm` for `root@10.11.99.1`.
3. On the tablet, install Vellum with the commands in its [installation instructions](https://github.com/vellum-dev/vellum-cli#installation), then run `exec bash --login`.
4. Install and start AppLoad. The last two commands restart the tablet's interface; follow the prompts of the first.

   ```sh
   vellum add appload
   /home/root/xovi/rebuild_hashtable
   /home/root/xovi/start
   ```

5. On the Mac, with the tablet [requirements](#requirements) installed, build and install the app:

   ```sh
   python3 tools/tablet.py build
   python3 tools/tablet.py deploy
   ```

6. On the tablet, add the icon, then open Knowledge from AppLoad:

   ```sh
   mkdir -p /home/root/xovi/exthome/appload/knowledge
   cat > /home/root/xovi/exthome/appload/knowledge/external.manifest.json <<'JSON'
   {
     "name": "Knowledge",
     "application": "/usr/bin/systemd-run",
     "args": ["--collect", "--unit=knowledge-launch", "/home/root/knowledge/current/run-on-tablet.sh", "evdevtablet"],
     "disablesWindowedMode": true
   }
   JSON
   ```

The app takes the place of the tablet's interface, which returns when the app exits, crashes or freezes for 30 seconds. To leave the app at any time, hold the power button for 3 seconds.

AppLoad is off after a restart. Run `/home/root/xovi/start` to bring the icons back. Before a tablet OS update, run `vellum check-os <version>` to see whether the installed packages support it. Afterwards, run `vellum upgrade` and `vellum reenable`, then repeat the last two commands of step 4.

### Your notes stay safe

Edits are merged into the note as it is now, so changes made on another device stay. If the same text changed in both places, the tablet shows a conflict to review, with a copy beside the note. Each replaced version of a note is kept in `.write-recovery` inside the vault; exclude that folder from sync, and keep it while a conflict is open.

If edits stay pending, run `docker compose logs backend`: it says why when the vault is read-only. The vault's filesystem must also be able to swap two files atomically.

<details>
<summary><b>Network and discovery</b></summary>

On Linux, Compose starts discovery alongside Core. The discovery container uses host networking and advertises `DISPLAY_NAME` (default `Knowledge`) and the published port over mDNS on private IPv4 networks. The name and certificate fingerprint are visible to nearby devices. Every `/v1` route requires a paired device token.

Check `docker compose logs discovery` and run `avahi-browse -r _knowledge._tcp` from another host on the same LAN. Allow multicast UDP 5353 and the published HTTPS port on the trusted network. Discovery checks Core every five seconds and withdraws the record if Core becomes unavailable.

Docker Desktop on macOS and Windows runs containers in a VM, so tablets usually do not find the server. Enter the host's LAN address and port on the tablet's pairing screen instead. Pairing then works the same way and is needed once per tablet.

Give the host a fixed LAN address, such as through a DHCP reservation in the router. Set `BIND_ADDRESS` to a specific LAN address to limit access, or to `127.0.0.1` for local use without discovery. To check the server, run `curl -kf https://127.0.0.1:8080/health` with the configured address and port.

</details>

<details>
<summary><b>Managing devices</b></summary>

Core serves `/admin/*` without authentication on `ADMIN_PORT` (default 8081). The port listens on `ADMIN_HOST`, which is `127.0.0.1` outside Docker. The image listens on all container interfaces, and Compose does not publish the port. Run `docker compose exec backend pair` to issue a pairing code, `docker compose exec backend devices list` to list paired devices and `docker compose exec backend devices revoke <device_id>...` to revoke one or more. The Devices page of the workspace client approves or rejects tablets that ask to pair, shows the code and fingerprint of an approved one, and lists and revokes paired devices. Its server calls the admin port at `CORE_ADMIN_URL`, which defaults to `http://127.0.0.1:8081`.

Compose serves the workspace client on `http://127.0.0.1:3000` of the host only. Set `WORKSPACE_PORT` to change the port. From another machine, run `ssh -L 3000:127.0.0.1:3000 <host>` and open `http://127.0.0.1:3000`.

The tablet accepts only the certificate of the instance it is paired with.

</details>

<details>
<summary><b>Stored data and updates</b></summary>

Compose keeps the TLS key, certificate and SQLite database in the `backend-identity` volume, which survives `docker compose down`. Keep the same Compose project name across redeployments. Use a separate project name for each deployment on a shared Docker host. The `CONTAINER_USER` must stay consistent so it can read the private keystore.

The index updates on file events and on a full rescan every `VAULT_RESCAN_SECONDS` (default 60). `GET /v1/events` streams each change as a server-sent event with consecutive revisions. A client that sees a revision gap has missed changes and reloads `/v1/manifest` or `/v1/workspace`.

</details>

## Development

`just` lists every recipe. `just check` runs the backend and tablet checks. `just preview` opens the tablet app in a Mac window, where it pairs with your server like a tablet.

### Requirements

1. macOS with Homebrew `qt`, `cmake` and clang-format 23.x on `PATH`, plus Homebrew `llvm` 23.x for clang-tidy.
2. Docker Desktop (tablet build).
3. JDK 21 (backend).
4. SSH alias `rm` for the tablet.
5. Node 20 or later and pnpm (workspace client).
6. `just`, `uv` and `jq`.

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
| `client/tablet/toolkit/lifecycle/` | Tells systemd that the app still responds, and exits when the power button is held (`rm::lifecycle`) |
| `client/tablet/toolkit/network/` | HTTP(S) client over Qt Network (`rm::network`) |
| `client/tablet/toolkit/discovery/` | Core instances on the LAN, found over multicast DNS (`rm::discovery`) |
| `client/tablet/toolkit/storage/` | SQLite database with versioned migrations, statically linked (`rm::storage`) |
| `client/tablet/toolkit/ink/` | Stroke storage, pen and eraser tools (`rm::ink`) |
| `client/tablet/toolkit/markdown/` | Markdown block rendering (`rm::markdown`) |
| `client/tablet/toolkit/excalidraw/` | Excalidraw scenes, canvas and shape libraries (`rm::excalidraw`) |
| `client/tablet/toolkit/examples/interaction-benchmark/` | Scroll, drag, pen and typing test app for comparing display modes |
| `client/tablet/api/` | C++ API models generated from core's serializers (`rm::api`). Regenerate with `cd core && ./gradlew generateClientModels` |
| `client/tablet/deploy/` | SDK container, SDK candidate and on-device launcher |
| `client/workspace/` | Next.js workspace client for managing paired devices; `src/shared/ui/` holds its design system |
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

`run` stops Xochitl and restores it when the app exits, crashes or freezes for 30 seconds. See `client/tablet/toolkit/display/DISPLAY.md` for display-bridge limitations.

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

## License

[Apache 2.0](LICENSE). Bundled fonts, icons and md4c keep their own licenses, stored beside them.
