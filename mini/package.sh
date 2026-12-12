#!/bin/bash
set -euo pipefail
[[ -f /run/.containerenv ]] || exit 1
d=.build/pi
base=.build/wifi
obj=$base/obj
(cd "$d" && sha256sum --quiet -c SHA256SUMS)
while read -r option; do
  case "$option" in
    *=y) grep -Fxq "$option" "$obj/.config" || { echo "Missing $option"; exit 1; } ;;
    *=n) ! grep -Fxq "${option%=n}=y" "$obj/.config" || exit 1 ;;
  esac
done < "$base/defconfig"
r=$(mktemp -d)
mkdir -p "$r"/{dev,proc,sys,config,ffs,wifi,lib/firmware/brcm}
arm-linux-gnueabi-gcc -march=armv6 -mfloat-abi=soft -Os -static -pthread -s -Wall -Wextra -Werror src/zerg.c src/wifi.c -o "$r/init"
qemu-arm -cpu arm1176 "$r/init" --test
arm-linux-gnueabi-gcc -march=armv6 -mfloat-abi=soft -Os -static -pthread -Wall -Wextra -Werror wifi/test.c -o /tmp/wifi-test
qemu-arm -cpu arm1176 /tmp/wifi-test
cp "$d"/*.hcd "$r/lib/firmware/brcm/"
fw="$base/firmware/usr/lib/firmware/brcm"
# Use the Cypress firmware and CLM pair for the original CYW43430.
for ext in bin clm_blob; do
    cp "$fw/../cypress/cyfmac43430-sdio.$ext" "$r/lib/firmware/brcm/brcmfmac43430-sdio.$ext"
done
cp -L "$fw/brcmfmac43430-sdio.raspberrypi,model-zero-w.txt" "$r/lib/firmware/brcm/brcmfmac43430-sdio.txt"
nvram="$r/lib/firmware/brcm/brcmfmac43430-sdio.txt"
sed -i 's/^ccode=ALL$/ccode=IT/' "$nvram"
[[ $(grep '^ccode=' "$nvram") == ccode=IT ]]
cp "$r/lib/firmware/brcm/brcmfmac43430-sdio.txt" "$r/lib/firmware/brcm/brcmfmac43430-sdio.raspberrypi,model-zero-w.txt"
cp "$base"/regulatory.db* "$r/lib/firmware/"
usb=$base/usb
mkdir -p "$usb/overlays"
cp "$d/boot/"*.dtb "$usb/"
cp "$d/boot/overlays/"*.dtbo "$usb/overlays/"
cp "$d/boot/start_cd.elf" "$usb/start.elf"
cp "$d/boot/fixup_cd.dat" "$usb/fixup.dat"
cp .local-tools/usr/share/rpiboot/msd/bootcode.bin "$usb/"
cp "$obj/arch/arm/boot/zImage" "$usb/kernel.img"
cat > "$usb/config.txt" <<'END'
arm_64bit=0
gpu_mem=16
start_file=start.elf
fixup_file=fixup.dat
disable_splash=1
boot_delay=0
kernel=kernel.img
device_tree=bcm2708-rpi-zero-w.dtb
dtoverlay=dwc2,dr_mode=peripheral
initramfs init.gz followkernel
END
echo 'quiet loglevel=3 rdinit=/init rootfstype=ramfs cfg80211.ieee80211_regdom=IT' > "$usb/cmdline.txt"
(cd "$r" && find . -exec touch -d @1797033600 {} + && find . -print0 | sort -z | cpio --reproducible --null -o -H newc --owner=0:0) | gzip -n -6 > "$usb/init.gz"
sd=$(mktemp -d)
cp -r "$usb/." "$sd/"
cp NOTICE.txt "$sd/NOTICE.txt"
cp LICENSE "$sd/GPL-2.txt"
cp "$d/boot/bootcode.bin" "$sd/"
img=$base/ZeroG.img
fat=$base/boot.fat
truncate -s 0 "$fat" "$img"
truncate -s 32M "$fat"
mkfs.fat -F16 -i 5A455247 -h 2048 -n ZERGBOOT "$fat"
mcopy -i "$fat" -s "$sd"/* ::/
fsck.fat -n "$fat"
truncate -s 33M "$img"
printf 'label: dos\nlabel-id: 0x5a455247\nstart=2048,size=65536,type=0e,bootable\n' | sfdisk --no-reread "$img"
printf 'ZERG-SD-BOOT-v1' | dd of="$img" conv=notrunc status=none
dd if="$fat" of="$img" bs=1M seek=1 conv=notrunc status=none
sfdisk --verify "$img"
qemu-arm -cpu arm1176 "$r/init" --check-boot-card "$img"
if qemu-arm -cpu arm1176 "$r/init" --check-boot-card "$fat"; then exit 1; fi
verify=$(mktemp -d)
mcopy -s -i "$img@@1M" '::*' "$verify/"
diff -qr "$sd" "$verify"
gzip -n -6 -c "$img" > ZeroG.img.gz
gzip -t ZeroG.img.gz
sha256sum ZeroG.img.gz > ZeroG.img.gz.sha256
wc -c "$usb"/{kernel.img,init.gz} ZeroG.img.gz
