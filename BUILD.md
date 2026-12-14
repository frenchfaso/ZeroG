# Building ZeroG

Use x86-64 Linux, rootless Podman and wireless-regdb with both
`regulatory.db` and `regulatory.db.p7s` under `/lib/firmware`.
Allow about 10 GB for the container, downloads and build cache.

```sh
./build.sh test
sha256sum -c ZeroG.img.gz.sha256
```

Buildroot 2026.11 runs inside Podman. The first build downloads the Bootlin
ARMv6 musl toolchain and host tools. Buildroot uses the patched Raspberry Pi
Linux 6.18.65 tree and builds a minimal initramfs with a static C program
as PID 1. The cache lives in `.build/`.

The output is an 8 MiB disk image compressed with gzip. Each build runs
ARM userspace tests and checks the FAT filesystem, partition layout and
boot marker. The optional `test` argument also boots the kernel and initramfs
in QEMU up to storage initialization. No build step writes a physical drive.

To test in RAM, connect one Zero W without a card and run `./boot.sh`
after building. Your account needs USB access for rpiboot. Check the real
hardware with `lsusb -t`, `nmcli device`, `bluetoothctl list` and `lsblk`.

## Bluetooth diagnostics

Find ZeroG's bus and device numbers with `lsusb -d 0a5c:0bdc`. For example,
for bus 003 and device 012, run `.build/zerog-stats /dev/bus/usb/003/012`.
Linux requires read/write access to the USB node for control requests.
The helper checks the product name and reads counters without detaching
drivers or recording audio. Totals and maxima reset on power loss.

Compare two readings during playback. Forward time runs from the first
USB packet read to the HCI send returning. Event time covers the USB
interrupt write. Neither includes radio or earbud buffering. A full
eight-frame queue means the receiver had to wait for USB bulk IN space.

## Where things live

- `src/` runs as PID 1. It controls the LED, Bluetooth HCI, removable storage
  and the Wi-Fi USB endpoints. The host manages network profiles.
- `kernel/` contains the Linux configuration, patch and SDIO bridge.
  Broadcom BCDC commands and frames travel between the radio and the host.
- `build/` contains the container, Buildroot config, rootfs and image scripts.
  Set both country codes in `image.sh` before building outside Italy.
- `tests/` exercises USB commands and checks the emulated boot. QEMU cannot
  validate a radio link or the physical USB connection.

## Wi-Fi firmware

The original Zero W uses [Cypress CYW43438](https://www.raspberrypi.com/news/raspberry-pi-zero-w-joins-family/).
The driver reports BCM43430/1. This build pairs Cypress 7.45.98 with its
CLM radio data. [Raspberry Pi switched the Zero W alias](https://github.com/RPi-Distro/firmware-nonfree/commit/3e54334)
to Synaptics 7.45.96.s1 for WPA3. The public [package licenses](https://github.com/RPi-Distro/firmware-nonfree/blob/trixie/debian/copyright)
restrict that binary to use with Synaptics chips. Do not assume WPA3
support with the Cypress image.

## Release sources

Use the tag matching your image. The build downloads and checks all
dependencies automatically. To use the archived Linux 6.18.65+rpt1 source
from [v0.1.1](https://github.com/frenchfaso/ZeroG/releases/tag/v0.1.1),
download the kernel parts and assemble them in an empty directory.

```sh
gh release download v0.1.1 -R frenchfaso/ZeroG -p 'linux-source-6.18.deb.part-*' -p SHA256SUMS
cat linux-source-6.18.deb.part-* > linux-source-6.18.deb
grep '  linux-source-6.18.deb$' SHA256SUMS | sha256sum -c
```

Place the assembled file at `.build/downloads/source.deb` in your checkout.
Use the current tag's `kernel/` directory for the configuration and patches.
The musl source archive goes in `.build/downloads/musl-1.2.6.tar.gz`.
See [NOTICE.txt](NOTICE.txt) for licenses.

## Host compatibility

Linux needs `brcmfmac`, `btusb` and `usb-storage`. During startup ZeroG
briefly reconnects so Linux can load the Wi-Fi driver and its
`brcmfmac_wcc` plugin. ZeroG uses Broadcom's
runtime USB ID `0a5c:0bdc` for driver matching. This ID belongs to Broadcom
and is not assigned to ZeroG. The host may display a Broadcom product name.
Bluetooth SCO audio is unsupported. A2DP, macOS and Windows are unverified.
