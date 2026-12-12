#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")"
if ! podman image exists localhost/zerg-dev; then
  podman build -t localhost/zerg-dev -f Containerfile - < Containerfile
fi
if ! podman image exists localhost/zerg-mini; then
  podman build -t localhost/zerg-mini -f Containerfile.mini - < Containerfile.mini
fi
[[ -s .build/pi/boot/start_cd.elf && -e .local-tools/usr/share/rpiboot/msd/bootcode.bin ]] || bash fetch.sh
mkdir -p .build/mini
mkdir -p .build/wifi
cp /lib/firmware/regulatory.db /lib/firmware/regulatory.db.p7s .build/wifi/
run=(podman run --rm -v "$PWD:/work")
"${run[@]}" localhost/zerg-mini bash wifi/fetch.sh
if [[ ! -s .build/mini/source.deb ]]; then
  "${run[@]}" localhost/zerg-mini bash -ec 'cd .build/mini; curl -fLsS --retry 3 https://archive.raspberrypi.com/debian/pool/main/l/linux/linux-source-6.18_6.18.65-1+rpt1_all.deb -o source.tmp; mv source.tmp source.deb'
fi
"${run[@]}" --network none localhost/zerg-mini bash -ec '
cd .build/mini
echo "767d1e694c83ff7638734e52697d08b85efc32fb97d1c9a6c36143f73444c0bd  source.deb" | sha256sum -c
if [[ ! -e linux/Makefile ]]; then
  dpkg-deb -x source.deb /tmp/src
  mkdir -p linux
  tar -xf /tmp/src/usr/src/linux-source-6.18.tar.xz --strip-components=1 -C linux
fi
cd /work
if [[ ! -e .build/wifi/linux/Makefile ]]; then cp -ar --reflink=auto .build/mini/linux .build/wifi/; fi
bash wifi/compile.sh
bash mini/package.sh'
