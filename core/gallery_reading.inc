/* Relative SD paths only. A missing selection preserves the stock Photos root. */
static atomic_bool album_changed;
static int folders;
static atomic_int frame_mode;
static int natural(const char *a,const char *b)
{
    while (*a && *b) {
        if (*a>='0' && *a<='9' && *b>='0' && *b<='9') {
            while (*a=='0') a++;
            while (*b=='0') b++;
            size_t m=strspn(a,"0123456789"),n=strspn(b,"0123456789");
            if (m!=n) return m<n?-1:1;
            int r=memcmp(a,b,m);
            if (r) return r;
            a+=m; b+=n;
        } else {
            int r=strncasecmp(a,b,1);
            if (r) return r;
            a++; b++;
        }
    }
    return (unsigned char)*a-(unsigned char)*b;
}
typedef struct { char sub[512]; uint64_t check; } selection_t;
static int album_seconds=25;
static bool album_random;
static int album_effect;
static bool read_selection(char *out,size_t cap,int *mode)
{
    const char *root=port_card_dir();
    *mode=0;
    if (!root) return false;
    char path[240];
    snprintf(path,sizeof path,"%s/imageviewer/standby.bin",root);
    FILE *f=fopen(path,"rb");
    if (!f) {
        snprintf(path,sizeof path,"%s/imageviewer/standby.bak",root);
        f=fopen(path,"rb");
        if (!f) return false;
    }
    selection_t v;
    bool ok=fread(&v,1,sizeof v,f)==sizeof v && !v.sub[511] && tag(v.sub)==v.check;
    int options=fgetc(f);
    fclose(f);
    if (!ok || strpbrk(v.sub,"\\:\r\n")) return false;
    for (char *s=v.sub;*s;) {
        if (*s!='/' || !s[1] || s[1]=='.' || s[1]=='/') return false;
        s+=1+strcspn(s+1,"/");
    }
    if (options>=0 && options<80) *mode=options;
    return snprintf(out,cap,"%s/photos%s",root,v.sub)<(int)cap;
}
int gallery_album_options(void)
{
    if(folders)return frame_mode;
    int mode;
    char path[640];
    return read_selection(path,sizeof path,&mode)?mode:0;
}
static bool album_path(char *out,size_t cap)
{
    int mode;
    bool ok=read_selection(out,cap,&mode);
    album_seconds=(int[]){25,5,10,60}[mode&3];
    album_random=(mode&4)!=0;
    album_effect=mode>>3;
    return ok;
}
static int save_standby(const char *dir,const char *sub,int options)
{
    selection_t v={0};
    if (strlen(sub)>=sizeof v.sub) return -1;
    strcpy(v.sub,sub);
    v.check=tag(v.sub);
    char path[240],stage[240],backup[240];
    snprintf(path,sizeof path,"%s/standby.bin",dir);
    snprintf(stage,sizeof stage,"%s/standby.new",dir);
    snprintf(backup,sizeof backup,"%s/standby.bak",dir);
    FILE *f=fopen(stage,"wb");
    if (!f) return -1;
    bool ok=fwrite(&v,1,sizeof v,f)==sizeof v && fputc(options,f)!=EOF;
    if (fclose(f) || !ok) { remove(stage); return -1; }
    struct stat st;
    bool prior=stat(path,&st)==0;
    if (prior) {
        remove(backup);
        if (rename(path,backup)) { remove(stage); return -1; }
    }
    if (rename(stage,path)) {
        if (prior) rename(backup,path);
        remove(stage);
        return -1;
    }
    if (prior) remove(backup);
    atomic_store(&album_changed,true);
    return 1;
}
static int select_standby(const char *sub,int options)
{
    return save_standby(book->state_dir,sub,options);
}
/* Clock settings run without a foreground viewer and never own its book. */
int gallery_clock_set(int options)
{
    if(folders && options>=0 && options<80){frame_mode=options;atomic_store(&album_changed,true);return 1;}
    const char *root=port_card_dir();
    if (!root || options<0 || options>=80) return -1;
    char path[640],dir[240];
    int ignored;
    snprintf(dir,sizeof dir,"%s/imageviewer",root);
    if (album_mkdir(dir) && errno!=EEXIST) return -1;
    const char *sub=read_selection(path,sizeof path,&ignored)?path+strlen(root)+strlen("/photos"):"";
    return save_standby(dir,sub,options);
}
int gallery_standby(int options)
{
    const char *root=port_card_dir();
    if (options<0 || options>79 || gallery_archive() || !book || remote || !root || !book->state_dir[0]) return -1;
    int jpeg=0;
    for (int i=0;i<gallery.count;i++)
        if (gallery.files[i][0]!='/' && is_jpeg(strrchr(gallery.files[i],'.'))) jpeg++;
    if (!jpeg) return -2;
    if (jpeg>FILES)return -4;
    return select_standby(book->sd+strlen(root)+strlen("/photos"),options);
}
/* Only a page identifier is stored. Resolve it against the current listing. */
int gallery_bookmark(int index)
{
    if (!book || !listed(0) || gallery_item(0)==1) return -1;
    char path[240];
    snprintf(path,sizeof path,"%s/%016llx.page",book->state_dir,(unsigned long long)tag(current_dir()));
    if (index<0) {
        FILE *f=book->state_dir[0] && port_card_dir()?fopen(path,"rb"):NULL;
        if (!f) return 0;
        uint64_t id=0;
        int ok=fread(&id,1,sizeof id,f)==sizeof id;
        fclose(f);
        for (int i=0;ok && i<book->visible && visible_file(i)[0]!='/';i++)
            if (file_tag(visible_file(i))==id) return i;
        return 0;
    }
    if (!book->state_dir[0] || !port_card_dir() || !listed(index) || !gallery.full ||
        gallery.first!=index || gallery_status()!=1) return -1;
    uint64_t id=file_tag(visible_file(index));
    FILE *f=fopen(path,"wb");
    if (!f) return -1;
    bool ok=fwrite(&id,1,sizeof id,f)==sizeof id;
    return fclose(f) || !ok || !record_reading(index+1)?-1:0;
}
