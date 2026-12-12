# Building ZeroG

Use x86-64 Linux, rootless Podman and wireless-regdb with both
`regulatory.db` and `regulatory.db.p7s` under `/lib/firmware`.
Allow several GB for the toolchain and kernel tree.

```sh
./build.sh test
sha256sum -c ZeroG.img.gz.sha256
```

The build verifies the pinned downloads, then compiles offline. It runs
ARM userspace tests and checks the FAT filesystem, partition layout and
boot marker. The optional `test` argument also boots the kernel and initramfs
in QEMU. No build step writes a physical drive.

To test in RAM, connect one Zero W without a card and run `./boot.sh`
after building. Your account needs USB access for rpiboot. Check the real
hardware with `lsusb -t`, `nmcli device`, `bluetoothctl list` and `lsblk`.

## Where things live

- `src/` runs as PID 1. It controls the LED, Bluetooth HCI, removable storage
  and the Wi-Fi USB endpoints. The host manages network profiles.
- `kernel/` contains the Linux configuration, patch and SDIO bridge.
  Broadcom BCDC commands and frames travel between the radio and the host.
- `build/` contains the container, pinned downloads and image assembly.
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

Use the tag matching your image. For this tree, a cached kernel source
package goes in `.build/downloads/source.deb`. The build verifies the hash.
The firmware package provides the original board text file. To relink
against a modified glibc, install its ARM EABI development files in the
build container and rebuild. See [NOTICE.txt](NOTICE.txt) for licenses.

## Host compatibility

Linux needs `brcmfmac`, `btusb` and `usb-storage`. ZeroG uses Broadcom's
runtime USB ID `0a5c:0bdc` for driver matching. This ID belongs to Broadcom
and is not assigned to ZeroG. The host may display a Broadcom product name.
Bluetooth SCO audio is unsupported. A2DP, macOS and Windows are unverified.
