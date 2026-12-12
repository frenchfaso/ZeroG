#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")"
case ${1:-} in
    ""|test) ;;
    *) echo "Usage: ./build.sh [test]" >&2; exit 2 ;;
esac
image=localhost/zerog-buildroot
podman build -t "$image" -f build/Containerfile - < build/Containerfile
mkdir -p .build/br
run=(podman run --rm -v "$PWD:/work" -v "$PWD/.build/br:/br")
"${run[@]}" "$image" bash build/fetch.sh
cp /lib/firmware/regulatory.db{,.p7s} .build/
"${run[@]}" -e FORCE_UNSAFE_CONFIGURE=1 "$image" bash build/image.sh
if [[ ${1:-} == test ]]; then
    "${run[@]}" --network none "$image" bash tests/boot.sh
fi
