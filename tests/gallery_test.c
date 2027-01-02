/* Run in an isolated directory with the fixtures from gallery_test.py. */
#include <assert.h>
#ifdef _WIN32
#include <winsock2.h>
#endif
#include "hub.h"
#include "gallery_scale.h"
#include <unistd.h>
#include "../core/photo.c"
#undef assert
#define assert(x) do { if (!(x)) { fprintf(stderr,"failed line %d: %s\n",__LINE__,#x); exit(1); } } while(0)
static int no_memory;
void *foil_big_alloc(size_t n) { return no_memory?NULL:malloc(n); }
void foil_big_free(void *p) { free(p); }
static atomic_bool mounted=true;
const char *port_data_dir(void) { return "."; }
static int64_t now=100000;
int64_t port_us(void) { return now; }
uint8_t *foil_read_file(const char *path,size_t max,size_t *size) {
    assert(!strcmp(path,"./photos/trips/x.jpg") || !strcmp(path,"./photos/trips/z.jpg"));
    FILE *f=fopen(path,"rb"); assert(f);
    fseek(f,0,SEEK_END); *size=(size_t)ftell(f); rewind(f);
    assert(*size>0 && *size<=max);
    uint8_t *data=malloc(*size);
    assert(fread(data,1,*size,f)==*size);
    fclose(f);
    return data;
}
static void standby_tick(void) {
    foil_photo_want(320,180);
    foil_photo_tick();
    for (int i=0;i<2000 && !atomic_load(&ready);i++) usleep(1000);
    assert(atomic_load(&ready));
    foil_photo_tick();
    assert(foil_photo_count()==2 && foil_photo(320,180));
}
void foil_net_use(void) {}
foil_wifi_state_t foil_wifi_state(void) { return FOIL_WIFI_UP; }
const char *port_card_dir(void) { return mounted?".":NULL; }
static void wait_for_page(void) {
    for (int i=0;i<5000 && !atomic_load(&gallery.finished);i++) usleep(1000);
    assert(atomic_load(&gallery.finished));
}
static const char listing[]=
    "<?xml version=\"1.0\"?><D:multistatus xmlns:D=\"DAV:\">"
    "<D:response><D:href>/photos/Book%201.cbz</D:href></D:response>"
    "<D:response><D:href>/photos/</D:href></D:response>"
    "<D:response><D:href>/photos/01%20a.jpg</D:href></D:response>"
    "<D:response><D:href>https://nas/photos/02.jpeg</D:href></D:response>"
    "<D:response><D:href>https://other/photos/03.jpg</D:href></D:response>"
    "<D:response><D:href>/photos/%2e%2e%2fother.jpg</D:href></D:response>"
    "<D:response><D:href>/photos/sub/file.jpg</D:href></D:response>"
    "<D:response><D:href>/photos/folder.jpg</D:href><D:propstat><D:prop><D:resourcetype>"
    "<D:collection/></D:resourcetype></D:prop></D:propstat></D:response>"
    "<D:response><D:href>01%20a.jpg</D:href></D:response></D:multistatus>";
static struct foil_fetch { FILE *file; size_t pos,left; bool partial; } request;
static atomic_int response=207;
static bool broken_album;
static int drop_range,drop_list;
static foil_fetch_t *begin(const char *method,const char *url,const char *headers,const char *auth,
                           const void *body,size_t len,bool stream) {
    assert(stream && !strcmp(auth,"Authorization: Basic test"));
    request=(struct foil_fetch){0};
    if (!strcmp(method,"PROPFIND")) {
        assert((!strcmp(url,"https://nas/photos/") || !strcmp(url,"https://nas/photos/folder.jpg/")) && strstr(headers,"Depth: 1") && len && body);
    } else {
        assert(!strcmp(method,"GET"));
        bool first=!strcmp(url,"https://nas/photos/01%20a.jpg");
        bool volume=!strcmp(url,"https://nas/photos/Book%201.cbz");
        assert(volume || first || !strcmp(url,"https://nas/photos/02.jpeg"));
        request.file=fopen(volume?"book.cbz":first?"photos/a.JPG":broken_album?"photos/d.jpg":"photos/b.jpeg","rb");
        assert(request.file);
        if (volume) {
            unsigned a,b;
            request.partial=true;
            fseek(request.file,0,SEEK_END);
            long end=ftell(request.file);
            if(sscanf(headers,"Range: bytes=-%u",&a)==1) {
                request.left=a;fseek(request.file,end>a?end-a:0,SEEK_SET);
            } else {
                assert(sscanf(headers,"Range: bytes=%u-%u",&a,&b)==2);
                request.left=b-a+1;fseek(request.file,a,SEEK_SET);
            }
        }
    }
    return &request;
}
static void look_mock(foil_fetch_t *f,foil_http_res_t *r,void *dest,size_t max) {
    assert(max>=512);
    if (response==0) return;
    if ((f->partial && drop_range) || (!f->file && drop_list)) {
        if(f->partial)drop_range--;else drop_list--;
        r->state=-1;return;
    }
    size_t n=0;
    if (f->partial) {n=fread(dest,1,f->left<512?f->left:512,f->file); f->left-=n;}
    else if (f->file) n=fread(dest,1,512,f->file);
    else if (response==207) {
        n=strlen(listing)-f->pos;
        if (n>7) n=7;
        memcpy(dest,listing+f->pos,n);
        f->pos+=n;
    }
    r->copied_len=(int)n;
    r->status=f->partial?206:f->file?200:response;
    r->state=n?FOIL_HTTP_MORE:FOIL_HTTP_DONE;
}
static void end_mock(foil_fetch_t *f) { if (f->file) fclose(f->file); }
static const foil_app_net_t mock={.start=begin,.look=look_mock,.end=end_mock};
static void test_dav(void) {
    const char *auth="Authorization: Basic test";
    assert(gallery_webdav(&mock,"http://nas/photos/",auth)==DAV_SETTINGS);
    drop_list=1;
    assert(gallery_webdav(&mock,"https://nas/photos",auth)==DAV_PENDING);
    wait_for_page();
    assert(gallery_listing()==4 && gallery_item(3)==1);
    assert(!gallery_load(0,0));
    wait_for_page();
    assert(gallery_status()==3);
    assert(!gallery_load(1,1));
    wait_for_page();
    int w,h;
    const uint16_t *px=gallery_tile(0,&w,&h);
    assert(px && w==1024 && h==600 && (px[100*w+512]>>11)>27 && (px[500*w+512]&31)>27);
    assert(book->page && !gallery_load(0,0));
    wait_for_page();
    assert(gallery_status()==3 && !book->page);
    assert(gallery_navigate(3)==DAV_PENDING);
    wait_for_page();
    assert(gallery_depth()==1 && !strcmp(remote->base,"https://nas/photos/folder.jpg/"));
    assert(gallery_navigate(-1)==DAV_PENDING);
    wait_for_page();
    assert(gallery_depth()==0 && gallery_listing()==4);
    assert(!drop_list);
    drop_range=2;
    assert(gallery_item(2)==3 && !strcmp(gallery_name(2),"Book 1.cbz"));
    assert(gallery_navigate(2)==DAV_PENDING); wait_for_page();
    assert(gallery_archive() && gallery_listing()==3 && gallery_progress()>0);
    assert(!drop_range);
    puts("PASS lost listing and two range failures recovered");
    char temp[512];
    strcpy(temp,book->sd);
    assert(!*temp);
    assert(!gallery_load(1,2)); wait_for_page();
    assert(gallery_status()==1 && gallery_bookmark(1)==0);
    assert(gallery_navigate(-1)==DAV_PENDING); wait_for_page();
    struct stat st;
    assert(stat(temp,&st) && !gallery_archive() && gallery_listing()==4);
    assert(gallery_read_percent(2)==66 && gallery_filter(3)==1 && gallery_item(0)==3);
    assert(gallery_filter(0)==4);
    assert(gallery_navigate(2)==DAV_PENDING); wait_for_page();
    assert(gallery_bookmark(-1)==1);
    assert(gallery_navigate(-1)==DAV_PENDING); wait_for_page();
    response=0;
    assert(gallery_navigate(2)==DAV_PENDING);
    usleep(20000);
    response=207;
    assert(gallery_navigate(-1)==DAV_PENDING);
    wait_for_page();
    assert(gallery_listing()==4 && stat(temp,&st));
    response=0;
    assert(gallery_sync(0)==DAV_PENDING);
    usleep(20000);
    assert(gallery_sync_poll(1)<0 && stat("./photos/NAS-001",&st));
    puts("PASS remote CBZ, compressed PNG, SD cleanup, resume and interrupted album");
    response=401;
    assert(gallery_webdav(&mock,"https://nas/photos/",auth)==DAV_PENDING);
    wait_for_page();
    assert(gallery_listing()==DAV_AUTH);
    response=0;
    assert(gallery_webdav(&mock,"https://nas/photos/",auth)==DAV_PENDING);
    usleep(30000);
    assert(gallery_scan()==9);
    puts("PASS WebDAV mock: streamed 207 and JPEG, filtering, HTTP refusal, auth error, cancel to SD");
}
int main(int argc,char **argv) {
    int w,h;
    uint16_t *test=calloc(1024*600,2), line[1024];
    assert(test);
    test[1]=test[1024]=test[1025]=65535;
    gallery_scale_row(line,test,0,3,0,0,2,false,false);
    assert(line[0]==0 && line[1]==0x7bef && line[2]==65535);
    test[599]=0xf800;
    gallery_scale_row(line,test,0,1024,2048,1799,3,true,false);
    assert(line[1023]==0xf800);
    free(test);
    puts("PASS RGB565 interpolation and rotated last pixel");
#ifdef _WIN32
    WSADATA data;
    assert(!WSAStartup(MAKEWORD(2,2),&data));
#endif
    if (argc==2 && !strcmp(argv[1],"--photo-stream")) {
#ifdef _WIN32
        _setmode(_fileno(stdin),O_BINARY);
#endif
        void *room=foil_big_alloc(ROOM);
        uint16_t *pixels=foil_big_alloc(1024*600*2);
        assert(room && pixels);
        unsigned n;
        while (fread(&n,sizeof n,1,stdin)==1) {
            assert(n>0 && n<=32u*1024*1024);
            packed_page=foil_big_alloc(n);
            assert(packed_page && fread(packed_page,1,n,stdin)==n);
            packed_left=n; packed_at=0;
            int view=view_decode(NULL,pixels,1024,600,room);
            int standby=n<=FILE_MOST && foil_photo_unpack(packed_page,n,1024,600,pixels);
            foil_big_free(packed_page); packed_page=NULL;
            printf("view=%d standby=%d\n",view,standby);
            fflush(stdout);
        }
        foil_big_free(room);
        foil_big_free(pixels);
        return 0;
    }
    if (argc==2 && !strcmp(argv[1],"--reader")) {
        assert(gallery_scan()==5);
        for(int i=0;i<5;i++){
            assert(gallery_navigate(i)==DAV_PENDING);
            wait_for_page();
            assert(gallery_listing()>1);
            assert(gallery_archive() && gallery_listing()>1 && gallery_text(-1,0)==1);
            assert(novel->chars[0]==0xac00);
            assert(!gallery_load(0,1));wait_for_page();
            assert(gallery_status()==1 && gallery_tile(0,&w,&h));
            int choice=gallery_text(63,1);
            assert(choice>0 && gallery_text(-1,0)==63 && !gallery_load(choice&65535,1));
            wait_for_page();
            const uint16_t *px=gallery_tile(0,&w,&h);
            assert(px && px[0]==0x1082);
            int ink=0;
            for(int j=0;j<w*h;j++)if(px[j]!=px[0])ink++;
            assert(ink>100);
            assert(gallery_navigate(-1)==5 && !novel);
        }
        gallery_close();
        puts("PASS native TXT and EPUB, size, spacing, night and weight");
        return 0;
    }
    if (argc==2 && !strcmp(argv[1],"--limit")) {
        assert(gallery_scan()==2);
        assert(gallery_navigate(0)==-17);
        assert(gallery_navigate(-1)==2);
        assert(gallery_navigate(1)==-16);
        gallery_close();
        puts("PASS 301 pages and 256 MiB + 1 blocked");
        return 0;
    }
    if(argc==2 && !strcmp(argv[1],"--many")){
        assert(gallery_scan()==900 && gallery.capacity==900);
        assert(!strcmp(gallery_name(899),"900.jpg"));
        gallery_close();
        FILE *extra=fopen("photos/901.jpg","wb");assert(extra);fclose(extra);
        assert(gallery_scan()==DAV_LIMIT);gallery_close();
        puts("PASS folder 900 natural sort, 901 limit");
        return 0;
    }
    if (argc==2 && !strcmp(argv[1],"--novels")) {
        assert(gallery_scan()==1 && gallery_navigate(0)==3);
        for(int i=0;i<3;i++) {
            assert(gallery_navigate(i)==5 && gallery_archive());
            assert(gallery_next_title()==(i<2?1:-1));
            for(int m=4;m<=6;m++){assert(!gallery_load(0,m));wait_for_page();assert(gallery_status()==1 && gallery_tile(0,&w,&h));}
            for (int page=0;page<5;page++) {
                assert(!gallery_load(page,1));wait_for_page();
                assert(gallery_status()==1 && gallery_tile(0,&w,&h) && w==1024 && h==600);
            }
            assert(gallery_navigate(-1)==3);
            assert(gallery_next_title()==(i<2?i+1:-1));
        }
        gallery_close();
        puts("PASS all 15 novel pages CBZ, ZIP, CFZ");
        return 0;
    }
    if (argc==2 && !strcmp(argv[1],"--covers")) {
        assert(gallery_scan()==1);
        assert(gallery_navigate(0)==38 && gallery_filter(2)==38);
        for (int i=0;i<38;i++) {
            int n=i<30?55:56;
            assert(gallery_navigate(i)==n && gallery_archive());
            assert(!gallery_load(n-1,2)); wait_for_page();
            assert(gallery_status()==1 && gallery_tile(0,&w,&h));
            assert(gallery_navigate(-1)==38);
        }
        gallery_close();
        puts("PASS 38 CBZ covers, last page each");
        return 0;
    }
    if (argc==2 && !strcmp(argv[1],"--volumes")) {
        assert(gallery_scan()==7 && gallery_filter(2)==7);
        for (int i=0;i<7;i++) {
            int n=i==6?298:300;
            assert(gallery_navigate(i)==n && gallery_archive());
            assert(!gallery_load(n-1,2)); wait_for_page();
            assert(gallery_status()==1 && gallery_tile(0,&w,&h));
            assert(gallery_navigate(-1)==7);
        }
        gallery_close();
        puts("PASS native P4 decoder: 7 generated CBZ volumes, last page each");
        return 0;
    }
    if(argc==3 && !strcmp(argv[1],"--remote-text")){
        for(int i=0;i<2;i++){
            assert(gallery_webdav(&mock,argv[2],"demo:example")==DAV_PENDING);
            wait_for_page();
            int idx=-1;
            for(int j=0;j<gallery_listing();j++)if(strstr(gallery_name(j),i?".txt":".epub"))idx=j;
            assert(idx>=0 && gallery_navigate(idx)==DAV_PENDING);
            wait_for_page();
            assert(gallery_listing()>1 && novel && novel->chars[0]==0xac00);
            assert(!gallery_load(1,1));wait_for_page();assert(gallery_tile(0,&w,&h));
            gallery_close();
        }
        puts("PASS read-only FTP native TXT and EPUB");
        return 0;
    }
    if (argc==3 && !strcmp(argv[1],"--local-ftp")) {
        assert(!strncmp(argv[2],"ftp://127.0.0.1:",16));
        assert(gallery_webdav(&mock,argv[2],"demo:example")==DAV_PENDING);
        wait_for_page();
        assert(gallery_listing()==3 && gallery_item(1)==3 && gallery_item(2)==1);
        assert(!gallery_load(0,0)); wait_for_page();
        assert(gallery_tile(0,&w,&h));
        assert(gallery_navigate(1)==DAV_PENDING); wait_for_page();
        assert(gallery_archive() && gallery_listing()==1);
        assert(!gallery_load(0,2)); wait_for_page();
        assert(gallery_status()==1 && gallery_tile(0,&w,&h));
        gallery_close();
        puts("PASS pyftpdlib native viewer: login, JPEG, directory, CBZ and decode");
        return 0;
    }
    if (argc==2) {
        assert(gallery_lan_check("ftp://nas/a/../b")<0);
        assert(gallery_lan_check("ftp://user@nas/photos")<0);
        assert(gallery_webdav(&mock,argv[1],"demo:example")==DAV_PENDING);
        wait_for_page();
        assert(gallery_listing()==2 && !strcmp(gallery_name(1),"b.jpeg"));
        puts("PASS legacy FTP 502 -> second PASV -> NLST");
        assert(gallery_webdav(&mock,argv[1],"demo:example")==DAV_PENDING);
        wait_for_page();
        assert(gallery_listing()==4 && gallery_item(2)==3 && gallery_item(3)==1);
        assert(gallery_frame(5)==1);
        size_t bytes=0;uint8_t *pic=frame_read(0,&bytes);assert(pic && bytes>100);foil_big_free(pic);
        assert(gallery_scan()==9 && gallery_navigate(8)>0);
        assert(gallery_frame(5)==2 && total_frames==4);
        gallery_close();
        unsigned mask=0;
        album_random=true;
        frame_shuffle();
        for(int m=0;m<total_frames;m++){
            int k=frame_order[m];
            mask|=1u<<k;
            pic=frame_read(k,&bytes);
            assert(pic && bytes>100);foil_big_free(pic);
        }
        assert(mask==15 && gallery_frame(-1)==1 && !folders);
        assert(gallery_webdav(&mock,argv[1],"demo:example")==DAV_PENDING);
        wait_for_page();
        puts("PASS mixed FTP and SD frames after closing the viewer, random order, clear");
        assert(!gallery_load(0,0));
        wait_for_page();
        assert(gallery_status()==3);
        assert(gallery_tile(0,&w,&h) && w==224 && h==126);
        assert(gallery_navigate(2)==DAV_PENDING); wait_for_page();
        assert(gallery_listing()==3 && gallery_archive());
        assert(!gallery_load(0,2)); wait_for_page();
        assert(gallery_status()==1);
        puts("PASS FTP loopback: remote CBZ; USER, PASS, PASV, MLSD, RETR, 2 JPEGs");
    }
#ifdef GALLERY_SMB_MOCK
    const char *share="smb://test/Pictures/photos";
    assert(gallery_webdav(&mock,share,"demo:bad")==DAV_PENDING);
    wait_for_page();
    assert(gallery_listing()==-7);
    assert(gallery_webdav(&mock,share,"demo:example")==DAV_PENDING);
    wait_for_page();
    assert(gallery_listing()==3 && gallery_item(1)==3 && gallery_item(2)==1);
    assert(!gallery_load(0,0));
    wait_for_page();
    assert(gallery_status()==1 && gallery_tile(0,&w,&h));
    assert(gallery_navigate(1)==DAV_PENDING); wait_for_page();
    assert(gallery_archive() && gallery_listing()==3 && !book->sd[0]);
    assert(gallery_progress()<=65);
    assert(!gallery_load(1,2)); wait_for_page();
    assert(gallery_status()==1);
    gallery_close();
    mounted=false;
    assert(gallery_webdav(&mock,share,"demo:example")==DAV_PENDING);
    wait_for_page();
    assert(gallery_navigate(1)==DAV_PENDING);
    wait_for_page();
    assert(gallery_archive() && !book->sd[0] && !book->state_dir[0]);
    assert(!gallery_load(2,1)); wait_for_page();
    assert(gallery_status()==1 && gallery_tile(0,&w,&h));
    gallery_close();
    mounted=true;
    puts("PASS SMB mock no card, direct ZIP index and final page");
    puts("PASS SMB mock: CBZ page; signing requested, login rejection, read-only JPEG, folder");
#endif
    test_dav();
    assert(gallery_scan()==9);
    assert(gallery_load(-1,0)<0 && gallery_load(8,1)<0);
    assert(!gallery_load(0,0));
    wait_for_page();
    assert(gallery_status()==(511 | (28<<12)));
    assert(!raster_used);
    for (int i=5;i<=7;i++) {
        const uint16_t *r=gallery_tile(i,&w,&h);
        assert(r && (r[63*w+20]>>11)>27 && (r[63*w+190]&31)>27);
    }
    puts("PASS PNG, BMP, GIF, oversized PNG rejection and memory return");
    const uint16_t *p=gallery_tile(0,&w,&h);
    assert(p && w==224 && h==126 && (p[63*w+20]>>11)>27 && (p[63*w+190]&31)>27);
    assert(!gallery_tile(3,&w,&h));
    assert(!gallery_load(1,1));
    wait_for_page();
    p=gallery_tile(0,&w,&h);
    assert(p && w==1024 && h==600 && !p[300*w+10]);
    assert((p[100*w+512]>>11)>27 && (p[500*w+512]&31)>27);
    assert(gallery_item(8)==1 && !strcmp(gallery_name(8),"trips"));
    assert(gallery_mark(8,true)==1 && gallery_starred(8));
    assert(gallery_scan()==9 && gallery_filter(1)==1 && gallery_item(0)==1);
    assert(gallery_starred(0) && !strcmp(gallery_name(0),"trips"));
    assert(gallery_mark(0,true)==1 && !gallery_starred(0) && gallery_filter(1)==0);
    assert(gallery_filter(2)==1 && gallery_filter(0)==9);
    assert(gallery_navigate(8)==2 && gallery_depth()==1);
    assert(!gallery_load(0,0));
    wait_for_page();
    assert(thumb_cache("./photos/trips/x.jpg",gallery.pixels,false));
    char cache[240];
    snprintf(cache,sizeof cache,"./imageviewer/thumb%02u.bin",(unsigned)(tag("./photos/trips/x.jpg")%CACHE_SLOTS));
    FILE *f=fopen(cache,"wb"); assert(f); fclose(f);
    assert(!thumb_cache("./photos/trips/x.jpg",gallery.pixels,false));
    assert(!gallery_load(0,0)); wait_for_page();
    assert(thumb_cache("./photos/trips/x.jpg",gallery.pixels,false));
    assert(!gallery_load(1,1)); wait_for_page();
    assert(gallery_mark(1,false)==0 && gallery_mark(1,true)==2);
    char standby[512];
    assert(gallery_standby(0)==1 && album_path(standby,sizeof standby));
    assert(!strcmp(standby,"./photos/trips"));
    standby_tick();
    assert(photo.at==1 && !strcmp(photo.name[0],"x.jpg"));
    now+=24000000;
    foil_photo_want(320,180); foil_photo_tick();
    assert(!atomic_load(&busy) && photo.at==1);
    now+=1000000;
    standby_tick();
    assert(photo.at==2 && !strcmp(photo.name[1],"z.jpg"));
    assert(photo.reveal_rows==1 && photo.next && atomic_load(&busy));
    now+=300000;
    foil_photo_tick();
    assert(photo.reveal_rows==90 && !memcmp(photo.shown,photo.next,320*90*2));
    uint16_t *incoming=photo.next;
    now+=300000;
    foil_photo_tick();
    assert(photo.shown==incoming && !photo.reveal_rows && !photo.next && !atomic_load(&busy));
    for (int mode=1;mode<=3;mode++) {
        assert(gallery_standby(mode*8+1)==1 && gallery_album_options()==mode*8+1);
        standby_tick();
        assert(album_effect==mode && album_seconds==5);
        memset(photo.shown,0,320*180*2);
        now+=5000000;
        standby_tick();
        if (mode==3) { assert(!photo.next && !photo.reveal_rows); continue; }
        now+=300000;
        foil_photo_tick();
        int start=mode==1?90:45;
        assert(photo.reveal_rows==90 && !memcmp(photo.shown+start*320,photo.next+start*320,320*90*2));
        assert(!photo.shown[0] && (mode==1 || !photo.shown[320*180-1]));
        now+=300000;
        foil_photo_tick();
        assert(!atomic_load(&busy) && !photo.next);
    }
    assert(gallery_clear_cache()>=0);
    assert(gallery_clear_cache()==0);
    puts("PASS bounded SD thumbnail cache cleanup");
    assert(gallery_standby(80)<0);
    for(int i=7;i<=9;i++){
        assert(gallery_frame(8*i+1)==1 && gallery_frame(0)==-5);
        standby_tick();now+=5000000;standby_tick();
        now+=300000;foil_photo_tick();assert(photo.reveal_rows==8);
        now+=300000;foil_photo_tick();assert(!atomic_load(&busy));
        assert(gallery_frame(-1)==1 && !folders);
    }
    puts("PASS fade, dissolve, zoom movement and release");
    for(int i=4;i<=6;i++) {
        assert(gallery_clock_set(i*8+5)==1 && gallery_album_options()==i*8+5);
        standby_tick();
        assert(album_effect==i && album_random && album_seconds==5);
        int prev=-1;
        for(int j=0;j<3;j++) {
            now+=5000000;
            standby_tick();
            assert(photo.transition!=3 && (i!=6 || photo.transition!=prev));
            prev=photo.transition;
            now+=300000;
            foil_photo_tick();
            assert(photo.reveal_rows==(photo.transition>=4?160:90));
            now+=300000;
            foil_photo_tick();
            assert(!atomic_load(&busy));
        }
    }
    puts("PASS clock panel settings, random effects, left and right");
    puts("PASS four transitions, interval and saved options");
    now+=4000000;
    foil_photo_tick();
    assert(!foil_photo(320,180));
    puts("PASS standby worker: only selected JPEGs, 25s change and release");
    assert(natural("p2.jpg","p10.jpg")<0 && natural("10.jpg","1.jpg")>0);
    assert(!gallery_load(1,2)); wait_for_page();
    assert(!gallery_bookmark(1));
    assert(gallery_scan()==9 && gallery_resume()==8);
    assert(gallery_read_percent(8)==100 && gallery_read_percent(0)<0);
    assert(gallery_bookmark(-1)==0);
    assert(!gallery_load(1,2)); wait_for_page();
    assert(gallery_scroll(5000)>1000);
    p=gallery_tile(0,&w,&h);
    assert(p && w==1024 && h==600 && (p[520*w+512]&31)>27);
    assert(!gallery_scroll(-5000));
    p=gallery_tile(0,&w,&h);
    assert((p[20*w+512]>>11)>27);
    puts("PASS standby folder, natural sort, portrait width fit and scroll");
    assert(gallery_navigate(8)==2 && gallery_resume()==1 && gallery_item(1)==2);
    assert(gallery_bookmark(-1)==1);
    assert(gallery_filter(1)==1 && !strcmp(gallery_name(0),"z.jpg"));
    assert(gallery_mark(0,true)==0 && gallery_filter(1)==0);
    assert(gallery_navigate(-1)==9 && !gallery_depth());
    puts("PASS cache repair, nested resume, favorites, parent folder");
    for(int i=0;i<20;i++) assert(!gallery_load(i%2,i%2));
    gallery_close();
    response=207;
    assert(gallery_webdav(&mock,"https://nas/photos/","Authorization: Basic test")==DAV_PENDING);
    wait_for_page();
    assert(gallery_sync(6)==DAV_PENDING); wait_for_page();
    assert(gallery_sync_poll(0)==2 && album_path(standby,sizeof standby));
    assert(!strcmp(standby,"./photos/NAS-001") && album_random && album_seconds==10);
    broken_album=true;
    assert(gallery_sync(1)==DAV_PENDING); wait_for_page();
    assert(gallery_sync_poll(0)==NO_JPEG);
    assert(album_path(standby,sizeof standby) && !strcmp(standby,"./photos/NAS-001"));
    struct stat partial;
    assert(stat("./photos/NAS-002",&partial));
    broken_album=false;
    puts("PASS interrupted book and corrupt second JPEG leave no partial album");
    gallery_close();
    assert(!rename("photos/NAS-001","NAS-001"));
    puts("PASS offline NAS JPEG album, order and SD persistence");
    assert(!rename("book.cbz","photos/book.cbz"));
    assert(gallery_scan()==10 && gallery_item(8)==1);
    assert(gallery_filter(2)==2 && gallery_mark(0,true)==1 && gallery_mark(1,true)==1);
    assert(!gallery_load(0,0)); wait_for_page();
    assert(gallery_tile(0,&w,&h) && w==116 && h==166 && gallery_tile(1,&w,&h));
    assert(!gallery_tile(2,&w,&h));
    assert(!gallery_load(1,0)); wait_for_page();
    assert(gallery_tile(0,&w,&h) && !gallery_tile(1,&w,&h));
    puts("PASS portrait covers and partial shelf");
    assert(gallery_filter(1)==2 && !strcmp(gallery_name(0),"book.cbz") && gallery_mark(0,true)==1);
    assert(gallery_filter(1)==1 && gallery_starred(0) && gallery_mark(0,true)==1);
    assert(gallery_filter(0)==10);
    puts("PASS folder pins, SD persistence, removal and shelf filter");
    assert(!gallery_load(0,0)); wait_for_page();
    assert(gallery_tile(8,&w,&h) && gallery_tile(9,&w,&h));
    assert(gallery_navigate(8)==3 && gallery_archive());
    assert(!strcmp(gallery_name(0),"story/1.jpg") && !strcmp(gallery_name(1),"story/2.png"));
    assert(gallery_standby(0)<0);
    assert(!gallery_load(0,0)); wait_for_page();
    assert(gallery_status()==7 && gallery_tile(1,&w,&h));
    assert(!gallery_load(0,2)); wait_for_page();
    uint16_t *old=gallery.pixels;
    int height=gallery.content;
    no_memory=1;
    assert(!gallery_prefetch(1) && gallery.pixels==old && gallery_status()==1);
    no_memory=0;
    assert(!gallery_prefetch(2) && gallery_prefetch(1));
    uint16_t *next=ahead.pixels;
    wait_for_page();
    assert(gallery.content==height && gallery.pixels==old && gallery.first==0);
    assert(!gallery_load(1,2) && !gallery_status() && gallery_poll()==1);
    assert(gallery.pixels==next && !ahead.pixels && gallery.first==1 && !gallery.scroll);
    assert(gallery_prefetch(0) && !gallery_load(0,2));
    wait_for_page();
    assert(gallery_poll()==1);
    assert(gallery.first==0 && gallery_status()==1 && gallery_prefetch(1));
    wait_for_page();
    assert(!gallery_bookmark(0) && gallery_bookmark(-1)==0);
    ahead.ok=false; /* simulate a failed speculative decode */
    assert(!gallery_load(1,2) && gallery_poll()==0);
    wait_for_page();
    assert(gallery_poll()==1 && gallery.first==1 && !ahead.pixels && gallery_bookmark(-1)==0);
    assert(gallery_prefetch(2));
    puts("PASS prefetch reuse, reverse, bookmark, allocation/decode fallback, mode cancellation");
    assert(!gallery_load(2,3)); wait_for_page();
    assert(!ahead.pixels && gallery_tile(0,&w,&h) && w==600 && h==1024);
    assert(gallery_bookmark(2)==0);
    assert(gallery_navigate(-1)==10 && !gallery_archive());
    assert(gallery_scan()==10 && gallery_filter(3)==2);
    assert(!strcmp(gallery_name(0),"book.cbz") && !strcmp(gallery_name(1),"trips"));
    assert(gallery_read_percent(0)==100 && gallery_filter(0)==10);
    puts("PASS reading order, percentage, persistence and NAS archive");
    assert(gallery_navigate(8)==3 && gallery_bookmark(-1)==2);
    assert(gallery_navigate(-1)==10 && gallery_standby(5)==1);
    assert(album_path(standby,sizeof standby) && album_random && album_seconds==5);
    assert(!rename("photos/book.cbz","photos/book.zip"));
    assert(gallery_scan()==10 && gallery_navigate(8)==3);
    assert(gallery_navigate(-1)==10);
    f=fopen("photos/book.zip","wb"); assert(f); fclose(f);
    assert(gallery_navigate(8)==-13 && gallery_navigate(-1)==10);
    puts("PASS folder and archive covers, CBZ/ZIP stored+deflate, rotated page, bookmark, corrupt ZIP, shuffle");
    mounted=false;
    assert(gallery_scan()==-1);
    gallery_close();
    puts("PASS JPEG, EXIF, letterbox, corrupt/progressive files, cancellation, SD removal");
}
