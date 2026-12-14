// SPDX-License-Identifier: GPL-2.0-only
// Read only ZeroG's aggregate counters without detaching the kernel drivers.
#include <endian.h>
#include <fcntl.h>
#include <linux/usbdevice_fs.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/ioctl.h>
#include <unistd.h>
#include "../src/bt-stats.h"

int main(int argc,char **argv){
    if(argc!=2){
        fprintf(stderr,"Usage: %s /dev/bus/usb/BBB/DDD\n",argv[0]);
        return 2;
    }
    int fd=open(argv[1],O_RDWR|O_CLOEXEC);
    if(fd<0){perror("open");return 1;}
    uint8_t d[64];
    if(read(fd,d,18)!=18 || memcmp(d+8,"\x5c\x0a\xdc\x0b",4) || !d[15])return 1;
    struct usbdevfs_ctrltransfer product={0x80,6,0x300|d[15],0x409,sizeof d,1000,d};
    const char name[]="ZeroG WiFi + Bluetooth + SD";
    if(ioctl(fd,USBDEVFS_CONTROL,&product)!=2*sizeof name || d[1]!=3)return 1;
    for(unsigned i=0;i<sizeof name-1;i++)
        if(d[2+2*i]!=name[i] || d[3+2*i])return 1;
    uint32_t s[BT_COUNTERS];
    struct usbdevfs_ctrltransfer q={0xc0,BT_STATS_REQUEST,BT_STATS_VERSION,0,sizeof s,1000,s};
    int n=ioctl(fd,USBDEVFS_CONTROL,&q);
    if(n<0){perror("ZeroG stats");return 1;}
    if(n!=sizeof s)return 1;
    close(fd);
    for(int i=0;i<BT_COUNTERS;i++)s[i]=le32toh(s[i]);
    printf("ACL to radio %u, to USB %u, events %u, bad frames %u, HCI failures %u, "
           "USB failures %u, retries %u, queue full %u\n"
           "Forward >=10ms %u, max %u us. Event >=10ms %u, max %u us.\n",
           s[ACL_TO_RADIO],s[ACL_TO_USB],s[EVENTS_TO_USB],s[BAD_FRAME],s[HCI_FAILURE],
           s[USB_FAILURE],s[RETRIES],s[QUEUE_FULL],s[SLOW_FORWARD],s[MAX_FORWARD_US],
           s[SLOW_EVENT],s[MAX_EVENT_US]);
    return 0;
}
