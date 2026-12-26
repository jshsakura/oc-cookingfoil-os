/*
 * The PC's side of shell_link.h: real SSH through the system's libssh2, or the recorded
 * session when a picture has to come out the same every time. A PC without libssh2 has
 * only the recording.
 *
 *   FOIL_FAKE_SHELL=1   the recorded session, whatever host is asked for
 *   FOIL_FAKE_SHELL=2   the same, with the host key question first
 */
#include <pthread.h>
#include <stdlib.h>

#include "shell_link.h"

const foil_shell_link_t *port_shell_link(void)
{
    const char *fake = getenv("FOIL_FAKE_SHELL");
    if (fake && fake[0] == '2') return &foil_shell_canned_first_visit;
#ifdef FOIL_NO_SSH
    return &foil_shell_canned;
#else
    if (fake && fake[0] == '1') return &foil_shell_canned;
    return &foil_shell_libssh2;
#endif
}

bool port_shell_spawn(void *(*run)(void *))
{
    pthread_t thread;
    if (pthread_create(&thread, NULL, run, NULL) != 0) return false;
    pthread_detach(thread);
    return true;
}
