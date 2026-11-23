#!/bin/sh
set -eu
home=/data/schema-usb-dmx
service=schema-usb-dmx.service
unit=/run/systemd/system/$service

start_relay() {
    cmp -s "$home/$service" schema-usb-dmx.service
    if [ -e "$unit" ]; then
        cmp -s "$home/$service" "$unit"
    else
        cp "$home/$service" "$unit"
    fi
    systemctl daemon-reload
    systemctl start "$service"
    systemctl is-active "$service"
}

case "${1:-}" in
    install)
        set -- /dev/serial/by-id/usb-FTDI_FT232R_USB_UART_*-port0
        if [ "$#" -ne 1 ] || [ ! -c "$1" ]; then
            echo "Connect exactly one supported FT232R adapter" >&2
            exit 1
        fi
        adapter=$1
        if [ -e "$home" ] && ! cmp -s "$home/$service" schema-usb-dmx.service; then
            echo "Existing relay directory has no matching service unit" >&2
            exit 1
        fi
        if [ -e "$unit" ]; then
            cmp -s schema-usb-dmx.service "$unit" || {
                echo "Existing service unit differs" >&2
                exit 1
            }
            systemctl stop "$service"
        fi
        mkdir -p "$home"
        cp schema-usb-dmx-relay "$home/relay.next"
        chmod 755 "$home/relay.next"
        mv "$home/relay.next" "$home/schema-usb-dmx-relay"
        printf 'SCHEMA_DMX_DEVICE=%s\n' "$adapter" > "$home/device.conf"
        cp schema-usb-dmx.service "$home/$service"
        chmod 644 "$home/$service"
        start_relay
        ;;
    start) start_relay ;;
    uninstall)
        if [ ! -e "$unit" ] && [ ! -e "$home" ]; then
            exit 0
        fi
        cmp -s schema-usb-dmx.service "$home/$service" || {
            echo "Persisted service unit differs or is absent" >&2
            exit 1
        }
        if [ -e "$unit" ]; then
            cmp -s schema-usb-dmx.service "$unit"
            systemctl stop "$service"
        fi
        rm -f "$unit" "$home/$service" "$home/schema-usb-dmx-relay" "$home/device.conf"
        rmdir "$home"
        systemctl daemon-reload
        ;;
    *) echo "Usage: sh install-usb-dmx.sh install|start|uninstall" >&2; exit 2 ;;
esac
