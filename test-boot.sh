#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")"
tool="$PWD/.local-tools/usr/bin/rpiboot"
msd="$PWD/.local-tools/usr/share/rpiboot/msd"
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
port=${ports[0]}
echo "USB boot 0a5c:$(<"$port/idProduct") on port ${port##*/}"
[[ ${1:-} == --check ]] && exit 0
if [[ ! -x "$tool" || ! -f "$msd/start.elf" ]]; then
    echo "Missing rpiboot or mass storage firmware." >&2
    exit 1
fi
timeout 40s "$tool" -d "$msd"
for ((i=0;i<60;i++)); do
    for interface in "$port":*/bInterfaceClass; do
        if [[ -r "$interface" ]] && grep -qx 08 "$interface"; then
            echo "Boot successful. USB Mass Storage detected on ${port##*/}."
            exit 0
        fi
    done
    sleep 0.25
done
echo "No Mass Storage interface detected. Boot unconfirmed." >&2
exit 1
