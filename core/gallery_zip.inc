/* A member name is an opaque label, never an output path. Only one page
 * is unpacked in PSRAM. Standard single-volume ZIP, stored or deflated. */
typedef struct { uint32_t local,packed,size,crc; unsigned method; } member_t;
typedef struct { char name[NAME]; member_t member; } zip_page_t;
static zip_page_t *archive;
static bool text_name(const char *name)
{
    const char *ext=strrchr(name,'.');
    return ext && (!strcasecmp(ext,".txt") || !strcasecmp(ext,".epub"));
}
static bool zip_name(const char *name)
{
    if(text_name(name)) return true;
    const char *ext=strrchr(name,'.');
    return ext && (!strcasecmp(ext,".cfz") || !strcasecmp(ext,".cbz") || !strcasecmp(ext,".zip"));
}
static unsigned le16(const uint8_t *p) { return p[0]+256u*p[1]; }
static uint32_t le32(const uint8_t *p) { return le16(p) | ((uint32_t)le16(p+2)<<16); }
enum { ZIP_LIMIT=256u<<20, ZIP_TAIL=65557, ZIP_DIRECTORY=1u<<20 };
static int remote_span_once(int off,void *out,unsigned n)
{
    int rc=dav_open(remote,remote->volume,off,n);
    if (rc) return rc;
    unsigned used=0;
    while ((rc=dav_next(remote,n))==1) {
        memcpy((uint8_t *)out+used,remote->buf,remote->used);
        used+=remote->used;
        atomic_fetch_add(&remote->progress,(int)remote->used);
    }
    dav_end(remote);
    if (rc<0) return rc==DAV_LIMIT?-18:rc;
    if (!remote->lan && remote->status!=206) return -18;
    return (int)used;
}
static int remote_span(int off,void *out,unsigned n)
{
    int result;
    for (int attempt=0;;attempt++) {
        result=remote_span_once(off,out,n);
        if (result>=0 && off>=0 && (unsigned)result!=n) result=DAV_NETWORK;
        if (!gallery_retry(attempt,result)) return result;
    }
}
static bool read_at(FILE *f,uint32_t off,void *out,size_t n)
{
    if (off>ZIP_LIMIT || n>ZIP_LIMIT-off) return false;
    if (!f) return remote_span((int)off,out,n)==(int)n;
    return !fseek(f,(long)off,SEEK_SET) && fread(out,1,n,f)==n;
}
static int parse_entries(const uint8_t *table,unsigned limit,unsigned total,unsigned central,zip_page_t *entries,bool cover,bool epub)
{
    unsigned pos=0;
    int count=0;
    for (unsigned i=0;i<total;i++) {
        const uint8_t *h=table+pos;
        if (atomic_load(&gallery.cancel) || limit-pos<46 ||
            le32(h)!=0x02014b50) return -13;
        unsigned len=le16(h+28),step=46+len+le16(h+30)+le16(h+32);
        if (step>limit-pos) return -13;
        pos+=step;
        if (!len || len>=NAME) return -13;
        char name[NAME];
        memcpy(name,h+46,len);
        name[len]=0;
        if (strlen(name)!=len || name[0]=='/' || name[0]=='.' || strstr(name,"/.") ||
            strpbrk(name,"\\:\r\n") || !strncmp(name,"__MACOSX/",9)) continue;
        const char *ext=strrchr(name,'.');
        if(epub) {
            if(!ext || (strcmp(name,"META-INF/container.xml") && strcasecmp(ext,".opf") &&
                strcasecmp(ext,".xhtml") && strcasecmp(ext,".htm") && strcasecmp(ext,".html")))continue;
        } else if(!is_photo(ext))continue;
        member_t m={le32(h+42),le32(h+20),le32(h+24),le32(h+16),le16(h+10)};
        if (le16(h+8)&1 || (m.method!=0 && m.method!=8) || !m.size || !m.packed ||
            m.size>4u*1024*1024 || m.packed>4u*1024*1024 || m.local>=central) return -13;
        if (cover && count && natural(name,entries->name)>=0) continue;
        if (cover) count=0;
        if (count>=FILES) return -17;
        if (!cover) for (int k=0;k<count;k++) if (!strcmp(entries[k].name,name)) return -13;
        strcpy(entries[count].name,name);
        entries[count++].member=m;
    }
    return count?count:-13;
}
static int zip_index(FILE *f,zip_page_t *entries,bool cover,bool epub)
{
    long end=0;
    if (f) {
        if (fseek(f,0,SEEK_END) || (end=ftell(f))<22) return -13;
        if ((unsigned long)end>ZIP_LIMIT) return -16;
    }
    int n=f && end<ZIP_TAIL?(int)end:ZIP_TAIL;
    uint8_t *tail=foil_big_alloc(n);
    if (!tail) return -2;
    if (!f) n=remote_span(-1,tail,n);
    else if (!read_at(f,end-n,tail,n)) n=-13;
    int at=-1;
    for (int i=n-22;i>=0;i--) if (le32(tail+i)==0x06054b50 && i+22+le16(tail+i+20)==n) { at=i;break; }
    if (at<0 || le32(tail+at+4) || le16(tail+at+8)!=le16(tail+at+10)) {
        foil_big_free(tail); return n<0?n:-13;
    }
    uint32_t pos=le32(tail+at+16), bytes=le32(tail+at+12);
    unsigned total=le16(tail+at+10);
    uint64_t size=(uint64_t)pos+bytes+(n-at);
    int rc=-13;
    if (size>ZIP_LIMIT) rc=-16;
    else if (total && total<=4096 && bytes && bytes<=ZIP_DIRECTORY &&
            (f?size==(uint64_t)end:(n==ZIP_TAIL?size>=ZIP_TAIL:size==(uint64_t)n))) {
        if (bytes<=(unsigned)at) rc=parse_entries(tail+at-bytes,bytes,total,pos,entries,cover,epub);
        else {
            foil_big_free(tail); tail=foil_big_alloc(bytes);
            if (!tail) return -2;
            if (read_at(f,pos,tail,bytes)) rc=parse_entries(tail,bytes,total,pos,entries,cover,epub);
        }
    }
    foil_big_free(tail);
    return rc;
}
static int zip_folder(void)
{
    FILE *f=remote?NULL:fopen(book->sd,"rb");
    if (!remote && !f) return -1;
    archive=foil_big_alloc(FILES*sizeof *archive);
    int count=archive?zip_index(f,archive,false,false):-2;
    if (f) fclose(f);
    if (count<0) { foil_big_free(archive); archive=NULL; return count; }
    for (int i=0;i<count;i++) strcpy(gallery.files[i],archive[i].name);
    gallery.count=count;
    return count;
}
static bool zip_read(FILE *f,member_t m)
{
    uint8_t h[30];
    if (!read_at(f,m.local,h,sizeof h) || le32(h)!=0x04034b50 || (le16(h+6)&1) ||
        le16(h+8)!=m.method) return false;
    uint32_t off=m.local+30+le16(h+26)+le16(h+28);
    uint8_t *raw=foil_big_alloc(m.size+1);
    if (!raw) return false;
    bool ok=false;
    if (!m.method) ok=m.size==m.packed && read_at(f,off,raw,m.size);
    else {
        uint8_t *in=foil_big_alloc(m.packed);
        if (in && read_at(f,off,in,m.packed))
            ok=stbi_zlib_decode_noheader_buffer((char *)raw,m.size,(char *)in,m.packed)==(int)m.size;
        foil_big_free(in);
    }
    uint32_t crc=UINT32_MAX;
    for (size_t i=0;ok && i<m.size;i++) {
        crc^=raw[i];
        for (int j=0;j<8;j++) crc=(crc>>1)^((0u-(crc&1))&0xedb88320u);
        if (!(i&4095) && atomic_load(&gallery.cancel)) ok=false;
    }
    if (!ok || ~crc!=m.crc) { foil_big_free(raw); return false; }
    packed_page=raw; packed_left=m.size; packed_at=0;
    return true;
}
static bool book_cover(const char *path,uint16_t *dst,int w,int h,void *room)
{
    char first[NAME]={0},file[640];
    DIR *dir=opendir(path);
    FILE *f=NULL;
    if (dir) {
        for (struct dirent *e;!atomic_load(&gallery.cancel) && (e=readdir(dir));) {
            const char *s=e->d_name;
            if (*s!='.' && strlen(s)<NAME && !strpbrk(s,"/\\:") && is_photo(strrchr(s,'.')) &&
                (!*first || natural(s,first)<0)) strcpy(first,s);
        }
        closedir(dir);
        if (!*first || snprintf(file,sizeof file,"%s/%s",path,first)>=(int)sizeof file) return false;
        f=fopen(file,"rb");
        if (!f) return false;
    } else if (zip_name(path) && !text_name(path)) {
        zip_page_t page;
        f=fopen(path,"rb");
        if (!f) return false;
        if (zip_index(f,&page,true,false)!=1 || !zip_read(f,page.member)) { fclose(f); return false; }
        strcpy(first,page.name);
    } else return false;
    bool ok=is_jpeg(strrchr(first,'.'))?view_decode(f,dst,w,h,room):raster_decode(f,dst,w,h);
    fclose(f);
    foil_big_free(packed_page); packed_page=NULL;
    return ok;
}
