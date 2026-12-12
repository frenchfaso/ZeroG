#!/bin/bash
set -euo pipefail
export ARCH=arm CROSS_COMPILE=arm-linux-gnueabi- KBUILD_BUILD_USER=zerg KBUILD_BUILD_HOST=podman
export KBUILD_BUILD_TIMESTAMP='2026-12-12 00:00:00 UTC'
base=$PWD/.build/wifi
driver=drivers/net/wireless/broadcom/brcm80211/brcmfmac
cp ".build/mini/linux/$driver/sdio.c" "$base/linux/$driver/"
patch -s -d "$base/linux/$driver" -p1 < wifi/sdio.patch
cp wifi/zerg*.h "$base/linux/$driver/"
sed -i 's/fsg_string_interface\[\] = "Mass Storage"/fsg_string_interface[] = "ZeroG SD"/' "$base/linux/drivers/usb/gadget/function/f_mass_storage.c"
sed -i "s/^#define USB_COMP_EP0_BUFSIZ.*/#define USB_COMP_EP0_BUFSIZ  8208/" "$base/linux/include/linux/usb/composite.h"
sed 's/"-zerg"/"-zerg-wifi"/' mini/defconfig > "$base/defconfig"
cat wifi/options >> "$base/defconfig"
cd "$base/linux"
KCONFIG_ALLCONFIG="$base/defconfig" make O="$base/obj" allnoconfig
if grep -Fvx -f "$base/obj/.config" "$base/defconfig" | grep '=y$'; then exit 1; fi
make O="$base/obj" -j12 zImage > "$base/make.log" 2>&1 || { tail -30 "$base/make.log"; exit 1; }
