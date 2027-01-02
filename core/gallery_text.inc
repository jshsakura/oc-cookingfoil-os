/* Text-only, bounded reader. No archive entries are extracted to disk.
 * The SD font contains the system glyph subsets plus a CP949 table. */
enum { TEXT_MAX=512*1024, TEXT_CHARS=384000, FONT_COUNT=95+11172+112+64,
       FONT_BYTES=144*FONT_COUNT+126*190*2 };
typedef struct {
    uint16_t *chars;
    uint8_t *font;
    unsigned used, page[FILES+1];
    int style;
} reader_t;
static reader_t *novel;
static void reader_close(void)
{
    if (novel) {
        foil_big_free(novel->chars);
        foil_big_free(novel->font);
        foil_big_free(novel);
        novel=NULL;
    }
}
static bool reader_font(void)
{
    const char *root=port_card_dir();
    if (!root) return false;
    char path[224];
    snprintf(path,sizeof path,"%s/imageviewer/reader.bin",root);
    FILE *f=fopen(path,"rb");
    if (!f) return false;
    bool valid=false;
    if (!fseek(f,0,SEEK_END)) {
        long len=ftell(f);
        if (len>12 && len<=800000 && !fseek(f,0,SEEK_SET)) {
            uint8_t *buf=foil_big_alloc(len);
            if (buf && fread(buf,1,len,f)==(size_t)len && !memcmp(buf,"FNT1",4) && le32(buf+4)==FONT_BYTES) {
                novel->font=foil_big_alloc(FONT_BYTES);
                if (novel->font && stbi_zlib_decode_buffer((char*)novel->font,FONT_BYTES,(const char*)buf+12,len-12)==FONT_BYTES) {
                    unsigned crc=UINT32_MAX;
                    for (unsigned i=0;i<FONT_BYTES;i++) {
                        crc^=novel->font[i];
                        for(int k=0;k<8;k++)crc=(crc>>1)^((0u-(crc&1))&0xedb88320u);
                    }
                    valid=~crc==le32(buf+8);
                }
            }
            foil_big_free(buf);
        }
    }
    fclose(f);
    return valid;
}
static int reader_char(unsigned u)
{
    if (u==0xfeff || u=='\r') return 0;
    if (u=='\t' || u==160) u=32;
    if (u<32 && u!='\n') return -20;
    if (novel->used>=TEXT_CHARS) return -17;
    novel->chars[novel->used++]=u<=65535?u:'?';
    return 0;
}
static int reader_decode(const uint8_t *s,unsigned n,bool legacy)
{
    if (n>=2 && (le16(s)==0xfeff || le16(s)==0xfffe)) {
        if (n&1) return -20;
        for(unsigned i=2;i<n;i+=2) {
            int rc=reader_char(le16(s)==0xfeff?le16(s+i):256u*s[i]+s[i+1]);
            if (rc) return rc;
        }
        return 0;
    }
    for(unsigned i=0;i<n;) {
        unsigned u=s[i++];
        if(u>=128) {
            if (legacy) {
                if (u<129 || u>254 || i==n || s[i]<65 || s[i]>254) return -20;
                u=le16(novel->font+144*FONT_COUNT+2*((u-129)*190+s[i++]-65));
                if(u==0xfffd)return -20;
            } else {
                int need=u>=0xc2 && u<0xe0?1:u>=0xe0 && u<0xf0?2:u>=0xf0 && u<=0xf4?3:0;
                if(!need || n-i<(unsigned)need)return -20;
                u&=127u>>(need+1);
                for(int k=0;k<need;k++){
                    if ((s[i]&192)!=128) return -20;
                    u=u*64+(s[i++]&63);
                }
                if ((need==2 && u<2048) || (need==3 && u<65536) || (u>=0xd800 && u<=0xdfff) || u>0x10ffff) return -20;
            }
        }
        int rc=reader_char(u);
        if(rc)return rc;
    }
    return 0;
}
static int reader_size(int mode) {return (int[]){22,26,30,34}[mode&3];}
static int reader_step(int mode) {return reader_size(mode)+(int[]){6,12,18,22}[(mode>>2)&3];}
static int reader_advance(unsigned c,int size){return c<128?(size*3+4)/5:size;}
static int layout_text(int mode)
{
    unsigned offsets[FILES+1]={0};
    int count=1,x=0,y=0,size=reader_size(mode),step=reader_step(mode);
    for (unsigned i=0;i<novel->used;i++) {
        unsigned c=novel->chars[i];
        int advance=reader_advance(c,size);
        if (c=='\n' || x+advance>944) {
            x=0;y+=step;
            if (y+size>540) {
                unsigned start=i+(c=='\n');
                if (start==novel->used) break;
                if(count>=FILES)return -17;
                offsets[count++]=start;y=0;
            }
            if(c=='\n')continue;
        }
        x+=advance;
    }
    offsets[count]=novel->used;
    memcpy(novel->page,offsets,sizeof offsets);
    novel->style=mode;
    for(int i=0;i<count;i++)snprintf(gallery.files[i],NAME,"%04d.txt",i+1);
    gallery.count=count;
    return count;
}
static int glyph_index(unsigned u)
{
    if (u>=32 && u<=126)return u-32;
    if (u>=0xac00 && u<=0xd7a3)return 95+u-0xac00;
    if (u>=0x2000 && u<0x2070)return 95+11172+u-0x2000;
    if (u>=0x3000 && u<0x3040)return 95+11172+112+u-0x3000;
    return '?'-32;
}
static bool reader_draw(int index,uint16_t *dst,int w,int h)
{
    if(!novel || index<0 || index>=gallery.count)return false;
    int mode=novel->style,size=reader_size(mode),step=reader_step(mode);
    const uint16_t paper[]={0xef5b,0xb595,0x632c,0x1904},night[]={0x1082,0x52aa,0x9492,0xded9};
    const uint16_t *colors=mode&16?night:paper;
    for(int i=0;i<w*h;i++)dst[i]=colors[0];
    int x=0,y=0;
    for(unsigned i=novel->page[index];i<novel->page[index+1];i++) {
        unsigned c=novel->chars[i];
        int advance=reader_advance(c,size);
        if (c=='\n' || x+advance>944) {
            x=0;y+=step;
            if(c=='\n')continue;
        }
        if(c!=' ' && y+size<=540) {
            const uint8_t *glyph=novel->font+144*glyph_index(c);
            for(int v=0;v<size;v++) {
                int line=(y+30+v)*h/600;
                for(int u=0;u<advance;u++) {
                    int bit=(v*24/size)*24+u*24/advance;
                    int alpha=(glyph[bit/4]>>(6-2*(bit%4)))&3;
                    if(!alpha)continue;
                    int col=(x+40+u)*w/1024;
                    dst[line*w+col]=colors[alpha];
                    if((mode&32) && col+1<w)dst[line*w+col+1]=colors[alpha];
                }
            }
        }
        x+=advance;
    }
    return true;
}

/* Read only local, self-contained XHTML spine entries. Never fetch an
 * external resource, resolve a document type or use a member as a path. */
static const char *reader_tag(const char *p,const char *name)
{
    size_t n=strlen(name);
    while ((p=strchr(p,'<'))) {
        p++;
        if (!strncmp(p,name,n) && p[n] && strchr(" \r\n\t>/",p[n])) return p+n;
    }
    return NULL;
}
static bool reader_attr(const char *p,const char *key,char *out,size_t cap)
{
    if (!p) return false;
    const char *end=strchr(p,'>');
    size_t n=strlen(key);
    while (end && (p=strstr(p,key)) && p<end) {
        bool boundary=strchr(" \r\n\t",p[-1])!=NULL;
        p+=n;
        if (!boundary) continue;
        p+=strspn(p," \t");
        if (*p!='=') continue;
        p++; p+=strspn(p," \t");
        if (*p!='\'' && *p!='"') return false;
        const char *s=p+1,*last=strchr(s,*p);
        if(!last || last>=end || last==s || (size_t)(last-s)>=cap)return false;
        memcpy(out,s,last-s);out[last-s]=0;return true;
    }
    return false;
}
static char *reader_member(FILE *f,zip_page_t *list,int n,const char *name,size_t *budget)
{
    for(int i=0;i<n;i++)if(!strcmp(list[i].name,name)) {
        member_t m=list[i].member;
        if(m.size>TEXT_MAX || m.size>*budget || !zip_read(f,m))return NULL;
        *budget-=m.size;
        char *text=(char*)packed_page;
        packed_page=NULL;
        text[m.size]=0;
        if (memchr(text,0,m.size) || strstr(text,"<!ENTITY")) {foil_big_free(text);return NULL;}
        return text;
    }
    return NULL;
}
static int append_html(char *buf)
{
    const char *tag=reader_tag(buf,"body");
    const char *s=tag?strchr(tag,'>'):NULL;
    if(!s)return -20;
    s++;
    char *dst=buf;
    int space=0;
    while (*s) {
        if (*s=='<') {
            if(!strncmp(s,"</body",6))break;
            const char *end=strchr(s,'>');
            if (!end)return -20;
            if(!strncmp(s,"<script",7) || !strncmp(s,"<style",6)){
                const char *close=strstr(end,s[2]=='c'?"</script>":"</style>");
                if(!close)return -20;
                end=strchr(close,'>');
            }
            if (!strncmp(s,"</p",3) || !strncmp(s,"<br",3) || !strncmp(s,"</h",3) ||
                !strncmp(s,"</div",5) || !strncmp(s,"</li",4)) {
                if(dst>buf && dst[-1]!='\n')*dst++='\n';
                space=0;
            }
            s=end+1;continue;
        }
        if(strchr(" \t\r\n",*s)){space=1;s++;continue;}
        if(space && dst>buf && dst[-1]!='\n')*dst++=' ';
        space=0;
        if(*s=='&'){
            static const char *const esc[]={"&lt;","&gt;","&amp;","&apos;","&quot;","&nbsp;"};
            int j=0;
            while(j<6 && strncmp(s,esc[j],strlen(esc[j])))j++;
            if(j<6){*dst++="<>&'\" "[j];s+=strlen(esc[j]);continue;}
        }
        *dst++=*s++;
    }
    if(dst==buf)return 0;
    if(dst[-1]!='\n')*dst++='\n';
    return reader_decode((uint8_t*)buf,(unsigned)(dst-buf),false);
}
static int epub_text(FILE *f,zip_page_t *list,int n)
{
    size_t budget=4u<<20;
    char *meta=reader_member(f,list,n,"META-INF/container.xml",&budget);
    if(!meta)return -20;
    char package[NAME];
    bool ok=reader_attr(reader_tag(meta,"rootfile"),"full-path",package,sizeof package);
    foil_big_free(meta);
    if(!ok)return -20;
    char *opf=reader_member(f,list,n,package,&budget);
    if(!opf)return -20;
    char *slash=strrchr(package,'/');
    if(slash)slash[1]=0;else package[0]=0;
    const char *ref=opf;
    int rc=0,count=0;
    while((ref=reader_tag(ref,"itemref"))){
        char key[NAME],id[NAME],href[NAME],name[NAME];
        if (++count>FILES || !reader_attr(ref,"idref",key,sizeof key)){rc=-20;break;}
        const char *item=opf;
        while((item=reader_tag(item,"item")))if(reader_attr(item,"id",id,sizeof id) && !strcmp(id,key))break;
        if(!item || !reader_attr(item,"href",href,sizeof href) ||
            snprintf(name,sizeof name,"%s%s",package,href)>=(int)sizeof name){rc=-20;break;}
        char *body=reader_member(f,list,n,name,&budget);
        if(!body){rc=-20;break;}
        rc=append_html(body);
        foil_big_free(body);
        if(rc || atomic_load(&gallery.cancel))break;
    }
    foil_big_free(opf);
    return rc;
}
static int reader_open(FILE *f,bool epub)
{
    novel=foil_big_alloc(sizeof *novel);
    if (!novel)return -2;
    memset(novel,0,sizeof *novel);
    if(!reader_font())return -21;
    novel->chars=foil_big_alloc(TEXT_CHARS*sizeof *novel->chars);
    if(!novel->chars)return -2;
    int rc=0;
    if(epub){
        zip_page_t *list=foil_big_alloc(FILES*sizeof *list);
        if(!list)return -2;
        int n=zip_index(f,list,false,true);
        rc=n<0?n:epub_text(f,list,n);
        foil_big_free(list);
    }else{
        uint8_t *buf=foil_big_alloc(TEXT_MAX+1);
        if(!buf)return -2;
        size_t n=0;
        if (f) {
            n=fread(buf,1,TEXT_MAX+1,f);
            if(ferror(f))rc=-20;
        } else {
            rc=dav_begin(remote,remote->volume);
            if(!rc) {
                while ((rc=dav_next(remote,TEXT_MAX))==1) {
                    memcpy(buf+n,remote->buf,remote->used);
                    n+=remote->used;
                }
                dav_end(remote);
                if(rc==DAV_LIMIT)rc=-17;
                if(!rc && !remote->lan && remote->status!=200)rc=DAV_NETWORK;
            }
        }
        if(!rc && n>TEXT_MAX)rc=-17;
        if(!rc){
            rc=reader_decode(buf,n,false);
            if(rc==-20){novel->used=0;rc=reader_decode(buf,n,true);}
        }
        foil_big_free(buf);
    }
    if(rc || !novel->used)return rc?rc:-20;
    return layout_text(1);
}
