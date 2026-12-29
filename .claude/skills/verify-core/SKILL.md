---
name: verify-core
description: Launch and drive the knowledge core Ktor HTTPS service (core/) against a disposable seeded Obsidian vault, and capture HTTPS evidence. Use to prove behavior of /health, /v1/workspace (tree, titles, folder notes, links), /v1/manifest (live index, file hashes), /v1/events (change stream) or /v1/files (bytes, ETag, Range, path policy) after a change in core/.
---

# Verify core

`core/` reads an Obsidian vault from `VAULT_ROOT` and serves it over HTTPS. `verify.sh` uses `curl --insecure` against the disposable server's self-signed certificate. The tablet app (`client/tablet/`) needs the physical device and is outside this check.

All commands run from the repo root. `verify.sh` is `.claude/skills/verify-core/verify.sh`.

## Launch

```sh
export VERIFY_RUN="$(.claude/skills/verify-core/verify.sh launch)"
```

1. Runs `./gradlew installDist` in `core/`, so the current working tree is what runs.
2. Creates `$TMPDIR/verify-core/<run-id>/` with `instance/` (vault, server log) and `evidence/`.
3. Seeds `instance/vault-<run-id>/` with the fixture described in [features/README.md](features/README.md).
4. Starts the server on a free local port. The server keeps its identity and SQLite database in its own `instance/identity/` directory.
5. Pairs a device by inserting it into that database and stores its token in `$VERIFY_RUN/token`. `req` and `doctor` send it as a bearer token; every `/v1` route returns 401 without it.
6. Ready means `/health` returns status `ok`, a SHA-256 certificate fingerprint, and the device is paired. The script prints the run dir when ready. On failure it prints the server log and cleans up the run.

`launch <vault>` serves that folder instead of seeding one. The folder must contain `.obsidian/`. `stop` deletes it only when `verify.sh vault` created it.

AI settings (`AI_<ROLE>_MODEL`, `AI_<ROLE>_PROVIDER`, `OPENROUTER_API_KEY`, `ANTHROPIC_API_KEY`, `SELF_HOSTED_BASE_URL`, `SELF_HOSTED_API_KEY`) are passed through from the caller's environment. Every role must be configured, or the server exits and `launch` prints its log. Never read `.env` for keys.

`launch` fills each API key the caller left unset (`OPENROUTER_API_KEY`, `ANTHROPIC_API_KEY`, `SELF_HOSTED_API_KEY`) from the macOS keychain, service `knowledge-dev`, account named after the variable. The values reach only the server process. Store one with `security add-generic-password -U -s knowledge-dev -a ANTHROPIC_API_KEY -w`, which prompts for the value. Models, providers and base URLs are not secrets: set them in the environment or `.env`.

## Mock vaults

Build a vault holding exactly the files a check needs, such as a corrupt PNG or an SVG with a comment before its root:

```sh
vault="$(.claude/skills/verify-core/verify.sh vault)"   # empty vault with .obsidian/
mkdir -p "$vault/Media" && printf '<svg width="100" height="80"></svg>' > "$vault/Media/sized.svg"
export VERIFY_RUN="$(.claude/skills/verify-core/verify.sh launch "$vault")"
```

1. Write every file before `launch`, so the startup index includes it. Files written later arrive through the watcher; assert on `/v1/events` before trusting them.
2. Generate binary fixtures with a script, and keep that script in your scratch folder, not in the vault.
3. `just dev "$vault" --on mac` opens the same vault in the tablet app.

Each launch gets its own port and vault, so parallel runs are safe. Never drive port 8080 or a server this run did not start.

## Doctor

```sh
.claude/skills/verify-core/verify.sh doctor
```

Read-only. Passes only if the stored pid is alive, it owns the stored port, `/health` reports status `ok` and an instance ID, and `/v1/workspace` reports `name` equal to this run's vault directory name. Run it first, and again whenever a response looks wrong.

## Drive

```sh
.claude/skills/verify-core/verify.sh req <label> <path> [curl args]
```

Sends `GET https://127.0.0.1:<port><path>` with `curl --path-as-is` and prints `<status> <body-file>`. Extra arguments go to curl, for example `-H 'Range: bytes=0-9'`.

1. `GET /health` returns `status` and the certificate fingerprint as `instance_id`.
2. `GET /v1/workspace` returns the vault tree as JSON. Nodes carry a `kind` discriminator: `folder`, `page`, `diagram`, `base`, `attachment`.
3. `GET /v1/manifest` returns the live vault index as JSON: `revision`, `folders` (sorted paths) and `files` (path to `{hash, size, modified}`).
4. `GET /v1/events` is a server-sent event stream: one `ready` event carrying the current revision, then `change` events with consecutive revisions carrying `upserted`, `removed` and `folders`. A slow subscriber can miss changes past a 64-event buffer; on a revision gap, reload `/v1/manifest` or `/v1/workspace`. Drive it with `curl -sN` in the background, edit `$(cat "$VERIFY_RUN/root")`, then read the saved stream.
5. `GET /v1/files/{path...}` streams an indexed file's raw bytes with `ETag: "<sha256>"` from the index and a `Content-Type` from `FileFormat`. It honours `Range` and `If-None-Match`.

Assert with `jq` on the saved body, for example:

```sh
jq -r '.. | objects | select(.kind=="page" and .path=="Home.md") | .title' "$VERIFY_RUN/evidence/workspace.body"
```

Per-feature recipes are in [features/README.md](features/README.md).

## Evidence

For each `req`, `$VERIFY_RUN/evidence/` gets `<label>.request`, `<label>.headers`, `<label>.body` and `<label>.status`. `stop` also copies `server.log` there.

1. Drive the real HTTP route. Never call services directly or use `testApplication` as proof.
2. Assert status, headers and body together. A 200 alone proves nothing.
3. For a change to file reading, compare the body and ETag against the seeded file (`shasum -a 256`).
4. For a write route, also check the vault file on disk after the call. A launch on a real vault can change it.

## Cleanup

```sh
.claude/skills/verify-core/verify.sh stop
```

Stops the stored server process, copies the server log into `evidence/`, and deletes `instance/`. Evidence stays at `$VERIFY_RUN/evidence`.
