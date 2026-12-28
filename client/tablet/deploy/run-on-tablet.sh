#!/bin/sh
# Temporary systemd service: restore Xochitl independently of the SSH client.
set -eu
pen_input=${1:-none}
case "$pen_input" in
    none|evdevtablet) ;;
    *) echo 'Usage: run-on-tablet.sh [none|evdevtablet] [seconds|infinity]' >&2; exit 1 ;;
esac
time_limit=${2:-600}
if test "$pen_input" = evdevtablet; then
    tablet_plugin=$(find /usr/lib -path '*/generic/*evdevtablet*.so' -print -quit)
    if test -z "$tablet_plugin"; then
        echo 'Qt evdevtablet plugin not installed; Xochitl left running. Collect device diagnostics.' >&2
        exit 1
    fi
fi
# Installed as /home/root/<name>/current/run-on-tablet.sh beside the <name> executable.
current=$(cd "$(dirname "$0")" && pwd)
name=$(basename "$(dirname "$current")")
app=$current/$name
test -x "$app" || { echo 'Deploy the tablet binary first.' >&2; exit 1; }
"$app" --probe
# One launch at a time across all apps, until the unit has stopped Xochitl.
lock=/run/tablet-app-launch.lock
mkdir "$lock" 2>/dev/null || { echo 'Another tablet app launch is in progress.' >&2; exit 1; }
trap 'rmdir "$lock"' EXIT
systemctl is-active --quiet xochitl || {
    echo "Xochitl must be running before starting $name." >&2; exit 1;
}
if systemctl is-active --quiet "$name.service"; then
    echo "$name is already running." >&2; exit 1
fi
# Refuse display takeover if the required platform/scenegraph plugins are absent.
platform_plugin=$(find /usr/lib -path '*/platforms/*epaper*.so' -print -quit)
scenegraph_plugin=$(find /usr/lib -path '*/scenegraph/*epaper*.so' -print -quit)
if test -z "$platform_plugin" || test -z "$scenegraph_plugin"; then
    echo 'Standalone epaper platform or scenegraph plugin missing; Xochitl left running.' >&2
    exit 1
fi
systemctl_path=$(command -v systemctl)
systemctl reset-failed "$name.service" 2>/dev/null || true
# Repeated launches must not reach their start limits.
systemctl reset-failed xochitl rm-sync
# Stopping Xochitl while it starts can crash it, which reboots the tablet.
while started=$(systemctl show xochitl --timestamp=unix --property=ActiveEnterTimestamp --value) &&
    test $(($(date +%s) - ${started#@})) -lt 15; do sleep 1; done
set --
if test "$pen_input" = evdevtablet; then
    set -- --setenv=QT_QPA_GENERIC_PLUGINS=evdevtablet --setenv=QT_LOGGING_RULES=qt.qpa.input=true
fi
systemd-run --collect --unit="$name" \
    --property=Type=exec \
    --property="ExecStartPre=$systemctl_path stop xochitl" \
    --property="ExecStopPost=$systemctl_path start xochitl" \
    --property=RuntimeMaxSec="$time_limit" \
    --property=TimeoutStopSec=10 \
    --property=TimeoutStartSec=30 \
    --property=KillMode=control-group \
    --setenv=QT_QUICK_BACKEND=epaper \
    --setenv=QT_QPA_PLATFORM=epaper \
    --setenv=QML_DISABLE_DISK_CACHE=1 \
    --setenv=LD_PRELOAD= \
    --setenv=HOME=/home/root \
    "$@" \
    "$app" --fullscreen -platform epaper
echo "$name started. Exit on-screen, or: systemctl stop $name.service"
echo "Time limit: $time_limit seconds. Logs: journalctl -u $name.service"
