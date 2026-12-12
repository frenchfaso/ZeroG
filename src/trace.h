// Diagnostic builds only: log lengths and opcodes, never payloads.
#ifdef DIAGNOSTIC
static char lines[4096];
static size_t used;
static unsigned commands;
static pthread_mutex_t lock=PTHREAD_MUTEX_INITIALIZER;
static void trace(char kind,int op,int length,int result){
    pthread_mutex_lock(&lock);
    if(kind=='C')commands++;
    if(used<sizeof(lines)-80)
        used+=snprintf(lines+used,sizeof(lines)-used,"%c %04x n=%d result=%d errno=%d\r\n",kind,op,length,result,result<0?errno:0);
    pthread_mutex_unlock(&lock);
}
static void *diagnose(void *arg){
    (void)arg;
    sleep(6);
    pthread_mutex_lock(&lock);
    if(commands<14 && access("/dev/mmcblk0",F_OK)){
        int f=open("/trace.img",O_RDWR);
        if(f>=0){
            int n=pwrite(f,lines,used,33*512);
            close(f);
            if(n>0 && !put(LUN "/ro","1"))put(LUN "/file","/trace.img");
        }
    }
    pthread_mutex_unlock(&lock);
    return NULL;
}
#else
#define trace(...) ((void)0)
#endif
