#!/bin/bash
set -eu
cd .build/wifi
if [[ ! -s fw.deb ]]; then
 curl -fLsS --retry 3 'https://archive.raspberrypi.com/debian/pool/main/f/firmware-nonfree/firmware-brcm80211_20260519-1~bpo13+1+rpt4_all.deb' -o fw.tmp
 mv fw.tmp fw.deb
fi
echo '45fd359a0783d476eaeb863ffeed6ba4cc701d77a8aea9afeaab7517cc6f42f0  fw.deb' | sha256sum -c
dpkg-deb -x fw.deb firmware
