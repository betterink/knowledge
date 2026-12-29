# knowledge

Layout and commands live in `README.md` and `justfile`.

## Domains

A PR stays inside one domain. A change that crosses domains ships as stacked PRs in the order listed.

1. **Core API contract**: serializers in `core/` plus regenerated `client/tablet/api/` (`just models`). Contract first, consumers after.
2. **Core vault service**: indexing, file serving, path policy, events in `core/`.
3. **Tablet feature**: one `client/tablet/app/<feature>/` (screens and stores together).
4. **Tablet toolkit**: one module under `client/tablet/toolkit/`.
5. **Tooling**: `tools/`, `justfile`, `compose.yaml`, `.claude/skills/`, `core/lint-rules/`.

## Kotlin style (`core/`)

ktlint enforces `knowledge:no-for-loop` and `knowledge:no-local-var` (`core/lint-rules/`). Fix violations; never suppress them.

1. Iterate with collection operations: `forEach`, `map`, `filter`, `any`, `fold`, `associate`.
2. Prefer expressions over statements: `?.let`, `also`, `apply`, `run`, `takeIf`, `when`.
3. Build objects with `apply`; add side effects with `also`; transform nullables with `?.let`.
4. Prefer `val` and read-only collections. Keep mutable state private to the class that owns it.
5. Avoid regex in business logic. Read Markdown structure from commonmark nodes and source spans; otherwise use `String`/`Char` operations.

## Verification evidence

The final message cites the evidence for every domain touched.

| Domain touched | Evidence |
| --- | --- |
| `core/` | `just backend-check` output, then `verify-core` skill responses for each changed endpoint |
| `FileService`, `VaultProperties.excluded`, `FileFormat`, `/v1/files` | `verify-vault-path-policy` skill result |
| API contract | `just models` leaves no diff beyond the intended change; `just tablet-test` passes |
| `client/tablet/` | `just tablet-test` output, then a `just dev --on mac` screenshot of the changed screen |
| Pen input, display modes, device-only behaviour | Mark "unverified on device" and name the `tools/tablet.py run` check for the user |

## Anti-rationalization

| Rationalization | Action |
| --- | --- |
| "The serializer change is backend only." | Run `just models`. A diff in `client/tablet/api/` makes it a contract PR. |
| "The preview window covers the tablet." | Preview proves layout. Pen, e-ink refresh, and evdev input need the device; mark them unverified. |
| "curl shows the event, so the client handles it." | Drive the client in `just dev --on mac` and show it refetching. |
| "This path tweak cannot escape the vault." | Run `verify-vault-path-policy`. |
