/* The page's side of shell_link.h. A browser cannot open a connection of its own, so the
   shell here is always the recorded one. */
#include <pthread.h>

#include "shell_link.h"

const foil_shell_link_t *port_shell_link(void) { return &foil_shell_canned; }

bool port_shell_spawn(void *(*run)(void *))
{
    pthread_t thread;
    if (pthread_create(&thread, NULL, run, NULL) != 0) return false;
    pthread_detach(thread);
    return true;
}
