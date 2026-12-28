/* The page's side of port_net.h. A page has no network of its own to offer the system: nothing is reached. */
#include <pthread.h>

#include "port_net.h"

bool port_http(const port_http_request_t *request, port_http_response_t *response)
{
    (void) request;
    response->status = 0;
    return false;
}

bool port_net_spawn(void *(*run)(void *))
{
    pthread_t thread;
    if (pthread_create(&thread, NULL, run, NULL) != 0) return false;
    pthread_detach(thread);
    return true;
}

bool port_wake(const uint8_t mac[6]) { (void) mac; return false; }
