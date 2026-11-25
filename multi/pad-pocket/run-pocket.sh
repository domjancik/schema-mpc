#!/bin/sh
# Resolve the controller again when Bluetooth assigns a new ALSA client number.
set -eu

if [ "$#" -lt 1 ]; then
    echo "usage: run-pocket.sh /path/to/schema-pad-pocket [listener options]" >&2
    exit 2
fi
listener=$1
shift
test -x "$listener"

while :; do
    sources=$("$listener" --list) || sources=
    source=$(printf '%s\n' "$sources" | awk '
        /^[0-9]+:[0-9]+ SMC-PAD Pocket \/ SMC-PAD Pocket Bluetooth$/ { port=$1; count++ }
        END { if (count == 1) print port }
    ')
    if [ -n "$source" ]; then
        echo "Pocket Bluetooth at $source" >&2
        "$listener" --source "$source" "$@" || true
    fi
    sleep 2
done
