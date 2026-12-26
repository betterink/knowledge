#!/usr/bin/env bash
# Run the app with live QML against core on a disposable copy of a notes folder.
#   tools/theatre.sh mac|tablet|headless <notes-folder>
# headless runs offscreen on the tablet and leaves Xochitl alone.
# Needs THEATRE_DIR, and AI settings as `just demo` does. Ctrl-C stops everything.
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
VERIFY="$ROOT/.claude/skills/verify-core/verify.sh"
TABLET="$ROOT/client/tablet"
usage='usage: THEATRE_DIR=<checkout> tools/theatre.sh mac|tablet|headless <notes-folder>'
target="${1:?$usage}" notes="$(cd "${2:?$usage}" && pwd)"
theatre="$(cd "${THEATRE_DIR:?$usage}" && pwd)/server/theatre.py"
modules=(--module "KnowledgeApp=$TABLET/app" --module "Ink.Design=$TABLET/toolkit/design"
    --module "Ink.Markdown=$TABLET/toolkit/markdown")
ssh_tablet() { ssh -o ConnectTimeout=8 rm "$@"; }

case "$target" in
    mac)
        host=127.0.0.1
        binary="$ROOT/build/tablet-theatre/app/knowledge"
        cmake -S "$TABLET" -B "$ROOT/build/tablet-theatre" -DCMAKE_BUILD_TYPE=Release -DKNOWLEDGE_BUILD_TESTS=OFF \
            -DCMAKE_PREFIX_PATH="$(brew --prefix qt)" -DTHEATRE_DIR="$THEATRE_DIR" > /dev/null
        cmake --build "$ROOT/build/tablet-theatre" --target knowledge --parallel ;;
    tablet|headless)
        host="${THEATRE_HOST:-10.11.99.2}"
        binary="$ROOT/build/tablet-device/app/knowledge"
        grep -q '^THEATRE_DIR:PATH=/theatre$' "$ROOT/build/tablet-device/CMakeCache.txt" \
            || { echo "Build first: python3 tools/tablet.py build --theatre $THEATRE_DIR" >&2; exit 1; }
        ssh_tablet 'for plugin in platforms/*epaper* scenegraph/*epaper* generic/*evdevtablet*; do
            [ -n "$(find /usr/lib -path "*/$plugin.so" -print -quit)" ] || { echo "Missing Qt plugin $plugin" >&2; exit 1; }
        done; systemctl is-active --quiet xochitl || { echo "Xochitl is not running" >&2; exit 1; }' ;;
    *) echo "$usage" >&2; exit 1 ;;
esac

(cd "$ROOT/core" && ./gradlew -q publicationHelper)
export CONVERSION_PUBLICATION_HELPER="$ROOT/core/build/vault-exchange"
ADMIN_PORT="$(python3 -c 'import socket; s=socket.socket(); s.bind(("127.0.0.1",0)); print(s.getsockname()[1])')"
export ADMIN_PORT
vault="$("$VERIFY" vault)"
cp -R "$notes/." "$vault/"
VERIFY_RUN="$("$VERIFY" launch "$vault")"
export VERIFY_RUN
pids=()
cleanup() {
    for pid in ${pids[@]+"${pids[@]}"}; do kill "$pid" 2>/dev/null || true; done
    [ "$target" = mac ] || ssh_tablet 'rm -f /home/root/theatre/knowledge/connection.json' || true
    "$VERIFY" stop
}
trap cleanup EXIT
url="https://$host:$(cat "$VERIFY_RUN/port")"
connection="$VERIFY_RUN/instance/connection.json"
(umask 077 && curl -sf --insecure "$url/health" | jq --rawfile token "$VERIFY_RUN/token" --arg url "$url" \
    '{instance_id, name: "theatre", token: ($token | rtrimstr("\n")), endpoints: [$url]}' > "$connection")
echo "Vault: $vault"

if [ "$target" = mac ]; then
    python3 "$theatre" serve --host "$host" "${modules[@]}" & pids+=($!)
    THEATRE_SERVER="http://$host:8431/" QML_DISABLE_DISK_CACHE=1 "$binary" --connection "$connection"
else
    ssh_tablet 'umask 077; mkdir -p /home/root/theatre/knowledge; cat > /home/root/theatre/knowledge/connection.json' < "$connection"
    [ "$target" = tablet ] || modules+=(--headless)
    python3 "$theatre" run --host "$host" --binary "$binary" "${modules[@]}" \
        --env QT_QPA_GENERIC_PLUGINS=evdevtablet --env LD_PRELOAD= \
        -- --fullscreen --connection /home/root/theatre/knowledge/connection.json
fi
