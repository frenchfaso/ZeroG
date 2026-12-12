#!/bin/bash
set -euo pipefail
[[ -f /run/.containerenv ]] || exec podman run --rm -v "$PWD:/work" localhost/zerg-dev bash fetch.sh
mkdir -p .build/pi/boot/overlays .build/pi/mod .local-tools
repo=https://archive.raspberrypi.com/debian/pool/main
fetch(){
  local dest=.build/$1.deb
  if [[ ! -s "$dest" ]]; then
    curl -fsSL --retry 3 "$2" -o "$dest.tmp"
    mv "$dest.tmp" "$dest"
  fi
  echo "$3  $dest" | sha256sum -c
  dpkg-deb -x "$dest" "/tmp/$1"
}
fetch raspi "$repo/r/raspi-firmware/raspi-firmware_1.20260915-1_all.deb" 56b6f8792fb27bcc22f101a5a0d27af637e0d13e85dfc0fde5ff140abc929b0f
fetch bluez "$repo/b/bluez-firmware/bluez-firmware_1.2-13+rpt3_all.deb" 205e6a7a384128df1495c417c5db3ca92cd09f3a34b38acc6503267a65c3d23c
fetch loader 'https://archive.ubuntu.com/ubuntu/pool/multiverse/r/rpiboot/rpiboot_0~20220315+git6fa2ec0+nowin-0ubuntu1_amd64.deb' dcaff72760f5aac84ef1cba6555c3c760ef4483d824f327de657645ba2b09600
cp -r /tmp/loader/usr .local-tools/
for f in start_cd.elf fixup_cd.dat bootcode.bin; do
  cp "$(find /tmp/raspi -name "$f" -type f -print -quit)" .build/pi/boot/
done
cp "$(find /tmp/bluez -name BCM43430A1.hcd -type f -print -quit)" .build/pi/
bash kernel.sh
