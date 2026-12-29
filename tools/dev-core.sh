#!/usr/bin/env bash
# theatre.toml's before hook: starts core on a vault and gives the app its connection.
# Vault: DEV_VAULT, else VAULT_PATH in .env, else a seeded fixture. AI settings come from the shell, else from .env.
set -euo pipefail
cd "$(dirname "$0")/.."
verify=.claude/skills/verify-core/verify.sh
env_value() { local v; v="$(sed -n "s/^$1=//p" .env | tr -d '\r')"; v="${v#[\"\']}"; echo "${v%[\"\']}"; }
vault="${DEV_VAULT:-}"
if [ -f .env ]; then
    [ -n "$vault" ] || vault="$(env_value VAULT_PATH)"
    for key in AI_MULTIMODAL_{MODEL,PROVIDER} OPENROUTER_API_KEY ANTHROPIC_API_KEY SELF_HOSTED_BASE_URL SELF_HOSTED_API_KEY; do
        value="$(env_value "$key")"
        [ -n "${!key:-}" ] || [ -z "$value" ] || export "$key=$value"
    done
fi
ADMIN_PORT="$(python3 -c 'import socket; s=socket.socket(); s.bind(("127.0.0.1",0)); print(s.getsockname()[1])')"
export ADMIN_PORT
VERIFY_RUN="$("$verify" launch ${vault:+"$vault"})"
export VERIFY_RUN
trap '"$verify" stop' ERR
url="https://$THEATRE_HOST:$(cat "$VERIFY_RUN/port")"
connection="$VERIFY_RUN/instance/connection.json"
(umask 077 && curl -sf --insecure "$url/health" | jq --rawfile token "$VERIFY_RUN/token" --arg url "$url" \
    '{instance_id, name: "dev", token: ($token | rtrimstr("\n")), endpoints: [$url]}' > "$connection")
echo "Vault: $(cat "$VERIFY_RUN/root")" >&2
printf 'VERIFY_RUN=%s\nCONNECTION=%s\n' "$VERIFY_RUN" "$connection" >> "$THEATRE_ENV"
