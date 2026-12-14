#define _GNU_SOURCE
#include <linux/usb/functionfs.h>
#include <sys/mount.h>
#include <sys/ioctl.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <fcntl.h>
#include <pthread.h>
#include <stdint.h>
#include <stdatomic.h>
#include <string.h>
#include <unistd.h>
#include <errno.h>
#include <dirent.h>
#include <signal.h>
#include <time.h>
#include "wifi.h"
#include "bt-stats.h"

#define G "/config/usb_gadget/z"
#define LUN G "/functions/mass_storage.sd/lun.0"
#define PACKED __attribute__((packed))
#define HCI_USER 1
struct hci_addr { sa_family_t family; uint16_t dev,channel; };
static int hci,ctrl,evt,rx,tx;
static int put(const char *path,const char *s){
    int f=open(path,O_WRONLY);
    if(f<0) return -1;
    int ok=write(f,s,strlen(s))==(ssize_t)strlen(s);
    close(f);
    return ok?0:-1;
}
// The ACT GPIO on Zero W is active low. The LED class handles polarity.
enum status { STARTING, CONFIGURED, STORAGE_ONLY, FAILED };
static _Atomic int state=STARTING;
static int light(int status,unsigned tick){
    if(status==CONFIGURED)return 1;
    if(status==STORAGE_ONLY)return tick%20==0 || tick%20==3;
    if(status==FAILED)return tick%2==0;
    return tick%10<5;
}
static void *indicator(void *arg){
    (void)arg;
    const char *path="/sys/class/leds/ACT/brightness";
    int last=-1;
    for(unsigned tick=0;;tick++){
        int on=light(atomic_load(&state),tick);
        if(on!=last){
            if(last<0)put("/sys/class/leds/ACT/trigger","none");
            if(!put(path,on?"1":"0"))last=on;
        }
        usleep(100000);
    }
    return NULL;
}
static void check(int r,const char *where){
    if(r>=0)return;
    atomic_store(&state,FAILED);
    (void)write(2,where,strlen(where));
    (void)write(2," failed\n",8);
    for(;;)pause();
}
// Empty second interface reserves the legacy SCO slot expected by btusb.
// No isochronous audio endpoints in this version.
struct speed_desc {
    struct usb_interface_descriptor bt;
    struct usb_endpoint_descriptor_no_audio event,in,out;
    struct usb_interface_descriptor voice;
} PACKED;
struct descriptors {
    struct usb_functionfs_descs_head_v2 head;
    uint32_t nfs,nhs;
    struct speed_desc fs,hs;
} PACKED;
static struct speed_desc speed(int high){
    int bulk=high?512:64;
    return (struct speed_desc){
        {9,4,0,0,3,0xe0,1,1,1},
        {7,5,0x81,3,64,high?4:1},
        {7,5,0x82,2,bulk,0},
        {7,5,0x03,2,bulk,0},
        {9,4,1,0,0,0xe0,1,1,1}
    };
}
static int functionfs(void){
    if(mkdir(G "/functions/ffs.bt",0755)||mount("bt","/ffs","functionfs",0,NULL))return -1;
    ctrl=open("/ffs/ep0",O_RDWR);
    struct descriptors d={
        {FUNCTIONFS_DESCRIPTORS_MAGIC_V2,sizeof d,
         FUNCTIONFS_HAS_FS_DESC|FUNCTIONFS_HAS_HS_DESC|FUNCTIONFS_ALL_CTRL_RECIP},
        5,5,speed(0),speed(1)};
    struct {
        struct usb_functionfs_strings_head head;
        uint16_t language;
        char label[sizeof "ZeroG Bluetooth"];
    } PACKED s={{FUNCTIONFS_STRINGS_MAGIC,sizeof s,1,1},0x0409,"ZeroG Bluetooth"};
    if(ctrl<0 || write(ctrl,&d,sizeof d)!=sizeof d || write(ctrl,&s,sizeof s)!=sizeof s)return -1;
    evt=open("/ffs/ep1",O_RDWR);
    tx=open("/ffs/ep2",O_RDWR);
    rx=open("/ffs/ep3",O_RDWR);
    if(evt<0||tx<0||rx<0)return -1;
    return symlink(G "/functions/ffs.bt",G "/configs/c.1/bt");
}
static struct timespec after_ms(long ms){
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC,&t);
    t.tv_nsec+=ms*1000000L;
    if(t.tv_nsec>=1000000000L){t.tv_nsec-=1000000000L;t.tv_sec++;}
    return t;
}
static void wait_until(struct timespec t){
    while(clock_nanosleep(CLOCK_MONOTONIC,TIMER_ABSTIME,&t,NULL)==EINTR){}
}
static int radio(void){
    struct hci_addr addr={AF_BLUETOOTH,0,HCI_USER};
    for(int n=0;n<100;n++){
        int fd=socket(AF_BLUETOOTH,SOCK_RAW,1);
        if(fd>=0 && !bind(fd,(struct sockaddr *)&addr,sizeof addr))return fd;
        if(fd>=0)close(fd);
        usleep(30000);
    }
    return -1;
}
static int command(const uint8_t *p,int n){
    return n>=3 && n==3+p[2];
}
static _Atomic uint32_t stats[BT_COUNTERS];
static uint32_t now_us(void){
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC,&t);
    return (uint32_t)t.tv_sec*1000000u+(uint32_t)t.tv_nsec/1000;
}
// Each timing pair has exactly one writer. Unsigned subtraction handles wrap.
static void elapsed(unsigned slow,unsigned peak,uint32_t start){
    uint32_t us=now_us()-start;
    if(us>=10000)stats[slow]++;
    if(us>stats[peak])stats[peak]=us;
}
static int send_radio(const uint8_t *p,int n){
    unsigned retries=0;
    for(;;){
        int r=send(hci,p,n,0);
        if(r==n)return 0;
        if(r<0 && errno==EINTR){stats[RETRIES]++;continue;}
        if(r<0 && (errno==EAGAIN || errno==ENOBUFS) && retries++<2){
            stats[RETRIES]++;
            sched_yield();
            continue;
        }
        // HCI is packet oriented. Never send a partial packet's tail.
        stats[HCI_FAILURE]++;
        return -1;
    }
}
static int usb_packet(int fd,const void *p,int n){
    for(;;){
        int r=write(fd,p,n);
        if(r==n)return 0;
        if(r<0 && errno==EINTR){stats[RETRIES]++;continue;}
        stats[USB_FAILURE]++;
        return -1;
    }
}

// Keep a slow USB bulk IN transfer from delaying HCI completion events.
// Bound memory and apply backpressure instead of dropping ACL data.
enum { ACL_DEPTH=8, ACL_MAX=4096 };
struct frame { int n; uint8_t data[ACL_MAX]; };
static struct frame fifo[ACL_DEPTH];
static unsigned head,count;
static pthread_mutex_t lock=PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t changed=PTHREAD_COND_INITIALIZER;
static void queue_acl(const uint8_t *p,int n){
    pthread_mutex_lock(&lock);
    if(count==ACL_DEPTH)stats[QUEUE_FULL]++;
    while(count==ACL_DEPTH)pthread_cond_wait(&changed,&lock);
    if(atomic_load(&state)==CONFIGURED){
        struct frame *f=&fifo[(head+count)%ACL_DEPTH];
        f->n=n;
        memcpy(f->data,p,n);
        count++;
        pthread_cond_signal(&changed);
    }
    pthread_mutex_unlock(&lock);
}
static void *bulk_in(void *arg){
    (void)arg;
    struct frame f;
    for(;;){
        pthread_mutex_lock(&lock);
        while(!count)pthread_cond_wait(&changed,&lock);
        f.n=fifo[head].n;
        memcpy(f.data,fifo[head].data,f.n);
        head=(head+1)%ACL_DEPTH;
        count--;
        pthread_cond_signal(&changed);
        pthread_mutex_unlock(&lock);
        if(!usb_packet(tx,f.data,f.n))stats[ACL_TO_USB]++;
    }
    return NULL;
}
static void *control(void *arg){
    (void)arg;
    struct usb_functionfs_event e;
    uint8_t buf[259]={1};
    for(;;){
        int r=read(ctrl,&e,sizeof e);
        if(r<0 && errno==EINTR)continue;
        if(r!=sizeof e){usleep(10000);continue;}
        if(e.type==FUNCTIONFS_ENABLE)atomic_store(&state,CONFIGURED);
        if(e.type==FUNCTIONFS_DISABLE || e.type==FUNCTIONFS_UNBIND){
            pthread_mutex_lock(&lock);
            atomic_store(&state,STARTING);
            count=0;
            pthread_cond_broadcast(&changed);
            pthread_mutex_unlock(&lock);
        }
        if(e.type!=FUNCTIONFS_SETUP)continue;
        struct usb_ctrlrequest q=e.u.setup;
        if(q.bRequestType==0xc0 && q.bRequest==BT_STATS_REQUEST &&
           q.wValue==BT_STATS_VERSION && !q.wIndex && q.wLength==sizeof(uint32_t)*BT_COUNTERS){
            uint32_t snapshot[BT_COUNTERS];
            for(int i=0;i<BT_COUNTERS;i++)snapshot[i]=stats[i];
            usb_packet(ctrl,snapshot,sizeof snapshot);
        }else if((q.bRequestType==0x20||q.bRequestType==0x21) && q.bRequest==0 &&
           !q.wValue && !q.wIndex && q.wLength>=3 && q.wLength<=258){
            int n=read(ctrl,buf+1,q.wLength);
            if(n==q.wLength && command(buf+1,n))send_radio(buf,n+1);
            else stats[BAD_FRAME]++;
        }else if(q.bRequestType&0x80) (void)read(ctrl,buf,0);
        else (void)write(ctrl,buf,0);
    }
    return NULL;
}
// Read exactly one USB packet at a time: an ACL frame ending at the
// endpoint packet boundary need not be followed by a zero-length packet.
static int acl_size(const uint8_t *p,int n){
    if(n<4)return 0;
    int length=4+p[2]+256*p[3];
    return length>ACL_MAX||length<n ? -1:length;
}
static void *receive(void *arg){
    (void)arg;
    uint8_t b[1+ACL_MAX+512]={2};
    uint32_t start=0;
    int used=0,packet=0;
    for(;;){
        if(!packet){
            struct usb_endpoint_descriptor desc={0};
            if(ioctl(rx,FUNCTIONFS_ENDPOINT_DESC,&desc)<0){usleep(20000);continue;}
            packet=desc.wMaxPacketSize==512?512:64;
        }
        int n=read(rx,b+1+used,packet);
        if(n<0 && errno==EINTR){stats[RETRIES]++;continue;}
        if(n<0){
            if(errno!=ESHUTDOWN && errno!=ENODEV)stats[USB_FAILURE]++;
            used=packet=0;
            usleep(10000);
            continue;
        }
        if(!n)continue;
        if(!used)start=now_us();
        used+=n;
        int expected=acl_size(b+1,used);
        if(used==expected){
            if(!send_radio(b,used+1))stats[ACL_TO_RADIO]++;
            elapsed(SLOW_FORWARD,MAX_FORWARD_US,start);
            used=0;
        }else if(expected<0 || n<packet){
            stats[BAD_FRAME]++;
            used=0;
        }
    }
    return NULL;
}
static void *transmit(void *arg){
    (void)arg;
    uint8_t b[1+ACL_MAX];
    for(;;){
        int n=recv(hci,b,sizeof b,0);
        if(n<0 && errno==EINTR){stats[RETRIES]++;continue;}
        if(n<=1){stats[HCI_FAILURE]++;usleep(10000);continue;}
        if(b[0]==4){
            uint32_t start=now_us();
            if(!usb_packet(evt,b+1,n-1))stats[EVENTS_TO_USB]++;
            elapsed(SLOW_EVENT,MAX_EVENT_US,start);
        }else if(b[0]==2)queue_acl(b+1,n-1);
    }
    return NULL;
}
static int bind_usb(void){
    for(int i=0;i<100;i++){
        DIR *d=opendir("/sys/class/udc");
        if(d){
            struct dirent *e;
            while((e=readdir(d))){
                if(e->d_name[0]=='.')continue;
                int r=put(G "/UDC",e->d_name);
                closedir(d);
                return r;
            }
            closedir(d);
        }
        usleep(20000);
    }
    errno=ENODEV;
    return -1;
}
// The standalone image has a reserved signature at the start of the MBR.
// Never expose that card to the PC, even if it is reinserted after a swap.
static int firmware_card(const char *path){
    unsigned char sector[512];
    int fd=open(path,O_RDONLY);
    if(fd<0)return -1;
    ssize_t n=read(fd,sector,sizeof sector);
    close(fd);
    if(n!=sizeof sector)return -1;
    return !memcmp(sector,"ZERG-SD-BOOT-v1",15) &&
           sector[510]==0x55 && sector[511]==0xaa;
}
// Avoid stdio and formatted input on the card polling path.
static uint64_t diskseq(void){
    char buf[24];
    int fd=open("/sys/block/mmcblk0/diskseq",O_RDONLY);
    if(fd<0)return 0;
    ssize_t len=read(fd,buf,sizeof buf);
    close(fd);
    uint64_t seq=0;
    for(ssize_t i=0;i<len && buf[i]>='0' && buf[i]<='9';i++)
        seq=seq*10+(buf[i]-'0');
    return seq;
}
static void cards(void){
    // diskseq changes even if the same card is removed and reinserted.
    // Leave an ejected medium offline until physical reinsertion.
    unsigned long long current=0,hidden=0;
    for(;;){
        uint64_t seq=diskseq();
        if(hidden && hidden==seq){usleep(200000);continue;}
        hidden=0;
        if(current!=seq){
            if(current && put(LUN "/forced_eject","1")){usleep(200000);continue;}
            current=0;
            if(seq){
                int boot=firmware_card("/dev/mmcblk0");
                if(boot==1)hidden=seq;
                if(boot==0 && !put(LUN "/file","/dev/mmcblk0"))current=seq;
            }
        }
        usleep(200000);
    }
}
int main(int argc,char **argv){
    if(argc==3 && !strcmp(argv[1],"--check-boot-card"))
        return firmware_card(argv[2])!=1;
    if(argc==2 && !strcmp(argv[1],"--test")){
        if(wifi_selftest())return 1;
        int pulses[4]={0};
        for(int s=0;s<4;s++)for(int t=0;t<20;t++)pulses[s]+=light(s,t);
        if(pulses[STARTING]!=10 || pulses[CONFIGURED]!=20 ||
           pulses[STORAGE_ONLY]!=2 || pulses[FAILED]!=10 ||
           !light(STARTING,1) || light(FAILED,1))return 1;
        uint8_t reset[]={3,12,0};
        uint8_t acl[]={1,0,252,1};
        return !(acl_size(acl,4)==512 && acl_size(acl,513)==-1 && command(reset,3)&&!command(reset,2)&&sizeof(struct speed_desc)==39&&speed(1).in.wMaxPacketSize==512);
    }
    if(getpid()!=1)return 2;
    mount("devtmpfs","/dev","devtmpfs",0,NULL);
    int con=open("/dev/console",O_RDWR);
    if(con>=0)for(int i=0;i<3;i++)dup2(con,i);
    check(mount("sysfs","/sys","sysfs",0,NULL),"sys");
    pthread_t led;
    if(!pthread_create(&led,NULL,indicator,NULL))pthread_detach(led);
    check(mount("proc","/proc","proc",0,NULL),"proc");
    check(mount("configfs","/config","configfs",0,NULL),"configfs");
    check(mkdir(G,0755),"gadget");
    put(G "/idVendor","0x1d6b");
    put(G "/idProduct","0x0104");
    mkdir(G "/strings/0x409",0755);
    put(G "/strings/0x409/manufacturer","ZeroG");
    put(G "/strings/0x409/product","ZeroG SD");
    char serial[32]={0};
    int fd=open("/proc/device-tree/serial-number",O_RDONLY);
    if(fd>=0){if(read(fd,serial,sizeof serial-1)>0)put(G "/strings/0x409/serialnumber",serial);close(fd);}
    check(mkdir(G "/configs/c.1",0755),"configuration");
    put(G "/configs/c.1/MaxPower","500");
    check(mkdir(G "/functions/mass_storage.sd",0755),"storage");
    check(put(LUN "/removable","1"),"removable");
    check(put(LUN "/ro","0"),"writable");
    put(LUN "/inquiry_string","ZeroG   ZeroG SD        1.00");
    // Wi-Fi needs interface zero for the driver's initial DL_GETVER.
    // The following two interfaces belong to Bluetooth, then storage.
    int wlan=wifi_prepare();
    if(wlan==0){
        // Local interoperability experiment: Broadcom's runtime BCDC ID.
        check(put(G "/idVendor","0x0a5c"),"WLAN VID");
        check(put(G "/idProduct","0x0bdc"),"WLAN PID");
        // Linux can load brcmfmac synchronously inside its first USB probe.
        // Probing the runtime radio there can block loading brcmfmac-wcc
        // (which itself depends on brcmfmac). First advertise a per-interface
        // class device. This loads the USB module without attaching the radio.
        // No storage or Bluetooth is presented during that transition.
        check(put(G "/bDeviceClass","0"),"preload class");
        put(G "/strings/0x409/product","ZeroG starting");
        check(bind_usb(),"preload");
        wifi_preload();
        // Start the radios while Linux is loading the host driver.
        struct timespec deadline=after_ms(450);
        hci=radio();
        wlan=wifi_radio();
        wait_until(deadline);
        check(put(G "/UDC","\n"),"preload disconnect");
        struct timespec reconnect=after_ms(200);
        if(!wlan){
            check(put(G "/bDeviceClass","0xef"),"composite class");
            check(put(G "/bDeviceSubClass","2"),"composite subclass");
            check(put(G "/bDeviceProtocol","1"),"composite protocol");
        }else{
            check(unlink(G "/configs/c.1/wlan"),"unlink WLAN");
            check(put(G "/idVendor","0x1d6b"),"fallback VID");
            check(put(G "/idProduct","0x0104"),"fallback PID");
        }
        wait_until(reconnect);
    }else hci=radio();
    int bt=hci>=0 && functionfs()==0;
    if(!wlan)put(G "/strings/0x409/product",bt?"ZeroG WiFi + Bluetooth + SD":"ZeroG WiFi + SD");
    else if(bt)put(G "/strings/0x409/product",wlan==-1?"ZeroG BT + SD (radio offline)":"ZeroG BT + SD (WiFi FFS error)");
    check(symlink(G "/functions/mass_storage.sd",G "/configs/c.1/sd"),"link sd");
    int bound=bind_usb();
    if(bound<0 && !wlan){
        check(unlink(G "/configs/c.1/wlan"),"unlink WLAN");
        wlan=-1;
        put(G "/idVendor","0x1d6b");
        put(G "/idProduct","0x0104");
        put(G "/bDeviceClass","0");
        put(G "/bDeviceSubClass","0");
        put(G "/bDeviceProtocol","0");
        put(G "/strings/0x409/product","ZeroG (WiFi bind error)");
        bound=bind_usb();
    }
    if(bound<0 && bt){
        check(unlink(G "/configs/c.1/bt"),"unlink bluetooth");
        bt=0;
        put(G "/strings/0x409/product","ZeroG SD (bind error)");
        bound=bind_usb();
    }
    check(bound,"bind USB");
    if(!wlan)check(wifi_start(),"WLAN threads");
    if(bt){
        pthread_t t;
        check(-pthread_create(&t,NULL,bulk_in,NULL),"ACL IN");
        check(-pthread_create(&t,NULL,receive,NULL),"ACL RX");
        check(-pthread_create(&t,NULL,transmit,NULL),"HCI TX");
        check(-pthread_create(&t,NULL,control,NULL),"HCI control");
    }else atomic_store(&state,STORAGE_ONLY);
    cards();
    return 0;
}
