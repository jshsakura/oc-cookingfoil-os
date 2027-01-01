/* The threads of sound: for the player, core/stream.c and core/radio.c. */
#include "music_thread.h"

#include <pthread.h>
#ifdef ESP_PLATFORM
#include "esp_heap_caps.h"
#include "esp_pthread.h"
#include "sdkconfig.h"
#endif

/* Unpacking a song takes up to 20 KB of it at once: Opus. */
bool music_thread(void *(*run)(void *), int prio) { return music_thread_of(run, prio, 32 * 1024); }

static bool make(void *(*run)(void *), int prio, int stack, bool near)
{
    (void) prio, (void) stack, (void) near; /* a desk has time for all of them */
    pthread_t thread;
    pthread_attr_t attr;
#ifdef ESP_PLATFORM
    esp_pthread_cfg_t before;
    if (esp_pthread_get_cfg(&before) != ESP_OK) before = esp_pthread_get_default_config();
    esp_pthread_cfg_t mine = esp_pthread_get_default_config();
    mine.stack_size = (size_t) stack;
#if CONFIG_SPIRAM_XIP_FROM_PSRAM /* only then is the far memory there while the flash is written */
    if (!near) mine.stack_alloc_caps = MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT;
#endif
    mine.thread_name = "music";
    mine.prio = prio;
    esp_pthread_set_cfg(&mine);
#endif
    pthread_attr_init(&attr);
#ifdef ESP_PLATFORM
    pthread_attr_setstacksize(&attr, (size_t) stack);
#endif
    const bool made = pthread_create(&thread, &attr, run, NULL) == 0;
    pthread_attr_destroy(&attr);
    if (made) pthread_detach(thread);
#ifdef ESP_PLATFORM
    esp_pthread_set_cfg(&before);
#endif
    return made;
}

bool music_thread_of(void *(*run)(void *), int prio, int stack) { return make(run, prio, stack, false); }
#ifdef FOIL_TABLET
bool music_thread_quick(void *(*run)(void *), int prio, int stack) { return make(run, prio, stack, false); }
#else
bool music_thread_quick(void *(*run)(void *), int prio, int stack) { return make(run, prio, stack, true); }
#endif
