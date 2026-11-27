#!/bin/sh
# Resolve the controller again when ALSA assigns a new client number.
set -eu

if [ "$#" -lt 1 ]; then
    echo "usage: run-pocket.sh /path/to/schema-pad-pocket [listener options]" >&2
    exit 2
fi
listener=$1
shift
test -x "$listener"
minilab=${SCHEMA_POCKET_MINILAB:-0}

while :; do
    sources=$("$listener" --list) || sources=
    source=$(printf '%s\n' "$sources" | awk '
        /^[0-9]+:[0-9]+ SMC-PAD Pocket \/ SMC-PAD Pocket( Bluetooth| MIDI 1)?$/ { port=$1; count++ }
        END { if (count == 1) print port }
    ')
    if [ -n "$source" ] && [ "$minilab" = 0 ]; then
        echo "Pocket at $source" >&2
        "$listener" --source "$source" "$@" || true
    elif [ -n "$source" ]; then
        mini=$(printf '%s\n' "$sources" | awk '
            /^[0-9]+:[0-9]+ Minilab3 \/ Minilab3 MIDI$/ { port=$1; count++ }
            END { if (count == 1) print port }
        ')
        if [ -n "$mini" ]; then
            echo "Pocket at $source, MiniLab MIDI at $mini" >&2
            "$listener" --source "$source" --minilab "$mini" "$@" || true
        else
            "$listener" --source "$source" "$@" || true
        fi
    fi
    sleep 2
done
