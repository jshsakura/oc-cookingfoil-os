/* The radio and USB tasks only publish inputs. The UI loads on attachment.
 * Only the foreground editor and the UI ever touch the card. */
#include "pad_profiles.h"
#include "port.h"
#include "pad.h"
#include "sha256.h"
#include <dirent.h>
#include <errno.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
#ifdef _WIN32
#include <direct.h>
#include <io.h>
#define mkdir(path, mode) _mkdir(path)
#define fsync _commit
#endif

_Static_assert(sizeof(foil_profile_t) == 120, "profile ABI");
static pthread_mutex_t disk = PTHREAD_MUTEX_INITIALIZER, live = PTHREAD_MUTEX_INITIALIZER;
static foil_profile_t active[2];
static bool home_latched[2];
static atomic_uint raw[2], zone[2];
unsigned profiles_deadzone(int bus) { return atomic_load(&zone[bus]); }
static atomic_bool pending, editing;
static bool mounted;

static bool empty(const uint8_t *id) { return !memcmp(id, (uint8_t[8]){0}, 8); }
static void digest(const void *data, size_t n, uint8_t out[32])
{
    foil_sha256_t hash;
    foil_sha256_begin(&hash);
    foil_sha256_add(&hash, data, n);
    foil_sha256_end(&hash, out);
}

/* The owner installs a matching program digest on the SD. Merely declaring
 * a permission or copying an app's name cannot grant another app access. */
static bool trusted_program(const uint8_t *program, size_t size,const char *file)
{
    const char *root = port_card_dir();
    if (!root) return false;
    char path[128];
    snprintf(path, sizeof path, "%s/config/%s", root,file);
    FILE *f = fopen(path, "rb");
    if (!f) return false;
    uint8_t want[32], got[32];
    bool ok = fread(want, 1, 32, f) == 32 && fgetc(f) == EOF;
    fclose(f);
    digest(program, size, got);
    return ok && !memcmp(want, got, 32);
}

bool profiles_trusted(const uint8_t *program, size_t size)
{
    return trusted_program(program,size,"pad-manager.sha");
}

bool viewer_trusted(const uint8_t *program, size_t size)
{
    return trusted_program(program,size,"image-viewer.sha");
}

void profiles_connect(int bus, const void *key, size_t size, const void *extra, size_t count, const char *name, bool shared)
{
    foil_profile_t p = {.bus = bus, .shared = shared};
    foil_sha256_t hash;
    uint8_t id[32];
    foil_sha256_begin(&hash);
    foil_sha256_add(&hash, &p.bus, 1);
    foil_sha256_add(&hash, key, size);
    if (count) foil_sha256_add(&hash, extra, count);
    foil_sha256_end(&hash, id);
    memcpy(p.id, id, 8);
    snprintf(p.device, sizeof p.device, "%s", name);
    for (int i = 0; i < PP_KEYS; i++) p.map[i] = i < 15 ? i : PP_NONE;
    pthread_mutex_lock(&live);
    active[bus] = p;
    atomic_store(&zone[bus], 0);
    atomic_store(&raw[bus], 0);
    home_latched[bus] = false;
    pthread_mutex_unlock(&live);
    atomic_store(&pending, true);
}

void profiles_disconnect(int bus)
{
    pthread_mutex_lock(&live);
    atomic_store(&zone[bus], 0);
    memset(&active[bus], 0, sizeof active[bus]);
    home_latched[bus] = false;
    atomic_store(&raw[bus], 0);
    pthread_mutex_unlock(&live);
}

void profiles_input(int bus, uint32_t mask) { atomic_store(&raw[bus], mask); }

/* In the editor the pad HOME key is a binding candidate. The board
 * button and the touchscreen system key remain available to leave it. */
void profiles_editing(bool on) { atomic_store(&editing, on); }

uint32_t profiles_apply(int bus, uint32_t fallback)
{
    pthread_mutex_lock(&live);
    const foil_profile_t *p = &active[bus];
    uint32_t result = fallback;
    if (p->saved) {
        uint32_t bits = atomic_load(&raw[bus]);
        result = fallback & ~0x7fffu;
        if (p->map[17] != PP_NONE) result &= ~FOIL_HOLD_PLAY;
        if (p->map[18] != PP_NONE) result &= ~FOIL_HOLD_PREV;
        if (p->map[19] != PP_NONE) result &= ~FOIL_HOLD_NEXT;
        for (int i = 0; i < PP_KEYS; i++)
            if ((bits & (1u << i)) && p->map[i] < 15) result |= 1u << p->map[i];
    }
    /* The KM pad sends Consumer Home for its physical START. Respect an
     * explicit reassignment, otherwise let that key participate in the chord. */
    if (bus == PP_BLE && (result & FOIL_HOLD_HOME) && !strcmp(p->device, "Q36 Pro for KM") &&
        (!p->saved || p->map[14] == 14) && (atomic_load(&raw[bus]) & FOIL_HOLD_HOME))
        result = (result & ~FOIL_HOLD_HOME) | FOIL_HOLD_START;

    /* Resolve after remapping, before combining the two controllers. A long
     * SELECT lead is valid. Do not leak either button on staggered release. */
    const uint32_t pair = FOIL_HOLD_SELECT | FOIL_HOLD_START;
    if ((result & pair) == pair) {
        home_latched[bus] = true;
        result = (result & ~pair) | FOIL_HOLD_HOME;
    } else if (!(result & pair)) home_latched[bus] = false;
    else if (home_latched[bus]) result &= ~pair;
    pthread_mutex_unlock(&live);
    return atomic_load(&editing) ? result & ~FOIL_HOLD_HOME : result;
}

static bool valid(const foil_profile_t *p)
{
    if (p->deadzone && p->deadzone != 30 && p->deadzone != 60 && p->deadzone != 75) return false;
    if (empty(p->id) || p->bus > PP_USB || !p->name[0] || p->name[39] || p->device[39]) return false;
    for (int i = 0; i < PP_KEYS; i++) if (p->map[i] != PP_NONE && p->map[i] >= 15) return false;
    return true;
}

/* Two alternating records. A short write cannot destroy the last good mapping. */
typedef struct { uint32_t version, serial; foil_profile_t pad; uint8_t check[32]; } record_t;

static void filename(char path[160], const char *dir, const uint8_t *id, int side)
{
    char hex[17];
    for (int i = 0; i < 8; i++) snprintf(hex + 2*i, 3, "%02x", id[i]);
    snprintf(path, 160, "%s/%s.p%d", dir, hex, side);
}

static int read_record(const char *dir, const uint8_t *id, record_t *best)
{
    best->serial = 0;
    int result = 0;
    for (int i = 0; i < 2; i++) {
        char path[160];
        filename(path, dir, id, i);
        FILE *f = fopen(path, "rb");
        if (!f) {
            if (errno != ENOENT) return -1;
            continue;
        }
        record_t r;
        bool ok = fread(&r, sizeof r, 1, f) == 1;
        fclose(f);
        if (!best->serial) result = -1;
        if (!ok || r.version != 1 || !r.serial || (r.serial & 1) != i ||
            memcmp(r.pad.id, id, 8) || !valid(&r.pad)) continue;
        uint8_t sum[32];
        digest(&r, offsetof(record_t, check), sum);
        if (memcmp(sum, r.check, 32)) continue;
        if (r.serial > best->serial) *best = r;
        result = 1;
    }
    return result;
}

static int store(const char *dir, foil_profile_t *p, uint32_t serial)
{
    if (mkdir(dir, 0775) && errno != EEXIST) return -1;
    record_t r = {.version = 1, .serial = serial + 1, .pad = *p};
    if (!r.serial) return -1;
    r.pad.down = 0;
    r.pad.saved = 1;
    digest(&r, offsetof(record_t, check), r.check);
    char path[160];
    filename(path, dir, p->id, r.serial & 1);
    FILE *f = fopen(path, "wb");
    if (!f) return -1;
    bool ok = fwrite(&r, sizeof r, 1, f) == 1 && fflush(f) == 0 && fsync(fileno(f)) == 0;
    if (fclose(f) || !ok) return -1;
    record_t verify;
    return read_record(dir, p->id, &verify) == 1 && verify.serial == r.serial ? 1 : -1;
}

static int next(const char *dir, foil_profile_t *p)
{
    /* Page by opaque ID. No permanent in-memory directory. */
    DIR *d = opendir(dir);
    if (!d) return errno == ENOENT ? 0 : -1;
    uint8_t best[8] = {0};
    struct dirent *entry;
    while ((entry = readdir(d))) {
        const char *s = entry->d_name;
        if (strlen(s) != 19 || s[16] != '.' || (s[17] != 'p' && s[17] != 'P') ||
            (s[18] != '0' && s[18] != '1')) continue;
        uint8_t id[8];
        int i = 0;
        for (; i < 8; i++) {
            unsigned v;
            if (sscanf(s + 2*i, "%2x", &v) != 1) break;
            id[i] = v;
        }
        if (i == 8 && memcmp(id, p->id, 8) > 0 && (empty(best) || memcmp(id, best, 8) < 0)) memcpy(best, id, 8);
    }
    closedir(d);
    if (empty(best)) return 0;
    record_t r;
    if (read_record(dir, best, &r) != 1) return -1;
    *p = r.pad;
    return 1;
}

static char running_game[112];
void profiles_game(const char *game)
{
    if (!strcmp(running_game, game)) return;
    snprintf(running_game,sizeof running_game,"%s",game);
    atomic_store(&pending,true);
}
static bool scoped_path(char dir[128],const char *root,const char *game)
{
    uint8_t h[32];
    digest(game,strlen(game),h);
    return snprintf(dir,128,"%s/config/gamepads/g%02x%02x%02x%02x%02x%02x%02x%02x",
                    root,h[0],h[1],h[2],h[3],h[4],h[5],h[6],h[7])<128;
}
void profiles_tick(void)
{
    const char *root = port_card_dir();
    if (!atomic_exchange(&pending, false) && mounted == (root != NULL)) return;
    mounted = root != NULL;
    pthread_mutex_lock(&disk);
    for (int i = 0; i < 2; i++) {
        pthread_mutex_lock(&live);
        foil_profile_t p = active[i];
        pthread_mutex_unlock(&live);
        if (empty(p.id)) continue;
        record_t r;
        char dir[128];
        if (root) snprintf(dir, sizeof dir, "%s/config/gamepads", root);
        bool found = root && read_record(dir, p.id, &r) == 1 && r.pad.bus == i;
        if(root && running_game[0] && scoped_path(dir,root,running_game)){
            record_t g;
            if(read_record(dir,p.id,&g)==1 && g.pad.bus==i){r=g;found=true;}
        }
        pthread_mutex_lock(&live);
        foil_profile_t *a = &active[i];
        if (!memcmp(a->id, p.id, 8)) {
            a->saved = found;
            a->deadzone = found ? r.pad.deadzone : 0;
            atomic_store(&zone[i], a->deadzone);
            if (found) {
                memcpy(a->map, r.pad.map, PP_KEYS);
                memcpy(a->name, r.pad.name, sizeof a->name);
            } else {
                memset(a->name, 0, sizeof a->name);
                for (int j = 0; j < PP_KEYS; j++) a->map[j] = j < 15 ? j : PP_NONE;
            }
        }
        pthread_mutex_unlock(&live);
    }
    pthread_mutex_unlock(&disk);
}

static int change(const char *dir, int op, foil_profile_t *p)
{
    if (op == PP_NEXT) return next(dir, p);
    if ((op != PP_SAVE && op != PP_DELETE) || !valid(p)) return -2;
    record_t old;
    int exists = read_record(dir, p->id, &old);
    if (exists < 0) return -1;
    if (op == PP_DELETE) {
        if (!exists) return 0;
        char path[160];
        for (int i = 0; i < 2; i++) {
            filename(path, dir, p->id, (old.serial + 1 + i) & 1);
            if (unlink(path) && errno != ENOENT) return -1;
        }
    } else {
        pthread_mutex_lock(&live);
        foil_profile_t a = active[p->bus];
        pthread_mutex_unlock(&live);
        if (memcmp(a.id, p->id, 8)) {
            if (!exists || p->bus != old.pad.bus) return -4;
            a = old.pad;
        }
        memcpy(a.name, p->name, sizeof a.name);
        a.deadzone = p->deadzone;
        memcpy(a.map, p->map, PP_KEYS);
        if (store(dir, &a, old.serial) != 1) return -1;
        p->saved = 1;
    }
    atomic_store(&pending, true);
    return 1;
}

/* Saved game overrides and manual SD snapshots use the same checksummed
 * alternating records as the default mapping. Never store pairing secrets. */
int profiles_scoped(int op, foil_profile_t *p, const char *game)
{
    const char *root=port_card_dir();
    if(!root)return -1;
    if(!valid(p))return -2;
    char base[128],dir[128];
    if(snprintf(base,sizeof base,"%s/config/gamepads",root)>=sizeof base)return -1;
    if(op==PP_EXPORT || op==PP_IMPORT){
        if(snprintf(dir,sizeof dir,"%s/config/gamepads/backup",root)>=sizeof dir)return -1;
    }else if(!game || !*game || !scoped_path(dir,root,game))return -2;
    pthread_mutex_lock(&disk);
    record_t item;
    int rc=read_record(dir,p->id,&item);
    if(rc==1 && item.pad.bus!=p->bus)rc=-2;
    if(rc>=0){
        if(op==PP_GAME_READ || op==PP_IMPORT){
            if(rc==1)*p=item.pad;
        }else if(op==PP_GAME_DELETE)rc=change(dir,PP_DELETE,p);
        else if(op==PP_EXPORT || op==PP_GAME_SAVE){
            if(mkdir(base,0775) && errno!=EEXIST)rc=-1;
            else if(op==PP_EXPORT)rc=store(dir,p,item.serial);
            else {
                record_t def;
                int state=read_record(base,p->id,&def);
                if(state==1 && def.pad.bus==p->bus)rc=store(dir,p,item.serial);
                else rc=-4;
            }
        }else rc=-2;
    }
    pthread_mutex_unlock(&disk);
    if(rc==1 && op==PP_GAME_SAVE)atomic_store(&pending,true);
    return rc;
}

int profiles_request(int op, foil_profile_t *p)
{
    if(op==PP_EXPORT || op==PP_IMPORT)return profiles_scoped(op,p,NULL);
    if (op == PP_BLE || op == PP_USB) {
        pthread_mutex_lock(&live);
        *p = active[op];
        p->down = atomic_load(&raw[op]) & ((1u << PP_KEYS) - 1);
        pthread_mutex_unlock(&live);
        return !empty(p->id);
    }
    const char *root = port_card_dir();
    if (!root) return -1;
    char dir[128];
    snprintf(dir, sizeof dir, "%s/config/gamepads", root);
    pthread_mutex_lock(&disk);
    int result = change(dir, op, p);
    pthread_mutex_unlock(&disk);
    return result;
}
