#!/bin/bash
set -euo pipefail
[[ -f /run/.containerenv ]] || exit 1
base=$PWD/.build
# Extract a fresh kernel tree only when the pinned source or patch changes.
key=$(sha256sum "$base/downloads/source.deb" kernel/zerog.patch | sha256sum | cut -c1-16)
linux="$base/linux-$key"
if [[ ! -f "$linux/.patched" ]]; then
    dpkg-deb -x "$base/downloads/source.deb" /tmp/source
    mkdir -p "$linux"
    tar -xf /tmp/source/usr/src/linux-source-6.18.tar.xz --strip-components=1 -C "$linux"
    patch -s -d "$linux" -p1 < kernel/zerog.patch
    touch "$linux/.patched"
fi
driver=$linux/drivers/net/wireless/broadcom/brcm80211/brcmfmac
for h in kernel/zerg*.h; do
    cmp -s "$h" "$driver/${h##*/}" || cp "$h" "$driver/"
done

for pkg in raspi pi bluez fw loader; do
    dpkg-deb -x "$base/downloads/$pkg.deb" "/tmp/$pkg"
done
install -m 755 /tmp/loader/usr/bin/rpiboot "$base/rpiboot"
gcc -O2 -Wall -Wextra -Werror tests/stats.c -o "$base/zerog-stats"
dt=/tmp/pi/usr/lib/modules/6.18.65+rpt-rpi-v6/dtb
r=/tmp/root
mkdir -p "$r"/{dev,proc,sys,config,ffs,wifi,lib/firmware/brcm}
cp "$(find /tmp/bluez -name BCM43430A1.hcd -print -quit)" "$r/lib/firmware/brcm/"
fw="/tmp/fw/usr/lib/firmware/brcm"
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

# Use the patched Pi tree and the external toolchain selected by Buildroot.
br=/br/buildroot-2026.11
[[ -d "$br" ]] || tar -xf "$br.tar.xz" -C /br
mkdir -p /br/out
echo "LINUX_OVERRIDE_SRCDIR = $linux" > /br/out/local.mk
buildroot() { make -C "$br" O=/br/out "$@"; }
buildroot BR2_DEFCONFIG=/work/build/buildroot.config defconfig
buildroot toolchain
make -C "$linux" O=/br/config ARCH=arm CROSS_COMPILE=/br/out/host/bin/arm-linux- \
    KCONFIG_ALLCONFIG=/work/kernel/defconfig allnoconfig
cp /br/config/.config /br/kconfig
buildroot linux-reconfigure
buildroot
obj=/br/out/build/linux-custom
while read -r option; do
  case "$option" in
    *=y|*=[0-9]*) grep -Fxq "$option" "$obj/.config" || { echo "Missing $option"; exit 1; } ;;
    *=n) grep -Fxq "# ${option%=n} is not set" "$obj/.config" || exit 1 ;;
  esac
done < kernel/defconfig

usb=$(mktemp -d)
mkdir -p "$usb/overlays"
cp "$dt/bcm2708-rpi-zero-w.dtb" "$usb/"
cp "$dt/overlays/dwc2.dtbo" "$usb/overlays/"
cp "$(find /tmp/raspi -name start_cd.elf -print -quit)" "$usb/start.elf"
cp "$(find /tmp/raspi -name fixup_cd.dat -print -quit)" "$usb/fixup.dat"
cp /tmp/loader/usr/share/rpiboot/msd/bootcode.bin "$usb/"
cp /br/out/images/zImage "$usb/kernel.img"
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
cp /br/out/images/rootfs.cpio.gz "$usb/init.gz"
sd=$(mktemp -d)
cp -r "$usb/." "$sd/"
cp NOTICE.txt "$sd/NOTICE.txt"
tar -xOf "$base/downloads/musl-1.2.6.tar.gz" musl-1.2.6/COPYRIGHT > "$sd/MUSL.txt"
cp LICENSE "$sd/GPL-2.txt"
cp "$(find /tmp/raspi -name bootcode.bin -print -quit)" "$sd/"
img=$base/ZeroG.img
fat=$base/boot.fat
truncate -s 0 "$fat" "$img"
truncate -s 7M "$fat"
mkfs.fat --invariant -F16 -s 1 -i 5A455247 -h 2048 -n ZERGBOOT "$fat"
find "$sd" -exec touch -d @1797033600 {} +
mcopy -i "$fat" -sm "$sd"/* ::/
fsck.fat -n "$fat"
truncate -s 8M "$img"
printf 'label: dos\nlabel-id: 0x5a455247\nstart=2048,size=14336,type=0e,bootable\n' | sfdisk --no-reread "$img"
printf 'ZERG-SD-BOOT-v1' | dd of="$img" conv=notrunc status=none
dd if="$fat" of="$img" bs=1M seek=1 conv=notrunc status=none
sfdisk --verify "$img"
qemu-arm -cpu arm1176 /br/out/target/init --check-boot-card "$img"
if qemu-arm -cpu arm1176 /br/out/target/init --check-boot-card "$fat"; then exit 1; fi
verify=$(mktemp -d)
mcopy -s -i "$img@@1M" '::*' "$verify/"
diff -qr "$sd" "$verify"
gzip -n -9 -c "$img" > ZeroG.img.gz
gzip -t ZeroG.img.gz
sha256sum ZeroG.img.gz > ZeroG.img.gz.sha256
mkdir -p "$base/boot-usb"
cp -r "$usb/." "$base/boot-usb/"
wc -c "$usb"/{kernel.img,init.gz} ZeroG.img.gz
