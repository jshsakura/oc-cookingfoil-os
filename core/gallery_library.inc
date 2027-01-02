/* No raw paths or credentials are restored from SD. Resume only by matching
 * a hash against entries supplied by the current directory listing. */
#ifdef _WIN32
#include <direct.h>
#define album_mkdir(dir) _mkdir(dir)
#else
#define album_mkdir(dir) mkdir(dir,0775)
#endif
enum { LEVELS=12, STARS=128, CACHE_SLOTS=64, THUMB_BYTES=TW*TH*2 };
typedef struct {
    uint64_t stars[STARS], trail[LEVELS+1];
    uint32_t generation, checksum;
} album_record_t;
enum { HISTORY=32 };
typedef struct {
    uint64_t id[HISTORY];
    uint16_t page[HISTORY],total[HISTORY];
    uint32_t generation,checksum;
} history_t;
typedef struct {
    history_t recent;
    char sd[512], state_dir[192], next_title[NAME];
    size_t offset[LEVELS];
    uint64_t trail[LEVELS], root;
    int level, visible;
    bool shelf;
    uint16_t order[ITEMS];
    album_record_t record;
    uint16_t *page;
    int page_at;
    unsigned page_ready;
} album_t;
static album_t *book;
static uint64_t fingerprint(uint64_t h,const void *data,size_t n)
{
    const uint8_t *b=data;
    while (n--) h=(h ^ *b++)*UINT64_C(1099511628211);
    return h;
}
static uint64_t tag(const char *s) { return fingerprint(UINT64_C(14695981039346656037),s,strlen(s)); }
static const char *current_dir(void) { return remote?(remote->volume[0]?remote->identity:remote->base):book->sd; }
static const char *visible_file(int i) { return gallery.files[book->order[i]]; }
static uint64_t file_tag(const char *s)
{
    uint64_t h=fingerprint(tag(current_dir()),"\0",1);
    return fingerprint(h,s,strlen(s));
}
static void record_path(char *out,int slot)
{
    snprintf(out,240,"%s/%016llx.%d",book->state_dir,(unsigned long long)book->root,slot);
}
static uint32_t record_sum(const album_record_t *r)
{
    return (uint32_t)fingerprint(1,r,offsetof(album_record_t,checksum));
}
static void history_path(char *path,int slot)
{
    snprintf(path,240,"%s/%016llx.recent%d",book->state_dir,(unsigned long long)book->root,slot);
}
static uint32_t history_sum(const history_t *r)
{
    return (uint32_t)fingerprint(1,r,offsetof(history_t,checksum));
}
static bool record_reading(int page)
{
    if (!book->level) return true;
    uint64_t id=book->trail[book->level-1];
    int total=book->visible;
    while (total && visible_file(total-1)[0]=='/') total--;
    history_t r=book->recent;
    if (r.id[0]==id && r.page[0]==page && r.total[0]==total) return true;
    int i=0;
    while (i<HISTORY-1 && r.id[i] && r.id[i]!=id) i++;
    for (;i>0;i--) {
        r.id[i]=r.id[i-1];
        r.page[i]=r.page[i-1];
        r.total[i]=r.total[i-1];
    }
    r.id[0]=id;
    r.page[0]=page;
    r.total[0]=total;
    r.generation++;
    r.checksum=history_sum(&r);
    char path[240];
    history_path(path,r.generation&1);
    FILE *f=fopen(path,"wb");
    if (!f) return false;
    bool ok=fwrite(&r,1,sizeof r,f)==sizeof r;
    if (fclose(f) || !ok) return false;
    book->recent=r;
    return true;
}
static bool album_open(void)
{
    book=foil_big_alloc(sizeof *book);
    if (!book) return false;
    memset(book,0,sizeof *book);
    const char *root=port_card_dir();
    if (!remote && !root) return false;
    if (!remote) snprintf(book->sd,sizeof book->sd,"%s/photos",root);
    book->root=tag(current_dir());
    if (!root) return true;
    snprintf(book->state_dir,sizeof book->state_dir,"%s/imageviewer",root);
    album_mkdir(book->state_dir);
    for (int i=0;i<2;i++) {
        char path[240];
        history_path(path,i);
        FILE *hist=fopen(path,"rb");
        if (hist) {
            history_t entry;
            if (fread(&entry,1,sizeof entry,hist)==sizeof entry && fgetc(hist)==EOF &&
                entry.checksum==history_sum(&entry) && entry.generation>book->recent.generation)
                book->recent=entry;
            fclose(hist);
        }
        record_path(path,i);
        FILE *f=fopen(path,"rb");
        if (!f) continue;
        album_record_t r;
        if (fread(&r,1,sizeof r,f)==sizeof r && fgetc(f)==EOF &&
            r.checksum==record_sum(&r) && r.generation>book->record.generation) book->record=r;
        fclose(f);
    }
    return true;
}
static bool save_album(album_record_t *r)
{
    if (!book->state_dir[0] || !port_card_dir()) return false;
    char path[240];
    r->generation++;
    r->checksum=record_sum(r);
    record_path(path,r->generation&1);
    FILE *f=fopen(path,"wb");
    if (!f) return false;
    bool ok=fwrite(r,1,sizeof *r,f)==sizeof *r;
    if (fclose(f) || !ok) return false;
    book->record=*r;
    return true;
}
static int star_index(uint64_t id)
{
    for (int i=0;i<STARS;i++) if (book->record.stars[i]==id) return i;
    return -1;
}
static void drop_page(void)
{
    foil_big_free(book->page);
    book->page=NULL;
    book->page_ready=0;
}
static int set_order(int filter)
{
    book->shelf=filter>=2;
    book->visible=0;
    if (filter==3) {
        for (int j=0;j<HISTORY && book->recent.id[j];j++)
            for (int i=0;i<gallery.count;i++)
                if (gallery.files[i][0]=='/' && file_tag(gallery.files[i])==book->recent.id[j]) {
                    book->order[book->visible++]=(uint16_t)i;
                    break;
                }
        return book->visible;
    }
    for (int i=0;i<gallery.count;i++) {
        const char *s=gallery.files[i];
        if (!filter || (filter==1 && star_index(file_tag(s))>=0) || (filter==2 && s[0]=='/'))
            book->order[book->visible++]=(uint16_t)i;
    }
    return book->visible;
}
static bool listed(int i)
{
    return book && atomic_load(&gallery.listing)>=0 && i>=0 && i<book->visible;
}
const char *gallery_name(int i)
{
    if (!listed(i)) return "";
    const char *s=visible_file(i);
    return s+(*s=='/'?(s[1]=='/'?2:1):0);
}
int gallery_item(int i)
{
    if (!listed(i)) return -1;
    const char *s=visible_file(i);
    if (*s=='/') return s[1]=='/'?3:1;
    return star_index(file_tag(s))>=0?2:0;
}
int gallery_read_percent(int i)
{
    if (!listed(i) || *visible_file(i)!='/') return -1;
    uint64_t id=file_tag(visible_file(i));
    const history_t *r=&book->recent;
    for (int j=0;j<HISTORY && r->id[j];j++)
        if (r->id[j]==id && r->total[j] && r->page[j]<=r->total[j])
            return r->page[j]*100/r->total[j];
    return -1;
}
int gallery_starred(int i)
{
    return listed(i) && star_index(file_tag(visible_file(i)))>=0;
}
int gallery_mark(int i,bool star)
{
    if (!listed(i) || (!star && visible_file(i)[0]=='/')) return -1;
    album_record_t r=book->record;
    uint64_t id=file_tag(visible_file(i));
    if (star) {
        int at=star_index(id);
        if (at<0) {
            at=star_index(0);
            if (at<0) return -2;
            r.stars[at]=id;
        } else r.stars[at]=0;
    } else {
        if (!gallery.full || gallery.first!=i || !(atomic_load(&gallery.ready)&1) ||
            (atomic_load(&gallery.failed)&1)) return -1;
        memset(r.trail,0,sizeof r.trail);
        memcpy(r.trail,book->trail,book->level*sizeof(uint64_t));
        r.trail[book->level]=id;
        if (!memcmp(r.trail,book->record.trail,sizeof r.trail)) return 0;
    }
    return save_album(&r)?gallery_item(i):-1;
}
int gallery_resume(void)
{
    if (!book || atomic_load(&gallery.listing)<0) return -1;
    uint64_t goal=book->record.trail[book->level];
    if (goal) for (int i=0;i<book->visible;i++)
        if (file_tag(visible_file(i))==goal) return i;
    return -1;
}

/* SD only. A collision evicts a slot; a torn record is always a miss. */
typedef struct { uint64_t key,sum; } thumb_header_t;
static bool thumb_cache(const char *path,uint16_t *pixels,bool write)
{
    if (remote || !book->state_dir[0] || !port_card_dir()) return false;
    struct stat st;
    if (stat(path,&st)) return false;
    uint64_t key=fingerprint(tag(path),&st.st_size,sizeof st.st_size);
    key=fingerprint(key,&st.st_mtime,sizeof st.st_mtime);
    char file[240];
    snprintf(file,sizeof file,"%s/thumb%02u.bin",book->state_dir,(unsigned)(tag(path)%CACHE_SLOTS));
    FILE *f=fopen(file,write?"wb":"rb");
    if (!f) return false;
    thumb_header_t h;
    bool ok;
    if (write) {
        h=(thumb_header_t){key,fingerprint(key,pixels,THUMB_BYTES)};
        ok=fwrite(&h,1,sizeof h,f)==sizeof h && fwrite(pixels,1,THUMB_BYTES,f)==THUMB_BYTES;
    } else {
        ok=fread(&h,1,sizeof h,f)==sizeof h && h.key==key &&
            fread(pixels,1,THUMB_BYTES,f)==THUMB_BYTES && fingerprint(key,pixels,THUMB_BYTES)==h.sum;
    }
    return fclose(f)==0 && ok;
}
