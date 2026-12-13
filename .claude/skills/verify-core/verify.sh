#!/usr/bin/env bash
# Drive the core Ktor service against a disposable vault.
set -euo pipefail

CORE="$(cd "$(dirname "$0")/../../../core" && pwd)"
BIN="$CORE/build/install/knowledge-backend/bin/knowledge-backend"
TMP="${TMPDIR:-/tmp}"
BASE="${TMP%/}/verify-core"

AI_SETTINGS=(AI_{OCR,CLASSIFICATION,MULTIMODAL}_{MODEL,PROVIDER} OPENROUTER_API_KEY ANTHROPIC_API_KEY SELF_HOSTED_BASE_URL SELF_HOSTED_API_KEY)

die() { echo "error: $*" >&2; exit 1; }
need_run() { [[ -n "${VERIFY_RUN:-}" && -d "$VERIFY_RUN" ]] || die "set VERIFY_RUN to the dir printed by launch"; }
port() { cat "$VERIFY_RUN/port"; }
pid() { cat "$VERIFY_RUN/pid"; }
https() { curl --insecure "$@"; }
authed() { https -H "Authorization: Bearer $(cat "$VERIFY_RUN/token")" "$@"; }
health_ok() { https -sf "$1/health" | jq -e '.status == "ok" and (.instance_id | test("^[0-9a-f]{64}$"))' > /dev/null; }

write() { mkdir -p "$(dirname "$1")"; printf '%b' "$2" > "$1"; }

seed() {
  local v="$1" out="$2"
  write "$v/Home.md" '---\ntitle: x\n# not a title\n---\n# Home Page\n[[Notes.base#Table]] [[Missing]] [[#Local]]\n'
  write "$v/Projects/Projects.md" '[[Home|Start]] ![[Diagram.excalidraw]] ![[image.png|300]]\n```\n[[Ignored]]\n```\n| [[Home\\|Escaped]] |\n'
  write "$v/Projects/Diagram.excalidraw.md" '## Text Elements\n[[Home]]\n'
  write "$v/Projects/image.png" 'png'
  write "$v/Notes.base" 'views: []\n'
  write "$v/A/Same.md" 'a'
  write "$v/A/Other.md" '[[Same]]'
  write "$v/B/Same.md" 'b'
  write "$v/.obsidian/app.json" '{}'
  write "$v/notes.txt" 'unknown format'
  mkdir -p "$v/Empty"
  write "$out/secret.md" 'outside the vault'
  ln -s "$out/secret.md" "$v/Escape.md"
}

# vault: prints a new empty Obsidian vault to fill and launch; stop deletes it.
cmd_vault() {
  local v="$BASE/vaults/vault-$(date +%Y%m%d-%H%M%S)-$$"
  write "$v/.obsidian/app.json" '{}'
  echo "$v"
}

# keychain: exports each AI setting the caller left unset from the macOS keychain (service knowledge-dev).
keychain() {
  command -v security > /dev/null || return 0
  local name value
  for name in "${AI_SETTINGS[@]}"; do
    [[ -z "${!name:-}" ]] || continue
    value="$(security find-generic-password -s knowledge-dev -a "$name" -w 2> /dev/null)" || continue
    export "$name=$value"
  done
}

# pair <run>: registers a device in the run's database and stores its token.
pair() {
  local token now
  token="$(openssl rand -hex 32)"
  now="$(($(date +%s) * 1000))"
  sqlite3 -cmd '.timeout 5000' "$1/instance/identity/knowledge.db" \
    "INSERT INTO devices (device_id, display_name, device_info, token_hash, paired_at, last_seen)
     VALUES ('verify-core', 'verify-core', 'verify.sh', x'$(printf %s "$token" | shasum -a 256 | cut -d' ' -f1)', $now, $now)"
  (umask 077 && echo "$token" > "$1/token")
}

# launch [vault]: serves vault, or a freshly seeded fixture when none is given.
cmd_launch() {
  local vault=""
  if [[ -n "${1:-}" ]]; then
    vault="$(cd "$1" && pwd)" || die "no vault folder at $1"
    [[ -d "$vault/.obsidian" ]] || die "$vault has no .obsidian folder; create vaults with: verify.sh vault"
  fi
  (cd "$CORE" && ./gradlew installDist -q)
  local id run p
  id="$(date +%Y%m%d-%H%M%S)-$$"
  run="$BASE/$id"
  mkdir -p "$run/instance" "$run/evidence"
  if [[ -z "$vault" ]]; then
    vault="$run/instance/vault-$id"
    seed "$vault" "$run/instance/outside"
  fi
  p="$(python3 -c 'import socket; s=socket.socket(); s.bind(("127.0.0.1",0)); print(s.getsockname()[1])')"
  echo "$p" > "$run/port"
  basename "$vault" > "$run/vault"
  echo "$vault" > "$run/root"
  keychain
  PORT="$p" VAULT_ROOT="$vault" IDENTITY_DIR="$run/instance/identity" \
    nohup "$BIN" > "$run/instance/server.log" 2>&1 &
  echo $! > "$run/pid"
  for _ in $(seq 1 60); do
    if health_ok "https://127.0.0.1:$p"; then pair "$run" || abort "$run" "could not pair a device"; echo "$run"; return; fi
    kill -0 "$(cat "$run/pid")" 2>/dev/null || abort "$run" "server exited"
    sleep 0.5
  done
  abort "$run" "not ready after 30s"
}

# abort <run> <message>: prints the server log, removes the run, and exits.
abort() {
  [[ ! -f "$1/pid" ]] || kill "$(cat "$1/pid")" 2>/dev/null || true
  [[ ! -f "$1/instance/server.log" ]] || cat "$1/instance/server.log" >&2
  rm -rf "$1"
  die "$2"
}

cmd_doctor() {
  need_run
  local p; p="$(port)"
  kill -0 "$(pid)" 2>/dev/null || die "pid $(pid) not running"
  lsof -nP -a -p "$(pid)" -iTCP:"$p" -sTCP:LISTEN > /dev/null || die "port $p not owned by pid $(pid)"
  health_ok "https://127.0.0.1:$p" || die "/health not ok"
  local name; name="$(authed -sf "https://127.0.0.1:$p/v1/workspace" | jq -r .name)"
  [[ "$name" == "$(cat "$VERIFY_RUN/vault")" ]] || die "serving vault '$name', expected '$(cat "$VERIFY_RUN/vault")'"
  echo "ok pid=$(pid) port=$p vault=$name"
}

# req <label> <path> [curl args]: saves request, headers, body, status under evidence/.
cmd_req() {
  need_run
  local label="$1" path="$2" dir="$VERIFY_RUN/evidence"
  shift 2
  local url="https://127.0.0.1:$(port)$path"
  echo "GET $url${*:+ $*}" > "$dir/$label.request"
  authed -s --path-as-is "$@" -D "$dir/$label.headers" -o "$dir/$label.body" -w '%{http_code}' "$url" > "$dir/$label.status"
  echo "$(cat "$dir/$label.status") $dir/$label.body"
}

cmd_stop() {
  need_run
  if [[ -f "$VERIFY_RUN/pid" ]] && kill -0 "$(pid)" 2>/dev/null; then
    kill "$(pid)"
    for _ in $(seq 1 20); do kill -0 "$(pid)" 2>/dev/null || break; sleep 0.25; done
  fi
  [[ -d "$VERIFY_RUN/instance" ]] && cp "$VERIFY_RUN/instance/server.log" "$VERIFY_RUN/evidence/server.log"
  rm -rf "$VERIFY_RUN/instance" "$VERIFY_RUN/pid" "$VERIFY_RUN/token"
  [[ "$(cat "$VERIFY_RUN/root")" == "$BASE/vaults/"* ]] && rm -rf "$(cat "$VERIFY_RUN/root")"
  echo "stopped; evidence kept at $VERIFY_RUN/evidence"
}

case "${1:-}" in
  vault) cmd_vault ;;
  launch) shift; cmd_launch "$@" ;;
  doctor) cmd_doctor ;;
  req) shift; cmd_req "$@" ;;
  stop) cmd_stop ;;
  *) die "usage: verify.sh vault | launch [vault] | doctor | req <label> <path> [curl args] | stop" ;;
esac
