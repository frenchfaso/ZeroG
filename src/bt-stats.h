/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef ZEROG_BT_STATS_H
#define ZEROG_BT_STATS_H

/* Read-only vendor request. The reply contains little-endian uint32_t values. */
#define BT_STATS_REQUEST 0x5a
#define BT_STATS_VERSION 1
enum bt_counter {
    ACL_TO_RADIO, ACL_TO_USB, EVENTS_TO_USB, BAD_FRAME, HCI_FAILURE,
    USB_FAILURE, RETRIES, QUEUE_FULL, SLOW_FORWARD, MAX_FORWARD_US,
    SLOW_EVENT, MAX_EVENT_US, BT_COUNTERS
};
#endif
