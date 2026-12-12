#!/bin/bash
set -euo pipefail
repo=https://archive.raspberrypi.com/debian/pool/main
mkdir -p .build/downloads
fetch() {
    local dest=".build/downloads/$1.deb"
    if [[ ! -s "$dest" ]]; then
        curl -fsSL --retry 3 "$2" -o "$dest.tmp"
        mv "$dest.tmp" "$dest"
    fi
    echo "$3  $dest" | sha256sum -c
}
fetch raspi "$repo/r/raspi-firmware/raspi-firmware_1.20260915-1_all.deb" 56b6f8792fb27bcc22f101a5a0d27af637e0d13e85dfc0fde5ff140abc929b0f
fetch bluez "$repo/b/bluez-firmware/bluez-firmware_1.2-13+rpt3_all.deb" 205e6a7a384128df1495c417c5db3ca92cd09f3a34b38acc6503267a65c3d23c
fetch loader 'https://archive.ubuntu.com/ubuntu/pool/multiverse/r/rpiboot/rpiboot_0~20220315+git6fa2ec0+nowin-0ubuntu1_amd64.deb' dcaff72760f5aac84ef1cba6555c3c760ef4483d824f327de657645ba2b09600
fetch pi "$repo/l/linux/linux-image-6.18.65+rpt-rpi-v6_6.18.65-1+rpt1_armhf.deb" 89f31d38863e1c9cfde3d33036bc679e4f985a399ee7124b96ac1535ba7b292c
fetch fw "$repo/f/firmware-nonfree/firmware-brcm80211_20260519-1~bpo13+1+rpt4_all.deb" 45fd359a0783d476eaeb863ffeed6ba4cc701d77a8aea9afeaab7517cc6f42f0
fetch source "$repo/l/linux/linux-source-6.18_6.18.65-1+rpt1_all.deb" 767d1e694c83ff7638734e52697d08b85efc32fb97d1c9a6c36143f73444c0bd
musl=musl-1.2.6.tar.gz
if [[ ! -s .build/downloads/$musl ]]; then
    curl -fsSL --retry 3 "https://sources.buildroot.net/musl/$musl" -o ".build/downloads/$musl.tmp"
    mv ".build/downloads/$musl.tmp" ".build/downloads/$musl"
fi
echo "d585fd3b613c66151fc3249e8ed44f77020cb5e6c1e635a616d3f9f82460512a  .build/downloads/$musl" | sha256sum -c
br=buildroot-2026.11.tar.xz
if [[ ! -s /br/$br ]]; then
    curl -fsSL --retry 3 "https://buildroot.org/downloads/$br" -o "/br/$br.tmp"
    mv "/br/$br.tmp" "/br/$br"
fi
echo "55ca95e9c864403ebd87e346110a68d8c079644e9922cd886872674e4797d616  /br/$br" | sha256sum -c
