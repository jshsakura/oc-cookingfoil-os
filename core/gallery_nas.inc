/* NAS reads use the session that opened the parent. Book members are never
 * interpreted as remote paths. Only explicit standby export writes pictures to SD. */
#include <fcntl.h>
#include <errno.h>
#ifdef _WIN32
#define album_rmdir _rmdir
#else
#define album_rmdir rmdir
#endif
enum { SD_WRITE=-14, NO_JPEG=-15, TRANSFER_LIMIT=-16, MAX_VOLUME=256<<20 };

static FILE *create_new(const char *path)
{
    int flags=O_CREAT|O_EXCL|O_WRONLY;
#ifdef _WIN32
    flags|=O_BINARY;
#endif
    int fd=open(path,flags,0600);
    if (fd<0) return NULL;
    FILE *f=fdopen(fd,"wb");
    if (!f) { close(fd); remove(path); }
    return f;
}

static int transfer_to(FILE *file,const char *name,size_t limit,size_t *total)
{
    int rc=dav_begin(remote,name);
    if (rc) { fclose(file); return rc; }
    while ((rc=dav_next(remote,limit))==1) {
        if (*total>MAX_VOLUME-remote->used) {rc=TRANSFER_LIMIT;break;}
        if (fwrite(remote->buf,1,remote->used,file)!=remote->used) {rc=SD_WRITE;break;}
        *total+=remote->used;
        atomic_store(&remote->progress,(int)(*total/1024));
    }
    if (!rc && !remote->lan && remote->status!=200) rc=DAV_NETWORK;
    if (!rc && !remote->total) rc=DAV_FORMAT;
    if (rc==DAV_LIMIT) rc=-19;
    dav_end(remote);
    if (fclose(file)) rc=SD_WRITE;
    return rc;
}

/* A new offline album is published only after all transfers have finished.
 * Only files created by this invocation can be rolled back. */
static int save_remote_album(void)
{
    const char *root=port_card_dir();
    if (!root || !book->state_dir[0]) return SD_WRITE;
    char dir[256],sub[48],path[300];
    snprintf(dir,sizeof dir,"%s/photos",root);
    if (album_mkdir(dir) && errno!=EEXIST) return SD_WRITE;
    bool created=false;
    for (int i=1;i<=999;i++) {
        snprintf(sub,sizeof sub,"/NAS-%03d",i);
        snprintf(dir,sizeof dir,"%s/photos%s",root,sub);
        if (album_mkdir(dir)==0) {created=true;break;}
        if (errno!=EEXIST) break;
    }
    if (!created) return SD_WRITE;
    size_t total=0;
    int count=0,rc=0;
    for (int i=0;i<gallery.count;i++) {
        const char *name=gallery.files[i];
        if (*name=='/' || !is_jpeg(strrchr(name,'.'))) continue;
        if (atomic_load(&gallery.cancel)) {rc=DAV_NETWORK;break;}
        if(count>=FILES){rc=DAV_LIMIT;break;}
        snprintf(path,sizeof path,"%s/%03d.jpg",dir,count+1);
        FILE *file=create_new(path);
        if (!file) { rc=SD_WRITE;break; }
        count++;
        rc=transfer_to(file,name,FILE_MOST,&total);
        if (rc) break;
        file=fopen(path,"rb");
        if (!file) {rc=SD_WRITE;break;}
        void *room=foil_big_alloc(ROOM);
        uint16_t sample;
        bool jpeg=room && view_decode(file,&sample,1,1,room);
        foil_big_free(room);
        fclose(file);
        if (!jpeg) {rc=NO_JPEG;break;}
    }
    if (!rc && !count) rc=NO_JPEG;
    if (!rc && atomic_load(&gallery.cancel)) rc=DAV_NETWORK;
    if (!rc && select_standby(sub,remote->sync_options)<0) rc=SD_WRITE;
    if (!rc) return count;
    while (count) {
        snprintf(path,sizeof path,"%s/%03d.jpg",dir,count--);
        remove(path);
    }
    album_rmdir(dir);
    return rc;
}
