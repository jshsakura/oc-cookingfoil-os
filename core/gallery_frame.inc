/* UI owns the list; after busy is set the worker has exclusive read access.
 * Do not persist connection details, source names or remote images. */
typedef struct {
    const foil_app_net_t *net;
    bool network,lan;
    char base[640],auth[720];
    int n;
    char names[][NAME];
} frame_folder_t;
static frame_folder_t *frames[4];
static int total_frames,frame_order[FILES],last_frame=-1;
static void frame_clear(void)
{
    while(folders) {
        frame_folder_t *p=frames[--folders];
        for(size_t i=0;i<sizeof p->auth;i++) ((volatile char*)p->auth)[i]=0;
        foil_big_free(p);
        frames[folders]=NULL;
    }
    total_frames=0;
    last_frame=-1;
    atomic_store(&album_changed,true);
}
int gallery_frame(int mode)
{
    if(mode==-2) return folders;
    if(atomic_load(&busy))return -3;
    if(mode==-1){ frame_clear();return 1; }
    if(!book || gallery_listing()<0 || gallery_archive() || mode<0 || mode>=80)return -1;
    const char *base=remote?remote->base:book->sd;
    for(int i=0;i<folders;i++) if(!strcmp(frames[i]->base,base))return -5;
    int n=0;
    for(int i=0;i<gallery.count;i++)
        if(gallery.files[i][0]!='/' && is_jpeg(strrchr(gallery.files[i],'.')))n++;
    if(!n)return -2;
    if(folders==4 || n+total_frames>FILES || strlen(base)>=sizeof frames[0]->base)return -4;
    frame_folder_t *f=foil_big_alloc(sizeof *f+n*NAME);
    if(!f)return -1;
    memset(f,0,sizeof *f);
    strcpy(f->base,base);
    if(remote){
        f->network=true;f->lan=remote->lan;f->net=remote->net;
        strcpy(f->auth,remote->auth);
    }
    for(int i=0;i<gallery.count;i++)
        if(gallery.files[i][0]!='/' && is_jpeg(strrchr(gallery.files[i],'.')))
            strcpy(f->names[f->n++],gallery.files[i]);
    frames[folders++]=f;
    total_frames+=n;
    frame_mode=mode;
    atomic_store(&album_changed,true);
    return folders;
}
static void frame_shuffle(void)
{
    unsigned seed=(unsigned)port_us();
    for(int i=0;i<total_frames;i++){
        seed=1664525u*seed+1013904223u;
        int j=album_random?(int)(seed%(unsigned)(i+1)):i;
        frame_order[i]=frame_order[j];
        frame_order[j]=i;
    }
    if(album_random && total_frames>1 && frame_order[0]==last_frame){
        frame_order[0]=frame_order[1];frame_order[1]=last_frame;
    }
}
static uint8_t *frame_read(int index,size_t *size)
{
    last_frame=index;
    int i=0;
    while(i<folders && index>=frames[i]->n) index-=frames[i++]->n;
    if(i>=folders)return NULL;
    frame_folder_t *f=frames[i];
    if(!f->network) {
        char path[768];
        snprintf(path,sizeof path,"%s/%s",f->base,f->names[index]);
        return foil_read_file(path,FILE_MOST,size);
    }
    dav_t *d=foil_big_alloc(sizeof *d);
    if(!d)return NULL;
    memset(d,0,sizeof *d);
    d->frame=true;d->lan=f->lan;d->net=f->net;
    strcpy(d->base,f->base);strcpy(d->auth,f->auth);
    uint8_t *data=NULL;
    size_t cap=0;
    int rc=dav_begin(d,f->names[index]);
    if(!rc)while((rc=dav_next(d,FILE_MOST))==1) {
        if(d->total>cap){
            cap=cap?cap*2:DAV_WINDOW;
            uint8_t *next=foil_big_alloc(cap);
            if(!next){rc=DAV_LIMIT;break;}
            if(data)memcpy(next,data,d->total-d->used);
            foil_big_free(data);data=next;
        }
        memcpy(data+d->total-d->used,d->buf,d->used);
    }
    dav_end(d);
    if(rc || (!d->lan && d->status!=200)){foil_big_free(data);data=NULL;}
    *size=d->total;
    for(size_t j=0;j<sizeof d->auth;j++)((volatile char*)d->auth)[j]=0;
    foil_big_free(d);
    return data;
}
