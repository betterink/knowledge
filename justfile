set shell := ["bash", "-euo", "pipefail", "-c"]

tablet := "python3 tools/tablet.py"
mac_build := "build/tablet-mac"
theatre := "git+https://github.com/betterink/theatre@v0.1.0"

# List recipes
default:
    @just --list --unsorted

# Backend

# Run the backend against a vault folder
server vault port="8080":
    cd core && vault_root="$(cd "{{vault}}" && pwd)" && VAULT_ROOT="$vault_root" PORT={{port}} ./gradlew run

# Run the backend in Docker Compose (reads .env)
compose-up:
    docker compose up -d --build

compose-down:
    docker compose down

# Compile, test and ktlint the backend
backend-check:
    cd core && ./gradlew build

backend-test:
    cd core && ./gradlew test

# Regenerate the tablet's C++ API models from core
models:
    cd core && ./gradlew generateClientModels

# Render a note and optional pen paths through the desktop canvas.
[positional-arguments]
capture-recognition directory *paths:
    cmake -S client/tablet -B {{mac_build}} -DCMAKE_BUILD_TYPE=Release -DCMAKE_PREFIX_PATH="$(brew --prefix qt)"
    cmake --build {{mac_build}} --target page-screen-test --parallel
    python3 tools/capture_recognition.py "$@"

# Score a corpus or generated cases. Live makes one model call per case.
# AI settings come from the shell, else from .env; API keys otherwise from keychain service knowledge-dev.
evaluate-recognition mode="scripted" source="corpus" *args:
    #!/usr/bin/env bash
    set -euo pipefail
    env_value() { local v; v="$(sed -n "s/^$1=//p" .env | tr -d '\r')"; v="${v#[\"\']}"; echo "${v%[\"\']}"; }
    if [ -f .env ]; then
        for key in AI_MULTIMODAL_{MODEL,PROVIDER} OPENROUTER_API_KEY ANTHROPIC_API_KEY; do
            value="$(env_value "$key")"
            [ -n "${!key:-}" ] || [ -z "$value" ] || export "$key=$value"
        done
    fi
    if [ {{quote(mode)}} = live ] && command -v security >/dev/null; then
        for key in OPENROUTER_API_KEY ANTHROPIC_API_KEY; do
            [ -n "${!key:-}" ] || ! value="$(security find-generic-password -s knowledge-dev -a "$key" -w 2>/dev/null)" || export "$key=$value"
        done
    fi
    cd core && ./gradlew -q evaluateRecognition --args={{quote(trim(mode + " " + source + " " + args))}}

# Workspace client

workspace-install:
    cd client/workspace && pnpm install --frozen-lockfile

# Open the workspace client on http://localhost:3000
workspace:
    cd client/workspace && pnpm dev

# Lint, typecheck, test and build the workspace client
workspace-check:
    cd client/workspace && pnpm lint && pnpm typecheck && pnpm test && pnpm build

# Tablet (macOS)

# Mac build and all native tests (includes format, tidy and qmllint)
tablet-test:
    {{tablet}} test

# Open the preview window
preview:
    {{tablet}} preview

# Backend on a vault plus preview window; stops the backend on exit.
# vault defaults to VAULT_PATH in .env, else a seeded fixture.
# Mock vault: v="$(.claude/skills/verify-core/verify.sh vault)", add files, just demo "$v".
# AI settings come from the shell, else from .env.
demo vault="":
    #!/usr/bin/env bash
    set -euo pipefail
    env_value() { local v; v="$(sed -n "s/^$1=//p" .env | tr -d '\r')"; v="${v#[\"\']}"; echo "${v%[\"\']}"; }
    vault={{quote(vault)}}
    if [ -f .env ]; then
        [ -n "$vault" ] || vault="$(env_value VAULT_PATH)"
        for key in AI_MULTIMODAL_{MODEL,PROVIDER} OPENROUTER_API_KEY ANTHROPIC_API_KEY SELF_HOSTED_BASE_URL SELF_HOSTED_API_KEY; do
            value="$(env_value "$key")"
            [ -n "${!key:-}" ] || [ -z "$value" ] || export "$key=$value"
        done
    fi
    VERIFY_RUN="$(.claude/skills/verify-core/verify.sh launch ${vault:+"$vault"})"
    export VERIFY_RUN
    trap '.claude/skills/verify-core/verify.sh stop' EXIT
    echo "Vault: $(cat "$VERIFY_RUN/root")"
    url="https://127.0.0.1:$(cat "$VERIFY_RUN/port")"
    connection="$VERIFY_RUN/instance/connection.json"
    (umask 077 && curl -sf --insecure "$url/health" | jq --rawfile token "$VERIFY_RUN/token" --arg url "$url" \
        '{instance_id, name: "demo", token: ($token | rtrimstr("\n")), endpoints: [$url]}' > "$connection")
    {{tablet}} preview --connection "$connection"

# Runs on the tablet when it answers over ssh, else in a Mac window.
# The tablet is THEATRE_TABLET, else the USB address. vault as in demo.
# Later args go to theatre dev, such as --on mac or --headless.
# Backend on a vault plus the app with live QML and the viewer in a browser
[positional-arguments]
dev *args:
    #!/usr/bin/env bash
    set -euo pipefail
    vault=""
    if [ $# -gt 0 ] && [ "${1#-}" = "$1" ]; then vault="$1"; shift; fi
    tablet="${THEATRE_TABLET:-root@10.11.99.1}"
    target=(--on mac)
    ! ssh -o BatchMode=yes -o ConnectTimeout=3 "$tablet" true 2>/dev/null || target=(--on tablet --tablet "$tablet")
    echo "Running: ${target[*]}"
    DEV_VAULT="$vault" uvx --from {{theatre}} theatre dev "${target[@]}" --open "$@"

# Lint and format

# Check formatting and lints without changing files
lint: _configure
    cd core && ./gradlew ktlintCheck
    cmake -DMODE=check -P client/tablet/cmake/ClangFormat.cmake
    cmake --build {{mac_build}} --target knowledge-app_qmllint

# Fix formatting
fmt:
    cd core && ./gradlew ktlintFormat
    {{tablet}} format

# Backend and tablet checks
check: backend-check tablet-test

# Tablet device

# Build for the tablet in the SDK container
tablet-build:
    {{tablet}} build

deploy app="knowledge":
    {{tablet}} deploy --app {{app}}

# Run on the tablet; stops Xochitl for the session
run app="knowledge":
    {{tablet}} run --app {{app}} --pen-input evdevtablet

stop app="knowledge":
    {{tablet}} stop --app {{app}}

logs app="knowledge":
    {{tablet}} logs --app {{app}}

_configure:
    [ -f {{mac_build}}/CMakeCache.txt ] || cmake -S client/tablet -B {{mac_build}} -DCMAKE_BUILD_TYPE=Release -DCMAKE_PREFIX_PATH="$(brew --prefix qt)"
