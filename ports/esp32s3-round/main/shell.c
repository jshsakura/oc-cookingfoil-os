/*
 * The round board's side of shell_link.h: SSH through libssh2 on the mbedTLS that IDF
 * brings. Nothing of it is in memory until a session is opened.
 */
#include <pthread.h>

#include "esp_heap_caps.h"
#include "esp_pthread.h"
#include "port_net.h"
#include "sdkconfig.h"
#include "shell_link.h"

/* As in net.c: with code in PSRAM a stack may live there too, and a key exchange needs
   more of it than the internal memory can spare beside a game. */
#if CONFIG_SPIRAM_XIP_FROM_PSRAM
#define STACK_CAPS (MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT)
#else
#define STACK_CAPS (MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT)
#endif
#define STACK_SIZE 20480

/* Without Wi-Fi the answer is known at once; looking the name up would only wait. */
static foil_shell_error_t connect_online(const char *host, int port, uint8_t key_hash[32], bool (*stop)(void))
{
    port_net_awake(true); /* a letter typed is waited for */
    if (port_wifi_state() != PORT_WIFI_UP) return FOIL_SHELL_NO_NETWORK;
    return foil_shell_libssh2.connect(host, port, key_hash, stop);
}

/* The session calls this after every attempt to connect, made or not. */
static void close_online(void)
{
    foil_shell_libssh2.close();
    port_net_awake(false);
}

const foil_shell_link_t *port_shell_link(void)
{
    static foil_shell_link_t link;
    link = foil_shell_libssh2;
    link.connect = connect_online;
    link.close = close_online;
    return &link;
}

bool port_shell_spawn(void *(*run)(void *))
{
    /* The caller's settings are put back afterwards, as port_net_spawn() does. */
    esp_pthread_cfg_t before;
    if (esp_pthread_get_cfg(&before) != ESP_OK) before = esp_pthread_get_default_config();
    esp_pthread_cfg_t mine = esp_pthread_get_default_config();
    mine.stack_size = STACK_SIZE;
    mine.stack_alloc_caps = STACK_CAPS;
    mine.prio = 3;
    mine.pin_to_core = 0;
    mine.thread_name = "shell";
    esp_pthread_set_cfg(&mine);
    pthread_t thread;
    const bool made = pthread_create(&thread, NULL, run, NULL) == 0;
    if (made) pthread_detach(thread);
    esp_pthread_set_cfg(&before);
    return made;
}
