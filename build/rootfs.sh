#!/bin/bash
set -euo pipefail
case "$1" in
    /br/out/target)
        cp -a /tmp/root/. "$1/"
        cc=("$HOST_DIR/bin/arm-linux-gcc" -Oz -Wall -Wextra -Werror -flto
            -ffunction-sections -fdata-sections -Wl,--gc-sections,--build-id=none
            -static -pthread -s)
        "${cc[@]}" /work/src/main.c /work/src/wifi.c -o "$1/init"
        qemu-arm -cpu arm1176 "$1/init" --test
        "${cc[@]}" /work/tests/wifi.c -o /tmp/wifi-test
        qemu-arm -cpu arm1176 /tmp/wifi-test
        "${cc[@]}" /work/tests/bluetooth.c /work/src/wifi.c -o /tmp/bt-test
        qemu-arm -cpu arm1176 /tmp/bt-test
        ;;
    /br/out/build/buildroot-fs/cpio/target)
        # Keep the firmware, PID 1 and mount points in the final CPIO.
        cd "$1"
        unused=$(mktemp -d)
        for item in *; do
            case "$item" in
                dev|proc|sys|config|ffs|wifi|init|lib|run|tmp) ;;
                *) mv "$item" "$unused/" ;;
            esac
        done
        ;;
    *) exit 1 ;;
esac
