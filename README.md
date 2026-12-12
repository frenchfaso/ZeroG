# ZeroG

**One Pi. One cable. Three fewer dongles.**

Turn an original Raspberry Pi Zero W into a **2.4 GHz Wi-Fi adapter**, a
**Bluetooth controller** and a **microSD reader/writer** for Linux.
The Pi boots into RAM, so the very slot that got it started is up for grabs.

[SD images and checksums](https://github.com/frenchfaso/ZeroG/releases) · [Build it yourself](BUILD.md)

## Take it for a spin

1. Build or download `ZeroG.img.gz` and flash it to a spare microSD
   with Raspberry Pi Imager. Skip OS customisation.
   **This erases the card.**
2. Insert it and connect a data cable to **USB**, next to mini-HDMI.
   The **PWR IN** port will give you a very small green lamp.
3. Wait for the steady green LED and USB detection. Use your usual Linux
   Wi-Fi and Bluetooth controls.
4. Want the reader? Leave the Pi plugged in, swap the hidden boot card for
   a data card and **eject it on the computer before removal**. Put the boot
   card back before the next power-up.

## Tiny print for a tiny computer

Experimental. Use a trusted host and spare cards. Linux needs `brcmfmac`,
`btusb` and `usb-storage`. The prototype uses Broadcom's runtime USB ID
`0a5c:0bdc` for driver matching. It belongs to Broadcom, so `lsusb` may
call your Pi a Broadcom adapter. ZeroG has no assigned USB ID.

Wi-Fi defaults to Italy (`IT`). Check local radio settings before use.
Tested on an original Zero W with Cypress 7.45.98 and a Linux host.
WPA2 worked, including automatic reconnection after a power cycle and
checksum-verified downloads over USB Wi-Fi. WPA3 is unverified.
Headset calls and microphones (Bluetooth SCO) are unsupported. Stereo
playback (A2DP), macOS and Windows are untested. See the release
notes for hardware test coverage.

ZeroG code is [GPL-2.0-only](LICENSE). The image includes proprietary Pi
and radio firmware under [separate terms](NOTICE.txt).
