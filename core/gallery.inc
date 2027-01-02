/* Included by photo.c. Only the foreground viewer may own this worker.
 * Keep at most one NAS page when opening a photo. Publish immutable slots one at a time. */
enum { ITEMS=900, GW=1024, GH=600, TW=224, TH=126, CW=116, CH=166, PAGE=12 };
static struct {
    char (*files)[NAME];
    uint16_t *pixels;
    int count, first, capacity;
    bool full, running, comic, rotated, overflow, pair, reverse, trim;
    int content, scroll, decoded_height;
    pthread_t thread;
    atomic_bool cancel, finished;
    atomic_uint ready, failed;
    atomic_int listing;
} gallery;

/* Only the UI changes ownership. The single decoder publishes ok and height
 * through finished, leaving the displayed page and its scroll bounds intact. */
static struct {
    uint16_t *pixels;
    int index;
    bool ok, pending;
} ahead;

static void drop_ahead(void)
{
    foil_big_free(ahead.pixels);
    memset(&ahead,0,sizeof ahead);
}

#include "gallery_dav.inc"
static dav_t *remote;
#include "gallery_library.inc"
#include "gallery_reading.inc"
static uint8_t *packed_page;
static size_t packed_left,packed_at;
static size_t packed_read(void *out,size_t n)
{
    if (n>packed_left) n=packed_left;
    if (out) memcpy(out,packed_page+packed_at,n);
    packed_left-=n;
    packed_at+=n;
    return n;
}
#include "gallery_raster.inc"

typedef struct {
    FILE *file;
    uint16_t *out;
    int width, height, w, h, way;
} view_jpeg_t;

static size_t view_read(JDEC *jd, uint8_t *to, size_t n)
{
    FILE *f = ((view_jpeg_t *)jd->device)->file;
    if (atomic_load(&gallery.cancel)) return 0;
    if (packed_page) return packed_read(to,n);
    if (!f) return dav_read(remote,to,n);
    if (!to) return fseek(f,(long)n,SEEK_CUR) == 0 ? n : 0;
    return fread(to,1,n,f);
}

/* Convert only pixels covered by this MCU. Map the target rectangle back to
 * the source so adjacent blocks meet exactly, including when upscaling. */
static int view_block(JDEC *jd, void *pixels, JRECT *r)
{
    view_jpeg_t *j = jd->device;
    if (atomic_load(&gallery.cancel)) return 0;
    int sw=jd->width, sh=jd->height, w=j->w, h=j->h;
    int x0=(r->left*w+sw-1)/sw, x1=((r->right+1)*w+sw-1)/sw;
    int y0=(r->top*h+sh-1)/sh, y1=((r->bottom+1)*h+sh-1)/sh;
    bool side=j->way==6 || j->way==8;
    int left=(j->width-(side?h:w))/2, top=(j->height-(side?w:h))/2;
    for (int y=y0; y<y1; y++) {
        int row=(y*sh/h-r->top)*(r->right+1-r->left);
        for (int x=x0; x<x1; x++) {
            const uint8_t *b=(uint8_t *)pixels + 3*(row+x*sw/w-r->left);
            int u=j->way==6?h-1-y:j->way==8?y:j->way==3?w-1-x:x;
            int v=j->way==6?x:j->way==8?w-1-x:j->way==3?h-1-y:y;
            j->out[(top+v)*j->width+left+u]=(b[2]>>3)<<11 | (b[1]>>2)<<5 | (b[0]>>3);
        }
    }
    return 1;
}

static bool view_decode(FILE *f, uint16_t *out, int width, int height, void *room)
{
    JDEC jd;
    int way;
    if (packed_page) way=held(packed_page,packed_left);
    else if (f) {
        size_t n=fread(room,1,ROOM,f);
        way=held(room,n);
        if (fseek(f,0,SEEK_SET)) return false;
    } else {
        if (dav_next(remote,32u<<20)!=1) return false;
        way=held(remote->buf,remote->used);
    }
    view_jpeg_t j={.file=f,.out=out,.width=width,.height=height,.way=way};
    if (jd_prepare(&jd,view_read,room,ROOM,&j)!=JDR_OK || !jd.width || !jd.height ||
        jd.width>16384 || jd.height>16384 || (unsigned)jd.width*jd.height>32000000u) return false;
    bool side=way==6 || way==8;
    j.w=side?height:width;
    j.h=side?width:height;
    if (jd.width*j.h > jd.height*j.w) j.h=(jd.height*j.w+jd.width-1)/jd.width;
    else j.w=(jd.width*j.h+jd.height-1)/jd.height;
    if (gallery.comic) gallery.decoded_height=side?j.w:j.h;
    memset(out,0,(size_t)width*height*2);
    return jd_decomp(&jd,view_block,0)==JDR_OK;
}

#include "gallery_zip.inc"
#include "gallery_text.inc"
#include "gallery_pages.inc"
#include "gallery_nas.inc"
static int by_name(const void *a,const void *b);
static void *gallery_worker(void *unused)
{
    (void)unused;
    if (remote && atomic_load(&remote->sync_state)==DAV_PENDING) {
        int rc=save_remote_album();
        atomic_store(&remote->sync_state,rc);
        atomic_store(&gallery.finished,true);
        return NULL;
    }
    if (atomic_load(&gallery.listing)==DAV_PENDING) {
        int rc;
        const char *name=remote?remote->volume:book->sd;
        if (text_name(name)) {
            FILE *f=remote?NULL:fopen(name,"rb");
            rc=(remote || f)?reader_open(f,!strcasecmp(strrchr(name,'.'),".epub")):-1;
            if (f) fclose(f);
            if (rc<0) reader_close();
        } else if (remote->volume[0]) rc=zip_folder();
        else for (int attempt=0;;attempt++) {
            gallery.count=0;
            gallery.overflow=false;
            rc=dav_list(remote);
            if (!gallery_retry(attempt,rc)) break;
        }
        if ((!remote || remote->volume[0]) && rc>0) rc=0;
        if (!rc && gallery.overflow) rc=DAV_LIMIT;
        if (!rc) {
            qsort(gallery.files,gallery.count,NAME,by_name);
            set_order(false);
        }
        atomic_store(&gallery.listing,rc?rc:gallery.count);
        atomic_store(&gallery.finished,true);
        return NULL;
    }
    int w=gallery.pair?GW/2:gallery.rotated?GH:gallery.full?GW:book->shelf?CW:TW;
    int h=gallery.rotated?GW:gallery.comic?2048:gallery.full?GH:book->shelf?CH:TH;
    int first=ahead.pixels?ahead.index:gallery.first;
    void *room=foil_big_alloc(ROOM);
    int slots=gallery.pair?2:gallery.full?1:PAGE;
    if(gallery.pair)memset(gallery.pixels,0,GW*GH*2);
    bool pair_ok=true;
    for (int i=0; i<slots && i+first<book->visible; i++) {
        if (atomic_load(&gallery.cancel)) break;
        const char *name=visible_file(i+first);
        if (!ahead.pixels && (atomic_load(&gallery.ready)&(1u<<i))) continue;
        if (*name=='/') {
            if(gallery.pair) break;
            char cover[640];
            if (room && !remote && port_card_dir() &&
                snprintf(cover,sizeof cover,"%s/%s",book->sd,name+1)<(int)sizeof cover &&
                book_cover(cover,gallery.pixels+i*w*h,w,h,room)) atomic_fetch_or(&gallery.ready,1u<<i);
            continue;
        }
        char path[640];
        const char *root=remote?NULL:port_card_dir();
        int n=root?snprintf(path,sizeof path,"%s/%s",book->sd,name):-1;
        uint16_t *dest=ahead.pixels?ahead.pixels:gallery.pixels+i*w*h;
        if (novel) {
            if(!reader_draw(atoi(name)-1,dest,w,h))atomic_fetch_or(&gallery.failed,1u<<i);
            atomic_fetch_or(&gallery.ready,1u<<i);
            continue;
        }
        if (!archive && !gallery.full && n>0 && thumb_cache(path,dest,false)) {
            atomic_fetch_or(&gallery.ready,1u<<i);
            continue;
        }
        FILE *f=room && archive && !remote && port_card_dir()?fopen(book->sd,"rb"):
                room && !archive && n>0 && n<(int)sizeof path?fopen(path,"rb"):NULL;
        bool opened=f || (!archive && room && remote && !dav_begin(remote,name));
        if (room && archive && (f || remote)) {
            opened=false;
            for (int k=0;k<gallery.count;k++) if (!strcmp(archive[k].name,name)) {
                opened=zip_read(f,archive[k].member); break;
            }
        }
        bool jpeg=is_jpeg(strrchr(name,'.'));
        bool ok=opened && (jpeg?view_decode(f,dest,w,h,room):raster_decode(f,dest,w,h));
        if (remote) {
            dav_end(remote);
            if (!archive && room && gallery.full) {
                for (int attempt=0;!ok && gallery_retry(attempt,remote->status);attempt++) {
                    int rc=dav_begin(remote,name);
                    if (rc) { remote->status=rc; continue; }
                    ok=jpeg?view_decode(NULL,dest,w,h,room):raster_decode(NULL,dest,w,h);
                    dav_end(remote);
                }
            }
        }
        if (f) fclose(f);
        foil_big_free(packed_page); packed_page=NULL;
        if (ahead.pixels) { ahead.ok=ok; break; }
        if (ok && gallery.comic) gallery.content=gallery.decoded_height;
        if (ok && gallery.trim)trim_page(dest,w,h);
        if (gallery.pair) { if(!ok)pair_ok=false;continue; }
        if (ok && !archive && !gallery.full && n>0 && !atomic_load(&gallery.cancel)) thumb_cache(path,dest,true);
        if (!ok) atomic_fetch_or(&gallery.failed,1u<<i);
        atomic_fetch_or(&gallery.ready,1u<<i);
    }
    if(gallery.pair && !atomic_load(&gallery.cancel)) {
        uint16_t *p=gallery.pixels;
        uint16_t *out=p+GW*GH;
        for(int y=0;y<GH;y++) {
            memcpy(out+y*GW+(gallery.reverse?w:0),p+y*w,w*2);
            memcpy(out+y*GW+(gallery.reverse?0:w),p+(y+GH)*w,w*2);
        }
        memcpy(p,out,GW*GH*2);
        if(!pair_ok)atomic_store(&gallery.failed,1);
        atomic_store(&gallery.ready,1);
    }
    foil_big_free(room);
    atomic_store(&gallery.finished,true);
    return NULL;
}

static void gallery_stop(bool cache)
{
    if (gallery.running) {
        atomic_store(&gallery.cancel,true);
        pthread_join(gallery.thread,NULL);
        gallery.running=false;
    }
    drop_ahead();
    if (cache && remote && !gallery.full && gallery.pixels) {
        drop_page();
        book->page=gallery.pixels;
        book->page_at=gallery.first;
        book->page_ready=atomic_load(&gallery.ready)&~atomic_load(&gallery.failed);
        gallery.pixels=NULL;
    }
    atomic_store(&gallery.ready,0);
    atomic_store(&gallery.failed,0);
    foil_big_free(gallery.pixels);
    gallery.pixels=NULL;
}

void gallery_close(void)
{
    gallery_stop(false);
    reader_close();
    foil_big_free(archive); archive=NULL;
    if (book) { drop_page(); foil_big_free(book); book=NULL; }
    if (remote) {
        volatile char *a=remote->auth;
        for (size_t i=0;i<sizeof remote->auth;i++) a[i]=0;
        foil_big_free(remote);
        remote=NULL;
    }
    atomic_store(&gallery.listing,0);
    foil_big_free(gallery.files);
    gallery.files=NULL;
    gallery.count=0;
}

static int by_name(const void *a,const void *b)
{
    bool ad=*(const char *)a=='/', bd=*(const char *)b=='/';
    if (ad!=bd) return ad?1:-1;
    int result=natural(a,b);
    return result?result:strcmp(a,b);
}

static int gallery_start(void);
static int scan_folder(void)
{
    gallery.count=book->visible=0;
    gallery.overflow=false;
    reader_close();
    foil_big_free(archive); archive=NULL;
    drop_page();
    atomic_store(&gallery.listing,0);
    if (remote || text_name(book->sd)) {
        if(remote)atomic_store(&remote->progress,0);
        atomic_store(&gallery.listing,DAV_PENDING);
        if (gallery_start()) { atomic_store(&gallery.listing,-2); return -2; }
        return DAV_PENDING;
    }
    DIR *dir=port_card_dir()?opendir(book->sd):NULL;
    if (!dir) {
        if (!port_card_dir() || !zip_name(book->sd)) return -1;
        atomic_store(&gallery.cancel,false);
        int rc=zip_folder();
        if (rc<0) return rc;
        qsort(gallery.files,gallery.count,NAME,by_name);
        return set_order(false);
    }
    for (struct dirent *e; !gallery.overflow && (e=readdir(dir));) {
        const char *s=e->d_name;
        if (*s=='.' || strlen(s)>=NAME || strpbrk(s,"/\\:\r\n")) continue;
        char path[640];
        snprintf(path,sizeof path,"%s/%s",book->sd,s);
        struct stat st;
        if (stat(path,&st)) continue;
        if (S_ISDIR(st.st_mode) || (S_ISREG(st.st_mode) && zip_name(s))) add_folder(s);
        else if (S_ISREG(st.st_mode)) add_leaf(s);
    }
    closedir(dir);
    if (gallery.overflow) return DAV_LIMIT;
    qsort(gallery.files,gallery.count,NAME,by_name);
    return set_order(false);
}

int gallery_scan(void)
{
    gallery_close();
    if (!port_card_dir()) return -1;
    gallery.capacity=FILES;
    gallery.files=foil_big_alloc(FILES*NAME);
    if (!gallery.files || !album_open()) { gallery_close(); return -2; }
    return scan_folder();
}

static int gallery_start(void)
{
    atomic_store(&gallery.cancel,false);
    atomic_store(&gallery.finished,false);
    pthread_attr_t attr;
    pthread_attr_init(&attr);
#ifdef ESP_PLATFORM
    /* stb detects GIF by content even for a renamed PNG. Its 34 KiB local
     * dictionary and recursive LZW output must fit on the PSRAM stack. */
    size_t stack=24*1024;
    if (atomic_load(&gallery.listing)!=DAV_PENDING) {
        int first=ahead.pixels?ahead.index:gallery.first;
        for (int i=0;i<(gallery.full?1:PAGE) && first+i<book->visible;i++) {
            const char *name=visible_file(first+i);
            if (*name=='/' || !is_jpeg(strrchr(name,'.'))) { stack=208*1024; break; }
        }
    }
    pthread_attr_setstacksize(&attr,stack);
    esp_pthread_cfg_t was, cfg=esp_pthread_get_default_config();
    bool had=esp_pthread_get_cfg(&was)==ESP_OK;
    cfg.prio=1;
    cfg.stack_size=stack;
    cfg.stack_alloc_caps=MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT;
    cfg.thread_name="gallery";
    esp_pthread_set_cfg(&cfg);
#endif
    gallery.running=pthread_create(&gallery.thread,&attr,gallery_worker,NULL)==0;
#ifdef ESP_PLATFORM
    if (!had) was=esp_pthread_get_default_config();
    esp_pthread_set_cfg(&was);
#endif
    pthread_attr_destroy(&attr);
    if (!gallery.running) {
        atomic_store(&gallery.finished,true);
        if (ahead.pixels) drop_ahead();
        else gallery_stop(false);
        return -2;
    }
    return 0;
}

int gallery_webdav(const foil_app_net_t *net,const char *base,const char *auth)
{
    gallery_close();
    if (!net || !base || strlen(base)>512 || !auth || strlen(auth)>=sizeof remote->auth) return DAV_SETTINGS;
    bool lan=strncmp(base,"https://",8)!=0;
    if (lan) {
        int rc=gallery_lan_check(base);
        if (rc) return rc;
    } else if (!base[8] || base[8]=='/' || strpbrk(base,"?#@\\")) return DAV_SETTINGS;
    gallery.capacity=FILES;
    gallery.files=foil_big_alloc(FILES*NAME);
    remote=foil_big_alloc(sizeof *remote);
    if (!remote || !gallery.files) { gallery_close(); return -2; }
    memset(remote,0,sizeof *remote);
    remote->net=net;
    remote->lan=lan;
    strcpy(remote->base,base);
    if (!lan && base[strlen(base)-1]!='/') strcat(remote->base,"/");
    strcpy(remote->auth,auth);
    if (!album_open()) { gallery_close(); return -2; }
    return scan_folder();
}

int gallery_listing(void) { return atomic_load(&gallery.listing); }

int gallery_depth(void) { return book?book->level:0; }
int gallery_filter(int only)
{
    if (!book || only<0 || only>3 || gallery_listing()<0) return -1;
    gallery_stop(false);
    drop_page();
    return set_order(only);
}

/* A caller only supplies an index. The path always starts at the trusted root. */
int gallery_navigate(int index)
{
    if (!book || index< -2) return -1;
    char *path=remote?remote->base:book->sd;
    if (index>=0) {
        int kind=gallery_item(index);
        if ((kind!=1 && kind!=3) || book->level>=LEVELS) return -12;
        const char *name=gallery_name(index);
        book->next_title[0]=0;
        if(zip_name(name)){
            for(int k=book->order[index]+1;k<gallery.count;k++) {
                const char *next=gallery.files[k];
                if(*next!='/')continue;
                next+=next[1]=='/'?2:1;
                if(zip_name(next) && text_name(next)==text_name(name)) {
                    strcpy(book->next_title,next);break;
                }
            }
        }
        size_t old=strlen(path);
        if (remote && kind==3) {
            gallery_stop(false);
            book->trail[book->level]=file_tag(visible_file(index));
            book->offset[book->level++]=old;
            strcpy(remote->volume,name);
            snprintf(remote->identity,sizeof remote->identity,"%s#%s",path,name);
            return scan_folder();
        }
        char part[3*NAME+3];
        size_t n=0;
        if (path[old-1]!='/') part[n++]='/';
        if (remote && !remote->lan) {
            static const char digits[]="0123456789ABCDEF";
            for (const unsigned char *p=(const unsigned char *)name;*p;p++) {
                if ((*p>='a' && *p<='z') || (*p>='A' && *p<='Z') || (*p>='0' && *p<='9') ||
                    strchr("-_.~",*p)) part[n++]=*p;
                else { part[n++]='%'; part[n++]=digits[*p>>4]; part[n++]=digits[*p&15]; }
            }
            part[n++]='/';
        } else { memcpy(part+n,name,strlen(name)); n+=strlen(name); }
        if (old+n>510) return -12;
        gallery_stop(false);
        book->trail[book->level]=file_tag(visible_file(index));
        book->offset[book->level++]=old;
        memcpy(path+old,part,n);
        path[old+n]=0;
    } else {
        gallery_stop(false);
        if (index==-1 && book->level) {
            if (remote) remote->volume[0]=0;
            path[book->offset[--book->level]]=0;
        }
    }
    return scan_folder();
}

static int current_view(void)
{
    return gallery.rotated?3:gallery.comic?2:gallery.full?1:0;
}

int gallery_prefetch(int index)
{
    if (gallery.pair || gallery.trim || novel || ahead.pixels || !gallery.full || gallery_status()!=1 || !listed(index) ||
        abs(index-gallery.first)!=1 || (remote && !archive) || !port_card_dir() ||
        *visible_file(index)=='/') return 0;
    if (gallery.running) {
        pthread_join(gallery.thread,NULL);
        gallery.running=false;
    }
    size_t bytes=2*GW*(gallery.comic?2048:GH);
#ifdef ESP_PLATFORM
    if (heap_caps_get_free_size(MALLOC_CAP_SPIRAM)<bytes+(4u<<20)) return 0;
    ahead.pixels=heap_caps_malloc(bytes,MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT);
#else
    ahead.pixels=foil_big_alloc(bytes);
#endif
    if (!ahead.pixels) return 0;
    ahead.index=index;
    return gallery_start()==0;
}

int gallery_load(int first,int full)
{
    if (!listed(first) || (full<0 || full>6 || (novel && full>1)) || (full && gallery_item(first)==1)) return -1;
    if (ahead.pixels && first==ahead.index && full==current_view() && port_card_dir()) {
        ahead.pending=true;
        return 0;
    }
    gallery_stop(full);
    gallery.pair=full==4 || full==5;
    gallery.reverse=full==5;
    gallery.trim=full==6;
    gallery.rotated=full==3;
    gallery.comic=full==2;
    gallery.scroll=gallery.content=0;
    if (gallery.comic) drop_page();
    if (!full && book->page && book->page_at==first) {
        gallery.pixels=book->page;
        book->page=NULL;
        atomic_store(&gallery.ready,book->page_ready);
    } else {
        if (!full) drop_page();
        int slots=book->visible-first;
        if (slots>PAGE) slots=PAGE;
        int pixels=gallery.pair?GW*GH*2:gallery.comic?GW*2048:full?GW*GH:slots*(book->shelf?CW*CH:TW*TH);
        gallery.pixels=foil_big_alloc(2*pixels);
        if (!gallery.pixels && book->page) {
            drop_page();
            gallery.pixels=foil_big_alloc(2*pixels);
        }
    }
    if (!gallery.pixels) return -2;
    gallery.first=first;
    gallery.full=full;
    return gallery_start();
}

int gallery_status(void)
{
    if (ahead.pending) return 0;
    unsigned ready=atomic_load(&gallery.ready);
    return (int)(ready | ((atomic_load(&gallery.failed)&ready)<<PAGE));
}

int gallery_poll(void)
{
    if (!ahead.pending) return gallery_status();
    if (!atomic_load(&gallery.finished)) return 0;
    int first=ahead.index, mode=current_view();
    uint16_t *next=ahead.ok && port_card_dir()?ahead.pixels:NULL;
    if (next) ahead.pixels=NULL;
    gallery_stop(false);
    if (!next) return gallery_load(first,mode)<0?4097:0;
    gallery.first=first;
    gallery.pixels=next;
    gallery.content=gallery.comic?gallery.decoded_height:0;
    gallery.scroll=0;
    atomic_store(&gallery.ready,1);
    return 1;
}

const uint16_t *gallery_tile(int i,int *w,int *h)
{
    if (i<0 || i>=(gallery.full?1:PAGE) || !(atomic_load(&gallery.ready)&(1u<<i)) ||
        (atomic_load(&gallery.failed)&(1u<<i))) return NULL;
    *w=gallery.rotated?GH:gallery.full?GW:book->shelf?CW:TW;
    *h=gallery.rotated?GW:gallery.full?GH:book->shelf?CH:TH;
    if (gallery.comic) return gallery.pixels+GW*((2048-(gallery.content>GH?gallery.content:GH))/2+gallery.scroll);
    return gallery.pixels+i*(*w)*(*h);
}

int gallery_scroll(int delta)
{
    if (!gallery.comic || gallery_status()!=1) return 0;
    int max=gallery.content>GH?gallery.content-GH:0;
    if (delta>max-gallery.scroll) gallery.scroll=max;
    else if (delta< -gallery.scroll) gallery.scroll=0;
    else gallery.scroll+=delta;
    return gallery.scroll;
}

int gallery_clear_cache(void)
{
    if(!book || !book->state_dir[0] || !port_card_dir() || remote || gallery_listing()<0)return -1;
    gallery_stop(false);
    drop_page();
    uint16_t *pixels=foil_big_alloc(THUMB_BYTES);
    if(!pixels)return -1;
    int removed=0;
    for(unsigned i=0;i<CACHE_SLOTS;i++){
        char file[240];
        snprintf(file,sizeof file,"%s/thumb%02u.bin",book->state_dir,i);
        FILE *f=fopen(file,"rb");
        if(!f)continue;
        thumb_header_t h;
        bool ok=fread(&h,1,sizeof h,f)==sizeof h && fread(pixels,1,THUMB_BYTES,f)==THUMB_BYTES &&
                fgetc(f)==EOF && !ferror(f) && fingerprint(h.key,pixels,THUMB_BYTES)==h.sum;
        fclose(f);
        if(ok){ if(remove(file)){removed=-1;break;} removed++; }
    }
    foil_big_free(pixels);
    return removed;
}
int gallery_next_title(void)
{
    if(!book || !book->next_title[0] || gallery_listing()<0)return -1;
    if(archive || novel)return 1;
    for(int i=0;i<book->visible;i++)
        if(!strcmp(gallery_name(i),book->next_title))return i;
    return -1;
}
int gallery_archive(void) { return archive!=NULL || novel!=NULL; }
int gallery_text(int style,int current)
{
    if (gallery_listing()<0 || !novel) return -1;
    if (style<0)return novel->style;
    if (style>63 || current<0 || current>=gallery.count)return -1;
    gallery_stop(false);drop_page();
    unsigned offset=novel->page[current];
    int n=layout_text(style);
    if (n<0)return n;
    set_order(0);
    int page=0;
    while(page+1<n && novel->page[page+1]<=offset)page++;
    atomic_store(&gallery.listing,n);
    return (n<<16)|page;
}

int gallery_sync(int options)
{
    if (!remote || !book || options<0 || options>79 || remote->volume[0] || gallery_listing()<1) return -1;
    gallery_stop(false);
    remote->sync_options=options;
    atomic_store(&remote->progress,0);
    atomic_store(&remote->sync_state,DAV_PENDING);
    if (gallery_start()) { atomic_store(&remote->sync_state,-2); return -2; }
    return DAV_PENDING;
}
int gallery_sync_poll(int cancel)
{
    if (!remote) return -1;
    if (cancel) gallery_stop(false);
    return atomic_load(&remote->sync_state);
}
int gallery_progress(void) { return remote?(remote->volume[0]?(atomic_load(&remote->progress)+1023)/1024:atomic_load(&remote->progress)):0; }
