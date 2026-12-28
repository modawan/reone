#!/usr/bin/env bash
# Run under xvfb-run with the tarball's reone entry point.
set -euo pipefail
entry=$(realpath -s "$1")
tmp=$(mktemp -d)
cleanup() {
    if [[ -n ${pid:-} ]]; then kill -KILL "$pid" 2>/dev/null || true; fi
    rm -rf "$tmp"
}
trap cleanup EXIT
cd "$tmp"
export HOME=$tmp XDG_CONFIG_HOME=$tmp/config XDG_STATE_HOME=$tmp/state ALSOFT_DRIVERS=null
mkdir -p config/reone game/streamwaves
printf 'NOT A KEY FILE' >game/chitin.key
printf 'game=%s/game\nheadless=1\n' "$tmp" >config/reone/reone.cfg

"$entry" toolkit &
pid=$!
timeout 20 xdotool search --sync --onlyvisible --name '^reone toolkit$'
# SDL translates SIGTERM into a quit event, but wxWidgets owns the event loop.
kill -KILL "$pid"
wait "$pid" 2>/dev/null || [[ $? == 137 ]]
unset pid

"$entry" &
pid=$!
window=$(timeout 20 xdotool search --sync --onlyvisible --name '^reone [^ ]+$')
xdotool windowfocus --sync "$window" key alt+l
# A nonzero engine exit leaves the launcher open with a modal error.
# Wait for evidence from the child, independent of GTK dialog decorations.
timeout 30 bash -c 'until grep -sF "KEY signature" state/reone/engine.log; do sleep 0.2; done'
