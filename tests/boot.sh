#!/bin/bash
set -euo pipefail
cd .build
cp boot-usb/overlays/dwc2.dtbo /tmp/dwc2.dtbo
fdtput -r /tmp/dwc2.dtbo /__symbols__ /__overrides__ /__local_fixups__
fdtoverlay -i boot-usb/bcm2708-rpi-zero-w.dtb -o /tmp/board.dtb /tmp/dwc2.dtbo
fdtput -t s /tmp/board.dtb /soc/usb@7e980000 dr_mode peripheral
# QEMU emulates a Zero without radio. Use PL011 as console in this test only.
fdtput -t s /tmp/board.dtb /soc/serial@7e201000/bluetooth status disabled
status=0
timeout 10 qemu-system-arm -M raspi0 -kernel boot-usb/kernel.img -dtb /tmp/board.dtb -initrd boot-usb/init.gz -append "console=ttyAMA1 earlycon=pl011,0x20201000 rdinit=/init loglevel=7" -display none -serial stdio -no-reboot >qemu.log 2>&1 || status=$?
tail -12 qemu.log
[[ $status == 124 ]]
grep -q 'Run /init as init process' qemu.log
grep -q 'LUN: removable' qemu.log
if grep -q 'preload failed' qemu.log; then
    grep -q 'Controller does not support device mode' qemu.log
    echo 'QEMU reached USB preload. Test peripheral mode on the physical Pi.'
fi
! grep -Eq 'Internal error|Kernel panic|Unhandled fault|Oops:' qemu.log
