/* SPDX-License-Identifier: GPL-2.0-only */
/* Included in brcmfmac/sdio.c, for the single, soldered-down Zero W radio.
 * SDPCM framing, clock management, firmware/CLM loading remain in brcmfmac.
 * A local, root-only descriptor transports BCDC commands and packets.
 */
#include <linux/miscdevice.h>
#include <linux/fs.h>
#include <linux/uaccess.h>
#include "zerg_io.h"
static DEFINE_MUTEX(zg_lock);
static struct device *zg_dev;
static DECLARE_WAIT_QUEUE_HEAD(zg_wait);
static struct sk_buff_head zg_queue;
static bool zg_packet(struct sk_buff *skb)
{
    if (!smp_load_acquire(&zg_online))
        return false;
    if (skb->len < 4 || skb->len > ZG_FRAME ||
        skb_queue_len(&zg_queue) >= 128) {
        kfree_skb(skb);
        return true;
    }
    skb_queue_tail(&zg_queue, skb);
    wake_up_interruptible(&zg_wait);
    return true;
}

static ssize_t zg_read(struct file *fp, char __user *data, size_t count, loff_t *off)
{
    struct sk_buff *skb;
    int n;
    do {
        n = wait_event_interruptible(zg_wait, !skb_queue_empty(&zg_queue) ||
                                     !READ_ONCE(zg_online));
        if (n) return n;
        if (!READ_ONCE(zg_online)) return -ENODEV;
        skb = skb_dequeue(&zg_queue);
    } while (!skb);
    n = skb->len;
    if (count < n || skb_linearize(skb) || copy_to_user(data, skb->data, n))
        n = -EFAULT;
    kfree_skb(skb);
    return n;
}
static ssize_t zg_write(struct file *fp, const char __user *data, size_t n, loff_t *off)
{
    struct sk_buff *skb;
    int ret;
    if (n < 4 || n > ZG_FRAME) return -EINVAL;
    skb = alloc_skb(n + 1024, GFP_KERNEL);
    if (!skb) return -ENOMEM;
    skb_reserve(skb, 256);
    if (copy_from_user(skb_put(skb,n), data,n)) {
        kfree_skb(skb);
        return -EFAULT;
    }
    if ((skb->data[0] >> 4) != 2 || 4 + 4*skb->data[3] > n) {
        kfree_skb(skb);
        return -EINVAL;
    }
    skb->priority = skb->data[1] & 7;
    mutex_lock(&zg_lock);
    ret = zg_dev ? brcmf_sdio_bus_txdata(zg_dev, skb) : -ENODEV;
    mutex_unlock(&zg_lock);
    if (ret) {
        kfree_skb(skb);
        return ret;
    }
    return n;
}
static long zg_ioctl(struct file *fp, unsigned int cmd, unsigned long arg)
{
    struct zg_command __user *user = (void __user *)arg;
    struct brcmf_bus *bus;
    u32 len;
    u8 *buf;
    int ret;
    if (cmd != ZG_XFER) return -ENOTTY;
    if (get_user(len, &user->length)) return -EFAULT;
    if (len < 16 || len > ZG_CMD) return -EINVAL;
    /* SDIO prepends its own header and rounds the transfer to a block. */
    buf = kzalloc(ZG_REPLY + 1024, GFP_KERNEL);
    if (!buf) return -ENOMEM;
    if (copy_from_user(buf + 256, user->bytes, len)) {
        ret = -EFAULT;
        goto out;
    }
    mutex_lock(&zg_lock);
    ret = -ENODEV;
    if (zg_dev) {
        bus = dev_get_drvdata(zg_dev);
        mutex_lock(&bus->drvr->proto_block);
        ret = brcmf_sdio_bus_txctl(zg_dev, buf + 256, len);
        if (!ret)
            ret = brcmf_sdio_bus_rxctl(zg_dev, buf, ZG_REPLY);
        mutex_unlock(&bus->drvr->proto_block);
    }
    mutex_unlock(&zg_lock);
    if (ret > ZG_REPLY) ret = -EMSGSIZE;
    if (ret > 0 && copy_to_user(user->bytes, buf, ret)) ret = -EFAULT;
out:
    kfree_sensitive(buf);
    return ret;
}
static const struct file_operations zg_ops = {
    .owner = THIS_MODULE, .read = zg_read, .write = zg_write,
    .unlocked_ioctl = zg_ioctl,
};
static struct miscdevice zg_misc = {
    .minor = MISC_DYNAMIC_MINOR, .name = "zerg-radio", .fops = &zg_ops,
    .mode = 0600,
};
static void zg_start(struct device *dev)
{
    mutex_lock(&zg_lock);
    if (!zg_dev && !misc_register(&zg_misc)) {
        zg_dev = dev;
        skb_queue_head_init(&zg_queue);
        smp_store_release(&zg_online, true);
    }
    mutex_unlock(&zg_lock);
}
static void zg_stop(struct device *dev)
{
    mutex_lock(&zg_lock);
    if (zg_dev == dev) {
        WRITE_ONCE(zg_online, false);
        zg_dev = NULL;
        misc_deregister(&zg_misc);
        wake_up_interruptible(&zg_wait);
    }
    mutex_unlock(&zg_lock);
}
