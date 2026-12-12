#!/bin/bash
set -euo pipefail
cd .build
v=6.18.65+rpt-rpi-v6
sum=89f31d38863e1c9cfde3d33036bc679e4f985a399ee7124b96ac1535ba7b292c
if [[ ! -e pi.deb ]]; then
  curl -fsSL --retry 2 "https://archive.raspberrypi.com/debian/pool/main/l/linux/linux-image-${v}_6.18.65-1+rpt1_armhf.deb" -o pi.deb.tmp
  mv pi.deb.tmp pi.deb
fi
echo "$sum  pi.deb" | sha256sum -c
k=$(mktemp -d)
dpkg-deb -x pi.deb "$k"
ln -s usr/lib "$k/lib"
depmod -b "$k" "$v"
dt="$k/lib/modules/$v/dtb"
cp "$k/boot/vmlinuz-$v" pi/boot/kernel.img
cp "$dt/bcm2708-rpi-zero-w.dtb" pi/boot/
cp "$dt"/overlays/{dwc2,disable-wifi}.dtbo pi/boot/overlays/
for m in dwc2 usb_f_fs usb_f_mass_storage hci_uart; do
  modprobe -d "$k" -S "$v" --show-depends "$m"
done | awk '$1=="insmod" && !seen[$2]++ {print $2}' > pi/paths
: > pi/modules
while read -r path; do
  cp "$path" pi/mod/
  echo "${path##*/}" >> pi/modules
done < pi/paths
echo "$v" > pi/version
(cd pi && sha256sum boot/*.* boot/overlays/* mod/* *.hcd > SHA256SUMS)
