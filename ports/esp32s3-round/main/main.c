/*
 * CookingFoil on the round board.
 *
 * This thread runs the interface on the first core. A running game has the second core
 * to itself. The serial line takes a few commands so the device can be driven and
 * measured without a hand on it:
 *
 *   home | power | hold        the side keys
 *   tap X Y                    a finger at X,Y for a moment
 *   down X Y | up              a finger that stays
 *   stat                       screen, speed, memory, battery
 *   time SECONDS               sets the clock, in seconds since 1970
 *   freeze H M B C             holds the clock at H:M, the battery at B percent, charging C
 *   shot                       starts copying what goes to the panel and redraws
 *   dump                       prints that copy, each row with its number and a checksum
 *   row N                      prints one row of it again
 *   wake                       touches the screen for a moment, also while it sleeps
 *   card                       the SD card, and the error when it was not taken in
 *   files                      every file kept, with its size
 *   put SIZE CRC NAME          a game for the shelf, sent as tools/foil/put.py does
 *   core SIZE CRC NAME.core     a console, sent the same way (core/core_file.h)
 *   drop NAME                  takes one game off the shelf, with its saves, or a console away
 *   net and the rest           the network commands of core/net_console.h
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <dirent.h>
#include <sys/stat.h>

#include "app.h"
#include "radio.h"
#include "stream.h"
#include "ui_kit.h"
#include "port_net.h"
#include "board.h"
#include "hub.h"
#include "hub_chat.h"
#include "hub_voice.h"
#include "weather.h"
#include "driver/usb_serial_jtag.h"
#include "driver/usb_serial_jtag_vfs.h"
#include "core_file.h"
#include "engine.h"
#include "foil_app.h"
#include "guarded.h"
#include "esp_heap_caps.h"
#include "esp_netif.h"
#if CONFIG_HEAP_TRACING_STANDALONE
#include "esp_heap_trace.h"
#endif
#include "esp_rom_crc.h"
#include "esp_pthread.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"
#include "esp_freertos_hooks.h"
#include "xtensa_context.h"
#include "lvgl.h"
#include "mtp_hook.h"
#include "net_console.h"
#include "slow.h"
#include "port.h"

/* Long enough for a network name and its password. */
#define LINE 160
/* Above the network's thread (3) and below the one that reads the touch chip (6). The loop
   sleeps every round, so whatever is below still gets its turn. */
#define UI_PRIORITY 4

static QueueHandle_t lines;

/* A file into games/, or a console into its own folder. The sender waits for every PUT line, so nothing outruns the port. */
static void take_file(const char *line, bool console)
{
    unsigned size = 0, want = 0;
    int skip = 0;
    char path[260], temp[270];
    uint8_t piece[512];
    if (sscanf(line, "%u %x %n", &size, &want, &skip) != 2 || !skip || !line[skip] || strchr(line + skip, '/') || (!console && !foil_engine_for(line + skip))) {
        puts("PUT refused");
        return;
    }
    uint64_t total, free_bytes;
    port_storage_usage(&total, &free_bytes);
    if (console) mkdir(port_core_dir(), 0775);
    snprintf(path, sizeof path, "%s%s/%s", console ? port_core_dir() : port_data_dir(), console ? "" : "/games", line + skip);
    snprintf(temp, sizeof temp, "%s.new", path);
    FILE *f = free_bytes > size + (256u << 10) ? fopen(temp, "wb") : NULL;
    if (!f) {
        puts("PUT no room");
        return;
    }
    uint32_t crc = 0;
    unsigned got = 0;
    bool good = true;
    while (good && got < size) {
        printf("PUT %u\n", got);
        const unsigned n = size - got < sizeof piece ? size - got : sizeof piece;
        /* Now and then a packet is lost on the way: the piece is asked for again. */
        for (unsigned have = 0, asked = 1; good && have < n;) {
            const int r = usb_serial_jtag_read_bytes(piece + have, n - have, pdMS_TO_TICKS(700));
            if (r > 0) {
                have += (unsigned) r;
            } else if ((good = ++asked < 8)) {
                have = 0;
                printf("PUT %u\n", got);
            }
        }
        good = good && fwrite(piece, 1, n, f) == n;
        crc = esp_rom_crc32_le(crc, piece, n);
        got += n;
    }
    good = fclose(f) == 0 && good && crc == want && foil_replace_file(temp, path);
    if (!good) remove(temp);
    puts(good ? "PUT done" : "PUT failed");
    static const char scan[LINE] = "scan";
    if (good) xQueueSend(lines, scan, portMAX_DELAY);
}

static void print_files(void)
{
    static const char *const folders[] = {"games", "saves", "art", "info", "config", "notes", "rec", "music", ""};
    char dir[200], path[480];
    struct stat st;
    for (size_t i = 0; i < sizeof folders / sizeof *folders; i++) {
        snprintf(dir, sizeof dir, "%s%s%s", port_data_dir(), folders[i][0] ? "/" : "", folders[i]);
        DIR *d = opendir(dir);
        for (struct dirent *e; d && (e = readdir(d)) != NULL;) {
            snprintf(path, sizeof path, "%s/%s", dir, e->d_name);
            if (stat(path, &st) == 0) printf("FILE %8ld %s/%s%s\n", (long) st.st_size, folders[i], e->d_name, S_ISDIR(st.st_mode) ? "/" : "");
        }
        if (d) closedir(d);
    }
}

static void serial_task(void *unused)
{
    (void) unused;
    char line[LINE];
    for (;;) {
        /* A reading that went wrong once is no end: without this the board never heard a word again. */
        if (!fgets(line, sizeof line, stdin)) {
            clearerr(stdin);
            vTaskDelay(pdMS_TO_TICKS(50));
            continue;
        }
        line[strcspn(line, "\r\n")] = 0;
        if (line[0]) mtp_hook_heard();
        if (!strcmp(line, "wake")) {
            /* The interface is not listening while the screen sleeps, so this one acts here. */
            board_fake_touch(233, 233, true);
            vTaskDelay(pdMS_TO_TICKS(400));
            board_fake_touch(0, 0, false);
            puts("OK wake");
        } else if (!strncmp(line, "put ", 4)) {
            take_file(line + 4, false);
        } else if (!strncmp(line, "core ", 5)) {
            take_file(line + 5, true);
        } else if (line[0]) {
            xQueueSend(lines, line, 0);
        }
    }
}

static void print_stat(void)
{
    int update, draw, paint;
    foil_app_spent(&update, &draw, &paint);
    if (update) printf("APP update_us=%d draw_us=%d paint_us=%d\n", update, draw, paint);
    int fps = 0, drawn = 0, work = 0;
    bool charging = false;
    foil_play_stats(&fps, &drawn, &work);
    const int battery = port_battery(&charging);
    printf("STAT screen=%s picked=%d game=%s fps=%d drawn=%d work_us=%d engine_us=%d push_us=%d ui_ms=%d ui_worst_ms=%d ram=%u psram=%u battery=%d charging=%d power=%04x games=%d store=%d rtc=%d\n",
           foil_ui_screen(), foil_ui_picked(), foil_settings.last, fps, drawn, work, foil_play_engine_us(), board_present_us(), board_render_ms(false), board_render_ms(true),
           (unsigned) heap_caps_get_free_size(MALLOC_CAP_INTERNAL), (unsigned) heap_caps_get_free_size(MALLOC_CAP_SPIRAM),
           battery, charging, board_power_raw(), foil_game_count, (int) foil_store_state(), board_clock_chip());
}

/* How fast the chip itself runs, apart from any game: a plain loop, then memory far away. */
static void bench(void)
{
    volatile uint32_t sum = 0;
    int64_t began = esp_timer_get_time();
    for (uint32_t i = 0; i < 10000000; i++) sum += i ^ (sum >> 3);
    const int loop_ms = (int) ((esp_timer_get_time() - began) / 1000);
    const size_t size = 1024 * 1024;
    uint8_t *far = heap_caps_malloc(size, MALLOC_CAP_SPIRAM);
    int far_ms = -1;
    if (far) {
        began = esp_timer_get_time();
        for (int pass = 0; pass < 4; pass++) {
            for (size_t i = 0; i < size; i += 4) far[i] = (uint8_t) (far[(i * 7919) % size] + 1);
        }
        far_ms = (int) ((esp_timer_get_time() - began) / 1000);
        free(far);
    }
    printf("BENCH loop_ms=%d far_ms=%d\n", loop_ms, far_ms);
}

#if CONFIG_FREERTOS_GENERATE_RUN_TIME_STATS && CONFIG_FREERTOS_USE_TRACE_FACILITY
/* What each thread had of a core since this was asked last, and how much of its stack it never used. For a build made to measure. */
static void print_tasks(void)
{
    enum { MOST = 40 };
    static EXT_RAM_BSS_ATTR TaskStatus_t now[MOST];
    static EXT_RAM_BSS_ATTR struct { TaskHandle_t task; uint32_t ran; } was[MOST];
    static uint32_t was_all;
    uint32_t all = 0;
    const int n = uxTaskGetSystemState(now, MOST, &all);
    for (int i = 0; i < n; i++) {
        uint32_t before = 0;
        for (int k = 0; k < MOST; k++) if (was[k].task == now[i].xHandle) before = was[k].ran;
        const uint32_t part = (now[i].ulRunTimeCounter - before) / ((all - was_all) / 1000 + 1);
        printf("TASK %-16s prio=%2d core=%2d permille=%4u stack_left=%u\n", now[i].pcTaskName, (int) now[i].uxCurrentPriority,
               now[i].xCoreID == tskNO_AFFINITY ? -1 : (int) now[i].xCoreID, (unsigned) part, (unsigned) now[i].usStackHighWaterMark);
    }
    memset(was, 0, sizeof was);
    for (int i = 0; i < n; i++) was[i].task = now[i].xHandle, was[i].ran = now[i].ulRunTimeCounter;
    was_all = all;
}

/* Where a core is, a thousand times a second for three seconds: the host finds the lines (addr2line). */
enum { LOOKS = 3000 };
static EXT_RAM_BSS_ATTR uint32_t seen_at[LOOKS];
static volatile int looks = LOOKS;
static IRAM_ATTR void look(void)
{
    if (looks >= LOOKS) return;
    const XtExcFrame *frame = *(const XtExcFrame *const *) xTaskGetCurrentTaskHandleForCore(xPortGetCoreID());
    seen_at[looks++] = (uint32_t) frame->pc;
}
static void print_looks(int core)
{
    looks = 0;
    esp_register_freertos_tick_hook_for_cpu(look, core);
    while (looks < LOOKS) vTaskDelay(20);
    esp_deregister_freertos_tick_hook_for_cpu(look, core);
    for (int i = 0; i < LOOKS; i++) printf(i % 20 ? " %x" : "\nLOOK %x", (unsigned) seen_at[i]);
    puts("");
}
#else
static void print_tasks(void) { puts("this build does not count"); }
static void print_looks(int core) { (void) core, print_tasks(); }
#endif

static int64_t fake_up_at;

static void command(const char *line)
{
    int x = 0, y = 0, battery = 0, charging = 0;
    char reply[256];
    if (foil_net_command(line, reply, sizeof reply)) {
        puts(reply);
        return;
    }
    if (mtp_hook_command(line)) return;
#if CONFIG_HEAP_TRACING_STANDALONE
    /* What was taken and not given back between the two, with who took it: only in a build that traces. */
    if (!strcmp(line, "trace on")) {
        static heap_trace_record_t *kept;
        enum { KEPT = 1500 };
        if (!kept) {
            kept = heap_caps_calloc(KEPT, sizeof *kept, MALLOC_CAP_SPIRAM);
            heap_trace_init_standalone(kept, kept ? KEPT : 0);
        }
        heap_trace_start(HEAP_TRACE_LEAKS);
        return;
    }
    if (!strcmp(line, "trace off")) {
        heap_trace_stop();
        heap_trace_dump();
        return;
    }
#endif
    if (!strcmp(line, "home")) foil_ui_key(FOIL_KEY_HOME, false);
    else if (sscanf(line, "go %d", &x) == 1) ui_go((screen_t) x);
    else if (sscanf(line, "app %d", &x) == 1) ui_apps_pick(x), ui_go(S_APP);
    else if (!strncmp(line, "play ", 5)) {
        for (int i = 0; i < foil_game_count; i++) if (!strcmp(foil_games[i].file, line + 5)) ui_play_game(i, false);
    }
    else if (!strncmp(line, "volume", 6)) {
        /* volume N: without the note the settings give, for somebody may be asleep beside it. */
        if (sscanf(line + 6, "%d", &x) == 1 && x >= 0 && x <= 100) {
            foil_settings.volume = x;
            foil_settings_save();
        }
        printf("VOLUME %d\n", foil_settings.volume);
    }
    else if (!strcmp(line, "leave")) {
        /* The game goes, and what it kept stays as it was before this sitting. */
        foil_play_drop();
        foil_net_rest(false);
        ui_go(S_HOME);
    }
    else if (!strncmp(line, "radio ", 6)) {
        /* radio N: plays the station; radio -1: silence. */
        x = atoi(line + 6);
        if (x < 0) foil_radio_quiet();
        else foil_radio_play(x);
    }
    else if (!strcmp(line, "radio")) {
        foil_radio_now_t r;
        foil_stream_told_t t;
        int made, reused;
        port_http_told(&made, &reused);
        foil_radio_now(&r);
        foil_stream_told(&t);
        printf("RADIO at=%d playing=%d waiting=%d failed=%d packed_ms=%d ready_ms=%d dry=%d dry_ms=%d lowest_ms=%d asks=%d slow_ask_ms=%d lines=%d reused=%d\n", r.at, r.playing, r.waiting, r.failed,
               t.packed_ms, t.ready_ms, t.dry, t.dry_ms, t.lowest_ms, t.asks, t.slow_ask_ms, made, reused);
    }
    else if (!strcmp(line, "hold")) foil_ui_key(FOIL_KEY_HOME, true);
    else if (!strcmp(line, "power")) foil_ui_key(FOIL_KEY_POWER, false);
    else if (!strncmp(line, "time ", 5)) port_clock_set(atoll(line + 5));
    else if (!strcmp(line, "stat")) print_stat();
    else if (!strcmp(line, "bench")) bench();
    else if (!strcmp(line, "tasks")) print_tasks();
    else if (sscanf(line, "looks %d", &x) == 1) print_looks(x != 0);
    else if (!strcmp(line, "speed")) guarded_speed(port_data_dir());
    else if (!strcmp(line, "speed card") && port_card_dir()) guarded_speed(port_card_dir());
    else if (!strcmp(line, "files")) print_files();
    else if (!strcmp(line, "card")) board_card_print();
    else if (!strncmp(line, "pace", 4)) foil_slow_say(line[4] != 0);
    else if (!strcmp(line, "scan")) foil_library_scan();
    else if (!strncmp(line, "drop ", 5)) {
        const char *dot = strrchr(line, '.');
        if (dot && !strcmp(dot, ".core") && !strchr(line, '/')) { /* a console */
            char path[LINE + 40];
            snprintf(path, sizeof path, "%s/%s", port_core_dir(), line + 5);
            printf("DROP %d\n", remove(path) == 0);
            foil_library_scan();
            return;
        }
        /* One game by its file name, with what it saved. */
        for (int i = 0; i < foil_game_count; i++) {
            if (strcmp(foil_games[i].file, line + 5)) continue;
            printf("DROP %d\n", foil_library_remove(i, true));
            break;
        }
    }
    else if (!strcmp(line, "ota check")) foil_update_check();
    else if (!strcmp(line, "ota get")) printf("OTA taken=%d\n", foil_update_start());
    else if (!strcmp(line, "ota")) {
        foil_update_t u;
        foil_update_state(&u);
        printf("OTA running=%s hub=%s available=%d checking=%d progress=%d staged=%d error=%s\n", FOIL_VERSION, u.version, u.available, u.checking, u.progress, u.staged,
               u.error ? u.error : "none");
    }
    else if (!strcmp(line, "i2c")) board_i2c_scan();
    else if (sscanf(line, "edge %d %d", &x, &y) == 2) board_edge_test(x, y);
    else if (!strncmp(line, "ask ", 4)) printf("ASK taken=%d\n", foil_chat_ask(line + 4, (unsigned char) line[4] >= 0x80, NULL, 0));
    else if (!strcmp(line, "hear")) printf("HEAR taken=%d\n", foil_voice_begin(foil_settings.lang == 0));
    else if (!strcmp(line, "heard")) {
        int low, high;
        foil_voice_range(&low, &high);
        printf("HEARD state=%d used=%d low=%d high=%d\n", (int) foil_voice_state(), foil_voice_used(), low, high);
    }
    else if (!strcmp(line, "answer")) printf("ANSWER state=%d bytes=%d weather=%d\n", (int) foil_chat_state(), (int) strlen(foil_chat_reply()), foil_weather_seen());
    else if (!strcmp(line, "clock")) board_clock_print();
    else if (!strncmp(line, "nap ", 4)) board_nap_test(atoi(line + 4));
    else if (!strncmp(line, "unplug ", 7)) board_as_if_out(atoi(line + 7));
    else if (!strcmp(line, "slept")) board_slept_print();
    else if (!strcmp(line, "powerlog")) board_power_log(false);
    else if (!strcmp(line, "fell")) board_fell_log();
    else if (!strcmp(line, "powerlog clear")) board_power_log(true);
    else if (!strcmp(line, "shot")) {
        board_shot_start();
        lv_obj_invalidate(lv_screen_active());
    } else if (!strcmp(line, "dump")) {
        board_shot_print(-1);
        return;
    } else if (sscanf(line, "row %d", &x) == 1) {
        board_shot_print(x);
        return;
    } else if (sscanf(line, "freeze %d %d %d %d", &x, &y, &battery, &charging) == 4) {
        foil_ui_freeze(x, y, battery, charging != 0);
    }
    else if (!strcmp(line, "up")) board_fake_touch(0, 0, false);
    else if (sscanf(line, "tap %d %d", &x, &y) == 2) {
        board_fake_touch(x, y, true);
        fake_up_at = esp_timer_get_time() + 90000;
    } else if (sscanf(line, "down %d %d", &x, &y) == 2) {
        board_fake_touch(x, y, true);
    } else {
        printf("unknown: %s\n", line);
        return;
    }
    if (strcmp(line, "stat") != 0) printf("OK %s\n", line);
}

/* Free storage is erased ahead only while nothing runs that has to keep time. */
static void storage_tick(void)
{
    const char *at = foil_ui_screen();
    foil_radio_now_t radio;
    foil_radio_now(&radio);
    guarded_busy(radio.playing || !strcmp(at, "play") || !strcmp(at, "pause"));
}

static uint32_t tick(void) { return (uint32_t) (esp_timer_get_time() / 1000); }

void app_main(void)
{
    vTaskPrioritySet(NULL, UI_PRIORITY);
    board_start();
    lv_init();
    lv_tick_set_cb(tick);
    board_display();

    /* The game thread: second core, above the interface. */
    esp_pthread_cfg_t game = esp_pthread_get_default_config();
    game.stack_size = 32768;
    /* Its stack lives in the big memory: 32 KB of the small one is more than is left once the network is up. */
    game.stack_alloc_caps = MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT;
    game.prio = 18;
    game.pin_to_core = 1;
    game.thread_name = "game";
    esp_pthread_set_cfg(&game);

    /* Before any thread may look up an address: with Wi-Fi off since the start that was an abort, not a failure. */
    esp_netif_init();
    foil_ui_start();

    usb_serial_jtag_driver_config_t usb = USB_SERIAL_JTAG_DRIVER_CONFIG_DEFAULT();
    usb.rx_buffer_size = 1024; /* two pieces of a file */
    usb_serial_jtag_driver_install(&usb);
    usb_serial_jtag_vfs_use_driver();
    lines = xQueueCreate(8, LINE);
    xTaskCreatePinnedToCore(serial_task, "serial", 5120, NULL, 2, NULL, 0);
    printf("READY cookingfoil %s\n", FOIL_VERSION);

    char line[LINE];
    for (;;) {
        const uint32_t wait = lv_timer_handler();
        foil_ui_tick();
        storage_tick();
        board_card_tick();
        mtp_hook_tick();
        board_power_note(foil_ui_screen());
        switch (board_key()) {
        case BOARD_KEY_HOME: foil_ui_key(FOIL_KEY_HOME, false); break;
        case BOARD_KEY_HOME_LONG: foil_ui_key(FOIL_KEY_HOME, true); break;
        case BOARD_KEY_POWER: foil_ui_key(FOIL_KEY_POWER, false); break;
        case BOARD_KEY_POWER_LONG: foil_ui_key(FOIL_KEY_POWER, true); break;
        default: break;
        }
        if (fake_up_at && esp_timer_get_time() >= fake_up_at) {
            board_fake_touch(0, 0, false);
            fake_up_at = 0;
        }
        while (xQueueReceive(lines, line, 0) == pdTRUE) command(line);
        vTaskDelay(pdMS_TO_TICKS(wait < 1 ? 1 : wait > 10 ? 10 : wait));
    }
}
