// SPDX-License-Identifier: GPL-2.0-only
// Test both directions without a radio or USB controller.
#define _GNU_SOURCE
#include <assert.h>
#include <stdio.h>
#include <unistd.h>
#include <sys/ioctl.h>
#include <sys/socket.h>
static int fake_ioctl(int,unsigned long,void *);
static ssize_t fake_send(int,const void *,size_t,int);
static ssize_t fake_write(int,const void *,size_t);
static ssize_t fake_read(int,void *,size_t);
#define ioctl fake_ioctl
#define send fake_send
#define write fake_write
#define read fake_read
#define main firmware_main
#include "../src/main.c"
#undef main
#undef read
#undef write
#undef send
#undef ioctl

static int gate[2],fault,interrupted;
static int fake_ioctl(int fd,unsigned long op,void *arg){
    assert(fd==rx && op==FUNCTIONFS_ENDPOINT_DESC);
    ((struct usb_endpoint_descriptor *)arg)->wMaxPacketSize=512;
    return 0;
}
static ssize_t fake_send(int fd,const void *p,size_t n,int flags){
    if(fault==1)return n-1;
    if(fault==2){errno=ENOBUFS;return -1;}
    if(fault==3){fault=0;errno=EAGAIN;return -1;}
    return send(fd,p,n,flags);
}
static ssize_t fake_write(int fd,const void *p,size_t n){
    if(fd==tx){
        char b;
        assert(write(gate[0],"x",1)==1);
        assert(read(gate[0],&b,1)==1);
    }
    return write(fd,p,n);
}
static ssize_t fake_read(int fd,void *p,size_t n){
    if(fd==rx && interrupted++==1){errno=EINTR;return -1;}
    return read(fd,p,n);
}
static int pair(int *fd){
    int f[2];
    assert(!socketpair(AF_UNIX,SOCK_SEQPACKET,0,f));
    *fd=f[0];
    return f[1];
}
int main(void){
    alarm(10);
    int radio_peer=pair(&hci),out=pair(&rx),in=pair(&tx),events=pair(&evt),ep0=pair(&ctrl);
    assert(!socketpair(AF_UNIX,SOCK_SEQPACKET,0,gate));
    uint8_t b[4097],acl[616]={1,0,100,2},data[]={2,1,0,1,0,42};
    uint8_t done[]={4,0x13,5,1,1,0,1,0};
    fault=1;
    assert(send_radio(data,sizeof data)<0 && stats[RETRIES]==0);
    fault=2;
    assert(send_radio(data,sizeof data)<0 && stats[RETRIES]==2);
    fault=3;
    assert(!send_radio(data,sizeof data) && stats[RETRIES]==3);
    assert(read(radio_peer,b,sizeof b)==sizeof data && !memcmp(b,data,sizeof data));
    pthread_t t;
    atomic_store(&state,CONFIGURED);
    assert(!pthread_create(&t,NULL,control,NULL));
    assert(!pthread_create(&t,NULL,receive,NULL));
    assert(!pthread_create(&t,NULL,bulk_in,NULL));
    assert(!pthread_create(&t,NULL,transmit,NULL));
    // Block the bulk IN endpoint while a completion event and audio pass.
    assert(write(radio_peer,data,sizeof data)==sizeof data);
    assert(read(gate[1],b,1)==1);
    assert(write(radio_peer,done,sizeof done)==sizeof done);
    assert(read(events,b,sizeof b)==sizeof done-1 && !memcmp(b,done+1,sizeof done-1));
    for(int i=0;i<1000;i++){
        acl[4]=i;
        assert(write(out,acl,512)==512);
        assert(write(out,acl+512,104)==104);
        assert(read(radio_peer,b,sizeof b)==617 && b[0]==2 && !memcmp(b+1,acl,616));
    }
    assert(write(gate[1],"x",1)==1);
    assert(read(in,b,sizeof b)==sizeof data-1 && !memcmp(b,data+1,sizeof data-1));
    // Exact 512-byte frame without a ZLP, then a short malformed transfer.
    acl[2]=252;acl[3]=1;
    assert(write(out,acl,512)==512);
    assert(write(out,acl,3)==3);
    assert(write(out,acl,512)==512);
    for(int i=0;i<2;i++)assert(read(radio_peer,b,sizeof b)==513 && !memcmp(b+1,acl,512));
    while(stats[ACL_TO_RADIO]!=1002 || stats[ACL_TO_USB]!=1)usleep(1000);
    uint32_t s[BT_COUNTERS];
    struct usb_functionfs_event req={.type=FUNCTIONFS_SETUP,
        .u.setup={0xc0,BT_STATS_REQUEST,BT_STATS_VERSION,0,sizeof s}};
    assert(write(ep0,&req,sizeof req)==sizeof req);
    assert(read(ep0,s,sizeof s)==sizeof s);
    assert(s[ACL_TO_RADIO]==1002 && s[ACL_TO_USB]==1 && s[EVENTS_TO_USB]==1);
    assert(s[BAD_FRAME]==1 && s[HCI_FAILURE]==2 && s[RETRIES]==4 && !s[USB_FAILURE]);
    // Fill the bounded queue, then release the writer and check FIFO order.
    for(int i=0;i<ACL_DEPTH+2;i++){
        data[5]=i;
        assert(write(radio_peer,data,sizeof data)==sizeof data);
    }
    while(!stats[QUEUE_FULL])usleep(1000);
    for(int i=0;i<ACL_DEPTH+2;i++){
        assert(read(gate[1],b,1)==1);
        assert(write(gate[1],"x",1)==1);
        assert(read(in,b,sizeof b)==sizeof data-1 && b[4]==i);
    }
    // Disable during a stalled transfer. Discard queued data from that session.
    assert(write(radio_peer,data,sizeof data)==sizeof data);
    assert(read(gate[1],b,1)==1);
    queue_acl(data+1,sizeof data-1);
    req.type=FUNCTIONFS_DISABLE;
    assert(write(ep0,&req,sizeof req)==sizeof req);
    while(atomic_load(&state)!=STARTING)usleep(1000);
    pthread_mutex_lock(&lock);
    assert(count==0);
    pthread_mutex_unlock(&lock);
    assert(write(gate[1],"x",1)==1);
    assert(read(in,b,sizeof b)==sizeof data-1);
    puts("Bluetooth: blocked bulk IN, HCI credits, ACL reassembly, retries and counters OK");
    return 0;
}
