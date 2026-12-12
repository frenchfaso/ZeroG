# Building ZeroG

Use x86-64 Linux, rootless Podman, wireless-regdb (both `regulatory.db`
and `regulatory.db.p7s` under `/lib/firmware`) and a few GB of free space.
The first build downloads Raspberry Pi packages and a Debian container.

```sh
./build.sh
sha256sum -c ZeroG.img.gz.sha256
```

The build produces a compressed 33 MiB disk image. It never writes a
physical drive. ARM userspace tests run under QEMU, followed by FAT and
partition checks. To smoke-test the kernel and initramfs without a Pi:

```sh
podman build -t localhost/zerg-test -f mini/Containerfile.test - < mini/Containerfile.test
podman run --rm --network none -v "$PWD:/work" localhost/zerg-test bash mini/smoke.sh
```

QEMU cannot verify the physical radios or the USB connection. For a RAM
test, connect exactly one original Zero W with an empty slot and run
`./boot.sh` after building. Your account needs USB access for rpiboot.
For normal use, flash the image and boot from microSD.

## How it works

The kernel patch in `wifi/` passes Broadcom BCDC commands and frames
between the SDIO radio and `src/wifi.c`. Linux on the host handles Wi-Fi
through brcmfmac. The Pi stores no network profiles. The C program in
`src/zerg.c` also bridges Bluetooth HCI and manages the removable storage
LUN. The boot card is identified by its MBR marker. Other cards are writable.

A brief first enumeration gives Linux time to load brcmfmac before its
vendor module is requested. If probing stalls on a fresh host, check the
kernel log for brcmfmac and brcmfmac-wcc. Verify the final interfaces with
`lsusb -t`, `nmcli device`, `bluetoothctl list` and `lsblk`.

For a different country, change both IT settings in `mini/package.sh`
before building. Host regulatory rules still apply.

## Release sources

The release tag contains ZeroG and its build scripts. To use the accompanying
kernel source package, place `linux-source-6.18.deb` at
`.build/mini/source.deb` before building. The build verifies its SHA-256.
The original board text file is also available in the release. The packaging
script extracts it from the pinned firmware package and sets the country.
For libc sources, unpack `glibc-source.tar.gz` and use
`dpkg-source -x glibc_2.36-8.dsc`. To relink, install the replacement
ARM EABI development library in the build container and run the build again.
