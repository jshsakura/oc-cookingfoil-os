/* lwIP exposes the family number even when its address type is disabled. */
#include <sys/socket.h>
#undef AF_INET6
