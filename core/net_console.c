#include "net_console.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "hub.h"

/* A screen test links a stand-in for hub.h, which has no networks to join. hub.c replaces this. */
__attribute__((weak)) void foil_net_join(const char *name, const char *password) { (void) name, (void) password; }

static void status(char *reply, int size)
{
    static const char *const wifi[] = {"none", "setup", "joining", "up", "failed", "asleep", "off"};
    static const char *const hub[] = {"none", "asking", "waiting", "ready", "denied", "unreachable"};
    static const char *const store[] = {"idle", "loading", "ready", "failed"};
    int sent, same;
    foil_store_asked(&sent, &same);
    snprintf(reply, (size_t) size, "NET wifi=%s name=%s hub=%s code=%s store=%s count=%d getting=%d progress=%d lists=%d same=%d",
             wifi[foil_wifi_state()], foil_wifi_name(), hub[foil_hub_state()], foil_hub_pair_code(),
             store[foil_store_state()], foil_store_count(), foil_store_getting(), foil_store_progress(), sent, same);
}

bool foil_net_command(const char *line, char *reply, int size)
{
    if (!strcmp(line, "net")) {
        status(reply, size);
        return true;
    }
    if (!strncmp(line, "wifi ", 5)) {
        char name[33] = "";
        const char *password = strchr(line + 5, ' ');
        const int length = password ? (int) (password - (line + 5)) : (int) strlen(line + 5);
        snprintf(name, sizeof name, "%.*s", length, line + 5);
        foil_net_join(name, password ? password + 1 : "");
        snprintf(reply, (size_t) size, "OK wifi");
        return true;
    }
    if (!strncmp(line, "hub ", 4)) foil_hub_set_address(line + 4);
    else if (!strcmp(line, "pair")) foil_hub_pair_begin();
#ifdef FOIL_TABLET
    else if (!strcmp(line, "look")) foil_wifi_look();
    else if (!strcmp(line, "seen")) printf("SEEN state=%d count=%d\n", (int) foil_wifi_looking(), foil_wifi_seen_count()); /* no names: they tell where one lives */
#endif
    else if (!strcmp(line, "setup")) foil_wifi_setup_begin();
    else if (!strcmp(line, "setup off")) foil_wifi_setup_end();
    else if (!strcmp(line, "store")) foil_store_refresh();
    else if (!strncmp(line, "get ", 4)) {
        if (!foil_store_get(atoi(line + 4))) {
            snprintf(reply, (size_t) size, "refused %s", foil_hub_error());
            return true;
        }
    } else return false;
    snprintf(reply, (size_t) size, "OK %s", line);
    return true;
}
