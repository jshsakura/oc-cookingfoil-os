/* What a console that comes as a file (core_file.c) may call. Its place in this list is how the file knows it, so
 * a name is only ever added at the end; when anything of what is here changes, or foil_engine_t does, FOIL_HOST
 * goes up and the files are made anew. tools/core_file.py reads this list too: one X per line. */
#define FOIL_HOST 1
#define FOIL_HOST_LIST \
    X(memcpy) \
    X(memmove) \
    X(memset) \
    X(memcmp) \
    X(strlen) \
    X(strcmp) \
    X(strncmp) \
    X(strcasecmp) \
    X(strncasecmp) \
    X(strrchr) \
    X(snprintf) \
    X(sprintf) \
    X(printf) \
    X(vprintf) \
    X(puts) \
    X(qsort) \
    X(rand) \
    X(time) \
    X(localtime) \
    X(calloc) \
    X(free) \
    X(abort) \
    X(foil_engine_fail) \
    X(foil_big_alloc) \
    X(foil_big_free) \
    X(foil_big_left) \
    X(foil_quick_alloc) \
    X(foil_inflate) \
    X(foil_crc32) \
    X(foil_rom_open) \
    X(foil_rom_size) \
    X(foil_rom_read) \
    X(foil_rom_close) \
    X(foil_rom_whole) \
    X(foil_battery_load) \
    X(foil_battery_store) \
    X(foil_spot_store) \
    X(foil_spot_fetch) \
    X(foil_pace_due) \
    X(foil_pace_sound) \
    X(__assert_func)
