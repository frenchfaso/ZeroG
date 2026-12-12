#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")"
dir="$PWD/.build/boot-usb"
[[ -s "$dir/init.gz" && -s "$dir/kernel.img" ]] || { echo "Run ./build.sh first" >&2; exit 1; }
if [[ $(uname) == Linux ]]; then
    ports=()
    for dev in /sys/bus/usb/devices/*; do
        [[ -r "$dev/idVendor" && -r "$dev/idProduct" ]] || continue
        if [[ "$(<"$dev/idVendor"):$(<"$dev/idProduct")" == 0a5c:276[34] ]]; then
            ports+=("$dev")
        fi
    done
    if (( ${#ports[@]} != 1 )); then
        echo "Connect exactly one Pi in USB boot mode without a microSD card." >&2
        exit 1
    fi
fi
tool=${RPIBOOT:-}
if [[ -z "$tool" && $(uname -sm) == "Linux x86_64" ]]; then tool=.build/rpiboot; fi
[[ -x "$tool" ]] || tool=$(command -v rpiboot)
exec "$tool" -d "$dir"
