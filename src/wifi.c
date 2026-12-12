// SPDX-License-Identifier: GPL-2.0-only
// FunctionFS adapter for the upstream brcmfmac USB transport.
#define _GNU_SOURCE
#include <linux/usb/functionfs.h>
#include <sys/ioctl.h>
#include <sys/stat.h>
#include <sys/mount.h>
#include <stdint.h>
#include <string.h>
#include <fcntl.h>
#include <unistd.h>
#include <pthread.h>
#include <poll.h>
#include <errno.h>
#include "wifi.h"
#include "../kernel/zerg_io.h"

#define G "/config/usb_gadget/z"
#define PACKED __attribute__((packed))
struct wf_speed {
    struct usb_interface_descriptor interface;
    struct usb_endpoint_descriptor_no_audio in,out;
} PACKED;
struct wf_desc {
    struct usb_functionfs_descs_head_v2 head;
    uint32_t nfs,nhs;
    struct wf_speed fs,hs;
} PACKED;
static struct wf_speed descriptors(int mps){
    return (struct wf_speed){
        {9,4,0,0,2,0xff,2,0xff,1},
        {7,5,0x81,2,mps,0}, {7,5,0x01,2,mps,0}
    };
}
static int radio_fd=-1,ep0=-1,epin=-1,epout=-1;
static int valid_control(const uint8_t *p,size_t n){
    uint32_t requested;
    if(n<16 || n>ZG_CMD)return 0;
    memcpy(&requested,p+4,4);
    if(requested>ZG_REPLY-16)return 0;
    return n==requested+16 || (n==ZG_CMD && requested+16>ZG_CMD);
}
static int valid_data(const uint8_t *p,size_t n){
    return n>=4 && n<=ZG_FRAME && (p[0]>>4)==2 && 4u+4u*p[3]<=n;
}
static void stall(int in){
    char c=0;
    if(in)(void)read(ep0,&c,0);
    else (void)write(ep0,&c,0);
}
static void *commands(void *unused){
    (void)unused;
    struct usb_functionfs_event event;
    struct zg_command c={0};
    int pending=0;
    // DL_GETVER and DL_RESETCFG identify a running radio, not a boot ROM.
    const uint32_t bootinfo[6]={0xa123,1,0,0,0,0};
    for(;;){
        if(read(ep0,&event,sizeof event)!=sizeof event){usleep(10000);continue;}
        if(event.type==FUNCTIONFS_DISABLE){pending=0;explicit_bzero(&c,sizeof c);}
        if(event.type!=FUNCTIONFS_SETUP)continue;
        struct usb_ctrlrequest q=event.u.setup;
        unsigned n=q.wLength;
        if(q.wIndex || q.wValue || !n){stall(q.bRequestType&128);continue;}
        if(q.bRequestType==0xc1 && (q.bRequest==5 || q.bRequest==8)){
            (void)write(ep0,bootinfo,n<sizeof bootinfo?n:sizeof bootinfo);
        }else if(q.bRequestType==0x21 && q.bRequest==0 && n<=ZG_CMD){
            pending=0;
            if(read(ep0,c.bytes,n)!=(int)n || !valid_control(c.bytes,n))continue;
            c.length=n;
            uint8_t id[2]={c.bytes[10],c.bytes[11]};
            int len=ioctl(radio_fd,ZG_XFER,&c);
            if(len>=16 && len<=ZG_REPLY && !memcmp(c.bytes+10,id,2))pending=len;
        }else if(q.bRequestType==0xa1 && q.bRequest==1 && pending>0){
            (void)write(ep0,c.bytes,n<(unsigned)pending?n:(unsigned)pending);
            pending=0;
            explicit_bzero(&c,sizeof c);
        }else stall(q.bRequestType&128);
    }
    return NULL;
}
static void *to_chip(void *unused){
    (void)unused;
    uint8_t packet[2048];
    for(;;){
        int n=read(epout,packet,sizeof packet);
        if(n<0){usleep(10000);continue;}
        if(valid_data(packet,n))(void)write(radio_fd,packet,n);
    }
    return NULL;
}
static void *from_chip(void *unused){
    (void)unused;
    uint8_t packet[ZG_FRAME];
    for(;;){
        int n=read(radio_fd,packet,sizeof packet);
        if(n<0){usleep(10000);continue;}
        if(!valid_data(packet,n))continue;
        if(write(epin,packet,n)!=n)continue;
        if(!(n%64)){
            struct usb_endpoint_descriptor desc={0};
            if(ioctl(epin,FUNCTIONFS_ENDPOINT_DESC,&desc)==0 &&
               desc.wMaxPacketSize && !(n%desc.wMaxPacketSize))
                (void)write(epin,packet,0);
        }
    }
    return NULL;
}
int wifi_prepare(void){
    for(int i=0;i<100;i++){
        radio_fd=open("/dev/zerg-radio",O_RDWR);
        if(radio_fd>=0)break;
        usleep(30000);
    }
    if(radio_fd<0)return -1;
    if(mkdir(G "/functions/ffs.wlan",0755) ||
       mount("wlan","/wifi","functionfs",0,NULL))return -2;
    ep0=open("/wifi/ep0",O_RDWR);
    struct wf_desc d={
        {FUNCTIONFS_DESCRIPTORS_MAGIC_V2,sizeof d,
         FUNCTIONFS_HAS_FS_DESC|FUNCTIONFS_HAS_HS_DESC},
        3,3,descriptors(64),descriptors(512)};
    struct {
        struct usb_functionfs_strings_head head;
        uint16_t language;
        char label[sizeof "ZeroG WiFi"];
    } PACKED s={{FUNCTIONFS_STRINGS_MAGIC,sizeof s,1,1},0x0409,"ZeroG WiFi"};
    if(ep0<0 || write(ep0,&d,sizeof d)!=sizeof d ||
       write(ep0,&s,sizeof s)!=sizeof s)return -3;
    epin=open("/wifi/ep1",O_RDWR);
    epout=open("/wifi/ep2",O_RDWR);
    if(epin<0||epout<0)return -4;
    return symlink(G "/functions/ffs.wlan",G "/configs/c.1/wlan");
}
void wifi_preload(void){
    // The first enumeration has no active driver. Only consume its events.
    struct pollfd p={.fd=ep0,.events=POLLIN};
    for(int i=0;i<32;i++){
        struct usb_functionfs_event event;
        int ready=poll(&p,1,50);
        if(!ready)continue;
        if(ready<0 || !(p.revents&POLLIN) ||
           read(ep0,&event,sizeof event)!=sizeof event)break;
        if(event.type==FUNCTIONFS_ENABLE)break;
    }
    // Configuration precedes host driver loading. Keep a grace period for
    // cold hosts where brcmfmac and brcmfmac-wcc aren't loaded yet.
    usleep(800000);
}
int wifi_start(void){
    pthread_t t;
    return pthread_create(&t,NULL,commands,NULL) ||
           pthread_create(&t,NULL,to_chip,NULL) ||
           pthread_create(&t,NULL,from_chip,NULL) ? -1:0;
}
int wifi_selftest(void){
    uint8_t p[ZG_CMD]={0x20,0,0,0,4};
    if(!valid_data(p,20)||valid_data(p,3)||valid_data(p,ZG_FRAME+1))return 1;
    if(!valid_control(p,20)||valid_control(p,21)||valid_control(p,12))return 1;
    p[5]=32;
    if(valid_control(p,ZG_CMD))return 1;
    p[4]=0;
    if(!valid_control(p,ZG_CMD))return 1;
    return sizeof(struct wf_speed)!=23 || descriptors(512).out.wMaxPacketSize!=512;
}
