/* Private read-only transports for the trusted photo viewer. The socket worker
 * owns its strings and buffer so the UI never waits on DNS or a stalled peer. */
#include "gallery_lan.h"
#include "engine.h"
#include "hub.h"
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <ctype.h>
#include <errno.h>
#include <fcntl.h>
#include <sys/types.h>
#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
#define close_socket closesocket
#else
#include <sys/socket.h>
#include <netdb.h>
#include <arpa/inet.h>
#define close_socket close
#endif
#include <pthread.h>
#ifdef ESP_PLATFORM
#include "esp_pthread.h"
#include "esp_heap_caps.h"
#endif
#ifdef GALLERY_SMB
#include "smb2.h"
#include "libsmb2.h"
#endif

enum { BAD=-5, NETWORK=-6, LOGIN=-7, PATH=-8, UNSUPPORTED=-11, BUSY=-12, CHUNK=16384 };
struct gallery_transfer {
    char host[128], folder[512], user[129], pass[129], leaf[100];
    bool smb;
    int port, offset;
    unsigned length;
    atomic_int available, refs;
    atomic_bool cancel;
    uint8_t bytes[CHUNK];
};
typedef struct gallery_transfer job_t;
static atomic_int workers;

static int parse(const char *url,job_t *j)
{
    bool smb=!strncmp(url,"smb://",6);
    if ((!smb && strncmp(url,"ftp://",6)) || strlen(url)>510 || strpbrk(url,"?#@\\\r\n")) return BAD;
#ifndef GALLERY_SMB
    if (smb) return UNSUPPORTED;
#endif
    const char *host=url+6,*folder=strchr(host,'/');
    if (!folder || folder==host || (smb && (!folder[1] || folder[1]=='/'))) return BAD;
    size_t n=strcspn(host,":/");
    if (!n || n>=sizeof j->host) return BAD;
    for (size_t i=0;i<n;i++) if (!isalnum((unsigned char)host[i]) && !strchr("-._",host[i])) return BAD;
    int port=21;
    if (host[n]==':') {
        char *end;
        long number=strtol(host+n+1,&end,10);
        if (smb || end!=folder || number<1 || number>65535) return BAD;
        port=(int)number;
    }
    if (strstr(folder,"/../") || !strcmp(folder,"/..") || (strlen(folder)>3 && !strcmp(folder+strlen(folder)-3,"/.."))) return BAD;
    if (j) {
        j->smb=smb;
        j->port=port;
        memcpy(j->host,host,n);
        strcpy(j->folder,folder+smb);
        size_t len=strlen(j->folder);
        if (len>1 && j->folder[len-1]=='/') j->folder[len-1]=0;
    }
    return 0;
}
int gallery_lan_check(const char *base) { return parse(base,NULL); }

static bool publish(job_t *j,int n)
{
    atomic_store(&j->available,n);
    for (int i=0;i<3000 && !atomic_load(&j->cancel);i++) {
        if (!atomic_load(&j->available)) return true;
        usleep(10000);
    }
    return false;
}
static void release(job_t *j)
{
    if (atomic_fetch_sub(&j->refs,1)==1) {
        volatile char *p=j->pass;
        for (size_t i=0;i<sizeof j->pass;i++) p[i]=0;
        foil_big_free(j);
    }
}

#ifdef GALLERY_SMB
static int smb_read_job(job_t *j)
{
    struct smb2_context *s=smb2_init_context();
    if (!s) return -2;
    char *dir=strchr(j->folder,'/');
    if (dir) *dir++=0;
    else dir=j->folder+strlen(j->folder);
    smb2_set_timeout(s,5);
    smb2_set_security_mode(s,SMB2_NEGOTIATE_SIGNING_ENABLED);
    smb2_set_sign(s,1);
    smb2_set_user(s,j->user);
    smb2_set_password(s,j->pass);
    int rc=smb2_connect_share(s,j->host,j->folder,j->user);
    if (rc) { smb2_destroy_context(s); return rc==-EACCES?LOGIN:NETWORK; }
    if (!*j->leaf) {
        struct smb2dir *d=smb2_opendir(s,dir);
        if (!d) rc=PATH;
        else {
            int len=0;
            struct smb2dirent *e;
            while (!atomic_load(&j->cancel) && (e=smb2_readdir(s,d))) {
                bool folder=e->st.smb2_type==SMB2_TYPE_DIRECTORY;
                if ((!folder && e->st.smb2_type!=SMB2_TYPE_FILE) || !e->name || strpbrk(e->name,"\r\n\t/\\")) continue;
                size_t n=strlen(e->name);
                if (n>=sizeof j->leaf) continue;
                if (len+n+3>CHUNK) { if (!publish(j,len)) break; len=0; }
                if (folder) { j->bytes[len++]='D'; j->bytes[len++]='\t'; }
                memcpy(j->bytes+len,e->name,n);
                len+=n;
                j->bytes[len++]='\n';
            }
            if (len && !atomic_load(&j->cancel)) publish(j,len);
            smb2_closedir(s,d);
        }
    } else {
        char path[640];
        snprintf(path,sizeof path,"%s%s%s",dir,*dir?"/":"",j->leaf);
        struct smb2fh *file=smb2_open(s,path,O_RDONLY);
        if (!file) rc=PATH;
        else {
            uint64_t at=0;
            unsigned left=j->length;
            if (left) {
                struct smb2_stat_64 st;
                if (smb2_fstat(s,file,&st)) rc=NETWORK;
                else if (st.smb2_size>(256u<<20)) rc=-16;
                else at=j->offset<0?(st.smb2_size>left?st.smb2_size-left:0):(uint64_t)j->offset;
            }
            while (!rc && !atomic_load(&j->cancel) && (!j->length || left)) {
                int n=j->length?smb2_pread(s,file,j->bytes,left<CHUNK?left:CHUNK,at):smb2_read(s,file,j->bytes,CHUNK);
                if (n>0 && j->length) { at+=n; left-=n; }
                if (n<0) rc=NETWORK;
                if (n<=0 || !publish(j,n)) break;
            }
            smb2_close(s,file);
        }
    }
    smb2_destroy_context(s);
    return rc;
}
#endif

static int dial(struct sockaddr_in peer,int port)
{
    int fd=socket(AF_INET,SOCK_STREAM,0);
    if (fd<0) return -1;
#ifdef _WIN32
    DWORD time=5000;
#else
    struct timeval time={.tv_sec=5};
#endif
    setsockopt(fd,SOL_SOCKET,SO_RCVTIMEO,(const char *)&time,sizeof time);
    setsockopt(fd,SOL_SOCKET,SO_SNDTIMEO,(const char *)&time,sizeof time);
    peer.sin_port=htons(port);
    if (connect(fd,(struct sockaddr *)&peer,sizeof peer)) { close_socket(fd); return -1; }
    return fd;
}

static int reply(int fd,char *line)
{
    int multi=0;
    for (int row=0;row<50;row++) {
        int n=0;
        while (n<511) {
            if (recv(fd,line+n,1,0)!=1) return 0;
            if (line[n++]=='\n') break;
        }
        if (n<4 || line[n-1]!='\n') return 0;
        line[n]=0;
        int code=atoi(line);
        if (!multi && line[3]=='-') multi=code;
        else if (!multi || (code==multi && line[3]==' ')) return code;
    }
    return 0;
}
static int command(int fd,char *line,const char *verb,const char *arg)
{
    char cmd[600];
    if (arg && strpbrk(arg,"\r\n")) return 0;
    int n=snprintf(cmd,sizeof cmd,"%s%s%s\r\n",verb,arg?" ":"",arg?arg:"");
    if (n<0 || n>=(int)sizeof cmd || send(fd,cmd,n,0)!=n) return 0;
    return reply(fd,line);
}
static int ftp_read_job(job_t *j)
{
    struct addrinfo hint={.ai_family=AF_INET,.ai_socktype=SOCK_STREAM},*ai=NULL;
    if (getaddrinfo(j->host,NULL,&hint,&ai)) return NETWORK;
    struct sockaddr_in peer=*(struct sockaddr_in *)ai->ai_addr;
    freeaddrinfo(ai);
    int ctrl=dial(peer,j->port);
    if (ctrl<0) return NETWORK;
    char line[512];
    int rc=NETWORK,data=-1;
    if (reply(ctrl,line)!=220) goto done;
    int r=command(ctrl,line,"USER",*j->user?j->user:"anonymous");
    if (r==331) r=command(ctrl,line,"PASS",*j->user?j->pass:"viewer@");
    if (r!=230) { rc=r>=500?LOGIN:NETWORK; goto done; }
    if (command(ctrl,line,"TYPE","I")!=200) goto done;
    r=command(ctrl,line,"CWD",j->folder);
    if (r!=250) { rc=r>=500?PATH:NETWORK; goto done; }
    unsigned left=j->length;
    unsigned long long bytes=0;
    if (left) {
        if (command(ctrl,line,"SIZE",j->leaf)!=213 || sscanf(line+3,"%llu",&bytes)!=1) goto done;
        if (bytes>(256u<<20)) { rc=-16; goto done; }
    }
    bool detailed=!*j->leaf;
passive:
    if (command(ctrl,line,"PASV",NULL)!=227) goto done;
    /* Always connect to the control peer, never a server-supplied address. */
    char *p=strchr(line,'(');
    unsigned hi,lo;
    if (!p || sscanf(p,"(%*u,%*u,%*u,%*u,%u,%u",&hi,&lo)!=2 || hi>255 || lo>255 || hi<4) goto done;
    data=dial(peer,hi*256+lo);
    if (data<0) goto done;
    if (left) {
        unsigned at=j->offset<0?(bytes>left?(unsigned)bytes-left:0):(unsigned)j->offset;
        char pos[24]; snprintf(pos,sizeof pos,"%u",at);
        if (at && command(ctrl,line,"REST",pos)!=350) goto done;
    }
    r=*j->leaf?command(ctrl,line,"RETR",j->leaf):command(ctrl,line,detailed?"MLSD":"NLST",NULL);
    if (detailed && (r==500 || r==501 || r==502 || r==504)) {
        close_socket(data);
        data=-1;
        detailed=false;
        goto passive;
    }
    if (r!=125 && r!=150) { rc=r>=500?PATH:NETWORK; goto done; }
    while (!atomic_load(&j->cancel)) {
        int n=recv(data,(char *)j->bytes,left && left<CHUNK?left:CHUNK,0);
        if (n<0) break;
        if (!n) { rc=reply(ctrl,line)==226?0:NETWORK; break; }
        if (!publish(j,n)) break;
        if (left && !(left-=n)) { rc=0; break; }
    }
done:
    if (data>=0) close_socket(data);
    close_socket(ctrl);
    return rc;
}

static void *serve(void *arg)
{
    job_t *j=arg;
    int rc=NETWORK;
    for (int i=0;i<60 && !atomic_load(&j->cancel);i++) {
        foil_net_use();
        if (foil_wifi_state()==FOIL_WIFI_UP) {
#ifdef GALLERY_SMB
            if (j->smb) rc=smb_read_job(j);
            else
#endif
            rc=ftp_read_job(j);
            break;
        }
        usleep(200000);
    }
    atomic_store(&j->available,rc?rc:-1);
    atomic_fetch_sub(&workers,1);
    release(j);
    return NULL;
}

gallery_transfer_t *gallery_lan_open(const char *base,const char *login,const char *leaf)
{
    return gallery_lan_range(base,login,leaf,0,0);
}
gallery_transfer_t *gallery_lan_range(const char *base,const char *login,const char *leaf,int offset,unsigned length)
{
    if (atomic_load(&workers)>=2) return NULL;
    job_t *j=foil_big_alloc(sizeof *j);
    if (!j) return NULL;
    memset(j,0,sizeof *j);
    j->offset=offset; j->length=length;
    atomic_store(&j->refs,1);
    if (parse(base,j) || (leaf && (strlen(leaf)>=sizeof j->leaf || strpbrk(leaf,"/\\:\r\n")))) goto fail;
    if (leaf) strcpy(j->leaf,leaf);
    if (*login) {
        const char *sep=strchr(login,':');
        if (!sep || sep-login>128 || strlen(sep+1)>128) goto fail;
        memcpy(j->user,login,sep-login);
        strcpy(j->pass,sep+1);
    }
#ifdef ESP_PLATFORM
    esp_pthread_cfg_t old,cfg=esp_pthread_get_default_config();
    bool had=esp_pthread_get_cfg(&old)==ESP_OK;
    cfg.stack_size=32768;
    cfg.stack_alloc_caps=MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT;
    cfg.prio=2;
    cfg.thread_name="album_net";
    esp_pthread_set_cfg(&cfg);
#endif
    pthread_t thread;
    pthread_attr_t attr;
    pthread_attr_init(&attr);
#ifdef ESP_PLATFORM
    pthread_attr_setstacksize(&attr,cfg.stack_size);
#endif
    pthread_attr_setdetachstate(&attr,PTHREAD_CREATE_DETACHED);
    atomic_fetch_add(&workers,1);
    atomic_fetch_add(&j->refs,1);
    int err=pthread_create(&thread,&attr,serve,j);
    pthread_attr_destroy(&attr);
#ifdef ESP_PLATFORM
    if (!had) old=esp_pthread_get_default_config();
    esp_pthread_set_cfg(&old);
#endif
    if (!err) return j;
    atomic_fetch_sub(&workers,1);
    release(j);
fail:
    release(j);
    return NULL;
}
int gallery_lan_pull(job_t *j,uint8_t *data,size_t room)
{
    int n=atomic_load(&j->available);
    if (n>0) {
        if ((size_t)n>room) return NETWORK;
        memcpy(data,j->bytes,n);
        atomic_store(&j->available,0);
    }
    return n;
}
void gallery_lan_drop(job_t *j)
{
    atomic_store(&j->cancel,true);
    release(j);
}
