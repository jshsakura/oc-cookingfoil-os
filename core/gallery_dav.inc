/* Read-only WebDAV. Only the native viewer sees the OS-provided auth header.
 * The remote never supplies the destination of a request: only a leaf name
 * under the user-configured HTTPS collection can be used. */
#include "foil_app.h"
#include "gallery_lan.h"
#include <unistd.h>

enum { DAV_WINDOW=65536, DAV_PENDING=-4, DAV_SETTINGS=-5, DAV_NETWORK=-6,
       DAV_AUTH=-7, DAV_PATH=-8, DAV_FORMAT=-9, DAV_LIMIT=-10 };
typedef struct {
    const foil_app_net_t *net;
    char base[516], auth[720], url[832];
    foil_fetch_t *fetch;
    bool lan,frame;
    char volume[NAME], identity[640];
    int sync_options;
    atomic_int sync_state, progress;
    gallery_transfer_t *transfer;
    size_t pos, used, total;
    int status;
    uint8_t buf[DAV_WINDOW];
} dav_t;

/* Only independent read requests are replayed. Bound the wait even when
 * switching folders during a reconnect. Never retry a rejected login. */
static bool gallery_retry(int attempt,int status)
{
    if (status!=DAV_NETWORK || attempt>=2) return false;
    for (int i=0;i<(attempt+1)*12;i++) {
        if (atomic_load(&gallery.cancel)) return false;
        usleep(10000);
    }
    return !atomic_load(&gallery.cancel);
}

static void dav_end(dav_t *d)
{
    if (d->transfer) gallery_lan_drop(d->transfer);
    d->transfer=NULL;
    if (d->fetch) d->net->end(d->fetch);
    d->fetch=NULL;
}

static int dav_open(dav_t *d,const char *name,int offset,unsigned length)
{
    if (d->lan) {
        d->pos=d->used=d->total=0;
        d->status=0;
        d->transfer=gallery_lan_range(d->base,d->auth,name,offset,length);
        return d->transfer?0:DAV_NETWORK;
    }
    static const char xml[]="<propfind xmlns=\"DAV:\"><prop><resourcetype/></prop></propfind>";
    static const char hex[]="0123456789ABCDEF";
    size_t len=strlen(d->base);
    memcpy(d->url,d->base,len);
    if (name) for (const unsigned char *s=(const unsigned char *)name; *s; s++) {
        if (len+3>=sizeof d->url) return DAV_LIMIT;
        if ((*s>='a' && *s<='z') || (*s>='A' && *s<='Z') || (*s>='0' && *s<='9') ||
            strchr("-_.~",*s)) d->url[len++]=*s;
        else {
            d->url[len++]='%';
            d->url[len++]=hex[*s>>4];
            d->url[len++]=hex[*s&15];
        }
    }
    d->url[len]=0;
    d->pos=d->used=d->total=0;
    d->status=0;
    char range[90];
    if (offset<0) snprintf(range,sizeof range,"Range: bytes=-%u",length);
    else if (length) snprintf(range,sizeof range,"Range: bytes=%u-%u",(unsigned)offset,(unsigned)offset+length-1);
    d->fetch=d->net->start(name?"GET":"PROPFIND",d->url,
        length?range:name?"Accept: */*":"Depth: 1\nContent-Type: application/xml",
        d->auth,name?"":xml,name?0:sizeof xml-1,true);
    return d->fetch?0:DAV_NETWORK;
}

static int dav_begin(dav_t *d,const char *name) { return dav_open(d,name,0,0); }

/* No blocking network I/O in the UI thread, including during cancellation. */
static int dav_next(dav_t *d,size_t limit)
{
    for (;;) {
        if (!d->frame && atomic_load(&gallery.cancel)) return DAV_NETWORK;
        if (d->lan) {
            int n=gallery_lan_pull(d->transfer,d->buf,sizeof d->buf);
            if (!n) { usleep(10000); continue; }
            if (n<0) {d->status=n==-1?0:n;return d->status;}
            d->pos=0;
            d->used=(size_t)n;
            d->total+=d->used;
            return d->total>limit?DAV_LIMIT:1;
        }
        foil_http_res_t r={0};
        d->net->look(d->fetch,&r,d->buf,sizeof d->buf);
        if (r.state==FOIL_HTTP_MORE && r.copied_len>0) {
            d->pos=0;
            d->used=(size_t)r.copied_len;
            d->total+=d->used;
            return d->total>limit?DAV_LIMIT:1;
        }
        if (r.state==FOIL_HTTP_DONE || r.state<0) {
            d->status=r.status;
            if (r.status==401 || r.status==403) return DAV_AUTH;
            if (r.status==404 || r.status==405) return DAV_PATH;
            if (r.state!=FOIL_HTTP_DONE) { d->status=DAV_NETWORK; return DAV_NETWORK; }
            return 0;
        }
        usleep(10000);
    }
}

static size_t dav_read(dav_t *d,uint8_t *out,size_t n)
{
    size_t got=0;
    while (got<n && !atomic_load(&gallery.cancel)) {
        if (d->pos==d->used && dav_next(d,32u<<20)!=1) break;
        size_t part=d->used-d->pos;
        if (part>n-got) part=n-got;
        if (out) memcpy(out+got,d->buf+d->pos,part);
        d->pos+=part;
        got+=part;
    }
    return got;
}

static int dav_hex(char c)
{
    if (c>='0' && c<='9') return c-'0';
    if (c>='a' && c<='f') return c-'a'+10;
    if (c>='A' && c<='F') return c-'A'+10;
    return -1;
}

static bool is_jpeg(const char *dot)
{
    return dot && (!strcasecmp(dot,".jpg") || !strcasecmp(dot,".jpeg"));
}
static bool is_photo(const char *dot)
{
    return dot && (is_jpeg(dot) || !strcasecmp(dot,".png") || !strcasecmp(dot,".bmp") || !strcasecmp(dot,".gif"));
}
static bool zip_name(const char *name);
static bool list_room(void)
{
    if(gallery.count<gallery.capacity)return true;
    int cap=gallery.capacity+FILES;
    if(cap>ITEMS){gallery.overflow=true;return false;}
    char (*new_files)[NAME]=foil_big_alloc(cap*NAME);
    if(!new_files){gallery.overflow=true;return false;}
    memcpy(new_files,gallery.files,gallery.count*NAME);
    foil_big_free(gallery.files);
    gallery.files=new_files;
    gallery.capacity=cap;
    return true;
}
static void add_leaf(const char *leaf)
{
    if (!*leaf || leaf[0]=='.' || strlen(leaf)>=NAME || strpbrk(leaf,"/\\:\r\n")) return;
    const char *dot=strrchr(leaf,'.');
    if (gallery.count>=ITEMS && (is_photo(dot) || zip_name(leaf))) {gallery.overflow=true;return;}
    if (!is_photo(dot)) {
        if (zip_name(leaf) && strlen(leaf)<NAME-2 && gallery.count<ITEMS) {
            for (int i=0;i<gallery.count;i++)
                if (!strncmp(gallery.files[i],"//",2) && !strcmp(gallery.files[i]+2,leaf)) return;
            if(!list_room())return;
            strcpy(gallery.files[gallery.count],"//");
            strcpy(gallery.files[gallery.count++]+2,leaf);
        }
        return;
    }
    for (int i=0;i<gallery.count;i++) if (!strcmp(gallery.files[i],leaf)) return;
    if (list_room()) strcpy(gallery.files[gallery.count++],leaf);
}

static void add_folder(const char *s)
{
    if (gallery.count>=ITEMS) {gallery.overflow=true;return;}
    if (!*s || s[0]=='.' || strlen(s)>=NAME-1 || strpbrk(s,"/\\:\r\n") || gallery.count>=ITEMS) return;
    for (int i=0;i<gallery.count;i++) if (*gallery.files[i]=='/' && !strcmp(gallery.files[i]+1,s)) return;
    if(!list_room())return;
    char *out=gallery.files[gallery.count++];
    *out++='/';
    strcpy(out,s);
}

static void lan_entry(char *line)
{
    if (line[0]=='/') return;
    if (!strncmp(line,"D\t",2)) add_folder(line+2);
    else if (strchr(line,';') && strchr(line,' ')) {
        char *name=strchr(line,' ');
        *name++=0;
        for (char *p=line;*p;) {
            if (!strncasecmp(p,"type=dir;",9)) { add_folder(name); return; }
            if (!strncasecmp(p,"type=file;",10)) { add_leaf(name); return; }
            p=strchr(p,';');
            if (!p) break;
            p++;
        }
    } else add_leaf(line);
}
static int lan_list(dav_t *d)
{
    char line[512];
    size_t n=0;
    int rc;
    while ((rc=dav_next(d,4u<<20))==1) {
        for (size_t i=0;i<d->used;i++) {
            unsigned char c=d->buf[i];
            if (c=='\r' || c=='\n') {
                if (n<sizeof line) { line[n]=0; lan_entry(line); }
                n=0;
            } else if ((c<32 && c!='\t') || c==127) n=sizeof line;
            else if (n<sizeof line) line[n++]=c;
        }
    }
    if (!rc && n<sizeof line) { line[n]=0; lan_entry(line); }
    dav_end(d);
    return rc;
}

static void dav_leaf(dav_t *d,char *href,bool folder)
{
    const char *path=strchr(d->base+8,'/');
    size_t origin=(size_t)(path-d->base);
    if (!strncmp(href,"https://",8)) {
        if (strncmp(href,d->base,origin) || href[origin]!='/') return;
        href+=origin;
    }
    if (*href=='/') {
        if (strncmp(href,path,strlen(path))) return;
        href+=strlen(path);
    }
    if (!*href || *href=='.' || strpbrk(href,"?#")) return;
    if (folder && href[strlen(href)-1]=='/') href[strlen(href)-1]=0;
    char leaf[NAME];
    size_t n=0;
    while (*href) {
        unsigned char c=*href++;
        if (c=='%') {
            int hi=dav_hex(*href);
            if (hi<0) return;
            int lo=dav_hex(href[1]);
            if (lo<0) return;
            c=(unsigned char)(hi*16+lo);
            href+=2;
        } else if (c=='&' && !strncmp(href,"amp;",4)) href+=4;
        if (c<32 || c==127 || strchr("/\\:%",c) || n>=NAME-1) return;
        leaf[n++]=c;
    }
    leaf[n]=0;
    if (folder) add_folder(leaf);
    else add_leaf(leaf);
}

/* A bounded DAV response reader. Namespaces may have arbitrary prefixes.
 * Ignore property hrefs, collections and oversized entries. Never expand DTDs. */
static int dav_list(dav_t *d)
{
    int rc=dav_begin(d,NULL);
    if (rc) return rc;
    if (d->lan) return lan_list(d);
    char tag[160], href[1024];
    size_t t=0,n=0;
    bool inside=false,reading=false,root=false,ended=false,folder=false,found=false;
    int depth=0;
    while ((rc=dav_next(d,4u<<20))==1) {
        for (size_t i=0;i<d->used;i++) {
            char c=d->buf[i];
            if (!c) { rc=DAV_FORMAT; goto done; }
            if (c=='<') { inside=true; t=0; continue; }
            if (!inside) {
                if (reading && n<sizeof href) href[n++]=c;
                continue;
            }
            if (c!='>') {
                if (t<sizeof tag-1) tag[t++]=c;
                continue;
            }
            inside=false;
            tag[t]=0;
            if (tag[0]=='?') continue;
            if (tag[0]=='!') { rc=DAV_FORMAT; goto done; }
            bool close=tag[0]=='/', single=t && tag[t-1]=='/';
            char *name=tag+close;
            name[strcspn(name," \r\n\t/")]=0;
            char *colon=strrchr(name,':');
            if (colon) name=colon+1;
            if (close) depth--;
            if (depth<0 || depth>48) { rc=DAV_FORMAT; goto done; }
            if (depth==0 && !strcmp(name,"multistatus")) {
                root=true;
                ended=single || close;
            } else if (root && depth==1 && !strcmp(name,"response")) {
                if (close && found) dav_leaf(d,href,folder);
                folder=found=reading=false;
            } else if (depth==2 && !strcmp(name,"href")) {
                if (close && reading && n<sizeof href) { href[n]=0; found=true; }
                reading=!close && !single;
                if (reading) { n=0; found=false; }
            } else if (!close && !strcmp(name,"collection")) folder=true;
            if (!close && !single) depth++;
        }
    }
    if (!rc && (d->status!=207 || !ended || depth!=0)) rc=DAV_FORMAT;
done:
    dav_end(d);
    return rc;
}
