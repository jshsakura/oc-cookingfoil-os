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
    connect_pad(PP_BLE, "one");
    profiles_editing(true);
    assert(!profiles_apply(PP_BLE, FOIL_HOLD_HOME));
    profiles_editing(false);
    assert(profiles_apply(PP_BLE, FOIL_HOLD_HOME) == FOIL_HOLD_HOME);
    assert(profiles_request(PP_BLE, &a) == 1 && !a.saved);
    strcpy(a.name, "Xbox");
    a.map[4] = 5; a.map[5] = 4;
    assert(profiles_request(PP_SAVE, &a) == 1);
    profiles_tick();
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
    usb.map[10] = 8;
    assert(profiles_request(PP_SAVE, &usb) == 1);
    profiles_tick();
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
