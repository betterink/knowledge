# knowledge

Obsidian-backed knowledge base for the reMarkable Paper Pro.

| Directory | Contents |
| --- | --- |
| `client/tablet/app/` | Qt Quick tablet application (QML module `KnowledgeApp`); `main.cpp` wires dependencies |
| `client/tablet/app/ui/` | `Main.qml` window shell and app-wide overlays |
| `client/tablet/app/<feature>/` | One domain: `screens/` QML views, `stores/` C++ state exposed to QML |
| `client/tablet/toolkit/` | Reusable tablet modules; `rm::toolkit` links all of them |
| `client/tablet/toolkit/interaction/` | Ink, pen navigation, display control and QML components (`rm::interaction`) |
| `client/tablet/toolkit/design/` | `Ink.Design` QML module (`rm::design`): tokens, Geist and OpenMono fonts, Lucide icons and controls; `InkDesign::install` registers it |
| `client/tablet/toolkit/network/` | HTTP(S) client over Qt Network (`rm::network`) |
| `client/tablet/toolkit/storage/` | SQLite database with versioned migrations, statically linked (`rm::storage`) |
| `client/tablet/toolkit/examples/interaction-benchmark/` | Scroll, drag and pen test app for comparing display modes |
| `client/tablet/api/` | C++ API models generated from core's serializers (`rm::api`). Regenerate with `cd core && ./gradlew generateClientModels` |
| `client/tablet/deploy/` | SDK container, SDK candidate and on-device launcher |
| `core/` | Kotlin + Ktor backend (Gradle) |
| `docs/adr/` | Architecture decision records |
| `tools/` | Host-side build, test and deploy scripts |

## Requirements

1. macOS with Homebrew `qt`, `cmake` and clang-format 23.x on `PATH`.
2. Docker Desktop (tablet build).
3. JDK 21 (backend).
4. SSH alias `rm` for the tablet.

## Tablet

```sh
python3 tools/tablet.py test                  # Mac build and native tests
python3 tools/tablet.py preview               # Mac preview window
python3 tools/tablet.py build                 # SDK container build -> dist/<app>.tar.gz
python3 tools/tablet.py deploy                # install to /home/root/knowledge
python3 tools/tablet.py run --pen-input evdevtablet --server https://host:8080
python3 tools/tablet.py stop
```

`preview`, `deploy`, `run`, `stop` and `logs` take `--app interaction-benchmark` to target the benchmark instead of `knowledge`.

`run` stops Xochitl for a 10-minute session and restores it on exit. See `client/tablet/toolkit/interaction/DISPLAY.md` for display-bridge limitations.

The app reads the backend URL from `KNOWLEDGE_SERVER` and stores its database at `/home/root/.local/share/knowledge/knowledge.db` on the tablet.

## Backend

```sh
cd core
./gradlew build   # compile, test, ktlint
export AI_OCR_MODEL=... AI_CLASSIFICATION_MODEL=... AI_MULTIMODAL_MODEL=... OPENROUTER_API_KEY=...
export AI_MULTIMODAL_PROVIDER=anthropic ANTHROPIC_API_KEY=...   # optional: route a role to Anthropic directly
export DATABASE_PASSWORD=...  # for the local knowledge database and user
./gradlew run     # https://localhost:8080/health
./gradlew ktlintFormat
```

For a host run, the default JDBC URL is `jdbc:postgresql://127.0.0.1:5432/knowledge` and the default database user is `knowledge`. Set `DATABASE_JDBC_URL` and `DATABASE_USER` to use a different connection. Set `IDENTITY_DIR` to override `secrets/identity` relative to the backend's working directory.

### Backend layout

`core/src/main/kotlin/ink/knowledge/` is split by role, then by domain. `ArchitectureTest` enforces these rules, and a failure names the broken rule and its fix.

| Folder | Holds |
| --- | --- |
| `controller/<domain>/` | Ktor routes. They call services and return models. |
| `service/<domain>/` | Services only. |
| `util/<domain>/` | Pure helpers: parsers, evaluators, lookups built per call. |
| `models/<domain>/` | `@Serializable` types visible outside their file, and other domain types. |
| `configuration/properties/` | `@Serializable` config read from `application.conf`. |

A service is a long-lived class that the app builds once through DI. Every service:

1. Lives in `service/<domain>/<Name>Service.kt` as the file's only non-private top-level declaration.
2. Is provided in `DependencyConfig.kt`.
3. Has a `<Name>ServiceTest`.
4. Declares no `@Serializable` types.

A class built per call is a util, not a service. `models/`, `util/` and `enums/` never import `service/`, `controller/` or `configuration/`.

## Self-hosting

The backend runs in Docker Compose and serves a vault folder that the host already syncs. The vault is mounted read-only.

1. `cp .env.example .env`
2. Set `VAULT_PATH` in `.env` to the vault folder. If the vault is not world-readable, also set `CONTAINER_USER` to its owner's `UID:GID`. Set `AI_<ROLE>_MODEL` for `OCR`, `CLASSIFICATION` and `MULTIMODAL`, and optionally `AI_<ROLE>_PROVIDER` (`openrouter` by default, or `anthropic`). Set `OPENROUTER_API_KEY` and/or `ANTHROPIC_API_KEY` for every provider a role uses. The backend starts without them, logs which are missing, and AI calls for an unconfigured role fail with 503.
3. Set `POSTGRES_PASSWORD` in `.env` for the bundled PostgreSQL service. Keep the same password when reusing an initialized database volume.
4. Run `docker compose up -d --build --wait`.
5. Run `curl -kf https://127.0.0.1:8080/health` as a local check of the self-signed HTTPS endpoint. Use your `PORT` if changed. The response includes `status` and `instance_id`.
6. For LAN access, set `BIND_ADDRESS=0.0.0.0` and rerun `docker compose up -d`. Clients that can reach this port can currently read the vault.

Compose keeps the TLS key and certificate in `backend-identity` and PostgreSQL data in `postgres-data`. Both named volumes survive `docker compose down`. Keep the same Compose project name across redeployments. Use a separate project name for each deployment on a shared Docker host. The `CONTAINER_USER` must stay consistent so it can read the private keystore.

Tablet certificate pinning is tracked in [ENG-85](https://linear.app/dawad/issue/ENG-85). `just demo` and the tablet currently require a certificate the client trusts.

The index updates on file events and on a full rescan every `VAULT_RESCAN_SECONDS` (default 60). `GET /v1/events` streams each change as a server-sent event with consecutive revisions. A client that sees a revision gap has missed changes and reloads `/v1/manifest` or `/v1/workspace`.
