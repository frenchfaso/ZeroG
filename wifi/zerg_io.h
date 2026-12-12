/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef ZERG_IO_H
#define ZERG_IO_H
#include <linux/ioctl.h>
#include <linux/types.h>
#define ZG_FRAME 1600
#define ZG_CMD 1518
#define ZG_REPLY (8192+16)
struct zg_command {
    __u32 length;
    __u8 bytes[ZG_REPLY];
};
#define ZG_XFER _IOWR('Z', 1, __u32)
#endif
