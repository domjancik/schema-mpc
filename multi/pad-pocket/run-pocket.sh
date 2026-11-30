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
lights=0
light_pid=
recorder_dir=
cleanup() {
    if [ -n "$light_pid" ]; then
        kill "$light_pid" 2>/dev/null || true
        wait "$light_pid" 2>/dev/null || true
        light_pid=
    fi
    if [ -n "$recorder_dir" ]; then
        rm -f "$recorder_dir/token"
        rmdir "$recorder_dir" || true
    fi
}
trap cleanup EXIT
trap 'exit 0' INT TERM
if [ "${1:-}" = --plugin ]; then
    shift
    minilab=1
    lights=1
    set -- --editor session --native-pads "$@"
    bundle=$(dirname "$(dirname "$listener")")
    config="$(dirname "$bundle")/Schema Lab - VST - Schéma Recorder/Content/recorder-remote.txt"
    if [ ! -r "$config" ]; then
        config="$(dirname "$bundle")/Schema Lab - VST - Schema Recorder/Content/recorder-remote.txt"
    fi
    if [ -r "$config" ] && read -r recorder_ip recorder_port recorder_token < "$config" &&
       [ "$recorder_port" = 19111 ] && [ "${#recorder_token}" -eq 32 ]; then
        recorder_dir=$(mktemp -d /run/schema-pocket-recorder.XXXXXX)
        (umask 077; printf '%s\n' "$recorder_token" > "$recorder_dir/token")
        unset recorder_token
        set -- "$@" --recorder-ip "$recorder_ip" --recorder-token-file "$recorder_dir/token"
    fi
fi

start_lights() {
    led="$(dirname "$listener")/schema-pocket-lights"
    [ "$lights" -eq 1 ] && [ -x "$led" ] && command -v busctl >/dev/null || return 0
    paths=$(busctl --list tree org.bluez 2>/dev/null) || return 0
    radio=
    for path in $(printf '%s\n' "$paths" | awk -F/ '$NF ~ /^dev_[0-9A-F_]+$/'); do
        alias=$(busctl get-property org.bluez "$path" org.bluez.Device1 Alias 2>/dev/null) || continue
        connected=$(busctl get-property org.bluez "$path" org.bluez.Device1 Connected 2>/dev/null) || continue
        if [ "$alias" = 's "SMC-PAD Pocket"' ] && [ "$connected" = 'b true' ]; then
            [ -z "$radio" ] || return 0
            radio=$path
        fi
    done
    [ -n "$radio" ] || return 0
    write=
    notify=
    for path in $(printf '%s\n' "$paths" | awk -F/ -v d="$radio/" 'index($0,d)==1 && $NF ~ /^char[0-9a-f]+$/'); do
        uuid=$(busctl get-property org.bluez "$path" org.bluez.GattCharacteristic1 UUID 2>/dev/null) || continue
        case "$uuid" in
            's "0000ae41-0000-1000-8000-00805f9b34fb"') write=$path ;;
            's "0000ae42-0000-1000-8000-00805f9b34fb"') notify=$path ;;
        esac
    done
    if [ -n "$write" ] && [ -n "$notify" ]; then
        "$led" "$write" "$notify" &
        light_pid=$!
    fi
}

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
        start_lights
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
        if [ -n "$light_pid" ]; then
            kill "$light_pid" 2>/dev/null || true
            wait "$light_pid" 2>/dev/null || true
            light_pid=
        fi
    fi
    sleep 2
done
