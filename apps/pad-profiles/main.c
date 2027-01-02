/* SD profile editor for the 1024 x 600 tablet. No save-game or network access. */
#include "foil.h"
#include "pad_profile.h"
#include <string.h>

#define BG RGB(16,16,20)
#define CARD RGB(35,35,43)
#define KEY RGB(50,50,61)
#define GOLD RGB(255,193,60)
#define MINT RGB(105,222,177)
#define INK RGB(248,248,250)
#define SUB RGB(186,186,201)
#define RED RGB(255,132,119)

enum { LIST, EDIT, NAME, REMOVE };
static const char *labels[] = {"위","아래","왼쪽","오른쪽","B","A","Y","X","L","R","L2","R2","SELECT","START","HOME",
                               "버튼 14","버튼 15","재생","이전 곡","다음 곡","음소거","음량 -","음량 +"};
static const int order[] = {5,4,7,6,13,8,9,10,11,12,0,1,2,3,14};
static const char *tags[] = {"내 패드","미니","거실","휴대용","아케이드","삼국지"};
static const char keys[] = "1234567890QWERTYUIOPASDFGHJKL-ZXCVBNM_+.";
static foil_profile_t live[2], rows[4], draft;
static int game_index=-1, base_saved;
static foil_profile_t base_profile;
static char game_title[40];
static int present[2], count, more, page, dirty, touched, font, waiting, ready, connected, lower;
static unsigned last, sample, refresh;
static char alias[40];
static const char *notice;
static foil_slot_t slot;

static int request(int op, foil_profile_t *p) { return foil_pad_profile(op, p, sizeof *p); }
static int same(const foil_profile_t *a, const foil_profile_t *b) { return !memcmp(a->id,b->id,8); }
static const char *bus(int i) { return i ? "USB" : "Bluetooth"; }
static const char *error(int n)
{
    return n == -3 ? "SD의 앱과 인증 파일을 함께 설치하세요" :
           n == -4 ? "선택한 패드를 다시 연결하세요" :
           n == -2 ? "프로필 이름과 설정을 확인하세요" : "SD 카드 또는 프로필을 확인하세요";
}

static void list(int next)
{
    foil_profile_t cursor = {0};
    if (next && count) cursor = rows[count-1];
    page = LIST;
    dirty = 1;
    count = more = 0;
    for (;;) {
        int n = request(PP_NEXT, &cursor);
        if (n < 0) notice = error(n);
        if (n != 1) break;
        if (count == 4) { more = 1; break; }
        rows[count++] = cursor;
    }
}

static void poll(void)
{
    for (int i=0; i<2; i++) {
        foil_profile_t p = {0};
        int n = request(i, &p);
        if (n < 0 && n != present[i]) notice = error(n);
        if (n != present[i] || memcmp(&p, &live[i], sizeof p)) dirty = 1;
        live[i] = p;
        present[i] = n;
    }
    if (page == LIST) return;
    connected = present[draft.bus] == 1 && same(&draft, &live[draft.bus]);
    if (!connected) waiting = -1;
}

static void edit(foil_profile_t p)
{
    draft = p;
    page = EDIT;
    waiting = -1;
    notice = NULL;
    if (!draft.name[0]) strcpy(draft.name, p.bus ? "USB" : "BLE");
    base_profile=draft;
    base_saved=p.saved;
    game_index=-1;
    poll();
}

static int source(int dest)
{
    for (int i=0; i<PP_KEYS; i++) if (draft.map[i] == dest) return i;
    return -1;
}

/* The shortcut follows the two assigned functions, without consuming
 * either binding or replacing a dedicated HOME key. */
static unsigned home_pair(void)
{
    int select = source(12), start = source(13);
    if (start == 13 && draft.map[14] == 14 && !strcmp(draft.device,"Q36 Pro for KM")) start = 14;
    return select < 0 || start < 0 ? 0 : (1u << select) | (1u << start);
}

static void capture(unsigned down)
{
    if (waiting < 0 || !connected) return;
    if (waiting == 14 && down && down == home_pair() && !(sample & ~down)) {
        waiting = -1;
        notice = "SELECT + START로 HOME을 엽니다";
        dirty = 1;
        return;
    }
    if (!ready) { ready = !down; return; }
    if (down) { sample |= down; return; }
    if (!sample) return;
    if (sample & (sample - 1)) {
        sample = 0;
        notice = waiting == 14 ? "SELECT와 START를 함께 누르세요" : "한 번에 하나만 누르세요";
        return;
    }
    int from = __builtin_ctz(sample), old = source(waiting);
    if (old >= 0) draft.map[old] = draft.map[from];
    draft.map[from] = waiting;
    waiting = -1;
    notice = "버튼 지정 완료";
    dirty = 1;
}

static void type(const char *word)
{
    if (strlen(alias) + strlen(word) < sizeof alias &&
        foil_letters_width(font, alias, 1) + foil_letters_width(font, word, 1) < 720) strcat(alias,word);
}

static void touch_name(int x, int y)
{
    if (y >= 145 && y < 197 && x >= 32 && x < 992) type(tags[(x-32)/160]);
    if (y >= 210 && y < 466 && x >= 32 && x < 992) {
        char c = keys[(y-210)/64*10 + (x-32)/96];
        if (lower && c >= 'A' && c <= 'Z') c += 32;
        type((char[]){c,0});
    }
    if (y < 490 || y >= 560 || x < 32 || x >= 992) return;
    switch ((x-32)/160) {
    case 0: page = EDIT; break;
    case 1: lower = !lower; break;
    case 2: type(" "); break;
    case 3: alias[0] = 0; break;
    case 4: {
        int len = strlen(alias);
        if (len) {
            do { len--; } while (len && (alias[len] & 0xc0) == 0x80);
            alias[len] = 0;
        }
        break;
    }
    case 5:
        if (alias[strspn(alias," ")]) { strcpy(draft.name, alias); page = EDIT; }
        break;
    }
}

static void touch(int x, int y)
{
    dirty = 1;
    notice = NULL;
    refresh = 0;
    if (page == NAME) { touch_name(x,y); return; }
    if (page == REMOVE) {
        if (y < 331 || y > 397) return;
        if (x >= 266 && x < 496) page = EDIT;
        if (x >= 528 && x < 758) {
            int n = request(game_index<0?PP_DELETE:PP_GAME_DELETE,&draft);
            notice = n == 1 ? "프로필 삭제 완료" : error(n);
            list(0);
        }
        return;
    }
    if (x < 32 || x >= 992) return;
    if (page == LIST) {
        if (y >= 88 && y < 201) {
            int i = x >= 512;
            if (present[i] < 0) notice = error(present[i]);
            else if (present[i] == 1) edit(live[i]);
            else notice = "OS에서 패드를 먼저 연결하세요";
        } else if (y >= 269 && y < 509) {
            int i = (y-269)/60;
            if (i < count) edit(rows[i]);
        } else if (y >= 524 && y < 584) list(x >= 790 && more);
        return;
    }
    if(y<70 && x>=338){
        waiting=-1;
        if(x<670){
            if(!base_saved){notice="먼저 기본 프로필을 저장하세요";return;}
            if(game_index<0)base_profile=draft;
            foil_profile_t p=base_profile;
            p.down=game_index+1;
            int rc=request(PP_GAME_READ,&p);
            if(rc<=0){
                draft=base_profile;
                notice=rc<0?error(rc):game_index<0?"등록된 게임이 없습니다":"기본 프로필";
                game_index=-1;
            }else{
                game_index++;
                strcpy(game_title,p.device);
                strcpy(p.device,base_profile.device);
                draft=p;
                notice=p.saved?"게임별 설정 편집 중":"기본 배치에서 시작합니다";
            }
        }else if(x<830){
            int rc=request(PP_EXPORT,&draft);
            notice=rc==1?"패드별 백업을 SD에 저장했습니다":error(rc);
        }else{
            foil_profile_t p=draft;
            int rc=request(PP_IMPORT,&p);
            if(rc==1){
                p.saved=draft.saved;
                strcpy(p.device,draft.device);
                draft=p;
                notice="백업을 불러왔습니다. 저장하면 적용됩니다";
            }else notice=rc==0?"저장된 백업이 없습니다":error(rc);
        }
        return;
    }
    if (y >= 78 && y < 144 && x >= 570 && x < 824) {
        waiting = -1;
        draft.deadzone = draft.deadzone == 0 ? 30 : draft.deadzone == 30 ? 60 : draft.deadzone == 60 ? 75 : 0;
        notice = "저장 후 스틱에 적용됩니다. 숫자가 클수록 더 멀리 밀어야 합니다";
    } else if (y >= 78 && y < 144) {
        strcpy(alias,draft.name);
        waiting = -1;
        page = NAME;
    } else if (y >= 169 && y < 421) {
        int dest = order[(y-169)/84*5 + (x-32)/192];
        waiting = waiting == dest ? -1 : dest;
        if (!connected) { waiting = -1; notice = "버튼 지정은 패드를 연결한 뒤 가능합니다"; }
        sample = 0;
        ready = !live[draft.bus].down;
    } else if (y >= 512 && y < 580) {
        waiting = -1;
        switch ((x-32)/240) {
        case 0: list(0); break;
        case 1:
            draft.deadzone = 0;
            for (int i=0; i<PP_KEYS; i++) draft.map[i] = i < 15 ? i : PP_NONE;
            notice = "기본 배치로 변경했습니다. 저장하면 적용됩니다";
            break;
        case 2: if (draft.saved) page = REMOVE; break;
        case 3: {
            int n = request(game_index<0?PP_SAVE:PP_GAME_SAVE,&draft);
            if (n != 1) notice = error(n);
            else { notice = "SD에 저장했습니다"; list(0); }
            break;
        }
        }
    }
}

FOIL_OUT(start)
{
    font = foil_letters_open("body");
    foil_slot_info(&slot,sizeof slot);
    list(0);
    poll();
}
FOIL_OUT(resized) { foil_slot_info(&slot,sizeof slot); dirty = 1; }
FOIL_OUT(update)
{
    unsigned now = foil_ms();
    if (page == EDIT || now - last >= 200) { poll(); last = now; }
    if (page == EDIT) capture(live[draft.bus].down);
    int t = foil_touch();
    if (t >= 0 && !touched && slot.width == 1024 && slot.height == 600) touch(t&65535,t>>16);
    touched = t >= 0;
    if (notice && dirty && !refresh) refresh = now;
    if (notice && present[0] >= 0 && now-refresh > 3000) { notice = NULL; dirty = 1; }
    if (!notice) refresh = 0;
}

static void box(int x,int y,int w,int h,int c) { foil_box(x,y,w,h,14,c,255); }
static void text(int x,int y,const char *s,int c) { foil_text(font,s,x,y,1,c); }
static void center(int x,int y,const char *s,int c)
{
    text(x-foil_letters_width(font,s,1)/2,y-foil_letters_height(font)/2,s,c);
}
static void button(int x,int y,int w,int h,const char *s,int c)
{
    box(x,y,w,h,c); center(x+w/2,y+h/2,s,c==GOLD?BG:INK);
}
static void title(int x,int y,int w,const char *s)
{
    foil_clip(x,y,w,30);
    text(x,y,s,INK);
    foil_clip(0,0,1024,600);
}
static void library(void)
{
    for (int i=0; i<2; i++) {
        int x = 32+i*484;
        const foil_profile_t *p = &live[i];
        box(x,88,476,113,CARD);
        text(x+20,105,bus(i),SUB);
        text(x+327,105,present[i]==1 ? p->saved ? "연결됨" : "+ 새로 등록" : "연결 대기",present[i]==1?MINT:SUB);
        title(x+20,149,432,present[i]==1 ? p->saved ? p->name : p->device : i ? "USB 수신기를 연결하세요" : "블루투스 설정에서 연결하세요");
    }
    text(35,226,"저장된 프로필",GOLD);
    if (!count) center(512,372,"위에서 연결된 패드를 선택해 이름과 버튼을 저장하세요",SUB);
    for (int i=0; i<count; i++) {
        int y = 269+i*60;
        box(32,y,960,54,CARD);
        title(50,y+14,400,rows[i].name);
        title(470,y+14,320,rows[i].device);
        text(850,y+14,"편집   >",SUB);
    }
    button(32,524,194,56,"새로고침",KEY);
    button(790,524,202,56,more?"다음 목록":"처음으로",KEY);
    center(510,552,notice?notice:"패드를 다시 연결하면 자동 적용됩니다",notice?GOLD:SUB);
}
static void editor(void)
{
    box(338,10,324,55,KEY);
    title(350,24,297,game_index<0?"기본 설정 · 다음 게임":game_title);
    button(670,10,154,55,"SD 백업",KEY);
    button(830,10,162,55,"불러오기",KEY);
    box(32,78,960,66,CARD);
    title(53,86,490,draft.name);
    title(53,114,490,draft.device);
    button(570,82,254,58,draft.deadzone==30?"스틱 데드존 30%":draft.deadzone==60?"스틱 데드존 60%":
           draft.deadzone==75?"스틱 데드존 75%":"스틱 데드존 기본",KEY);
    text(861,99,"이름 변경",GOLD);
    unsigned down = connected ? live[draft.bus].down : 0;
    for (int i=0; i<15; i++) {
        int dest = order[i], src = source(dest);
        int x=32+i%5*192, y=169+i/5*84;
        int selected = dest == waiting, hit = src >= 0 && (down & (1u<<src));
        if (dest == 14 && home_pair() && (down & home_pair()) == home_pair()) hit = 1;
        box(x,y,184,76,selected?GOLD:hit?MINT:CARD);
        center(x+92,y+22,labels[dest],selected||hit?BG:INK);
        const char *key = src<0?"-":labels[src];
        if (dest == 14 && (src == 14 || src < 0)) key = "SELECT + START";
        center(x+92,y+52,selected?"입력 대기":key,selected||hit?BG:SUB);
    }
    center(512,449,notice?notice:waiting==14?"SELECT를 누른 채 START를 누르거나 별도 HOME 버튼을 지정하세요":
           waiting>=0?"원하는 버튼 하나를 눌렀다 떼세요. 같은 칸을 누르면 취소됩니다":
           connected?"위는 게임 기능, 아래는 입력입니다. 바꿀 기능을 누르세요":"연결 대기 중  /  이름 변경과 삭제가 가능합니다",GOLD);
    center(512,482,draft.shared?"HOME = SELECT + START    /    시리얼 번호가 없는 동종 USB 수신기는 설정을 공유합니다":
           "HOME = SELECT + START    /    모든 패드에 기본 적용됩니다",SUB);
    const char *buttons[]={"취소","기본 배치",draft.saved?"삭제":"신규 등록 중","저장"};
    for (int i=0;i<4;i++) button(32+i*240,512,231,68,buttons[i],i==3?GOLD:KEY);
    if (page==REMOVE) {
        foil_box(0,0,1024,600,0,BG,210);
        box(210,186,604,245,CARD);
        center(512,245,game_index<0?"이 프로필을 SD에서 삭제할까요?":"이 게임 전용 설정을 삭제할까요?",RED);
        center(512,287,"패드 연결은 유지되고 기존 OS 설정으로 돌아갑니다",SUB);
        button(266,331,230,66,"취소",KEY); button(528,331,230,66,"삭제",GOLD);
    }
}
static void keyboard(void)
{
    box(32,77,960,58,CARD);
    title(50,94,900,alias);
    const char *actions[]={"취소","Aa","공백","모두 지우기","한 글자 삭제","완료"};
    for (int i=0; i<6; i++) {
        button(32+i*160,145,152,52,tags[i],CARD);
        button(32+i*160,490,152,70,actions[i],i==5?GOLD:KEY);
    }
    for (int i=0;i<40;i++) {
        char ch = keys[i];
        if (lower && ch >= 'A' && ch <= 'Z') ch += 32;
        button(32+i%10*96,210+i/10*64,88,56,(char[]){ch,0},KEY);
    }
}
FOIL_OUT(draw)
{
    if (!dirty) return;
    dirty = 0;
    foil_box(0,0,slot.width,slot.height,0,BG,255);
    if (slot.width != 1024 || slot.height != 600) { text(28,128,"1024 x 600 가로 화면에서 실행하세요",INK); return; }
    text(90,24,page==LIST?"패드 프로필":page==NAME?"이름 편집":"버튼 매핑",INK);
    if(page==LIST || page==NAME)text(855,24,"SD   /   P4",GOLD);
    if (page == LIST) library();
    else if (page == NAME) keyboard();
    else editor();
}
