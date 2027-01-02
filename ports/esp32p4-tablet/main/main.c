/*
 * CookingFoil on the tablet.
 *
 * This thread runs the interface on the first core. A running game has the second core
 * to itself. The serial line takes a few commands so the device can be driven and
 * measured without a hand on it:
 *
 *   home | power | hold        the keys
 *   tap X Y                    a finger at X,Y for a moment
 *   down X Y | up              a finger that stays
 *   stat                       screen, speed, memory
 *   time SECONDS               sets the clock, in seconds since 1970
 *   freeze H M B C             holds the clock at H:M, the battery at B percent, charging C
 *   dump                       prints what is on the panel, each row with its number and a checksum
 *   row N                      prints one row of it again
 *   hand X Y X Y ..          several fingers at once, held until "up"
 *   wake                       touches the screen for a moment, also while it sleeps
 *   files | card               every file kept, with its size; the SD card
 *   put SIZE CRC NAME          a game for the shelf, sent as tools/foil/put.py does
 *   core SIZE CRC NAME.core     a console, sent the same way (core/core_file.h); then scan
 *   drop NAME                  takes one game off the shelf, with its saves, or a console away
 *   net and the rest           the network commands of core/net_console.h
 */
#include "photo.h"
#include <stdio.h>
#include "usb_pad.h"
#include "pad_profiles.h"
#include <stdlib.h>
#include <string.h>
#include <dirent.h>
#include <sys/stat.h>

#include "app.h"
#include "stream.h"
#include "carry.h"
#include "music.h"
#include "ui_kit.h"
#include "board.h"
#include "hub.h"
#include "port_net.h"
#include "hub_chat.h"
#include "hub_voice.h"
#include "radio.h"
#include "weather.h"
#include "driver/uart.h"
#include "driver/uart_vfs.h"
#include "engine.h"
#include "guarded.h"
#include "sdkconfig.h"
#include "esp_heap_caps.h"
#include "esp_rom_crc.h"
#include "esp_pthread.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"
#include "lvgl.h"
#include "core_file.h"
#include "net_console.h"
#include "slow.h"
#include "port.h"
#include "port_pad.h"
#include "sdkconfig.h"

/* Long enough for a network name and its password. */
#define LINE 160
#define LINE_UART CONFIG_ESP_CONSOLE_UART_NUM
/* Above the network's thread (3) and below the one that reads the touch chip (6). The loop
   sleeps every round, so whatever is below still gets its turn. */
#define UI_PRIORITY 4

static QueueHandle_t lines;

/* A file into games/, or a console into its own folder. The sender waits for every PUT line, so nothing outruns the port.
 * Bytes are missed now and then while the flash is written. Such a piece is asked for once more, by its same place. */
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
    int missed = 0;
    bool good = true;
    while (good && got < size) {
        printf("PUT %u\n", got);
        const unsigned n = size - got < sizeof piece ? size - got : sizeof piece;
        unsigned have = 0;
        for (int r = 1; r > 0 && have < n; have += r > 0 ? (unsigned) r : 0)
            r = uart_read_bytes(LINE_UART, piece + have, n - have, pdMS_TO_TICKS(1000));
        if (have < n) {
            uart_flush_input(LINE_UART);
            good = ++missed < 50;
            continue;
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
    if (port_card_dir()) snprintf(dir, sizeof dir, "%s/games", port_card_dir());
    DIR *d = port_card_dir() ? opendir(dir) : NULL;
    for (struct dirent *e; d && (e = readdir(d)) != NULL;) {
        snprintf(path, sizeof path, "%s/%s", dir, e->d_name);
        if (stat(path, &st) == 0) printf("FILE %8ld sd/%s\n", (long) st.st_size, e->d_name);
    }
    if (d) closedir(d);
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
        if (!strcmp(line, "wake")) {
            /* The interface is not listening while the screen sleeps, so this one acts here. */
            board_fake_touch(512, 300, true);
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
    int fps = 0, drawn = 0, work = 0;
    int steps = 0, worst = 0;
    bool charging = false;
    board_reveal_stat(&steps, &worst);
    int frames, mean, slowest;
    board_live_stat(&frames, &mean, &slowest);
    foil_play_stats(&fps, &drawn, &work);
    const int battery = port_battery(&charging);
    printf("STAT screen=%s picked=%d game=%s fps=%d drawn=%d work_us=%d engine_us=%d push_us=%d ui_ms=%d ui_flush_ms=%d ui_worst_ms=%d ram=%u psram=%u battery=%d card=%s refreshes=%u games=%d store=%d reveal=%d/%dus live=%d/%d/%dus\n",
           foil_ui_screen(), foil_ui_picked(), foil_settings.last, fps, drawn, work, foil_play_engine_us(), board_present_us(), board_render_ms(false), board_flush_ms(), board_render_ms(true),
           (unsigned) heap_caps_get_free_size(MALLOC_CAP_INTERNAL), (unsigned) heap_caps_get_free_size(MALLOC_CAP_SPIRAM),
           battery, port_card_dir() ? "in" : port_card() == PORT_CARD_UNREADABLE ? "unreadable" : "none", board_refreshes(), foil_game_count, (int) foil_store_state(), steps, worst, frames, mean, slowest);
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

static int64_t fake_up_at;

/* It waits for the network, which nobody on the glass should have to. */
/* An update without a hub: this system, copied out twice as if one had been fetched, is handed to the updater, which
   writes it and starts it. All but the download is what core/hub_store.c does. */
static void renew_progress(int percent)
{
    if (percent % 20 == 0) printf("RENEW %d%%\n", percent);
}
static void renew_task(void *arg)
{
    (void) arg;
    char path[200], body[200], hex[65];
    uint8_t sum[32];
    bool kept = true;
    snprintf(path, sizeof path, "%s/update", port_home_dir());
    mkdir(path, 0777);
    for (int i = 0; kept && i < 2; i++) {
        snprintf(path, sizeof path, "%s/update/%s.bin", port_home_dir(), i ? "old" : "new");
        kept = port_update_keep(path, sum, renew_progress);
    }
    for (int i = 0; i < 32; i++) snprintf(hex + i * 2, 3, "%02x", sum[i]);
    const int n = snprintf(body, sizeof body, "step=install\nnew=%s\nold=%s\n", hex, hex);
    printf("RENEW size=%u kept=%d room=%u\n", (unsigned) port_update_size(), kept, (unsigned) port_update_room());
    snprintf(path, sizeof path, "%s/config/update.conf", port_home_dir());
    if (kept && foil_write_file(path, body, (size_t) n)) port_update_go();
    remove(path);
    printf("RENEW failed\n");
    vTaskDelete(NULL);
}

static void reach_task(void *unused)
{
    (void) unused;
    port_net_reach();
    vTaskDelete(NULL);
}

static void command(const char *line)
{
    if (usb_pad_command(line)) return;
    int x = 0, y = 0, battery = 0, charging = 0;
    char reply[256];
    if (foil_net_command(line, reply, sizeof reply)) {
        puts(reply);
        return;
    }
    if (!strcmp(line, "home")) foil_ui_key(FOIL_KEY_HOME, false);
    else if (sscanf(line, "go %d", &x) == 1) ui_go((screen_t) x);
    else if (sscanf(line, "app %d", &x) == 1) ui_apps_pick(x), ui_go(S_APP);
    else if (!strncmp(line, "play ", 5)) {
        for (int i = 0; i < foil_game_count; i++) if (!strcmp(foil_games[i].file, line + 5)) ui_play_game(i, false);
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
    else if (!strcmp(line, "clock")) ui_go(S_CLOCK); /* its whole picture, to time it */
    else if (!strcmp(line, "bench")) bench();
    else if (!strcmp(line, "speed")) guarded_speed(port_data_dir());
    else if (!strcmp(line, "speed card") && port_card_dir()) guarded_speed(port_card_dir());
    else if (!strcmp(line, "touch")) board_touch_print();
    else if (!strcmp(line, "reach")) xTaskCreate(reach_task, "reach", 6144, NULL, 2, NULL);
    else if (!strcmp(line, "pads")) {
        pad_tell();
        printf("PADFRAME screen=%s pressed=%04x\n",foil_ui_screen(),(unsigned)foil_play_pressed());
    }
    else if (!strcmp(line, "pads on") || !strcmp(line, "pads off")) port_pad_power(line[6] == 'n');
    else if (!strncmp(line, "pads pick ", 10)) port_pad_pick(atoi(line + 10));
    else if (!strcmp(line, "pads find")) port_pad_search(true);
    else if (!strcmp(line, "files")) print_files();
    else if (!strncmp(line, "pace", 4)) foil_slow_say(line[4] != 0);
    else if (!strcmp(line, "scan")) foil_library_scan();
    else if (!strncmp(line, "drop ", 5)) {
        const char *dot = strrchr(line, '.');
        if (dot && (!strcmp(dot, ".gif") || !strcmp(dot, ".jpg")) && !strchr(line, '/')) { /* a picture for the clock */
            char path[LINE + 40];
            snprintf(path, sizeof path, "%s/photos/%s", port_bulk_dir(), line + 5);
            printf("DROP %d\n", remove(path) == 0);
            return;
        }
        if (dot && !strcmp(dot, ".core") && !strchr(line, '/')) { /* a console */
            char path[LINE + 40];
            snprintf(path, sizeof path, "%s/%s", port_core_dir(), line + 5);
            printf("DROP %d\n", remove(path) == 0);
            foil_library_scan();
        }
        /* One game by its file name, with what it saved. */
        for (int i = 0; i < foil_game_count; i++) {
            if (strcmp(foil_games[i].file, line + 5)) continue;
            printf("DROP %d\n", foil_library_remove(i, true));
            break;
        }
    }
    else if (!strcmp(line, "i2c")) board_i2c_scan();
    else if (!strcmp(line, "battery")) {
        int least, mean, most;
        board_battery_mv(&least, &mean, &most);
        bool charging;
        const int percent = port_battery(&charging);
        printf("BATTERY mv=%d..%d..%d percent=%d charging=%d\n", least, mean, most, percent, charging);
    }
    else if (!strncmp(line, "ask ", 4)) printf("ASK taken=%d\n", foil_chat_ask(line + 4, (unsigned char) line[4] >= 0x80, NULL, 0));
    else if (!strcmp(line, "hear")) printf("HEAR taken=%d\n", foil_voice_begin(foil_settings.lang == 0));
    else if (!strcmp(line, "heard")) {
        int low, high;
        foil_voice_range(&low, &high);
        printf("HEARD state=%d used=%d low=%d high=%d\n", (int) foil_voice_state(), foil_voice_used(), low, high);
    }
    else if (!strcmp(line, "answer")) printf("ANSWER state=%d bytes=%d weather=%d\n", (int) foil_chat_state(), (int) strlen(foil_chat_reply()), foil_weather_seen());
    else if (!strcmp(line, "card")) store_card_print();
    else if (!strcmp(line, "dump")) {
        board_shot_print(-1);
        return;
    } else if (sscanf(line, "row %d", &x) == 1) {
        board_shot_print(x);
        return;
    } else if (sscanf(line, "freeze %d %d %d %d", &x, &y, &battery, &charging) == 4) {
        foil_ui_freeze(x, y, battery, charging != 0);
    }
    else if (!strcmp(line, "renew")) xTaskCreate(renew_task, "renew", 8192, NULL, 2, NULL);
    else if (!strncmp(line, "hand ", 5)) {
        port_point_t at[5];
        int count = 0, used = 0;
        for (const char *c = line + 5; count < 5 && sscanf(c, "%d %d%n", &x, &y, &used) == 2; c += used) at[count++] = (port_point_t){(int16_t) x, (int16_t) y};
        board_fake_hand(at, count);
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

/* Nothing is lost by starting anew now. */
static bool is_idle(void)
{
    foil_music_now_t song;
    foil_music_now(&song);
    foil_radio_now_t radio;
    foil_radio_now(&radio);
    return foil_play_state() == FOIL_PLAY_IDLE && foil_store_getting() < 0 && foil_carry_percent() < 0 && !song.playing && !radio.playing;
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
    store_start();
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

    foil_ui_start();
    usb_pad_start();

    uart_driver_install(LINE_UART, 1024, 0, 0, NULL, 0); /* two pieces of a file */
    uart_vfs_dev_use_driver(LINE_UART);
    lines = xQueueCreate(8, LINE);
    xTaskCreatePinnedToCore(serial_task, "serial", 5120, NULL, 2, NULL, 0);
    printf("READY cookingfoil %s\n", FOIL_VERSION);

    char line[LINE];
    for (;;) {
        const uint32_t wait = lv_timer_handler();
        profiles_game(!strcmp(foil_ui_screen(),"play") ? foil_settings.last : "");
        profiles_tick();
        foil_photo_tick();
        foil_ui_tick();
        storage_tick();
        const bool opening = board_reveal();
        store_card_tick(is_idle());
        switch (board_key()) {
        case BOARD_KEY_HOME: foil_ui_key(FOIL_KEY_HOME, false); break;
        case BOARD_KEY_HOME_LONG: foil_ui_key(FOIL_KEY_HOME, true); break;
        default: break;
        }
        if (fake_up_at && esp_timer_get_time() >= fake_up_at) {
            board_fake_touch(0, 0, false);
            fake_up_at = 0;
        }
        while (xQueueReceive(lines, line, 0) == pdTRUE) command(line);
        vTaskDelay(pdMS_TO_TICKS(opening ? 2 : wait < 1 ? 1 : wait > 10 ? 10 : wait));
    }
}
