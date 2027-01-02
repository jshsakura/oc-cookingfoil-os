/* Run in a fresh temporary directory. The Python runner supplies config/. */
#include "pad_profiles.h"
#include "pad.h"
#include "sha256.h"
#undef NDEBUG
#include <assert.h>
#include <stdio.h>
#include <string.h>

static bool card = true;
const char *port_card_dir(void) { return card ? "." : NULL; }

static void connect_pad(int bus, const char *key)
{
    profiles_connect(bus, key, strlen(key), NULL, 0, "same name", bus == PP_USB);
    profiles_tick();
}

int main(void)
{
    foil_profile_t a, b, usb, item = {0};
    const unsigned select = FOIL_HOLD_SELECT, start = FOIL_HOLD_START;
    const unsigned pair = select | start, home = FOIL_HOLD_HOME;
    for (int bus = 0; bus < 2; bus++) {
        connect_pad(bus, "shortcut");
        assert(profiles_apply(bus, start) == start);
        assert(profiles_apply(bus, 0) == 0);
        assert(profiles_apply(bus, pair) == home);
        assert(profiles_apply(bus, start) == 0);
        assert(profiles_apply(bus, 0) == 0);
        for (int i = 0; i < 120; i++) assert(profiles_apply(bus, select) == select);
        for (int i = 0; i < 120; i++) assert(profiles_apply(bus, pair | 8) == (home | 8));
        assert(profiles_apply(bus, select) == 0);
        assert(profiles_apply(bus, 0) == 0);
        profiles_editing(true);
        assert(profiles_apply(bus, pair) == 0);
        profiles_editing(false);
        profiles_disconnect(bus);
    }
    assert((profiles_apply(PP_USB, start) | profiles_apply(PP_BLE, select)) == pair);
    profiles_connect(PP_BLE, "km", 2, NULL, 0, "Q36 Pro for KM", false);
    profiles_input(PP_BLE, home);
    assert(profiles_apply(PP_BLE, home) == start);
    profiles_input(PP_BLE, home | select);
    assert(profiles_apply(PP_BLE, home | select) == home);
    profiles_disconnect(PP_BLE);
    connect_pad(PP_BLE, "one");
    profiles_editing(true);
    assert(!profiles_apply(PP_BLE, FOIL_HOLD_HOME));
    profiles_editing(false);
    assert(profiles_apply(PP_BLE, FOIL_HOLD_HOME) == FOIL_HOLD_HOME);
    assert(profiles_request(PP_BLE, &a) == 1 && !a.saved);
    strcpy(a.name, "Xbox");
    a.map[4] = 5; a.map[5] = 4;
    a.map[8] = 12; a.map[12] = 8;
    assert(profiles_request(PP_SAVE, &a) == 1);
    profiles_tick();
    profiles_input(PP_BLE, 256 | start);
    assert(profiles_apply(PP_BLE, 256 | start) == home);
    profiles_input(PP_BLE, 16);
    assert(profiles_apply(PP_BLE,16) == 32);
    profiles_disconnect(PP_BLE);
    connect_pad(PP_BLE, "two");
    assert(profiles_request(PP_BLE, &b) == 1 && !b.saved);
    assert(profiles_apply(PP_BLE,16) == 16);
    strcpy(b.name, "Q36");
    b.map[17] = 4;
    assert(profiles_request(PP_SAVE, &b) == 1);
    profiles_tick();
    profiles_input(PP_BLE, 1u << 17);
    assert(profiles_apply(PP_BLE,FOIL_HOLD_PLAY) == 16);
    connect_pad(PP_USB, "dongle");
    assert(profiles_request(PP_USB, &usb) == 1 && usb.shared);
    strcpy(usb.name, "Y04");
    usb.deadzone = 255;
    assert(profiles_request(PP_SAVE, &usb) == -2);
    usb.deadzone = 60;
    usb.map[10] = 8;
    assert(profiles_request(PP_SAVE, &usb) == 1);
    profiles_tick();
    profiles_disconnect(PP_USB);
    assert(!profiles_deadzone(PP_USB));
    connect_pad(PP_USB, "dongle");
    assert(profiles_deadzone(PP_USB) == 60 && !profiles_deadzone(PP_BLE));
    profiles_input(PP_USB, 1024);
    assert((profiles_apply(PP_USB,1024) | profiles_apply(PP_BLE,FOIL_HOLD_PLAY)) == 272);
    profiles_disconnect(PP_BLE);
    connect_pad(PP_BLE, "one");
    assert(profiles_request(PP_BLE, &a) == 1 && a.saved && !strcmp(a.name,"Xbox"));
    profiles_input(PP_BLE, 16);
    assert(profiles_apply(PP_BLE,16) == 32);
    int n = 0;
    while (profiles_request(PP_NEXT, &item) == 1) assert(++n <= 3);
    assert(n == 3);
    strcpy(a.name, "Renamed");
    assert(profiles_request(PP_SAVE,&a) == 1);
    profiles_tick();
    assert(profiles_request(PP_BLE,&item) == 1 && !strcmp(item.name,"Renamed"));
    char path[100] = "./config/gamepads/";
    for (int i=0; i<8; i++) sprintf(path + strlen(path), "%02x", a.id[i]);
    strcat(path, ".p0");
    FILE *bad = fopen(path,"wb");
    assert(bad && fputs("partial",bad) >= 0 && fclose(bad) == 0);
    profiles_disconnect(PP_BLE);
    connect_pad(PP_BLE,"one");
    assert(profiles_request(PP_BLE,&item)==1 && !strcmp(item.name,"Xbox"));
    a.map[0] = 31;
    assert(profiles_request(PP_SAVE,&a) == -2);
    card = false;
    profiles_tick();
    assert(profiles_request(PP_SAVE,&b) == -1);
    assert(profiles_apply(PP_USB,1024) == 1024);
    card = true;
    profiles_tick();
    assert(profiles_apply(PP_USB,1024) == 256);
    assert(profiles_request(PP_EXPORT,&usb)==1);
    foil_profile_t custom=usb;
    custom.deadzone=75;custom.map[10]=5;
    assert(profiles_scoped(PP_GAME_SAVE,&custom,"A.rom")==1);
    profiles_game("A.rom"); profiles_tick();
    assert(profiles_deadzone(PP_USB)==75 && profiles_apply(PP_USB,1024)==32);
    profiles_game("B.rom"); profiles_tick();
    assert(profiles_apply(PP_USB,1024)==256);
    assert(profiles_scoped(PP_GAME_READ,&custom,"B.rom")==0);
    assert(profiles_scoped(PP_GAME_DELETE,&custom,"A.rom")==1);
    assert(profiles_request(PP_IMPORT,&custom)==1 && custom.map[10]==usb.map[10]);
    profiles_game(""); profiles_tick();
    puts("PASS per-game mapping, default fallback and SD export / import");
    assert(profiles_request(PP_DELETE,&usb) == 1);
    profiles_tick();
    assert(profiles_apply(PP_USB,1024) == 1024);
    assert(profiles_request(PP_DELETE,&b) == 1);
    assert(profiles_request(PP_DELETE,&item) == 1);
    memset(&item,0,sizeof item);
    assert(profiles_request(PP_NEXT,&item) == 0);
    uint8_t sum[32], bytes[] = {1,2,3};
    assert(!profiles_trusted(bytes,3));
    foil_sha256_t hash;
    foil_sha256_begin(&hash);
    foil_sha256_add(&hash,bytes,3);
    foil_sha256_end(&hash,sum);
    FILE *f = fopen("config/pad-manager.sha","wb");
    assert(f && fwrite(sum,1,32,f)==32 && !fclose(f));
    assert(profiles_trusted(bytes,3));
    bytes[0]++;
    assert(!profiles_trusted(bytes,3));
    puts("PASS: reconnect, same-name swap, USB+BLE, list, rename, short write, invalid map, SD removal, delete, editor digest");
}
