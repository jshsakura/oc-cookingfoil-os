/*
 * The files of this device, as a computer sees them over USB.
 *
 * TinyUSB moves the packets and keeps the order of an MTP operation. This file answers
 * the operations. MTP names files by number, a file system names them by path, and the
 * table below holds the two together for as long as the computer is looking: an entry is
 * a parent and a name, added when first seen and never renumbered, and a path is built
 * by walking up from it.
 *
 * Everything here runs on the USB task and uses plain file calls on port_data_dir(), so
 * the device's own file system is the only thing that ever touches the flash. Nothing
 * here calls the interface or the library; foil_mtp_changed() is how they hear of it.
 *
 * What keeps the files whole while a game runs and saves beside this:
 *   - FatFs takes the volume's lock for every call, and with CONFIG_FATFS_FS_LOCK (see
 *     ../sdkconfig.defaults) it refuses to delete, rename or overwrite a file that
 *     another thread holds open. The computer is then told the file is busy.
 *   - A file on its way in is written under a name of its own and takes its real name
 *     only when all of it has arrived. A cable pulled halfway leaves the old file as it
 *     was, and the library never lists half a game.
 *   - The settings folder is not shown at all, and the folders the system itself made
 *     cannot be removed or renamed from outside.
 */
#include "mtp.h"

#include <dirent.h>
#include <errno.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#include "app.h"
#include "port.h"
#include "tusb.h"

#define STORAGE 0x00010001u /* physical 1, logical 1 */
#define TOP 0xFFFFFFFFu     /* how a computer says "the top folder"; the table says 0 */
#define NODES 1024
#define NAME_SIZE 128 /* bytes of UTF-8 with the end: 42 Korean letters */
#define PATH_SIZE 512
#define DEPTH 10
#define HEADER ((uint32_t) sizeof(mtp_container_header_t))
/* A list has to fit the one buffer whole; the class code has no way to continue one. */
#define LIST_MAX ((CFG_TUD_MTP_EP_BUFSIZE - HEADER - 8u) / 4u)
/* Where a file waits until all of it is here. Names with a dot in front are never shown. */
#define PART ".mtp.part"
/* How long the computer must have been quiet before the library looks again. */
#define QUIET_MS 1500u

#define MAKER "CookingFoil"
#define MODEL "CookingFoil OS"

typedef struct {
    uint32_t parent; /* 0 for the top folder */
    bool used, is_dir;
    char name[NAME_SIZE];
} node_t;

static node_t *nodes;
static const char *root;
static bool session;

/* The one file on its way in or out. MTP does one thing at a time. */
static struct {
    FILE *file;
    uint32_t size;   /* bytes this operation moves */
    uint32_t done;   /* bytes of an incoming file written so far */
    uint32_t handle; /* the object the computer announced and has yet to send; 0 for none */
    uint32_t told;   /* the size it announced for it */
    bool begun;      /* the first packet of an incoming file, the one with the header, was seen */
    bool failed;
} move;

/* What the data of the running operation came to; the answer is sent when it is all in. */
static uint16_t result;
static uint32_t told_parent, made, renamed;

static atomic_bool dirty;
static atomic_uint stirred_ms;

static unsigned now_ms(void) { return (unsigned) (port_us() / 1000); }
static void busy(void) { atomic_store(&stirred_ms, now_ms()); }

static void touched(void)
{
    busy();
    atomic_store(&dirty, true);
}

bool foil_mtp_changed(void)
{
    if (!atomic_load(&dirty) || now_ms() - atomic_load(&stirred_ms) < QUIET_MS) return false;
    return atomic_exchange(&dirty, false);
}

/* MTP writes UTF-16, the file system takes UTF-8. False when it does not fit. */
static bool to_utf8(const uint16_t *in, size_t count, char *out, size_t cap)
{
    size_t o = 0;
    for (size_t i = 0; i < count && in[i]; i++) {
        uint32_t c = in[i];
        if (c >= 0xD800 && c <= 0xDBFF && i + 1 < count && in[i + 1] >= 0xDC00 && in[i + 1] <= 0xDFFF) {
            c = 0x10000u + ((c - 0xD800u) << 10) + (in[i + 1] - 0xDC00u);
            i++;
        }
        const size_t n = c < 0x80 ? 1 : c < 0x800 ? 2 : c < 0x10000 ? 3 : 4;
        if (o + n >= cap) return false;
        if (n == 1) out[o++] = (char) c;
        else {
            static const uint8_t lead[] = {0, 0, 0xC0, 0xE0, 0xF0};
            out[o++] = (char) (lead[n] | (c >> (6 * (n - 1))));
            for (size_t k = n - 1; k-- > 0;) out[o++] = (char) (0x80 | ((c >> (6 * k)) & 0x3F));
        }
    }
    out[o] = 0;
    return true;
}

static void to_utf16(const char *in, uint16_t *out, size_t cap)
{
    size_t o = 0;
    for (size_t i = 0; in[i] && o + 2 < cap;) {
        const uint8_t c = (uint8_t) in[i];
        uint32_t point = c;
        int more = 0;
        if ((c & 0xE0) == 0xC0) point = c & 0x1F, more = 1;
        else if ((c & 0xF0) == 0xE0) point = c & 0x0F, more = 2;
        else if ((c & 0xF8) == 0xF0) point = c & 0x07, more = 3;
        i++;
        for (; more > 0 && ((uint8_t) in[i] & 0xC0) == 0x80; more--) point = (point << 6) | ((uint8_t) in[i++] & 0x3F);
        if (c >= 0x80 && (c & 0xC0) == 0x80) continue; /* a stray byte from the middle of a letter */
        if (point >= 0x10000) {
            point -= 0x10000u;
            out[o++] = (uint16_t) (0xD800u + (point >> 10));
            out[o++] = (uint16_t) (0xDC00u + (point & 0x3FF));
        } else {
            out[o++] = (uint16_t) point;
        }
    }
    out[o] = 0;
}

/* One MTP string from what the computer sent: a count, then that many 16-bit letters. */
static bool read_string(const uint8_t *in, uint32_t have, char *out, size_t cap)
{
    if (have < 1 || have < 1u + 2u * in[0]) return false;
    uint16_t wide[256];
    memcpy(wide, in + 1, 2u * in[0]);
    return to_utf8(wide, in[0], out, cap);
}

static node_t *node_at(uint32_t handle)
{
    if (handle == 0 || handle > NODES || !nodes[handle - 1].used) return NULL;
    return &nodes[handle - 1];
}

static uint32_t node_find(uint32_t parent, const char *name)
{
    for (uint32_t i = 0; i < NODES; i++) {
        if (nodes[i].used && nodes[i].parent == parent && !strcmp(nodes[i].name, name)) return i + 1;
    }
    return 0;
}

/* The number of this name in this folder, new or the one it already had. 0 when the table is full. */
static uint32_t node_intern(uint32_t parent, const char *name, bool is_dir)
{
    const uint32_t known = node_find(parent, name);
    if (known) {
        nodes[known - 1].is_dir = is_dir;
        return known;
    }
    for (uint32_t i = 0; i < NODES; i++) {
        if (nodes[i].used) continue;
        nodes[i].used = true;
        nodes[i].parent = parent;
        nodes[i].is_dir = is_dir;
        snprintf(nodes[i].name, sizeof nodes[i].name, "%s", name);
        return i + 1;
    }
    return 0;
}

static void node_forget(uint32_t handle)
{
    node_t *n = node_at(handle);
    if (!n) return;
    for (uint32_t i = 0; i < NODES; i++) {
        if (nodes[i].used && nodes[i].parent == handle) node_forget(i + 1);
    }
    memset(n, 0, sizeof *n);
}

static bool is_top(uint32_t handle) { return handle == 0 || handle == TOP; }

static bool node_path(uint32_t handle, char *out, size_t cap)
{
    const char *parts[DEPTH];
    int depth = 0;
    for (uint32_t h = handle; !is_top(h);) {
        const node_t *n = node_at(h);
        if (!n || depth >= DEPTH) return false;
        parts[depth++] = n->name;
        h = n->parent;
    }
    size_t at = (size_t) snprintf(out, cap, "%s", root);
    while (depth-- > 0 && at < cap) at += (size_t) snprintf(out + at, cap - at, "/%s", parts[depth]);
    return at < cap;
}

/* Settings hold the Wi-Fi password and are no business of whatever the cable leads to. */
static bool hidden(uint32_t parent, const char *name) { return parent == 0 && (!strcasecmp(name, "config") || !strcasecmp(name, "shell")); }

/* The folders the system made for itself at the top. */
static bool fixed(const node_t *n)
{
    return n->parent == 0 && n->is_dir && (!strcasecmp(n->name, "games") || !strcasecmp(n->name, "saves"));
}

static bool name_fits(uint32_t parent, const char *name)
{
    return name[0] && name[0] != '.' && !strchr(name, '/') && !strchr(name, '\\') && !hidden(parent, name);
}

static bool exists(const char *path)
{
    struct stat st;
    return stat(path, &st) == 0;
}

static void part_path(char *out, size_t cap) { snprintf(out, cap, "%s/" PART, root); }

static void move_close(void)
{
    if (move.file) fclose(move.file);
    move.file = NULL;
}

/* Gives up a file that was announced or half received. */
static void move_drop(void)
{
    char path[PATH_SIZE];
    move_close();
    part_path(path, sizeof path);
    remove(path);
    if (move.handle && node_path(move.handle, path, sizeof path) && !exists(path)) node_forget(move.handle);
    move.handle = 0;
}

void mtp_store_reset(void)
{
    if (!nodes) return;
    move_drop();
    session = false;
}

bool mtp_store_open(void)
{
    if (nodes) return true;
    /* 136 KB; an allocation this size comes from the big memory. */
    nodes = calloc(NODES, sizeof *nodes);
    if (!nodes) return false;
    root = port_data_dir();
    move_drop(); /* what a transfer left when the power went */
    return true;
}

/* Removes a file, or a folder with all that is in it. `path` is used as the workspace. */
static bool remove_tree(char *path, size_t cap, int depth)
{
    struct stat st;
    if (stat(path, &st) != 0) return false;
    if (!S_ISDIR(st.st_mode)) return unlink(path) == 0;
    if (depth >= DEPTH) return false;
    const size_t base = strlen(path);
    bool ok = true;
    /* A folder is read again after every removal, so no folder stays open while the one below is emptied. */
    for (;;) {
        DIR *d = opendir(path);
        if (!d) return false;
        const struct dirent *e;
        bool found = false;
        while ((e = readdir(d)) != NULL) {
            if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, "..")) continue;
            found = snprintf(path + base, cap - base, "/%s", e->d_name) < (int) (cap - base);
            if (!found) ok = false;
            break;
        }
        closedir(d);
        if (!found) break;
        if (!remove_tree(path, cap, depth + 1)) ok = false;
        path[base] = 0;
        if (!ok) return false;
    }
    path[base] = 0;
    return ok && rmdir(path) == 0;
}

static uint16_t format_of(const char *name, bool is_dir)
{
    if (is_dir) return MTP_OBJ_FORMAT_ASSOCIATION;
    const char *dot = strrchr(name, '.');
    if (dot && !strcasecmp(dot, ".txt")) return MTP_OBJ_FORMAT_TEXT;
    if (dot && !strcasecmp(dot, ".png")) return MTP_OBJ_FORMAT_PNG;
    return MTP_OBJ_FORMAT_UNDEFINED;
}

/* "YYYYMMDDThhmmss". A clock that was never set gives 1970, which is wrong and harmless. */
static void date_of(time_t t, char *out, size_t cap)
{
    struct tm tm;
    localtime_r(&t, &tm);
    strftime(out, cap, "%Y%m%dT%H%M%S", &tm);
}

static void add_text(mtp_container_info_t *io, const char *text)
{
    uint16_t wide[NAME_SIZE];
    to_utf16(text, wide, NAME_SIZE);
    (void) mtp_container_add_string(io, wide);
}

/* The entries of one folder, appended to `out`. */
static void list_folder(uint32_t parent, uint32_t *out, uint32_t *count)
{
    char path[PATH_SIZE];
    if (!node_path(parent, path, sizeof path)) return;
    DIR *d = opendir(path);
    if (!d) return;
    const struct dirent *e;
    while ((e = readdir(d)) != NULL && *count < LIST_MAX) {
        if (e->d_name[0] == '.' || strlen(e->d_name) >= NAME_SIZE || hidden(parent, e->d_name)) continue;
        const uint32_t h = node_intern(parent, e->d_name, e->d_type == DT_DIR);
        if (h) out[(*count)++] = h;
    }
    closedir(d);
}

/* ---- operations: each returns 0 when data follows, else the answer to send now ---- */

typedef tud_mtp_cb_data_t call_t;

static int32_t op_device_info(call_t *cb)
{
    mtp_container_info_t *io = &cb->io_container;
    /* The class code has put the lists of what is supported in already; the names follow. */
    (void) mtp_container_add_cstring(io, MAKER);
    (void) mtp_container_add_cstring(io, MODEL);
    (void) mtp_container_add_cstring(io, FOIL_VERSION);
    (void) mtp_container_add_cstring(io, mtp_serial());
    tud_mtp_data_send(io);
    return 0;
}

static int32_t op_open(call_t *cb)
{
    (void) cb;
    if (session) return MTP_RESP_SESSION_ALREADY_OPEN;
    /* Numbers hold for one session; a new one starts from an empty table. */
    move_drop();
    memset(nodes, 0, NODES * sizeof *nodes);
    session = true;
    return MTP_RESP_OK;
}

static int32_t op_close(call_t *cb)
{
    (void) cb;
    mtp_store_reset();
    return MTP_RESP_OK;
}

static int32_t op_storage_ids(call_t *cb)
{
    const uint32_t ids[] = {STORAGE};
    (void) mtp_container_add_auint32(&cb->io_container, 1, ids);
    tud_mtp_data_send(&cb->io_container);
    return 0;
}

static int32_t op_storage_info(call_t *cb)
{
    if (cb->command_container->params[0] != STORAGE) return MTP_RESP_INVALID_STORAGE_ID;
    uint64_t total = 0, free_bytes = 0;
    port_storage_usage(&total, &free_bytes);
    mtp_container_info_t *io = &cb->io_container;
    /* Fixed: the storage is part of the device and cannot be taken out. */
    (void) mtp_container_add_uint16(io, MTP_STORAGE_TYPE_FIXED_RAM);
    (void) mtp_container_add_uint16(io, MTP_FILESYSTEM_TYPE_GENERIC_HIERARCHICAL);
    (void) mtp_container_add_uint16(io, MTP_ACCESS_CAPABILITY_READ_WRITE);
    (void) mtp_container_add_uint64(io, total);
    (void) mtp_container_add_uint64(io, free_bytes);
    (void) mtp_container_add_uint32(io, 0xFFFFFFFFu); /* room counted in files: not known */
    (void) mtp_container_add_cstring(io, MAKER);
    (void) mtp_container_add_cstring(io, "foil");
    tud_mtp_data_send(io);
    return 0;
}

static int32_t op_device_prop(call_t *cb)
{
    const mtp_container_command_t *cmd = cb->command_container;
    mtp_container_info_t *io = &cb->io_container;
    if (cmd->params[0] != MTP_DEV_PROP_DEVICE_FRIENDLY_NAME) return MTP_RESP_DEVICE_PROP_NOT_SUPPORTED;
    if (cmd->header.code == MTP_OP_GET_DEVICE_PROP_DESC) {
        const mtp_device_prop_desc_header_t head = {
            .device_property_code = MTP_DEV_PROP_DEVICE_FRIENDLY_NAME, .datatype = MTP_DATA_TYPE_STR, .get_set = MTP_MODE_GET};
        (void) mtp_container_add_raw(io, &head, sizeof head);
        (void) mtp_container_add_cstring(io, MODEL); /* as made */
        (void) mtp_container_add_cstring(io, MODEL); /* now */
        (void) mtp_container_add_uint8(io, 0);       /* no list of choices */
    } else {
        (void) mtp_container_add_cstring(io, MODEL);
    }
    tud_mtp_data_send(io);
    return 0;
}

static int32_t op_handles(call_t *cb)
{
    const mtp_container_command_t *cmd = cb->command_container;
    const uint32_t parent = cmd->params[2];
    if (cmd->params[0] != TOP && cmd->params[0] != STORAGE) return MTP_RESP_INVALID_STORAGE_ID;
    if (cmd->params[1] != 0) return MTP_RESP_SPECIFICATION_BY_FORMAT_UNSUPPORTED;
    if (!is_top(parent) && !(node_at(parent) && node_at(parent)->is_dir)) return MTP_RESP_INVALID_PARENT_OBJECT;

    uint32_t *list = malloc(LIST_MAX * sizeof *list);
    if (!list) return MTP_RESP_GENERAL_ERROR;
    uint32_t count = 0;
    list_folder(is_top(parent) ? 0 : parent, list, &count);
    /* Asked with 0, the answer is everything there is: each folder found adds its own. */
    for (uint32_t i = 0; parent == 0 && i < count; i++) {
        if (node_at(list[i])->is_dir) list_folder(list[i], list, &count);
    }
    (void) mtp_container_add_auint32(&cb->io_container, count, list);
    free(list);
    tud_mtp_data_send(&cb->io_container);
    return 0;
}

static int32_t op_object_info(call_t *cb)
{
    const uint32_t handle = cb->command_container->params[0];
    mtp_container_info_t *io = &cb->io_container;
    const node_t *n = node_at(handle);
    char path[PATH_SIZE];
    struct stat st;
    if (!n || !node_path(handle, path, sizeof path) || stat(path, &st) != 0) return MTP_RESP_INVALID_OBJECT_HANDLE;
    const bool is_dir = S_ISDIR(st.st_mode);
    const mtp_object_info_header_t head = {
        .storage_id = STORAGE,
        .object_format = format_of(n->name, is_dir),
        .protection_status = MTP_PROTECTION_STATUS_NO_PROTECTION,
        .object_compressed_size = is_dir ? 0u : (uint32_t) st.st_size,
        .thumb_format = MTP_OBJ_FORMAT_UNDEFINED,
        .parent_object = n->parent,
        .association_type = is_dir ? MTP_ASSOCIATION_GENERIC_FOLDER : MTP_ASSOCIATION_UNDEFINED,
    };
    char when[20];
    date_of(st.st_mtime, when, sizeof when);
    (void) mtp_container_add_raw(io, &head, sizeof head);
    add_text(io, n->name);
    (void) mtp_container_add_cstring(io, when); /* made: FAT keeps one date worth giving */
    (void) mtp_container_add_cstring(io, when); /* changed */
    (void) mtp_container_add_cstring(io, "");   /* keywords */
    tud_mtp_data_send(io);
    return 0;
}

/* GetObject and GetPartialObject: the first buffer goes out here, the rest in send_more(). */
static int32_t send_file(call_t *cb, uint32_t handle, uint32_t offset, uint32_t most)
{
    mtp_container_info_t *io = &cb->io_container;
    char path[PATH_SIZE];
    struct stat st;
    if (!node_at(handle) || !node_path(handle, path, sizeof path) || stat(path, &st) != 0 || S_ISDIR(st.st_mode))
        return MTP_RESP_INVALID_OBJECT_HANDLE;
    move_close();
    move.file = fopen(path, "rb");
    if (!move.file) return MTP_RESP_ACCESS_DENIED;
    const uint32_t size = (uint32_t) st.st_size;
    const uint32_t left = offset >= size ? 0u : size - offset;
    move.size = left < most ? left : most;
    move.failed = false;
    const uint32_t room = CFG_TUD_MTP_EP_BUFSIZE - HEADER;
    const uint32_t first = move.size < room ? move.size : room;
    if ((offset && fseek(move.file, (long) offset, SEEK_SET) != 0) ||
        (first && fread(mtp_container_payload_ptr(io), 1, first, move.file) != first)) {
        move_close();
        return MTP_RESP_ACCESS_DENIED;
    }
    /* The whole length is said now; that is how the class code knows how much follows. */
    io->header->len += move.size;
    tud_mtp_data_send(io);
    return 0;
}

static void send_more(call_t *cb)
{
    mtp_container_info_t *io = &cb->io_container;
    const uint32_t done = cb->total_xferred_bytes - HEADER;
    if (!move.file || done >= move.size) return;
    const uint32_t left = move.size - done;
    const uint32_t n = left < io->payload_bytes ? left : io->payload_bytes;
    if (!move.failed && fread(io->payload, 1, n, move.file) != n) move.failed = true;
    /* The length is promised, so a file that stops short is padded and the answer says so. */
    if (move.failed) memset(io->payload, 0, n);
    tud_mtp_data_send(io);
}

static int32_t op_get(call_t *cb) { return send_file(cb, cb->command_container->params[0], 0, UINT32_MAX); }

static int32_t op_get_part(call_t *cb)
{
    const mtp_container_command_t *cmd = cb->command_container;
    return send_file(cb, cmd->params[0], cmd->params[1], cmd->params[2]);
}

/* An operation that brings data is always heard out; what was wrong is said afterwards. */
static int32_t hear(call_t *cb, uint16_t so_far)
{
    result = so_far;
    tud_mtp_data_receive(&cb->io_container);
    return 0;
}

/* SendObjectInfo: the computer says what it is about to send, and learns its number. */
static int32_t op_announce(call_t *cb)
{
    const mtp_container_command_t *cmd = cb->command_container;
    move_drop(); /* an earlier announcement whose file never came */
    told_parent = cmd->params[1];
    made = 0;
    const bool store_ok = cmd->params[0] == 0 || cmd->params[0] == TOP || cmd->params[0] == STORAGE;
    return hear(cb, store_ok ? MTP_RESP_OK : MTP_RESP_INVALID_STORAGE_ID);
}

static uint16_t announced(const mtp_container_info_t *io)
{
    mtp_object_info_header_t info;
    char name[NAME_SIZE], path[PATH_SIZE];
    if (io->payload_bytes < sizeof info) return MTP_RESP_INVALID_DATASET;
    memcpy(&info, io->payload, sizeof info);
    if (!read_string(io->payload + sizeof info, io->payload_bytes - (uint32_t) sizeof info, name, sizeof name))
        return MTP_RESP_INVALID_DATASET;
    const uint32_t parent = is_top(told_parent) ? 0 : told_parent;
    if (parent && !(node_at(parent) && node_at(parent)->is_dir)) return MTP_RESP_INVALID_PARENT_OBJECT;
    if (!name_fits(parent, name)) return MTP_RESP_ACCESS_DENIED;

    const bool is_dir = info.object_format == MTP_OBJ_FORMAT_ASSOCIATION;
    const uint32_t handle = node_intern(parent, name, is_dir);
    if (!handle) return MTP_RESP_STORE_FULL;
    struct stat st;
    const bool there = node_path(handle, path, sizeof path) && stat(path, &st) == 0;
    if (is_dir) {
        if (!(there && S_ISDIR(st.st_mode)) && mkdir(path, 0775) != 0) {
            node_forget(handle);
            return MTP_RESP_ACCESS_DENIED;
        }
        touched();
    } else {
        uint64_t total = 0, free_bytes = 0;
        port_storage_usage(&total, &free_bytes);
        /* The new file is whole before the old one goes, so both must fit for a moment. */
        const uint16_t why = there && S_ISDIR(st.st_mode) ? MTP_RESP_ACCESS_DENIED
                             : info.object_compressed_size > free_bytes ? MTP_RESP_STORE_FULL : MTP_RESP_OK;
        if (why != MTP_RESP_OK) {
            if (!there) node_forget(handle);
            return why;
        }
        move.handle = handle;
        move.told = info.object_compressed_size;
    }
    made = handle;
    return MTP_RESP_OK;
}

/* SendObject: the file that was announced. */
static int32_t op_receive(call_t *cb)
{
    mtp_container_info_t *io = &cb->io_container;
    char path[PATH_SIZE];
    if (!move.handle) return MTP_RESP_NO_VALID_OBJECTINFO;
    move_close();
    part_path(path, sizeof path);
    move.file = fopen(path, "wb");
    move.failed = !move.file;
    move.size = move.told;
    move.done = 0;
    move.begun = false;
    io->header->len += move.size;
    return hear(cb, MTP_RESP_OK);
}

static void received(call_t *cb)
{
    mtp_container_info_t *io = &cb->io_container;
    const uint32_t got = cb->total_xferred_bytes > HEADER ? cb->total_xferred_bytes - HEADER : 0;
    const uint32_t want = (got < move.size ? got : move.size) - move.done;
    const uint8_t *from = io->payload;
    if (io->payload_bytes < want) {
        /* When a transfer ends exactly on a full buffer, the class code waits for the empty
         * packet that closes it and only then calls here, with no bytes. The last buffer
         * is still where it arrived; in the very first one the header comes before it. */
        const uint32_t skip = move.begun ? 0 : HEADER;
        if (io->payload_bytes == 0 && want <= CFG_TUD_MTP_EP_BUFSIZE - skip) from = io->payload + skip;
        else move.failed = true;
    }
    move.begun = true;
    if (want && !move.failed && fwrite(from, 1, want, move.file) != want) move.failed = true;
    move.done += want;
    busy();
    /* An empty packet after the first ends the data, whether or not all of it came. */
    if (got < move.size && !(io->payload_bytes == 0 && got > 0)) tud_mtp_data_receive(io);
}

/* The file is all here: it takes its name, and the one it replaces goes. */
static uint16_t settle(bool arrived)
{
    char part[PATH_SIZE], path[PATH_SIZE];
    part_path(part, sizeof part);
    if (move.file && fclose(move.file) != 0) move.failed = true;
    move.file = NULL;
    uint16_t why = move.failed ? MTP_RESP_STORE_FULL : !arrived || move.done != move.size ? MTP_RESP_INCOMPLETE_TRANSFER : MTP_RESP_OK;
    if (why == MTP_RESP_OK) {
        if (!node_path(move.handle, path, sizeof path) || (remove(path) != 0 && errno != ENOENT) || rename(part, path) != 0)
            why = MTP_RESP_ACCESS_DENIED;
    }
    if (why == MTP_RESP_OK) {
        move.handle = 0;
        touched();
    } else {
        move_drop();
    }
    return why;
}

static bool under(uint32_t handle, uint32_t folder)
{
    for (int i = 0; i <= DEPTH && handle; i++) {
        if (handle == folder) return true;
        const node_t *n = node_at(handle);
        handle = n ? n->parent : 0;
    }
    return false;
}

/* Moves one object to a folder and a name, either of which may be the one it has. */
static uint16_t relocate(uint32_t handle, uint32_t parent, const char *name)
{
    node_t *n = node_at(handle);
    char from[PATH_SIZE], to[PATH_SIZE];
    if (!n || !node_path(handle, from, sizeof from)) return MTP_RESP_INVALID_OBJECT_HANDLE;
    if (fixed(n)) return MTP_RESP_OBJECT_WRITE_PROTECTED;
    if (parent && !(node_at(parent) && node_at(parent)->is_dir)) return MTP_RESP_INVALID_PARENT_OBJECT;
    if (under(parent, handle)) return MTP_RESP_INVALID_PARENT_OBJECT;
    if (!name_fits(parent, name) || strlen(name) >= NAME_SIZE) return MTP_RESP_INVALID_OBJECT_PROP_VALUE;
    if (parent == n->parent && !strcmp(name, n->name)) return MTP_RESP_OK;
    if (!node_path(parent, to, sizeof to) || strlen(to) + strlen(name) + 2 > sizeof to) return MTP_RESP_INVALID_OBJECT_PROP_VALUE;
    strcat(to, "/");
    strcat(to, name);
    /* FAT does not tell capital letters apart: a change of case alone is the same file. */
    const bool same_file = parent == n->parent && !strcasecmp(name, n->name);
    if (!same_file && exists(to)) return MTP_RESP_INVALID_OBJECT_PROP_VALUE;
    if (rename(from, to) != 0) return MTP_RESP_ACCESS_DENIED;
    const uint32_t stale = node_find(parent, name);
    if (stale && stale != handle) node_forget(stale);
    n->parent = parent;
    snprintf(n->name, sizeof n->name, "%s", name);
    touched();
    return MTP_RESP_OK;
}

static int32_t op_move(call_t *cb)
{
    const mtp_container_command_t *cmd = cb->command_container;
    const node_t *n = node_at(cmd->params[0]);
    if (!n) return MTP_RESP_INVALID_OBJECT_HANDLE;
    if (cmd->params[1] != STORAGE) return MTP_RESP_INVALID_STORAGE_ID;
    char name[NAME_SIZE];
    snprintf(name, sizeof name, "%s", n->name);
    const uint16_t why = relocate(cmd->params[0], is_top(cmd->params[2]) ? 0 : cmd->params[2], name);
    return why == MTP_RESP_INVALID_OBJECT_PROP_VALUE ? MTP_RESP_ACCESS_DENIED : why;
}

static int32_t op_delete(call_t *cb)
{
    const uint32_t handle = cb->command_container->params[0];
    const node_t *n = node_at(handle);
    char path[PATH_SIZE];
    /* 0xFFFFFFFF asks for everything to go. That is a format by another name: refused. */
    if (handle == TOP) return MTP_RESP_OBJECT_WRITE_PROTECTED;
    if (!n || !node_path(handle, path, sizeof path)) return MTP_RESP_INVALID_OBJECT_HANDLE;
    if (fixed(n)) return MTP_RESP_OBJECT_WRITE_PROTECTED;
    const bool gone = remove_tree(path, sizeof path, 0) || !exists(path);
    touched();
    if (!gone) return n->is_dir ? MTP_RESP_PARTIAL_DELETION : MTP_RESP_ACCESS_DENIED;
    node_forget(handle);
    return MTP_RESP_OK;
}

/* What can be asked about one object, beyond the plain GetObjectInfo. A computer renames
 * a file by setting its file name, which is why these are here at all. */
static const uint16_t props[] = {
    MTP_OBJ_PROP_STORAGE_ID, MTP_OBJ_PROP_OBJECT_FORMAT, MTP_OBJ_PROP_PROTECTION_STATUS, MTP_OBJ_PROP_OBJECT_SIZE,
    MTP_OBJ_PROP_OBJECT_FILE_NAME, MTP_OBJ_PROP_DATE_MODIFIED, MTP_OBJ_PROP_PARENT_OBJECT, MTP_OBJ_PROP_PERSISTENT_UID,
    MTP_OBJ_PROP_NAME,
};

static uint16_t prop_type(uint32_t prop)
{
    switch (prop) {
    case MTP_OBJ_PROP_STORAGE_ID:
    case MTP_OBJ_PROP_PARENT_OBJECT: return MTP_DATA_TYPE_UINT32;
    case MTP_OBJ_PROP_OBJECT_FORMAT:
    case MTP_OBJ_PROP_PROTECTION_STATUS: return MTP_DATA_TYPE_UINT16;
    case MTP_OBJ_PROP_OBJECT_SIZE: return MTP_DATA_TYPE_UINT64;
    case MTP_OBJ_PROP_PERSISTENT_UID: return MTP_DATA_TYPE_UINT128;
    case MTP_OBJ_PROP_OBJECT_FILE_NAME:
    case MTP_OBJ_PROP_DATE_MODIFIED:
    case MTP_OBJ_PROP_NAME: return MTP_DATA_TYPE_STR;
    default: return MTP_DATA_TYPE_UNDEFINED;
    }
}

static int32_t op_props(call_t *cb)
{
    (void) mtp_container_add_auint16(&cb->io_container, TU_ARRAY_SIZE(props), props);
    tud_mtp_data_send(&cb->io_container);
    return 0;
}

static int32_t op_prop_desc(call_t *cb)
{
    const uint32_t prop = cb->command_container->params[0];
    mtp_container_info_t *io = &cb->io_container;
    const uint16_t type = prop_type(prop);
    static const uint8_t nothing[16];
    if (type == MTP_DATA_TYPE_UNDEFINED) return MTP_RESP_INVALID_OBJECT_PROP_CODE;
    (void) mtp_container_add_uint16(io, (uint16_t) prop);
    (void) mtp_container_add_uint16(io, type);
    (void) mtp_container_add_uint8(io, prop == MTP_OBJ_PROP_OBJECT_FILE_NAME ? MTP_MODE_GET_SET : MTP_MODE_GET);
    /* The value a new object would have: nothing, in the size of the type. An empty string is one zero. */
    const uint32_t width = type == MTP_DATA_TYPE_STR ? 1 : type == MTP_DATA_TYPE_UINT16 ? 2 : type == MTP_DATA_TYPE_UINT32 ? 4
                           : type == MTP_DATA_TYPE_UINT64 ? 8 : 16;
    (void) mtp_container_add_raw(io, nothing, width);
    (void) mtp_container_add_uint32(io, 0);                                         /* group */
    (void) mtp_container_add_uint8(io, prop == MTP_OBJ_PROP_DATE_MODIFIED ? 3 : 0); /* form: a date, or none */
    tud_mtp_data_send(io);
    return 0;
}

static int32_t op_prop_get(call_t *cb)
{
    const mtp_container_command_t *cmd = cb->command_container;
    mtp_container_info_t *io = &cb->io_container;
    const node_t *n = node_at(cmd->params[0]);
    char path[PATH_SIZE], when[20];
    struct stat st;
    if (!n || !node_path(cmd->params[0], path, sizeof path) || stat(path, &st) != 0) return MTP_RESP_INVALID_OBJECT_HANDLE;
    const bool is_dir = S_ISDIR(st.st_mode);
    switch (cmd->params[1]) {
    case MTP_OBJ_PROP_STORAGE_ID: (void) mtp_container_add_uint32(io, STORAGE); break;
    case MTP_OBJ_PROP_PARENT_OBJECT: (void) mtp_container_add_uint32(io, n->parent); break;
    case MTP_OBJ_PROP_OBJECT_FORMAT: (void) mtp_container_add_uint16(io, format_of(n->name, is_dir)); break;
    case MTP_OBJ_PROP_PROTECTION_STATUS: (void) mtp_container_add_uint16(io, MTP_PROTECTION_STATUS_NO_PROTECTION); break;
    case MTP_OBJ_PROP_OBJECT_SIZE: (void) mtp_container_add_uint64(io, is_dir ? 0 : (uint64_t) st.st_size); break;
    case MTP_OBJ_PROP_PERSISTENT_UID: {
        /* The same for the same path in every session: two sums over it. */
        uint64_t id[2] = {0xcbf29ce484222325ull, 0x84222325cbf29ce4ull};
        for (const char *p = path + strlen(root); *p; p++) {
            id[0] = (id[0] ^ (uint8_t) *p) * 0x100000001b3ull;
            id[1] = (id[1] + (uint8_t) *p) * 0x100000001b3ull;
        }
        (void) mtp_container_add_uint128(io, id);
        break;
    }
    case MTP_OBJ_PROP_DATE_MODIFIED:
        date_of(st.st_mtime, when, sizeof when);
        (void) mtp_container_add_cstring(io, when);
        break;
    case MTP_OBJ_PROP_OBJECT_FILE_NAME:
    case MTP_OBJ_PROP_NAME: add_text(io, n->name); break;
    default: return MTP_RESP_INVALID_OBJECT_PROP_CODE;
    }
    tud_mtp_data_send(io);
    return 0;
}

static int32_t op_prop_set(call_t *cb)
{
    const mtp_container_command_t *cmd = cb->command_container;
    renamed = cmd->params[0];
    return hear(cb, !node_at(renamed) ? MTP_RESP_INVALID_OBJECT_HANDLE
                    : cmd->params[1] != MTP_OBJ_PROP_OBJECT_FILE_NAME ? MTP_RESP_ACCESS_DENIED : MTP_RESP_OK);
}

static const struct {
    uint16_t code;
    bool open; /* answers only inside a session */
    int32_t (*run)(call_t *cb);
} ops[] = {
    {MTP_OP_GET_DEVICE_INFO, false, op_device_info},
    {MTP_OP_OPEN_SESSION, false, op_open},
    {MTP_OP_CLOSE_SESSION, true, op_close},
    {MTP_OP_RESET_DEVICE, false, op_close},
    {MTP_OP_GET_STORAGE_IDS, true, op_storage_ids},
    {MTP_OP_GET_STORAGE_INFO, true, op_storage_info},
    {MTP_OP_GET_DEVICE_PROP_DESC, true, op_device_prop},
    {MTP_OP_GET_DEVICE_PROP_VALUE, true, op_device_prop},
    {MTP_OP_GET_OBJECT_HANDLES, true, op_handles},
    {MTP_OP_GET_OBJECT_INFO, true, op_object_info},
    {MTP_OP_GET_OBJECT, true, op_get},
    {MTP_OP_GET_PARTIAL_OBJECT, true, op_get_part},
    {MTP_OP_SEND_OBJECT_INFO, true, op_announce},
    {MTP_OP_SEND_OBJECT, true, op_receive},
    {MTP_OP_MOVE_OBJECT, true, op_move},
    {MTP_OP_DELETE_OBJECT, true, op_delete},
    {MTP_OP_GET_OBJECT_PROPS_SUPPORTED, true, op_props},
    {MTP_OP_GET_OBJECT_PROP_DESC, true, op_prop_desc},
    {MTP_OP_GET_OBJECT_PROP_VALUE, true, op_prop_get},
    {MTP_OP_SET_OBJECT_PROP_VALUE, true, op_prop_set},
};

/* ---- what TinyUSB calls ---- */

static void answer(call_t *cb, uint16_t code)
{
    cb->io_container.header->code = code;
    tud_mtp_response_send(&cb->io_container);
}

int32_t tud_mtp_command_received_cb(tud_mtp_cb_data_t *cb)
{
    int32_t why = MTP_RESP_OPERATION_NOT_SUPPORTED;
    for (size_t i = 0; i < TU_ARRAY_SIZE(ops); i++) {
        if (ops[i].code != cb->command_container->header.code) continue;
        why = ops[i].open && !session ? MTP_RESP_SESSION_NOT_OPEN : ops[i].run(cb);
        break;
    }
    if (why) {
        /* An answer carries no data; whatever an operation had begun to write is dropped. */
        cb->io_container.header->len = HEADER;
        answer(cb, (uint16_t) why);
    }
    return 0;
}

int32_t tud_mtp_data_xfer_cb(tud_mtp_cb_data_t *cb)
{
    switch (cb->command_container->header.code) {
    case MTP_OP_GET_OBJECT:
    case MTP_OP_GET_PARTIAL_OBJECT: send_more(cb); break;
    case MTP_OP_SEND_OBJECT: received(cb); break;
    case MTP_OP_SEND_OBJECT_INFO:
        if (result == MTP_RESP_OK) result = announced(&cb->io_container);
        break;
    case MTP_OP_SET_OBJECT_PROP_VALUE: {
        char name[NAME_SIZE];
        if (result != MTP_RESP_OK) break;
        const node_t *n = node_at(renamed);
        result = !read_string(cb->io_container.payload, cb->io_container.payload_bytes, name, sizeof name)
                     ? MTP_RESP_INVALID_OBJECT_PROP_VALUE : relocate(renamed, n ? n->parent : 0, name);
        break;
    }
    default: break;
    }
    return 0;
}

int32_t tud_mtp_data_complete_cb(tud_mtp_cb_data_t *cb)
{
    mtp_container_info_t *io = &cb->io_container;
    const bool arrived = cb->xfer_result == XFER_RESULT_SUCCESS;
    uint16_t why = arrived ? MTP_RESP_OK : MTP_RESP_INCOMPLETE_TRANSFER;
    switch (cb->command_container->header.code) {
    case MTP_OP_GET_OBJECT:
    case MTP_OP_GET_PARTIAL_OBJECT:
        move_close();
        if (move.failed) why = MTP_RESP_INCOMPLETE_TRANSFER;
        /* The partial one answers with how much it sent. */
        else if (cb->command_container->header.code == MTP_OP_GET_PARTIAL_OBJECT) (void) mtp_container_add_uint32(io, move.size);
        break;
    case MTP_OP_SEND_OBJECT_INFO:
        why = result;
        if (why != MTP_RESP_OK) break;
        (void) mtp_container_add_uint32(io, STORAGE);
        (void) mtp_container_add_uint32(io, node_at(made) ? node_at(made)->parent : 0);
        (void) mtp_container_add_uint32(io, made);
        break;
    case MTP_OP_SEND_OBJECT: why = settle(arrived); break;
    case MTP_OP_SET_OBJECT_PROP_VALUE: why = result; break;
    default: break;
    }
    answer(cb, why);
    return 0;
}

int32_t tud_mtp_response_complete_cb(tud_mtp_cb_data_t *cb)
{
    (void) cb;
    return 0;
}

/* The computer gave up the running transfer. A half file is not kept. */
bool tud_mtp_request_cancel_cb(tud_mtp_request_cb_data_t *cb)
{
    (void) cb;
    move_drop();
    return true;
}

bool tud_mtp_request_device_reset_cb(tud_mtp_request_cb_data_t *cb)
{
    (void) cb;
    mtp_store_reset();
    return true;
}

int32_t tud_mtp_request_get_extended_event_cb(tud_mtp_request_cb_data_t *cb)
{
    (void) cb;
    return -1;
}

int32_t tud_mtp_request_get_device_status_cb(tud_mtp_request_cb_data_t *cb)
{
    const uint16_t status[2] = {4, MTP_RESP_OK}; /* length, then "ready" */
    memcpy(cb->buf, status, sizeof status);
    return sizeof status;
}
