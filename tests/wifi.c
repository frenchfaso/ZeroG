#define _GNU_SOURCE
/* Exercise the FunctionFS command loop over a packet socket, without RF. */
#include <sys/socket.h>
#include <sys/ioctl.h>
#include <assert.h>
#include <stdio.h>
#include "../kernel/zerg_io.h"
static int fake_ioctl(int fd, unsigned long op, void *arg);
#define ioctl fake_ioctl
#include "../src/wifi.c"
#undef ioctl

static int fake_ioctl(int fd, unsigned long op, void *arg)
{
    struct zg_command *c=arg;
    assert(fd==-1 && op==ZG_XFER && c->length==20);
    assert(c->bytes[0]==1 && c->bytes[10]==17);
    c->bytes[16]=42;
    return 20;
}
static void setup(int fd,int type,int request,int n)
{
    struct usb_functionfs_event event={.type=FUNCTIONFS_SETUP};
    event.u.setup=(struct usb_ctrlrequest){type,request,0,0,n};
    assert(write(fd,&event,sizeof event)==sizeof event);
}
int main(void)
{
    int p[2];
    pthread_t t;
    uint8_t out[20]={1,0,0,0,4,0,0,0,0,0,17},in[64];
    alarm(5);
    assert(wifi_selftest()==0);
    assert(socketpair(AF_UNIX,SOCK_SEQPACKET,0,p)==0);
    ep0=p[0];
    struct usb_functionfs_event event={.type=FUNCTIONFS_BIND};
    assert(write(p[1],&event,sizeof event)==sizeof event);
    event.type=FUNCTIONFS_ENABLE;
    assert(write(p[1],&event,sizeof event)==sizeof event);
    wifi_preload();
    assert(recv(p[0],in,sizeof in,MSG_DONTWAIT)<0 && errno==EAGAIN);
    assert(pthread_create(&t,NULL,commands,NULL)==0);
    for(int q=5;q<=8;q+=3){
        setup(p[1],0xc1,q,24);
        assert(read(p[1],in,sizeof in)==24 && in[0]==0x23 && in[1]==0xa1);
    }
    setup(p[1],0x21,0,sizeof out);
    assert(write(p[1],out,sizeof out)==sizeof out);
    setup(p[1],0xa1,1,20);
    assert(read(p[1],in,sizeof in)==20 && in[10]==17 && in[16]==42);
    setup(p[1],0xa1,1,20);
    assert(write(p[1],out,0)==0); // ep0 stall reads zero bytes for IN
    setup(p[1],0xc1,5,24);
    assert(read(p[1],in,sizeof in)==24 && in[0]==0x23);
    puts("BCDC: GETVER RESETCFG control round-trip and stale reply rejection OK");
    return 0;
}
