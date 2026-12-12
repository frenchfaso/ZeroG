#!/bin/bash
set -euo pipefail
cd .build/wifi
cp usb/overlays/dwc2.dtbo /tmp/dwc2.dtbo
fdtput -r /tmp/dwc2.dtbo /__symbols__ /__overrides__ /__local_fixups__
fdtoverlay -i usb/bcm2708-rpi-zero-w.dtb -o /tmp/board.dtb /tmp/dwc2.dtbo
fdtput -t s /tmp/board.dtb /soc/usb@7e980000 dr_mode peripheral
# QEMU emulates a Zero without radio. Use PL011 as console in this test only.
fdtput -t s /tmp/board.dtb /soc/serial@7e201000/bluetooth status disabled
status=0
timeout 10 qemu-system-arm -M raspi0 -kernel usb/kernel.img -dtb /tmp/board.dtb -initrd usb/init.gz -append "console=ttyAMA1 earlycon=pl011,0x20201000 rdinit=/init loglevel=7" -display none -serial stdio -no-reboot >qemu.log 2>&1 || status=$?
tail -12 qemu.log
[[ $status == 124 ]]
grep -q 'Run /init as init process' qemu.log
grep -q 'LUN: removable' qemu.log
! grep -Eq 'Internal error|Kernel panic|Unhandled fault|Oops:' qemu.log
