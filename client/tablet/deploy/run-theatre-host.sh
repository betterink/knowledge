#!/bin/sh
# Shows the Theatre launcher in place of Xochitl until it exits.
set -eu
current=$(cd "$(dirname "$0")" && pwd)
# Theatre's own stop and logs commands expect this unit name.
unit=theatre
systemctl is-active --quiet xochitl || { echo 'Xochitl must be running before starting Theatre.' >&2; exit 1; }
systemctl reset-failed "$unit.service" 2>/dev/null || true
# Repeated launches must not reach their start limits.
systemctl reset-failed xochitl rm-sync
# Stopping Xochitl while it starts can crash it, which reboots the tablet.
while started=$(systemctl show xochitl --timestamp=unix --property=ActiveEnterTimestamp --value) &&
    test $(($(date +%s) - ${started#@})) -lt 15; do sleep 1; done
systemd-run --collect --unit="$unit" \
    --property=Type=exec \
    --property="ExecStartPre=/bin/systemctl stop xochitl" \
    --property="ExecStopPost=/bin/systemctl start xochitl" \
    --property=TimeoutStopSec=10 \
    --property=KillMode=control-group \
    --setenv=QT_QUICK_BACKEND=epaper \
    --setenv=QT_QPA_PLATFORM=epaper \
    --setenv=QT_QPA_GENERIC_PLUGINS=evdevtablet \
    --setenv=QML_DISABLE_DISK_CACHE=1 \
    --setenv=LD_PRELOAD= \
    --setenv=HOME=/home/root \
    --setenv="THEATRE_LISTEN=${THEATRE_LISTEN:-10.11.99.1}" \
    "$current/theatre-host"
echo "Theatre started. Stop it with: systemctl stop $unit"
