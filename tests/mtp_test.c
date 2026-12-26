/*
 * Plays the computer at the other end of the cable against the MTP code of the round
 * board, on a PC, over a folder made for the test.
 *
 * What is real: mtp_store.c as it ships, and TinyUSB's own MTP class code above it
 * (class/mtp/mtp_device.c), so the order of an operation, the split into buffers and the
 * layout of every container are the ones the device uses. What is played: the layer
 * under the class code, which on the device moves packets through the USB hardware.
 * Here it hands the bytes over directly, a buffer at a time, ending a transfer on a
 * short or an empty packet as a cable does. What it cannot show: that a real computer
 * asks these things in this order, and how FAT on flash behaves.
 *
 *   tools/fetch_mtp.sh
 *   M=ports/esp32s3-round/mtp/foil_mtp; T=.deps/tinyusb/src
 *   cc -g -Wall -Wextra -Wno-cpp -fsanitize=address,undefined -fno-sanitize=alignment \
 *      -DCFG_TUSB_MCU=OPT_MCU_NONE -DCFG_TUSB_OS=OPT_OS_NONE -Icore -I$M -I$T \
 *      tests/mtp_test.c $M/mtp_store.c $T/class/mtp/mtp_device.c -o mtp_test && ./mtp_test
 */
#define _GNU_SOURCE
#include <dirent.h>
#include <ftw.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "mtp.h"
#include "port.h"
#include "tusb.h"
#include "device/usbd_pvt.h"

static int checks, failures;

static void yes_at(int line, const char *what, bool right)
{
    checks++;
    if (right) return;
    failures++;
    printf("FAIL line %d: %s\n", line, what);
}
#define yes(what, right) yes_at(__LINE__, what, right)

/* ---- the board, as the code under test asks for it ---- */

static char folder[200];
static uint64_t room = 8u << 20;
static int64_t clock_us = 1000000;

const char *port_data_dir(void) { return folder; }
int64_t port_us(void) { return clock_us; }
const char *mtp_serial(void) { return "AABBCCDDEEFF"; }

void port_storage_usage(uint64_t *total, uint64_t *free_bytes)
{
    *total = 22u << 20;
    *free_bytes = room;
}

/* ---- the layer under the class code ---- */

#define EP_EVENT 0x81
#define EP_OUT 0x02
#define EP_IN 0x82

static struct {
    uint8_t *out_buffer; /* where the device waits for bytes from the computer */
    uint16_t out_room;
    bool out_armed;
    const uint8_t *in_buffer; /* what the device has handed over to be sent */
    uint16_t in_size;
    bool in_queued;
} wire;

/* One transfer from the computer on its way to the device. */
static struct {
    const uint8_t *bytes;
    uint32_t size, at;
    bool empty_packet; /* the empty packet that ends a transfer whose last packet was full */
    bool going;
} sending;

static uint8_t *heard; /* everything the device sent since the last command */
static uint32_t heard_size;

bool usbd_edpt_claim(uint8_t rhport, uint8_t ep)
{
    (void) rhport;
    return ep == EP_OUT ? !wire.out_armed : ep == EP_IN ? !wire.in_queued : true;
}

bool usbd_edpt_xfer(uint8_t rhport, uint8_t ep, uint8_t *buffer, uint16_t size, bool is_isr)
{
    (void) rhport, (void) is_isr;
    if (ep == EP_OUT) {
        wire.out_buffer = buffer;
        wire.out_room = size;
        wire.out_armed = true;
    } else if (ep == EP_IN) {
        wire.in_buffer = buffer;
        wire.in_size = size;
        wire.in_queued = true;
    }
    return true;
}

bool usbd_edpt_open(uint8_t rhport, tusb_desc_endpoint_t const *desc)
{
    (void) rhport, (void) desc;
    return true;
}

bool usbd_open_edpt_pair(uint8_t rhport, uint8_t const *desc, uint8_t count, uint8_t type, uint8_t *ep_out, uint8_t *ep_in)
{
    (void) rhport, (void) desc, (void) count, (void) type;
    *ep_out = EP_OUT;
    *ep_in = EP_IN;
    return true;
}

void usbd_edpt_stall(uint8_t rhport, uint8_t ep) { (void) rhport, (void) ep; }
void usbd_edpt_clear_stall(uint8_t rhport, uint8_t ep) { (void) rhport, (void) ep; }
bool usbd_edpt_stalled(uint8_t rhport, uint8_t ep) { return (void) rhport, (void) ep, false; }
tusb_speed_t tud_speed_get(void) { return TUSB_SPEED_FULL; }

bool tud_control_xfer(uint8_t rhport, tusb_control_request_t const *request, void *buffer, uint16_t size)
{
    (void) rhport, (void) request, (void) buffer, (void) size;
    return true;
}

/* Moves bytes both ways until neither side has anything to do. */
static void pump(void)
{
    for (;;) {
        if (wire.in_queued) {
            const uint16_t n = wire.in_size;
            heard = realloc(heard, heard_size + n + 1);
            if (n) memcpy(heard + heard_size, wire.in_buffer, n);
            heard_size += n;
            wire.in_queued = false;
            mtpd_xfer_cb(0, EP_IN, XFER_RESULT_SUCCESS, n);
        } else if (wire.out_armed && sending.going) {
            uint32_t n = sending.size - sending.at;
            if (n > wire.out_room) n = wire.out_room;
            if (n) memcpy(wire.out_buffer, sending.bytes + sending.at, n);
            sending.at += n;
            /* A buffer that fills ends on its own; anything less was ended by the short or empty packet. */
            if (n < wire.out_room || n == 0) sending.empty_packet = false;
            if (sending.at == sending.size && !sending.empty_packet) sending.going = false;
            wire.out_armed = false;
            mtpd_xfer_cb(0, EP_OUT, XFER_RESULT_SUCCESS, n);
        } else {
            return;
        }
    }
}

static void transfer(const uint8_t *bytes, uint32_t size)
{
    sending.bytes = bytes;
    sending.size = size;
    sending.at = 0;
    sending.empty_packet = size % 64 == 0;
    sending.going = true;
    pump();
}

static void plug_in(void)
{
    static const uint8_t interface[] = {TUD_MTP_DESCRIPTOR(0, 4, EP_EVENT, 64, 16, EP_OUT, EP_IN, 64)};
    memset(&wire, 0, sizeof wire);
    memset(&sending, 0, sizeof sending);
    mtpd_init();
    mtpd_open(0, (const tusb_desc_interface_t *) interface, sizeof interface);
    mtp_store_reset();
}

/* ---- the computer ---- */

typedef struct {
    uint16_t code;
    uint32_t params[5];
    int param_count;
    const uint8_t *data; /* inside `heard`: good until the next command */
    uint32_t size;
} reply_t;

static uint32_t next_id = 1;
static uint8_t *packed; /* the data container of the running operation */

static void put_header(uint8_t *out, uint32_t size, uint16_t type, uint16_t code)
{
    const mtp_container_header_t header = {.len = size, .type = type, .code = code, .transaction_id = next_id};
    memcpy(out, &header, sizeof header);
}

static reply_t collect(void)
{
    reply_t reply = {0};
    uint32_t at = 0;
    mtp_container_header_t header;
    if (heard_size >= sizeof header) memcpy(&header, heard, sizeof header);
    if (heard_size >= sizeof header && header.type == MTP_CONTAINER_TYPE_DATA_BLOCK && header.len <= heard_size) {
        reply.data = heard + sizeof header;
        reply.size = header.len - sizeof header;
        at = header.len;
    }
    if (heard_size >= at + sizeof header) {
        memcpy(&header, heard + at, sizeof header);
        if (header.type == MTP_CONTAINER_TYPE_RESPONSE_BLOCK && at + header.len == heard_size && header.transaction_id == next_id) {
            reply.code = header.code;
            reply.param_count = (int) ((header.len - sizeof header) / 4);
            memcpy(reply.params, heard + at + sizeof header, header.len - sizeof header);
        }
    }
    next_id++;
    return reply;
}

/* A command with up to three numbers and, when `data` is given, data sent after it. */
static void begin(uint16_t op, int count, uint32_t a, uint32_t b, uint32_t c)
{
    uint8_t command[12 + 12];
    const uint32_t params[3] = {a, b, c};
    heard_size = 0;
    put_header(command, 12 + 4u * (uint32_t) count, MTP_CONTAINER_TYPE_COMMAND_BLOCK, op);
    memcpy(command + 12, params, sizeof params);
    transfer(command, 12 + 4u * (uint32_t) count);
}

static void send_data(uint16_t op, const void *data, uint32_t size, uint32_t said)
{
    packed = realloc(packed, 12 + size);
    put_header(packed, 12 + said, MTP_CONTAINER_TYPE_DATA_BLOCK, op);
    if (size) memcpy(packed + 12, data, size);
    transfer(packed, 12 + size);
}

static reply_t ask(uint16_t op, int count, uint32_t a, uint32_t b, uint32_t c)
{
    begin(op, count, a, b, c);
    return collect();
}

static reply_t tell(uint16_t op, int count, uint32_t a, uint32_t b, const void *data, uint32_t size)
{
    begin(op, count, a, b, 0);
    /* A device that refuses at once has already answered and takes no data. */
    if (heard_size == 0) send_data(op, data, size, size);
    return collect();
}

#define STORAGE 0x00010001u
#define TOP 0xFFFFFFFFu

/* An MTP string: a count with the end included, then 16-bit letters. ASCII and Hangul are enough here. */
static uint32_t put_string(uint8_t *out, const char *text)
{
    uint32_t count = 0;
    for (const uint8_t *p = (const uint8_t *) text; *p; count++) {
        uint16_t letter = *p++;
        if (letter >= 0xE0) {
            letter = (uint16_t) (((letter & 0x0F) << 12) | ((p[0] & 0x3F) << 6) | (p[1] & 0x3F));
            p += 2;
        }
        memcpy(out + 1 + 2 * count, &letter, 2);
    }
    if (count == 0) return out[0] = 0, 1;
    memset(out + 1 + 2 * count, 0, 2);
    out[0] = (uint8_t) (count + 1);
    return 1 + 2 * (count + 1);
}

static reply_t announce(uint32_t parent, const char *name, bool is_folder, uint32_t size)
{
    uint8_t data[700];
    const mtp_object_info_header_t info = {
        .storage_id = STORAGE, .object_format = is_folder ? MTP_OBJ_FORMAT_ASSOCIATION : MTP_OBJ_FORMAT_UNDEFINED,
        .object_compressed_size = size, .parent_object = parent};
    memcpy(data, &info, sizeof info);
    uint32_t at = sizeof info;
    at += put_string(data + at, name);
    for (int i = 0; i < 3; i++) data[at++] = 0; /* no dates, no keywords */
    return tell(MTP_OP_SEND_OBJECT_INFO, 2, STORAGE, parent, data, at);
}

/* Sends a whole file the way a computer does. The object's number, or 0 with the answer in `code`. */
static uint32_t put_file(uint32_t parent, const char *name, const uint8_t *bytes, uint32_t size, uint16_t *code)
{
    reply_t r = announce(parent, name, false, size);
    const uint32_t handle = r.params[2];
    if (r.code == MTP_RESP_OK) r = tell(MTP_OP_SEND_OBJECT, 0, 0, 0, bytes, size);
    if (code) *code = r.code;
    return r.code == MTP_RESP_OK ? handle : 0;
}

static uint32_t find(uint32_t parent, const char *name)
{
    uint8_t want[300];
    const uint32_t want_size = put_string(want, name);
    begin(MTP_OP_GET_OBJECT_HANDLES, 3, STORAGE, 0, parent);
    const reply_t list = collect();
    uint32_t count = 0, found = 0;
    if (list.size >= 4) memcpy(&count, list.data, 4);
    uint32_t *handles = calloc(count + 1, 4);
    memcpy(handles, list.data + 4, 4 * count);
    for (uint32_t i = 0; i < count && !found; i++) {
        const reply_t info = ask(MTP_OP_GET_OBJECT_INFO, 1, handles[i], 0, 0);
        if (info.size >= sizeof(mtp_object_info_header_t) + want_size &&
            !memcmp(info.data + sizeof(mtp_object_info_header_t), want, want_size))
            found = handles[i];
    }
    free(handles);
    return found;
}

static uint32_t count_in(uint32_t parent)
{
    const reply_t list = ask(MTP_OP_GET_OBJECT_HANDLES, 3, STORAGE, 0, parent);
    uint32_t count = 0;
    if (list.code == MTP_RESP_OK && list.size >= 4) memcpy(&count, list.data, 4);
    return count;
}

/* ---- files on the PC side ---- */

static char *at_path(const char *below)
{
    static char path[400];
    snprintf(path, sizeof path, "%s/%s", folder, below);
    return path;
}

static void write_file(const char *below, const uint8_t *bytes, size_t size)
{
    FILE *f = fopen(at_path(below), "wb");
    fwrite(bytes, 1, size, f);
    fclose(f);
}

/* True when the file holds exactly these bytes. */
static bool holds(const char *below, const uint8_t *bytes, size_t size)
{
    FILE *f = fopen(at_path(below), "rb");
    if (!f) return false;
    uint8_t *read = malloc(size + 2);
    const size_t n = fread(read, 1, size + 1, f);
    fclose(f);
    const bool same = n == size && !memcmp(read, bytes, size);
    free(read);
    return same;
}

static bool there(const char *below) { return access(at_path(below), F_OK) == 0; }

static uint8_t *pattern(uint32_t size, uint32_t seed)
{
    uint8_t *bytes = malloc(size + 1);
    for (uint32_t i = 0; i < size; i++) bytes[i] = (uint8_t) ((i * 31 + seed) ^ (i >> 8));
    return bytes;
}

static int unlink_one(const char *path, const struct stat *st, int flag, struct FTW *ftw)
{
    (void) st, (void) flag, (void) ftw;
    return remove(path);
}

/* The sizes where a buffer of the device ends exactly: 2048 bytes a buffer, 12 of header in the first. */
static const uint32_t sizes[] = {0, 1, 52, 53, 2035, 2036, 2037, 4083, 4084, 4085, 6132, 70001};
#define SIZES ((int) (sizeof sizes / sizeof *sizes))

int main(void)
{
    const char *tmp = getenv("TMPDIR");
    snprintf(folder, sizeof folder, "%s/foil-mtp-XXXXXX", tmp && tmp[0] ? tmp : "/tmp");
    if (!mkdtemp(folder)) return perror("mkdtemp"), 2;
    mkdir(at_path("games"), 0775);
    mkdir(at_path("saves"), 0775);
    mkdir(at_path("config"), 0775);
    write_file("config/net.conf", (const uint8_t *) "secret", 6);
    write_file(".mtp.part", (const uint8_t *) "left over", 9);
    write_file(".hidden", (const uint8_t *) "x", 1);

    yes("store opens", mtp_store_open());
    yes("a transfer the power cut short is cleared away", !there(".mtp.part"));
    plug_in();

    /* Before a session. */
    reply_t r = ask(MTP_OP_GET_DEVICE_INFO, 0, 0, 0, 0);
    yes("device info answers without a session", r.code == MTP_RESP_OK && r.size > 60);
    yes("nothing else does", ask(MTP_OP_GET_STORAGE_IDS, 0, 0, 0, 0).code == MTP_RESP_SESSION_NOT_OPEN);
    yes("unknown operation", ask(0x9999, 0, 0, 0, 0).code == MTP_RESP_OPERATION_NOT_SUPPORTED);
    yes("session opens", ask(MTP_OP_OPEN_SESSION, 1, 1, 0, 0).code == MTP_RESP_OK);
    yes("and only once", ask(MTP_OP_OPEN_SESSION, 1, 1, 0, 0).code == MTP_RESP_SESSION_ALREADY_OPEN);

    r = ask(MTP_OP_GET_STORAGE_IDS, 0, 0, 0, 0);
    uint32_t pair[2] = {0, 0};
    if (r.size == 8) memcpy(pair, r.data, 8);
    yes("one storage", r.code == MTP_RESP_OK && pair[0] == 1 && pair[1] == STORAGE);
    r = ask(MTP_OP_GET_STORAGE_INFO, 1, STORAGE, 0, 0);
    uint64_t total = 0, free_bytes = 0;
    if (r.size > 22) memcpy(&total, r.data + 6, 8), memcpy(&free_bytes, r.data + 14, 8);
    yes("storage sizes", r.code == MTP_RESP_OK && total == 22u << 20 && free_bytes == room);
    yes("no such storage", ask(MTP_OP_GET_STORAGE_INFO, 1, 7, 0, 0).code == MTP_RESP_INVALID_STORAGE_ID);

    /* Listing. */
    yes("top shows the two folders and nothing hidden", count_in(TOP) == 2);
    const uint32_t games = find(TOP, "games"), saves = find(TOP, "saves");
    yes("games and saves are found", games && saves && games != saves);
    yes("settings are not shown", find(TOP, "config") == 0);
    yes("an empty folder lists empty", count_in(games) == 0);
    yes("a number that names nothing", ask(MTP_OP_GET_OBJECT_HANDLES, 3, STORAGE, 0, 777).code == MTP_RESP_INVALID_PARENT_OBJECT);

    /* Reading: files put there by the device itself, at every size where a buffer ends. */
    for (int i = 0; i < SIZES; i++) {
        char name[40], below[60];
        snprintf(name, sizeof name, "read%d.gb", i);
        snprintf(below, sizeof below, "games/%s", name);
        uint8_t *bytes = pattern(sizes[i], 7);
        write_file(below, bytes, sizes[i]);
        const uint32_t handle = find(games, name);
        r = ask(MTP_OP_GET_OBJECT_INFO, 1, handle, 0, 0);
        mtp_object_info_header_t info = {0};
        if (r.size >= sizeof info) memcpy(&info, r.data, sizeof info);
        yes("info gives size and parent", r.code == MTP_RESP_OK && info.object_compressed_size == sizes[i] && info.parent_object == games);
        r = ask(MTP_OP_GET_OBJECT, 1, handle, 0, 0);
        yes("a file reads back whole", r.code == MTP_RESP_OK && r.size == sizes[i] && !memcmp(r.data, bytes, sizes[i]));
        if (sizes[i] > 3000) {
            r = ask(MTP_OP_GET_PARTIAL_OBJECT, 3, handle, 1000, 2500);
            yes("a part of a file", r.code == MTP_RESP_OK && r.size == 2500 && r.params[0] == 2500 && !memcmp(r.data, bytes + 1000, 2500));
            r = ask(MTP_OP_GET_PARTIAL_OBJECT, 3, handle, sizes[i] - 10, 500);
            yes("a part that runs past the end", r.code == MTP_RESP_OK && r.size == 10 && !memcmp(r.data, bytes + sizes[i] - 10, 10));
        }
        free(bytes);
    }
    yes("a folder is not a file to read", ask(MTP_OP_GET_OBJECT, 1, games, 0, 0).code == MTP_RESP_INVALID_OBJECT_HANDLE);
    yes("reading what is not there", ask(MTP_OP_GET_OBJECT, 1, 900, 0, 0).code == MTP_RESP_INVALID_OBJECT_HANDLE);

    /* Writing, at the same sizes. */
    (void) foil_mtp_changed();
    clock_us += 10000000;
    (void) foil_mtp_changed();
    for (int i = 0; i < SIZES; i++) {
        char name[40], below[60];
        uint16_t code = 0;
        snprintf(name, sizeof name, "sent%d.nes", i);
        snprintf(below, sizeof below, "games/%s", name);
        uint8_t *bytes = pattern(sizes[i], 99);
        const uint32_t handle = put_file(games, name, bytes, sizes[i], &code);
        yes("a file is taken", code == MTP_RESP_OK && handle != 0);
        yes("and holds what was sent", holds(below, bytes, sizes[i]));
        yes("nothing is left waiting", !there(".mtp.part"));
        yes("it is listed under the number it was given", find(games, name) == handle);
        free(bytes);
    }
    yes("the library is not told while files still arrive", !foil_mtp_changed());
    clock_us += 2000000;
    yes("it is told once things are quiet", foil_mtp_changed());
    yes("and only once", !foil_mtp_changed());

    /* Replacing: the old file stays whole until the new one is. */
    uint8_t *old = pattern(3000, 1), *new = pattern(5000, 2);
    write_file("saves/hero.sav", old, 3000);
    r = announce(saves, "hero.sav", false, 5000);
    yes("a replacement is announced", r.code == MTP_RESP_OK && r.params[0] == STORAGE && r.params[1] == saves && r.params[2] != 0);
    yes("the old save is untouched so far", holds("saves/hero.sav", old, 3000));
    begin(MTP_OP_SEND_OBJECT, 0, 0, 0, 0);
    send_data(MTP_OP_SEND_OBJECT, new, 2500, 5000);
    yes("half a file is somewhere else", there(".mtp.part") && holds("saves/hero.sav", old, 3000));
    plug_in(); /* the cable is pulled and put back */
    yes("a pulled cable leaves the old save", holds("saves/hero.sav", old, 3000) && !there(".mtp.part"));
    yes("the session ended with the cable", ask(MTP_OP_GET_STORAGE_IDS, 0, 0, 0, 0).code == MTP_RESP_SESSION_NOT_OPEN);
    yes("a new session", ask(MTP_OP_OPEN_SESSION, 1, 2, 0, 0).code == MTP_RESP_OK);
    const uint32_t games2 = find(TOP, "games"), saves2 = find(TOP, "saves");
    uint16_t code = 0;
    yes("now all of it", put_file(saves2, "hero.sav", new, 5000, &code) && holds("saves/hero.sav", new, 5000));

    /* The computer gives up halfway. */
    r = announce(saves2, "fresh.sav", false, 5000);
    begin(MTP_OP_SEND_OBJECT, 0, 0, 0, 0);
    send_data(MTP_OP_SEND_OBJECT, new, 2500, 5000);
    yes("it was on its way", r.code == MTP_RESP_OK && there(".mtp.part"));
    tud_mtp_request_cancel_cb(NULL);
    yes("a cancelled file is not kept", !there("saves/fresh.sav") && !there(".mtp.part"));
    plug_in();
    ask(MTP_OP_OPEN_SESSION, 1, 3, 0, 0);
    yes("nor listed", find(find(TOP, "saves"), "fresh.sav") == 0);

    /* A file that says one size and brings less, ended properly. */
    const uint32_t saves3 = find(TOP, "saves"), games3 = find(TOP, "games");
    r = announce(saves3, "short.sav", false, 5000);
    begin(MTP_OP_SEND_OBJECT, 0, 0, 0, 0);
    send_data(MTP_OP_SEND_OBJECT, new, 2036, 5000); /* one full buffer, then the empty packet */
    r = collect();
    yes("a short file is refused", r.code == MTP_RESP_INCOMPLETE_TRANSFER && !there("saves/short.sav") && !there(".mtp.part"));
    yes("data with no announcement", ask(MTP_OP_SEND_OBJECT, 0, 0, 0, 0).code == MTP_RESP_NO_VALID_OBJECTINFO);

    /* No room. */
    room = 1000;
    yes("a file that cannot fit is refused before it is sent", announce(games3, "big.gb", false, 5000).code == MTP_RESP_STORE_FULL);
    yes("and leaves no trace", find(games3, "big.gb") == 0);
    room = 8u << 20;

    /* Names. */
    yes("a Korean name", put_file(games3, "고양이 대모험.gb", new, 100, &code) && holds("games/고양이 대모험.gb", new, 100));
    yes("no way out of the folder", announce(games3, "../x.gb", false, 1).code == MTP_RESP_ACCESS_DENIED && !there("x.gb"));
    yes("no hidden files", announce(games3, ".x", false, 1).code == MTP_RESP_ACCESS_DENIED);
    yes("no settings folder from outside", announce(TOP, "Config", true, 0).code == MTP_RESP_ACCESS_DENIED);
    yes("no parent that is a file", announce(find(games3, "sent1.nes"), "x", false, 1).code == MTP_RESP_INVALID_PARENT_OBJECT);
    char long_name[201];
    memset(long_name, 'a', 200);
    long_name[200] = 0;
    yes("a name too long for the table", announce(games3, long_name, false, 1).code == MTP_RESP_INVALID_DATASET);
    uint8_t lie[80] = {0};
    lie[sizeof(mtp_object_info_header_t)] = 255; /* a string that claims more letters than were sent */
    yes("a string that lies about its length", tell(MTP_OP_SEND_OBJECT_INFO, 2, STORAGE, games3, lie, sizeof(mtp_object_info_header_t) + 9).code == MTP_RESP_INVALID_DATASET);
    yes("a dataset cut short", tell(MTP_OP_SEND_OBJECT_INFO, 2, STORAGE, games3, lie, 20).code == MTP_RESP_INVALID_DATASET);

    /* Folders. */
    r = announce(TOP, "books", true, 0);
    const uint32_t books = r.params[2];
    yes("a folder is made", r.code == MTP_RESP_OK && books && there("books"));
    r = announce(books, "가을", true, 0);
    const uint32_t autumn = r.params[2];
    yes("and one inside it", r.code == MTP_RESP_OK && there("books/가을"));
    const uint32_t page = put_file(autumn, "page.txt", old, 300, &code);
    yes("with a file in that", page && holds("books/가을/page.txt", old, 300));
    r = ask(MTP_OP_GET_OBJECT_INFO, 1, autumn, 0, 0);
    mtp_object_info_header_t info = {0};
    if (r.size >= sizeof info) memcpy(&info, r.data, sizeof info);
    yes("a folder says it is one", info.object_format == MTP_OBJ_FORMAT_ASSOCIATION && info.parent_object == books);
    const uint32_t all = count_in(0);
    yes("asked for everything, every level answers", all == count_in(TOP) + count_in(games3) + count_in(saves3) + count_in(books) + count_in(autumn));

    /* Renaming. */
    uint8_t text[300];
    uint32_t n = put_string(text, "chapter.txt");
    yes("a file is renamed", tell(MTP_OP_SET_OBJECT_PROP_VALUE, 2, page, MTP_OBJ_PROP_OBJECT_FILE_NAME, text, n).code == MTP_RESP_OK);
    yes("on the disk too", holds("books/가을/chapter.txt", old, 300) && !there("books/가을/page.txt"));
    yes("under the same number", find(autumn, "chapter.txt") == page && find(autumn, "page.txt") == 0);
    r = ask(MTP_OP_GET_OBJECT_PROP_VALUE, 2, page, MTP_OBJ_PROP_OBJECT_FILE_NAME, 0);
    yes("and says its new name", r.code == MTP_RESP_OK && r.size == n && !memcmp(r.data, text, n));
    n = put_string(text, "겨울");
    yes("a folder is renamed", tell(MTP_OP_SET_OBJECT_PROP_VALUE, 2, autumn, MTP_OBJ_PROP_OBJECT_FILE_NAME, text, n).code == MTP_RESP_OK && holds("books/겨울/chapter.txt", old, 300));
    write_file("books/겨울/other.txt", new, 10);
    n = put_string(text, "other.txt");
    yes("not onto a name that is taken", tell(MTP_OP_SET_OBJECT_PROP_VALUE, 2, page, MTP_OBJ_PROP_OBJECT_FILE_NAME, text, n).code == MTP_RESP_INVALID_OBJECT_PROP_VALUE && holds("books/겨울/other.txt", new, 10));
    n = put_string(text, "a/b");
    yes("not to a path", tell(MTP_OP_SET_OBJECT_PROP_VALUE, 2, page, MTP_OBJ_PROP_OBJECT_FILE_NAME, text, n).code == MTP_RESP_INVALID_OBJECT_PROP_VALUE);
    n = put_string(text, "");
    yes("not to nothing", tell(MTP_OP_SET_OBJECT_PROP_VALUE, 2, page, MTP_OBJ_PROP_OBJECT_FILE_NAME, text, n).code == MTP_RESP_INVALID_OBJECT_PROP_VALUE);
    n = put_string(text, "play");
    yes("the system's folders keep their names", tell(MTP_OP_SET_OBJECT_PROP_VALUE, 2, games3, MTP_OBJ_PROP_OBJECT_FILE_NAME, text, n).code == MTP_RESP_OBJECT_WRITE_PROTECTED && there("games"));
    yes("only the name can be set", tell(MTP_OP_SET_OBJECT_PROP_VALUE, 2, page, MTP_OBJ_PROP_OBJECT_SIZE, text, n).code == MTP_RESP_ACCESS_DENIED);
    yes("renaming what is not there", tell(MTP_OP_SET_OBJECT_PROP_VALUE, 2, 900, MTP_OBJ_PROP_OBJECT_FILE_NAME, text, n).code == MTP_RESP_INVALID_OBJECT_HANDLE);

    /* What can be asked about an object. */
    r = ask(MTP_OP_GET_OBJECT_PROPS_SUPPORTED, 1, MTP_OBJ_FORMAT_UNDEFINED, 0, 0);
    uint32_t prop_count = 0;
    uint16_t prop_codes[16] = {0};
    if (r.size >= 4) memcpy(&prop_count, r.data, 4);
    if (prop_count <= 16 && r.size == 4 + 2 * prop_count) memcpy(prop_codes, r.data + 4, 2 * prop_count);
    yes("a list of properties", r.code == MTP_RESP_OK && prop_count == 9);
    for (uint32_t i = 0; i < prop_count && i < 16; i++) {
        r = ask(MTP_OP_GET_OBJECT_PROP_DESC, 2, prop_codes[i], MTP_OBJ_FORMAT_UNDEFINED, 0);
        uint16_t said = 0;
        if (r.size >= 2) memcpy(&said, r.data, 2);
        yes("each is described", r.code == MTP_RESP_OK && said == prop_codes[i] && r.size >= 11);
        yes("and has a value", ask(MTP_OP_GET_OBJECT_PROP_VALUE, 2, page, prop_codes[i], 0).code == MTP_RESP_OK);
    }
    r = ask(MTP_OP_GET_OBJECT_PROP_VALUE, 2, page, MTP_OBJ_PROP_OBJECT_SIZE, 0);
    uint64_t wide = 0;
    if (r.size == 8) memcpy(&wide, r.data, 8);
    yes("size as a property", wide == 300);
    yes("a property that is not offered", ask(MTP_OP_GET_OBJECT_PROP_VALUE, 2, page, MTP_OBJ_PROP_ARTIST, 0).code == MTP_RESP_INVALID_OBJECT_PROP_CODE);

    /* Moving. */
    yes("a file moves to another folder", ask(MTP_OP_MOVE_OBJECT, 3, page, STORAGE, books).code == MTP_RESP_OK && holds("books/chapter.txt", old, 300) && !there("books/겨울/chapter.txt"));
    yes("and is listed there", find(books, "chapter.txt") == page);
    yes("a folder does not move into itself", ask(MTP_OP_MOVE_OBJECT, 3, books, STORAGE, autumn).code == MTP_RESP_INVALID_PARENT_OBJECT && there("books/겨울"));
    yes("the system's folders stay where they are", ask(MTP_OP_MOVE_OBJECT, 3, saves3, STORAGE, books).code == MTP_RESP_OBJECT_WRITE_PROTECTED && there("saves"));

    /* Removing. */
    (void) foil_mtp_changed();
    clock_us += 5000000;
    (void) foil_mtp_changed();
    const uint32_t doomed = find(games3, "sent3.nes");
    yes("a file is removed", ask(MTP_OP_DELETE_OBJECT, 1, doomed, 0, 0).code == MTP_RESP_OK && !there("games/sent3.nes"));
    yes("and no longer listed", find(games3, "sent3.nes") == 0);
    yes("its number is gone", ask(MTP_OP_GET_OBJECT_INFO, 1, doomed, 0, 0).code == MTP_RESP_INVALID_OBJECT_HANDLE);
    clock_us += 2000000;
    yes("the library hears of a removal", foil_mtp_changed());
    yes("a folder goes with what is in it", ask(MTP_OP_DELETE_OBJECT, 1, books, 0, 0).code == MTP_RESP_OK && !there("books"));
    yes("the system's folders stay", ask(MTP_OP_DELETE_OBJECT, 1, saves3, 0, 0).code == MTP_RESP_OBJECT_WRITE_PROTECTED && there("saves/hero.sav"));
    yes("everything at once is refused", ask(MTP_OP_DELETE_OBJECT, 1, TOP, 0, 0).code == MTP_RESP_OBJECT_WRITE_PROTECTED && there("games"));
    yes("removing what is not there", ask(MTP_OP_DELETE_OBJECT, 1, 900, 0, 0).code == MTP_RESP_INVALID_OBJECT_HANDLE);
    yes("settings were never touched", holds("config/net.conf", (const uint8_t *) "secret", 6));

    /* More files in one folder than one answer holds, and more than the table holds. */
    mkdir(at_path("many"), 0775);
    for (int i = 0; i < 1200; i++) {
        char below[40];
        snprintf(below, sizeof below, "many/%04d.sav", i);
        write_file(below, old, 1);
    }
    const uint32_t many = find(TOP, "many");
    const uint32_t shown = count_in(many);
    yes("a crowded folder shows what one answer holds", shown > 400 && shown <= (CFG_TUD_MTP_EP_BUFSIZE - 12) / 4);
    mkdir(at_path("more"), 0775);
    for (int i = 0; i < 600; i++) {
        char below[40];
        snprintf(below, sizeof below, "more/%04d.sav", i);
        write_file(below, old, 1);
    }
    const uint32_t rest = count_in(find(TOP, "more"));
    yes("a full table lists what it still has room for", rest > 0 && rest < shown);
    yes("and the device still answers", ask(MTP_OP_GET_OBJECT, 1, find(games3, "sent1.nes"), 0, 0).code == MTP_RESP_OK);
    (void) games2;

    yes("the session closes", ask(MTP_OP_CLOSE_SESSION, 0, 0, 0, 0).code == MTP_RESP_OK);
    yes("and is closed", ask(MTP_OP_GET_STORAGE_IDS, 0, 0, 0, 0).code == MTP_RESP_SESSION_NOT_OPEN);

    free(old);
    free(new);
    free(heard);
    free(packed);
    nftw(folder, unlink_one, 16, FTW_DEPTH | FTW_PHYS);
    printf("%d checks, %d failed\n", checks, failures);
    return failures ? 1 : 0;
}
