#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")"
case ${1:-} in
    ""|test) ;;
    *) echo "Usage: ./build.sh [test]" >&2; exit 2 ;;
esac
image=localhost/zerog
podman build -t "$image" -f build/Containerfile - < build/Containerfile
run=(podman run --rm -v "$PWD:/work")
"${run[@]}" "$image" bash build/fetch.sh
cp /lib/firmware/regulatory.db{,.p7s} .build/
"${run[@]}" --network none "$image" bash build/image.sh
if [[ ${1:-} == test ]]; then
    "${run[@]}" --network none "$image" bash tests/boot.sh
fi
