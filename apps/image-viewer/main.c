#include "foil.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
FOIL_IN(dav_login) int dav_login(const char *url,const char *user);

FOIL_IN(gallery) int gallery(int op,int index,int x,int y);
FOIL_IN(gallery_name) int gallery_name(int index,char *dest,uint32_t size);
enum { ITEM=9, NAV, FILTER, STAR, REMEMBER, RESUME, DEPTH, STANDBY, BOOKMARK, READER, SCROLL, ARCHIVE, ROTATE, SYNC, SYNC_POLL, PROGRESS, PREFETCH, STARRED, FORGET, READ_PERCENT, PROFILE, ALBUM_OPTIONS };
static int downloading,copying,progress,offer=-1,notification;
static int packed,album_menu,options,continuous,edge,tail;
static int comic,rtl,whole,pages,feedback;
static int text_mode=-1, next_title, advance_book, layout_failed;
static int stride(void) {return whole==3?2:1;}
static int direction=1, seeking, target;
static int depth,fav,restoring,remembered,notice;
enum { SCAN, GRID, PHOTO, STATUS, TILE, DAV_SCAN, DAV_POLL, PAGE=12 };
#define BG RGB(16,16,20)
#define CARD RGB(36,36,44)
#define GOLD RGB(255,193,60)
#define INK RGB(248,248,250)
#define SUB RGB(172,174,192)
static int font,count,at,full,show,dirty,state,error,last,finger,sx,sy,ex,ey;
static foil_slot_t slot;
static int nas,saved_url,forgetting,reopen;
static int protocol,choice,confirm,zoom=1,panx,pany,slide;
static unsigned since;
static const char *const proto[]={"WebDAV","SMB","FTP"};
static const char *const keys_url[]={"dav_url","smb_folder","ftp_folder","dav_url2","smb_folder2","ftp_folder2","dav_url3","smb_folder3","ftp_folder3"};
static const char *const prefix[]={"https://","smb://","ftp://"};
static int setup,field,shift,symbols,masked,bad;
static char address[512],user[129];
static const char *keys(void)
{
    if (symbols) return "!@#$%^&*()_+[]{}<>|~\x60'\"\\;:,.?/-= ";
    return shift?"1234567890-.QWERTYUIOP:/ASDFGHJKL_@%ZXCVBNM+=&!?":
                 "1234567890-.qwertyuiop:/asdfghjkl_@%zxcvbnm+=&!?";
}

static void browse(int op,int index);
static int folder(int i) { int k=gallery(ITEM,i,0,0); return k==1 || k==3; }
static void load(int pos,int open)
{
    if (pos<0 || pos>=count) return;
    if (open && folder(pos)) {
        reopen=fav==3 && gallery(ITEM,pos,0,0)==1;
        if (!full && gallery(ITEM,pos,0,0)==3) {offer=pos;dirty=1;}
        else if (!full) browse(NAV,pos);
        return;
    }
    seeking=0;
    notice=remembered=feedback=edge=tail=0;
    int reload=full!=open || open || pos/PAGE!=at/PAGE || error;
    if (!full) direction=1;
    else if (comic && open && pos!=at) direction=pos>at?1:-1;
    at=pos; full=open; dirty=1; show=0;
    zoom=1; panx=pany=0;
    if (!open) slide=comic=whole=0;
    since=foil_ms();
    if (reload) {
        state=0;
        if(full && comic && whole>=3) error=gallery(33,at,whole==4?6:4+rtl,0);
        else error=gallery(full?(comic && whole==2?ROTATE:comic && !whole?READER:PHOTO):GRID,full?at:at/PAGE*PAGE,0,0);
    }
}
static void read_book(void)
{
    int i=gallery(BOOKMARK,-1,0,0);
    if (i<0) return;
    text_mode=packed?gallery(32,-1,0,0):-1;
    next_title=packed && gallery(34,0,0,0)>0;
    layout_failed=0;
    pages=count;
    while (pages>0 && folder(pages-1)) pages--;
    if (i<pages) { comic=1; whole=packed?1:0; load(i,1); show=1; }
}
static void scroll_page(int dy)
{
    if (!dy || whole || state!=1) return;
    int before=gallery(SCROLL,0,0,0);
    int after=gallery(SCROLL,dy,0,0);
    dirty=1;
    if (!continuous || after!=before) { edge=0; return; }
    edge+=dy;
    if (edge>=48 && at+1<pages) load(at+1,1);
    else if (edge<=-48 && at>0) { load(at-1,1); tail=1; }
}
static void browse(int op,int index)
{
    if (op!=DAV_POLL) {
        if (op!=NAV || index<0) reopen=0;
        downloading=0;
        progress=0;
        restoring=op==SCAN || op==DAV_SCAN;
        fav=op==FILTER?index:0;
    }
    count=gallery(op,index,0,0);
    full=at=state=slide=comic=whole=feedback=0;
    zoom=1;
    dirty=error=1;
    int pos=0;
    while (restoring && count>0) {
        int i=gallery(RESUME,0,0,0);
        if (i<0 || i>=count) break;
        if (!folder(i) || gallery(ITEM,i,0,0)==3) { pos=i; break; }
        count=gallery(NAV,i,0,0);
    }
    depth=count==-3?0:gallery(DEPTH,0,0,0);
    packed=count>0 && gallery(ARCHIVE,0,0,0)==1;
    if (count!=-4) downloading=0;
    if (advance_book && count!=-4) {
        advance_book=0;
        int next=count>0?gallery(34,0,0,0):-1;
        if(next>=0 && next<count){browse(NAV,next);return;}
    }
    if (count!=-4 && (packed || reopen) && ((op==NAV && index>=0) || op==DAV_POLL) && count>0) {
        read_book();
        if (!full) load(pos,0);
    }
    else if (count>0) load(pos,0);
    if (count!=-4) reopen=0;
}
static void refresh(void) { browse(nas?DAV_SCAN:SCAN,protocol); }
static void back(void)
{
    if (full && !fav) load(at,0);
    else if (fav) browse(FILTER,full);
    else if (depth) browse(NAV,-1);
}
static void move(int delta)
{
    if (count<=0) return;
    if (comic && rtl) delta=-delta;
    int next=at+delta*(comic?stride():1);
    if (comic && next>=pages && next_title) {
        advance_book=1;
        browse(NAV,-1);
        return;
    }
    if(comic && next<0 && at>0)next=0;
    if (comic && (next<0 || next>=pages)) { show=dirty=1; return; }
    load(next<0?0:next>=count?count-1:next,full);
}
static void settings(int mode)
{
    choice=mode;
    saved_url=foil_config_get(keys_url[mode],address,sizeof address)>0;
    forgetting=0;
    if (!saved_url) strcpy(address,prefix[mode%3]);
    user[0]=0;
    gallery(7,0,0,0);
    setup=dirty=1;
    field=shift=symbols=bad=masked=confirm=0;
}
static void type_key(int x,int y)
{
    dirty=1;
    bad=0;
    if (y<70 && x>=92 && x<572) { settings(choice/3*3+(x-92)/160); return; }
    if (y>=536 && x>=242 && x<782 && !confirm && !forgetting && !bad) {
        settings(choice%3+3*((x-242)/180));
        return;
    }
    if (saved_url && y<70 && x>=795) {
        confirm=0;
        if (!forgetting) { forgetting=1; return; }
        forgetting=0;
        if (gallery(FORGET,choice,0,0)<0) { bad=-1; return; }
        user[0]=0;
        setup=masked=nas=0;
        gallery(7,0,0,0);
        refresh();
        return;
    }
    forgetting=0;
    if (y<536 || x<=794) confirm=0;
    if (y>=74 && y<230) { field=(y-74)/52; return; }
    char *text=field?user:address;
    size_t n=strlen(text);
    if (y>=236 && y<468 && x>=32 && x<992) {
        int index=(y-236)/58*12+(x-32)/80;
        if (index>=(int)strlen(keys())) return;
        char ch=keys()[index];
        if (field==2) masked=gallery(7,ch,0,0);
        else if (n+1<(field?sizeof user:sizeof address)) { text[n]=ch; text[n+1]=0; }
    } else if (y>=470 && y<524) {
        if (x<222) shift=!shift;
        else if (x<416) symbols=!symbols;
        else if (x<608) field=(field+1)%3;
        else if (field==2) masked=gallery(7,x<800?-1:0,0,0);
        else if (n) text[x<800?n-1:0]=0;
    } else if (y>=536) {
        if (x<230) { setup=0; gallery(7,0,0,0); }
        else if (x>794) {
            if (strncmp(address,prefix[choice%3],strlen(prefix[choice%3]))) { bad=-5; return; }
            if (choice%3==2 && user[0] && !confirm) { confirm=1; return; }
            bad=gallery(PROFILE,choice,0,0)<0?-1:dav_login(address,user);
            if (!bad) { setup=masked=0; nas=1; protocol=choice; refresh(); }
        }
    }
}
static int bound(int v,int max) { return v<0?0:v>max?max:v; }
static void magnify(int factor)
{
    panx=bound((panx+512)*factor/zoom-512,1024*(factor-1));
    pany=bound((pany+300)*factor/zoom-300,600*(factor-1));
    zoom=factor; slide=0; dirty=1;
}
static void finish_copy(int result)
{
    copying=0;
    error=1;
    load(at,0);
    notification=result;
    dirty=1;
}
static void gesture(void)
{
    if (notification) { notification=0; dirty=1; return; }
    if (copying) {
        if (sy>=380 && sx>380 && sx<640) finish_copy(gallery(SYNC_POLL,1,0,0));
        return;
    }
    if (offer>=0) {
        if (sy>=390 && sy<480 && sx>545 && sx<815) {
            browse(NAV,offer);
            downloading=count==-4;
        }
        offer=-1;dirty=1;
        return;
    }
    if (album_menu) {
        dirty=1;
        if (sy>=163 && sy<226 && sx>=112 && sx<912) options=(options&7)+8*((sx-112)/200);
        else if (sy>=246 && sy<310 && sx>=112 && sx<912) options=(options&~3)+(sx-112)/200;
        else if (sy>=322 && sy<382 && sx>=112 && sx<712) {
            int effect=4+(sx-112)/200;
            options=(options&7)+8*effect;
        } else if (sy>=322 && sy<382 && sx>=712 && sx<912) options^=4;
        else if(!nas && sy>=407 && sy<476 && sx>=92 && sx<278){
            int deleted=gallery(36,0,0,0);
            album_menu=0;load(at,0);feedback=deleted<0?-1:10;
        }
        else if(sy>=487 && sy<548 && sx>=110 && sx<911){
            int pick=(sx-110)/200;
            int r=pick==0?gallery(35,options,0,0):pick==1?gallery(35,-1,0,0):0;
            if(pick>=2) {options=(options&7)+8*(pick==2?7:((options>>3)==8?9:8));return;}
            feedback=r<0?r-10:pick==0?4+r:9;
            album_menu=0;
        }
        else if (sy>=407 && sy<476 && sx>530 && sx<780) {
            album_menu=0;
            if(gallery(35,-2,0,0)>0){feedback=-16;return;}
            if (nas) {
                int result=gallery(SYNC,options,0,0);
                progress=0;
                if (result==-4) copying=1;
                else finish_copy(result);
            } else feedback=gallery(STANDBY,options,0,0);
        } else if (sy>=407 || sy<150) album_menu=0;
        return;
    }
    if (setup) { type_key(sx,sy); return; }
    if (zoom==1 && comic && whole==2 && abs(ey-sy)>70 && abs(ey-sy)>abs(ex-sx)) {
        move(ey<sy?1:-1);
        return;
    }
    if (comic && abs(ey-sy)>10 && abs(ey-sy)>=abs(ex-sx)) return;
    if (full && zoom>1 && (abs(ex-sx)>10 || abs(ey-sy)>10)) return;
    if (abs(ex-sx)>70 && abs(ex-sx)>abs(ey-sy)) {
        move((ex<sx?1:-1)*(full?1:PAGE));
        return;
    }
    if (abs(ey-sy)>35 || abs(ex-sx)>35) return;
    if (full) {
        if (comic && show && text_mode>=0 && ((sy<76 && sx>=585) || (sy>=528 && sx>=230 && sx<640))) {
            int style=text_mode;
            if(sy<76) style=sx<795?(style&~3)+((style+1)&3):(style&~12)+((style+4)&12);
            else style^=sx<440?16:32;
            int page=gallery(32,style,at,0);
            if(page>0) {
                layout_failed=0; text_mode=style; count=pages=page>>16;
                load(page&65535,1);show=1;
            } else {
                layout_failed=1;load(at,1);show=1;
            }
            return;
        }
        if(comic && show && text_mode<0 && sy>=450 && sy<520 && (sx<280 || sx>740)) {
            int choice=sx<280?3:4;
            whole=whole==choice?1:choice;load(at,1);show=1;return;
        }
        if (show && sy>=450 && sy<520 && sx>=335 && sx<689) {
            if (sx>=445 && sx<579) {
                if (comic && whole!=1) { whole=1; load(at,1); show=1; }
                else magnify(1);
            } else {
                int next=zoom+(sx<445?-1:1);
                if (next>=1 && next<=3) magnify(next);
            }
        }
        else if (show && comic && sy<76 && sx>=585) {
            if (sx<795) { whole=whole==2?0:2; load(at,1); show=1; }
            else { continuous=!continuous; if (whole) { whole=0; load(at,1); show=1; } dirty=1; }
        }
        else if (show && sy>=528) {
            if (sx<230) back();
            else if (comic && sx<440) { whole=!whole; load(at,1); show=1; }
            else if (comic && sx<640) { rtl=!rtl; if(whole==3){load(at,1);show=1;} dirty=1; }
            else if (comic) { if (sx>780) move(rtl?-1:1); }
            else if (sx<440) magnify(zoom==3?1:zoom+1);
            else if (sx>=448 && sx<638) { notice=gallery(STAR,at,0,0); dirty=1; }
            else if (sx>780) {
                int play=!slide;
                magnify(1); slide=play; since=foil_ms(); show=!play;
            }
        }
        else if (comic && whole==2) {
            if (sy<150) move(-1);
            else if (sy>450) move(1);
            else { show=!show; dirty=1; }
        }
        else if (zoom>1) { show=!show; dirty=1; }
        else if (sx<220) move(-1);
        else if (sx>804) move(1);
        else { show=!show; dirty=1; }
    } else if (sy<76 && depth && sx>=80 && sx<274) browse(NAV,-1);
    else if (sy<76 && sx>=670 && sx<800) settings(protocol);
    else if (sy<76 && sx>=274 && sx<658) {
        nas=sx>=466;
        refresh();
        if (count==-5) settings(protocol);
    } else if (sy<76 && sx>=800 && sx<898 && !packed && (count>0 || fav)) {
        browse(FILTER,fav>=2?0:2);
    } else if (sy<76 && sx>=898) { if (depth) browse(NAV,-2); else refresh(); }
    else if (sy>=532) {
        if (sx<225) move(-PAGE);
        if (sx>=232 && sx<=422 && (count>0 || fav)) browse(FILTER,fav==1?0:1);
        if (sx>=610 && sx<800 && fav>=2) { browse(FILTER,fav==2?3:2); return; }
        if (sx>=430 && sx<606 && count>0 && !fav && !packed) {
            options=gallery(ALBUM_OPTIONS,0,0,0);
            if (options<0 || options>=80) options=0;
            album_menu=dirty=1;
        }
        if (sx>=610 && sx<800 && count>0 && !fav) {
            read_book();
        }
        if (sx>804) move(PAGE);
    } else if (sy>=78 && sy<528 && sx>=20 && sx<1004) {
        int cols=fav>=2?6:4, cw=984/cols, ch=450/(12/cols);
        int index=at/PAGE*PAGE+(sy-78)/ch*cols+(sx-20)/cw;
        int pin=(sx-20)%cw;
        if (index<count && folder(index) && pin>=(fav>=2?96:180) && (sy-78)%ch<64) {
            feedback=gallery(STAR,index,0,0);
            feedback=feedback==-2?-3:feedback<0?-1:0;
            dirty=1;
            if (feedback>=0 && fav==1) browse(FILTER,1);
        } else load(index,1);
    }
}
FOIL_OUT(start)
{
    font=foil_letters_open("body");
    foil_slot_info(&slot,sizeof slot);
    refresh();
}
FOIL_OUT(resized) { foil_slot_info(&slot,sizeof slot); dirty=1; finger=0; }
FOIL_OUT(update)
{
    if (slot.width!=1024 || slot.height!=600) return;
    if (count==-4 && gallery(DAV_POLL,0,0,0)!=-4) browse(DAV_POLL,0);
    if (copying || downloading) {
        int value=gallery(PROGRESS,0,0,0);
        if (value!=progress) {progress=value;dirty=1;}
    }
    if (copying) {
        int result=gallery(SYNC_POLL,0,0,0);
        if (result!=-4) finish_copy(result);
    }
    int pad=foil_pad(),key=pad&~last;
    last=pad;
    if (seeking) { if (key&32) { seeking=-1; dirty=1; } }
    else if (notification) { if (key&48) {notification=0;dirty=1;} }
    else if (copying) { if (key&32) finish_copy(gallery(SYNC_POLL,1,0,0)); }
    else if (offer>=0) {
        if (key&32) {offer=-1;dirty=1;}
        else if (key&16) {browse(NAV,offer); offer=-1; downloading=count==-4;}
    }
    else if (album_menu) { if (key&32) { album_menu=0; dirty=1; } }
    else if (setup) { if (key&32) { setup=0; dirty=1; gallery(7,0,0,0); } }
    else if (key&32) { if (zoom>1) magnify(1); else back(); }
    else if (key&16) {
        if (count==-4) return;
        if (count<=0 || error) refresh();
        else if (!full) load(at,1);
        else { show=!show; dirty=1; }
    } else if (comic && (key&3)) {
        scroll_page(key&1?-480:480);
    } else if (full && key&1) magnify(zoom==3?1:zoom+1);
    else if (full && key&2) magnify(1);
    else if (key&4) move(-1);
    else if (key&8) move(1);
    else if (!full && (key&1)) move(fav>=2?-6:-4);
    else if (!full && (key&2)) move(fav>=2?6:4);
    int t=foil_touch();
    if (t>=0) {
        if (!finger && comic && full && show && pages>1 && (t>>16)<76 && (t&65535)>=72 && (t&65535)<575)
            seeking=1;
        if (seeking) {
            int offset=bound((t&65535)-92,448);
            target=((rtl?448-offset:offset)*(pages-1)+224)/448;
            if ((t>>16)>112) seeking=-1;
            dirty=1;
            finger=1;
            return;
        }
        if (finger && zoom==1 && comic && !whole && abs((t>>16)-sy)>10) {
            scroll_page(ey-(t>>16));
        }
        if (finger && zoom>1) {
            panx=bound(panx+ex-(t&65535),1024*(zoom-1));
            pany=bound(pany+ey-(t>>16),600*(zoom-1));
            dirty=1;
        }
        ex=t&65535; ey=t>>16;
        if (!finger) { edge=0; finger=1; sx=ex; sy=ey; }
    } else if (finger) {
        if (zoom>1) dirty=1;
        finger=0;
        if (seeking) {
            if (seeking>0 && target!=at) load(target,1);
            seeking=0;
            dirty=1;
        } else gesture();
    }
    if (!copying && count>0 && !error) {
        int s=gallery(STATUS,0,0,0);
        if (s!=state) { state=s; dirty=1; since=foil_ms(); }
        if (full && !remembered && (state&1) && !(state&4096)) {
            if (tail) { gallery(SCROLL,2048,0,0); tail=0; dirty=1; }
            remembered=1;
            if (gallery(REMEMBER,at,0,0)<0 || (comic && gallery(BOOKMARK,at,0,0)<0)) { notice=-1; dirty=1; }
            if (comic && pages>1) {
                int next=at+direction;
                gallery(PREFETCH,next<0 || next>=pages?at-direction:next,0,0);
            }
        }
        if (slide && full && !show && !finger && (state&1) && (unsigned)foil_ms()-since>=5000)
            load(at+1>=count || folder(at+1)?0:at+1,1);
    }
}
static void label(int x,int y,const char *s,int c)
{
    foil_text(font,s,x-foil_letters_width(font,s,1)/2,y-foil_letters_height(font)/2,1,c);
}
static void button(int x,int y,const char *s)
{
    foil_box(x,y,190,48,12,CARD,255);
    label(x+95,y+24,s,GOLD);
}
static void image(int i,int x,int y,int w,int h)
{
    if (!error && (state&(1<<i)) && (full && zoom>1?gallery(finger?31:8,zoom,panx,pany):gallery(TILE,i,x,y))) return;
    foil_box(x,y,w,h,10,CARD,255);
    label(x+w/2,y+h/2,error?"메모리 부족":state&(1<<(12+i))?"읽기 실패":"불러오는 중",SUB);
}
static void keyboard(void)
{
    for (int i=0;i<3;i++) {
        foil_box(92+i*160,12,154,48,10,i==choice%3?GOLD:CARD,255);
        label(169+i*160,36,proto[i],i==choice%3?BG:INK);
    }
    label(680,37,choice%3==2?"FTP 평문 전송":saved_url?"저장된 주소":"주소만 저장합니다",choice%3==2?GOLD:SUB);
    if (saved_url) button(804,12,forgetting?"삭제 확인":"주소 삭제");
    const char *names[]={"폴더 주소","사용자 ID","비밀번호"};
    char stars[129]={0};
    if (masked>0 && masked<=128) memset(stars,'*',masked);
    for (int i=0;i<3;i++) {
        int y=74+i*52;
        label(110,y+23,names[i],i==field?GOLD:SUB);
        foil_box(197,y,795,46,9,CARD,255);
        if (field==i) foil_frame(197,y,795,46,9,2,GOLD);
        const char *s=i==0?address:i==1?user:stars;
        if (strlen(s)>50) s+=strlen(s)-50;
        while (*s && foil_letters_width(font,s,1)>755) s++;
        foil_text(font,s,212,y+11,1,INK);
    }
    const char *k=keys();
    for (int i=0;k[i];i++) {
        int x=32+i%12*80,y=236+i/12*58;
        foil_box(x,y,74,52,9,CARD,255);
        label(x+37,y+26,k[i]==' '?"공백":(char[]){k[i],0},INK);
    }
    const char *actions[]={shift?"abc":"ABC",symbols?"문자":"기호","다음 칸","한 글자 삭제","전체 삭제"};
    for (int i=0;i<5;i++) button(30+i*193,472,actions[i]);
    button(30,540,"취소"); button(804,540,confirm?"평문 전송 동의":"연결");
    if (!bad && !forgetting && !confirm) {
        for (int i=0;i<3;i++) {
            int selected=choice/3==i;
            foil_box(242+i*180,540,168,48,10,selected?GOLD:CARD,255);
            label(326+i*180,564,i==0?"서버 1":i==1?"서버 2":"서버 3",selected?BG:INK);
        }
        return;
    }
    label(512,564,bad==-11?"이 빌드는 SMB를 지원하지 않습니다":bad?"주소와 계정 입력을 확인하세요":
          forgetting?"등록 주소 삭제 후 SD 카드로 이동합니다":confirm?"신뢰하는 내부망에서만 사용하세요":choice%3==1?"smb://NAS/Share/Photos":choice%3==2?"ftp://NAS:21/Photos/":"https://NAS:5006/Photos/",bad||confirm?GOLD:SUB);
}
FOIL_OUT(draw)
{
    if (!dirty) return;
    dirty=0;
    foil_box(0,0,slot.width,slot.height,0,BG,255);
    if (slot.width!=1024 || slot.height!=600) { label(slot.width/2,120,"가로 화면에서 실행하세요",INK); return; }
    if (setup) { keyboard(); return; }
    if (notification || copying || offer>=0) {
        char msg[64];
        foil_box(96,143,832,346,22,CARD,255);
        if (notification) {
            snprintf(msg,sizeof msg,"%d장 저장 완료",notification);
            label(512,243,notification>0?msg:notification==-15?"사용 가능한 JPG가 없습니다":
                notification==-19?"사진 한 장이 8 MiB를 넘습니다":notification==-16?"앨범 256 MiB 한도 초과":notification==-14?"SD 쓰기 실패":"복사가 중단됐습니다",INK);
            label(512,307,notification>0?"SD 카드의 NAS 폴더를 대기 앨범으로 지정했습니다":"기존 대기 앨범을 유지합니다",SUB);
            button(417,400,"확인");
        } else if (copying) {
            snprintf(msg,sizeof msg,"%d KB",progress);
            label(512,226,"NAS 사진을 SD 카드로 복사 중",INK);
            label(512,310,msg,GOLD); button(417,400,"취소");
        } else {
            label(512,220,"NAS 압축책 열기",GOLD);
            label(512,281,"NAS에서 바로 읽기  /  한 권 300장 · 256 MiB 이하",INK);
            label(512,328,"책에서 나오면 임시 파일을 삭제합니다",SUB);
            button(246,400,"취소"); button(580,400,"열기");
        }
        return;
    }
    if (album_menu) {
        foil_box(85,50,854,524,22,CARD,255);
        label(512,86,"대기 앨범 · 재생 목록은 재부팅 전까지 유지",INK);
        label(512,128,nas?"목록 추가는 NAS 직접 재생  /  SD 복사는 최대 256 MB":"목록 추가는 최대 4폴더 · JPG 300장",SUB);
        const char *effects[]={"아래로","위로","중앙 펼침","즉시 전환"};
        for (int i=0;i<4;i++) {
            int active=i==(options>>3);
            foil_box(112+i*200,165,190,58,10,active?GOLD:BG,255);
            label(207+i*200,194,effects[i],active?BG:INK);
        }
        const char *times[]={"25초","5초","10초","60초"};
        for (int i=0;i<4;i++) {
            int active=i==(options&3);
            foil_box(112+i*200,246,190,58,10,active?GOLD:BG,255);
            label(207+i*200,275,times[i],active?BG:INK);
        }
        const char *more[]={"오른쪽","왼쪽","효과 섞기",options&4?"무작위 순서":"이름순"};
        for (int i=0;i<4;i++) {
            int active=i==3?(options&4):i+4==(options>>3);
            foil_box(112+i*200,322,190,58,10,active?GOLD:BG,255);
            label(207+i*200,351,more[i],active?BG:INK);
        }
        if(!nas)button(92,414,"캐시 삭제");
        button(310,414,"취소"); button(580,414,nas?"SD 복사":"앨범 지정");
        button(112,490,"목록 추가");button(312,490,"목록 비우기");
        button(512,490,(options>>3)==7?"페이드 선택":"페이드");
        button(712,490,(options>>3)==9?"확대 이동":(options>>3)==8?"디졸브":"혼합 / 확대");
        return;
    }
    char buf[40];
    snprintf(buf,sizeof buf,"%d  /  %d",at+1,comic?pages:count);
    if (full) {
        image(0,0,0,1024,600);
        if (show || error || (state&4096)) {
            if (show && !error && !(state&4096) && notice>=0) {
                foil_box(335,450,354,70,18,BG,226);
                label(390,485,"- 축소",zoom>1?GOLD:SUB);
                label(512,485,"화면 맞춤",INK);
                label(634,485,"+ 확대",zoom<3?GOLD:SUB);
            }
            foil_box(0,528,1024,72,0,BG,220);
            button(28,540,"목록");
            if (comic) {
                foil_box(0,0,1024,76,0,BG,220);
                int page=seeking>0?target:at;
                int fill=pages>1?page*448/(pages-1):0;
                int knob=rtl?540-fill:92+fill;
                snprintf(buf,sizeof buf,"%d  /  %d",page+1,pages);
                label(316,19,buf,seeking>0?GOLD:INK);
                foil_box(92,49,448,6,3,CARD,255);
                if (fill) foil_box(rtl?knob:92,49,fill,6,3,GOLD,255);
                foil_box(knob-10,42,20,20,10,GOLD,255);
                if(text_mode>=0) {
                    snprintf(buf,sizeof buf,"글자 크기  %d",22+4*(text_mode&3));
                    button(590,14,buf);
                    snprintf(buf,sizeof buf,"줄 간격  %d",1+((text_mode>>2)&3));
                    button(806,14,buf);
                    button(238,540,text_mode&16?"밝게":"야간 모드");
                    button(448,540,text_mode&32?"보통 글씨":"굵은 글씨");
                    if(layout_failed)label(512,420,"300쪽 한도를 초과했습니다",GOLD);
                } else {
                button(28,459,whole==3?"한 장 보기":"두 장 펼침");
                button(806,459,whole==4?"여백 표시":"여백 제거");
                button(590,14,whole==2?"가로 복귀":"세로 회전");
                button(806,14,continuous?"연속 읽기 켬":"연속 읽기 끔");
                button(238,540,whole?"폭 맞춤":"한 페이지");
                button(448,540,rtl?"오른쪽부터":"왼쪽부터");
                }
                snprintf(buf,sizeof buf,"%d  /  %d",at+1,pages);
                label(718,564,buf,INK);
                button(806,540,at+stride()<pages?"다음 장":next_title?"다음 권":"마지막 장");
                if (notice<0) label(512,500,"읽던 위치 저장 실패",GOLD);
                return;
            }
            button(238,540,zoom==1?"2배 확대":zoom==2?"3배 확대":"원래 크기");
            button(448,540,gallery(ITEM,at,0,0)==2?"즐겨찾기 해제":"즐겨찾기 추가");
            label(718,564,buf,INK);
            if (notice<0) label(512,500,notice==-2?"즐겨찾기 가득 참":"SD 저장 실패",GOLD);
            button(806,540,slide?"자동 넘김 끄기":"5초 자동 넘김");
        }
        return;
    }
    label(176,37,depth?"< 상위 폴더":"사진 보기",depth?GOLD:INK);
    foil_box(274,14,384,48,12,CARD,255);
    foil_box(nas?466:274,14,192,48,12,GOLD,255);
    label(370,38,"SD 카드",nas?INK:BG);
    label(562,38,protocol%3==1?"NAS  /  SMB":protocol%3==2?"NAS  /  FTP":"NAS  /  WebDAV",nas?BG:INK);
    foil_box(670,14,125,48,12,CARD,255);
    label(732,38,"연결 설정",GOLD);
    if (!packed && (count>0 || fav)) {
        foil_box(804,14,90,48,10,fav>=2?GOLD:CARD,255);
        label(849,38,fav>=2?"전체":"서재",fav>=2?BG:GOLD);
    }
    foil_box(900,14,112,48,10,CARD,255);
    label(956,38,"새로고침",INK);
    if (count>0 || fav) button(232,540,fav==1?"전체 보기":"즐겨찾기");
    if (fav>=2) button(610,540,fav==2?"최근 읽은 책":"서재 전체");
    if (count<=0) {
        if (fav==3) { label(512,280,"이 폴더에서 최근 읽은 책이 없습니다",SUB); return; }
        if (fav==2) { label(512,280,"이 폴더에 책과 하위 폴더가 없습니다",SUB); return; }
        if (fav) { label(512,280,"이 폴더에 즐겨찾기가 없습니다",SUB); return; }
        if (downloading) {
            snprintf(buf,sizeof buf,"%d KB",progress);
            label(512,269,"NAS에서 책 목차 읽는 중",INK);
            label(512,320,buf,GOLD);return;
        }
        label(512,269,count==-14?"SD 카드와 남은 용량을 확인하세요":count==-16?"256 MiB 초과  /  PC에서 권별 파일로 준비하세요":count==-4?"NAS 사진 목록을 불러오는 중":
              count==-17?"본문 또는 300쪽 한도 초과  /  한 권씩 나눠 주세요":
              count==-20?"TXT 인코딩 또는 EPUB 본문을 확인하세요":
              count==-21?"SD에 reader.bin 글꼴을 설치하세요":
              count==-18?"서버가 부분 읽기를 지원하지 않습니다":
              count==-5?"연결 설정에서 주소와 계정을 확인하세요":
              count==-6?"연결 실패  /  와이파이와 서버 설정을 확인하세요":
              count==-7?"로그인 실패  /  계정과 읽기 권한을 확인하세요":
              count==-8?"공유 폴더 주소를 확인하세요":
              count==-13?"압축책을 열 수 없습니다":count==-12?"폴더 경로가 너무 깁니다":count==-11?"이 빌드는 SMB를 지원하지 않습니다":
              count==-9?"WebDAV 목록을 읽을 수 없습니다":
              count==-10?"목록 한도 초과  /  폴더당 900개 이하로 나눠 주세요":
              count==-3?"앱 인증 파일을 확인하세요":count==-2?"메모리가 부족합니다":
              count<0?"SD 카드와 사진 폴더를 확인하세요":"사진이 없습니다",INK);
        label(512,317,nas?proto[protocol%3]:"SD  /  cookingfoil  /  photos     JPG, PNG, BMP, GIF",SUB);
        return;
    }
    for (int i=0;i<PAGE && at/PAGE*PAGE+i<count;i++) {
        int x=31+i%4*246,y=88+i/4*150;
        int index=at/PAGE*PAGE+i,kind=gallery(ITEM,index,0,0);
        if (kind==1 || kind==3) {
            char name[100]={0};
            gallery_name(index,name,sizeof name);
            size_t n=strlen(name);
            const char *format="폴더";
            if (n>=4 && name[n-4]=='.') {
                char ext[4]={(char)(name[n-3]|32),(char)(name[n-2]|32),(char)(name[n-1]|32),0};
                if (!strcmp(ext,"cbz")) format="CBZ";
                else if (!strcmp(ext,"zip")) format="ZIP";
                else if (!strcmp(ext,"cfz")) format="CFZ";
                else if (!strcmp(ext,"txt")) format="TXT";
            }
            if(n>=5 && name[n-5]=='.' && (name[n-4]|32)=='e')format="EPUB";
            while (n && foil_letters_width(font,name,1)>(fav>=2?144:204)) {
                do { n--; } while (n && (name[n]&192)==128);
                name[n]=0;
            }
            if (fav>=2) {
                int left=44+i%6*164,top=88+i/6*225;
                int pinned=gallery(STARRED,index,0,0)>0;
                int percent=gallery(READ_PERCENT,index,0,0);
                foil_box(left+4,top+5,116,166,5,CARD,255);
                if (state&(1<<i)) image(i,left,top,116,166);
                else {
                    foil_box(left,top,116,166,6,CARD,255);
                    foil_box(left+7,top,3,166,0,SUB,100);
                    label(left+58,top+84,format,INK);
                }
                foil_box(left,top,54,32,5,BG,220);
                label(left+27,top+16,format,INK);
                foil_box(left+74,top,42,40,6,pinned?GOLD:BG,225);
                if (pinned) label(left+95,top+20,"찜",BG);
                else {
                    foil_box(left+86,top+18,18,4,2,GOLD,255);
                    foil_box(left+93,top+11,4,18,2,GOLD,255);
                }
                if (percent>=0) {
                    char rate[12];
                    snprintf(rate,sizeof rate,"%d%%",percent);
                    foil_box(left,top+130,116,36,0,BG,211);
                    label(left+58,top+146,rate,INK);
                    if (percent) foil_box(left,top+162,116*percent/100,4,0,GOLD,255);
                }
                if (i==at%PAGE) foil_frame(left-4,top-4,124,174,7,3,GOLD);
                label(left+58,top+190,name,i==at%PAGE?GOLD:INK);
                continue;
            }
            if (state&(1<<i)) {
                image(i,x,y,224,126);
                foil_box(x,y+92,224,34,6,BG,210);
                label(x+112,y+109,name,INK);
            } else {
                foil_box(x,y,224,126,10,CARD,255);
                if (kind==3) label(x+112,y+47,"ZIP / CBZ",GOLD);
                else {
                foil_box(x+81,y+23,28,16,5,GOLD,255);
                foil_box(x+81,y+31,62,40,6,GOLD,255);
                }
                label(x+112,y+96,name,INK);
            }
            int pinned=gallery(STARRED,index,0,0)>0;
            foil_box(x+171,y+4,49,42,9,pinned?GOLD:BG,235);
            if (pinned) label(x+195,y+25,"찜",BG);
            else {
                foil_box(x+185,y+23,20,4,2,GOLD,255);
                foil_box(x+193,y+15,4,20,2,GOLD,255);
            }
            int percent=gallery(READ_PERCENT,index,0,0);
            if (percent>=0) {
                char rate[12];
                snprintf(rate,sizeof rate,"%d%%",percent);
                foil_box(x+4,y+46,72,34,7,BG,235);
                label(x+40,y+63,rate,INK);
                foil_box(x,y+121,224,5,0,CARD,255);
                if (percent) foil_box(x,y+121,224*percent/100,5,0,GOLD,255);
            }
        } else {
            image(i,x,y,224,126);
            if (kind==2) {
                foil_box(x+6,y+6,40,30,8,BG,230);
                label(x+26,y+21,"찜",GOLD);
            }
        }
        if (i==at%PAGE) foil_frame(x-5,y-5,234,136,8,3,GOLD);
    }
    if (feedback<0 && fav) label(512,564,feedback==-3?"즐겨찾기 가득 참":"저장 실패",GOLD);
    else if (fav) label(512,564,buf,SUB);
    button(28,540,"이전 페이지");
    button(806,540,"다음 페이지");
    if (!fav && !packed) {
        foil_box(430,540,175,48,12,CARD,255);
        label(518,564,feedback==10?"캐시 정리됨":feedback==9?"목록 비움":feedback>=5?"목록 추가됨":feedback==-16?"목록 먼저 비우기":feedback==-15?"이미 추가됨":feedback==-14?"목록 가득 참":feedback==-13?"잠시 후 재시도":feedback==-12?"JPG 필요":feedback==1?"앨범 지정됨":feedback==-3?"즐겨찾기 가득 참":feedback==-2?"JPG 필요":feedback<0?"저장 실패":"대기 앨범 지정",GOLD);
    }
    if (!fav && !folder(0)) button(610,540,"만화 읽기");
    else if (!fav) label(700,564,buf,INK);
    if (!fav && !folder(0)) {
        foil_box(898,486,112,36,8,BG,225);
        label(954,504,buf,INK);
    }
}
