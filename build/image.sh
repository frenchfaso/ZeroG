#!/bin/bash
set -euo pipefail
[[ -f /run/.containerenv ]] || exit 1
export ARCH=arm CROSS_COMPILE=arm-linux-gnueabi- KBUILD_BUILD_USER=zerg KBUILD_BUILD_HOST=podman
export KBUILD_BUILD_TIMESTAMP='2026-12-12 00:00:00 UTC'
export KBUILD_BUILD_VERSION=1
base=$PWD/.build
obj=$base/obj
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
make -C "$linux" O="$obj" KCONFIG_ALLCONFIG="$PWD/kernel/defconfig" allnoconfig
make -C "$linux" O="$obj" -j"$(nproc)" zImage > "$base/make.log" 2>&1 || { tail -30 "$base/make.log"; exit 1; }
while read -r option; do
  case "$option" in
    *=y) grep -Fxq "$option" "$obj/.config" || { echo "Missing $option"; exit 1; } ;;
    *=n) grep -Fxq "# ${option%=n} is not set" "$obj/.config" || exit 1 ;;
  esac
done < kernel/defconfig

# Extract firmware and keep development tools out of the SD image.
for pkg in raspi pi bluez fw loader; do
    dpkg-deb -x "$base/downloads/$pkg.deb" "/tmp/$pkg"
done
install -m 755 /tmp/loader/usr/bin/rpiboot "$base/rpiboot"
dt=/tmp/pi/usr/lib/modules/6.18.65+rpt-rpi-v6/dtb
r=$(mktemp -d)
mkdir -p "$r"/{dev,proc,sys,config,ffs,wifi,lib/firmware/brcm}
# Build only static musl. Keep the toolchain's glibc headers out of the search path.
musl=$base/musl-1.2.6
if [[ ! -f "$musl/installed" ]]; then
    tar -xf "$base/downloads/musl-1.2.6.tar.gz" -C /tmp
    (
        cd /tmp/musl-1.2.6 || exit 1
        CFLAGS="-march=armv6 -mfloat-abi=soft -Os -ffunction-sections -fdata-sections" \
            ./configure --target=arm-linux-musleabi --prefix="$musl" \
            --disable-shared --enable-wrapper=gcc --disable-optimize || exit 1
        make -j"$(nproc)" install || exit 1
        cp COPYRIGHT "$musl/COPYRIGHT" || exit 1
        touch "$musl/installed"
    ) > "$base/musl.log" 2>&1 || { tail -25 "$base/musl.log"; exit 1; }
fi
mkdir -p /tmp/uapi
ln -s /usr/arm-linux-gnueabi/include/{linux,asm,asm-generic} /tmp/uapi/
cc=(arm-linux-gnueabi-gcc -specs="$musl/lib/musl-gcc.specs" -idirafter /tmp/uapi
    -march=armv6 -mfloat-abi=soft -Os -flto -ffunction-sections -fdata-sections
    -Wl,--gc-sections,--build-id=none -static -pthread -s -Wall -Wextra -Werror)
"${cc[@]}" src/main.c src/wifi.c -o "$r/init"
qemu-arm -cpu arm1176 "$r/init" --test
"${cc[@]}" tests/wifi.c -o /tmp/wifi-test
qemu-arm -cpu arm1176 /tmp/wifi-test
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
usb=$(mktemp -d)
mkdir -p "$usb/overlays"
cp "$dt/bcm2708-rpi-zero-w.dtb" "$usb/"
cp "$dt/overlays/dwc2.dtbo" "$usb/overlays/"
cp "$(find /tmp/raspi -name start_cd.elf -print -quit)" "$usb/start.elf"
cp "$(find /tmp/raspi -name fixup_cd.dat -print -quit)" "$usb/fixup.dat"
cp /tmp/loader/usr/share/rpiboot/msd/bootcode.bin "$usb/"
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
(cd "$r" && find . -exec touch -d @1797033600 {} + && find . -print0 | sort -z | cpio --reproducible --null -o -H newc --owner=0:0) | gzip -n -9 > "$usb/init.gz"
sd=$(mktemp -d)
cp -r "$usb/." "$sd/"
cp NOTICE.txt "$sd/NOTICE.txt"
cp "$musl/COPYRIGHT" "$sd/MUSL.txt"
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
qemu-arm -cpu arm1176 "$r/init" --check-boot-card "$img"
if qemu-arm -cpu arm1176 "$r/init" --check-boot-card "$fat"; then exit 1; fi
verify=$(mktemp -d)
mcopy -s -i "$img@@1M" '::*' "$verify/"
diff -qr "$sd" "$verify"
gzip -n -9 -c "$img" > ZeroG.img.gz
gzip -t ZeroG.img.gz
sha256sum ZeroG.img.gz > ZeroG.img.gz.sha256
mkdir -p "$base/boot-usb"
cp -r "$usb/." "$base/boot-usb/"
wc -c "$usb"/{kernel.img,init.gz} ZeroG.img.gz
