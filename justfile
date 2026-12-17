set shell := ["bash", "-euo", "pipefail", "-c"]

tablet := "python3 tools/tablet.py"
mac_build := "build/tablet-mac"
server_url := env("KNOWLEDGE_SERVER", "https://127.0.0.1:8080")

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

# Score a recogniser on generated recognition cases; live calls the multimodal model once per case.
# AI settings come from the shell, else from .env; API keys otherwise from keychain service knowledge-dev.
evaluate-recognition mode="scripted" seed="1" per_family="2" *tags:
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
    cd core && ./gradlew -q evaluateRecognition --args={{quote(trim(mode + " " + seed + " " + per_family + " " + tags))}}

# Evaluation client

evaluation-install:
    cd client/evaluation && pnpm install --frozen-lockfile

# Open the evaluation client on http://localhost:3000
evaluation:
    cd client/evaluation && pnpm dev

# Lint, typecheck, test and build the evaluation client
evaluation-check:
    cd client/evaluation && pnpm lint && pnpm typecheck && pnpm test && pnpm build

# Tablet (macOS)

# Mac build and all native tests (includes format, tidy and qmllint)
tablet-test:
    {{tablet}} test

# Open the preview window against KNOWLEDGE_SERVER (default localhost:8080)
preview server=server_url:
    KNOWLEDGE_SERVER={{server}} {{tablet}} preview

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
    KNOWLEDGE_SERVER="https://127.0.0.1:$(cat "$VERIFY_RUN/port")" {{tablet}} preview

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
run server=server_url app="knowledge":
    {{tablet}} run --app {{app}} --pen-input evdevtablet --server {{server}}

stop app="knowledge":
    {{tablet}} stop --app {{app}}

logs app="knowledge":
    {{tablet}} logs --app {{app}}

_configure:
    [ -f {{mac_build}}/CMakeCache.txt ] || cmake -S client/tablet -B {{mac_build}} -DCMAKE_BUILD_TYPE=Release -DCMAKE_PREFIX_PATH="$(brew --prefix qt)"
