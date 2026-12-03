set shell := ["bash", "-euo", "pipefail", "-c"]

tablet := "python3 tools/tablet.py"
mac_build := "build/tablet-mac"
server_url := env("KNOWLEDGE_SERVER", "http://127.0.0.1:8080")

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

# Tablet (macOS)

# Mac build and all native tests (includes format and qmllint)
tablet-test:
    {{tablet}} test

# Open the preview window against KNOWLEDGE_SERVER (default localhost:8080)
preview server=server_url:
    KNOWLEDGE_SERVER={{server}} {{tablet}} preview

# Backend on a vault plus preview window; stops the backend on exit.
# vault defaults to VAULT_PATH in .env, else a seeded fixture.
demo vault="":
    #!/usr/bin/env bash
    set -euo pipefail
    vault={{quote(vault)}}
    if [ -z "$vault" ] && [ -f .env ]; then
        vault="$(sed -n 's/^VAULT_PATH=//p' .env | tr -d '\r')"
        vault="${vault#[\"\']}"; vault="${vault%[\"\']}"
    fi
    VERIFY_RUN="$(.claude/skills/verify-core/verify.sh launch ${vault:+"$vault"})"
    export VERIFY_RUN
    trap '.claude/skills/verify-core/verify.sh stop' EXIT
    echo "Vault: $(cat "$VERIFY_RUN/root")"
    KNOWLEDGE_SERVER="http://127.0.0.1:$(cat "$VERIFY_RUN/port")" {{tablet}} preview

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
