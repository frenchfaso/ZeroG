#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")"
dir="$PWD/.build/wifi/usb"
[[ -s "$dir/init.gz" && -s "$dir/kernel.img" ]] || { echo "Build first with ./build.sh"; exit 1; }
if [[ $(uname) == Linux ]]; then bash test-boot.sh --check; fi
tool=${RPIBOOT:-}
if [[ -z "$tool" && $(uname -sm) == "Linux x86_64" ]]; then tool=.local-tools/usr/bin/rpiboot; fi
[[ -x "$tool" ]] || tool=$(command -v rpiboot)
exec "$tool" -d "$dir"
