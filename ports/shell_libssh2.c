/*
 * SSH through libssh2, for every port that has sockets. The library is used without
 * waiting inside it: each call that would wait comes back, and this file waits on the
 * socket itself so that it can be told to give up.
 */
#include <errno.h>
#include <fcntl.h>
#include <netdb.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <time.h>
#include <unistd.h>

#include <libssh2.h>

#include "shell_link.h"
#include "term.h"

#define REACH_MS 8000
#define KEYS_MS 20000
#define LOGIN_MS 20000
#define ALIVE_SECONDS 30

static int sock = -1;
static LIBSSH2_SESSION *session;
static LIBSSH2_CHANNEL *channel;
static const char *typed_password;

static int64_t now_ms(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return t.tv_sec * 1000LL + t.tv_nsec / 1000000;
}

/* Waits until the socket can go the way `want` says (1 read, 2 write, 3 either), in
   steps short enough to hear `stop`. False when `until` passed or it was told to stop. */
static bool socket_ready(int want, int64_t until, bool (*stop)(void))
{
    for (;;) {
        if (stop && stop()) return false;
        const int64_t left = until - now_ms();
        if (left <= 0) return false;
        fd_set reads, writes;
        FD_ZERO(&reads);
        FD_ZERO(&writes);
        if (want & 1) FD_SET(sock, &reads);
        if (want & 2) FD_SET(sock, &writes);
        struct timeval step = {.tv_sec = 0, .tv_usec = (left < 100 ? (int) left : 100) * 1000};
        if (select(sock + 1, &reads, &writes, NULL, &step) > 0) return true;
    }
}

/* After a call that said "again": waits for what the library is waiting for. */
static bool again(int64_t until, bool (*stop)(void))
{
    const int wants = libssh2_session_block_directions(session);
    const int want = (wants & LIBSSH2_SESSION_BLOCK_INBOUND ? 1 : 0) | (wants & LIBSSH2_SESSION_BLOCK_OUTBOUND ? 2 : 0);
    return socket_ready(want ? want : 1, until, stop);
}

/* Repeats `call` for as long as it only asks for patience. */
#define PATIENT(result, call, until, stop)                                              \
    do result = (call);                                                                 \
    while (result == LIBSSH2_ERROR_EAGAIN && again(until, stop))

static foil_shell_error_t reach(const char *host, int port, bool (*stop)(void))
{
    char service[8];
    struct addrinfo hints = {.ai_family = AF_UNSPEC, .ai_socktype = SOCK_STREAM}, *found = NULL;
    snprintf(service, sizeof service, "%d", port);
    if (getaddrinfo(host, service, &hints, &found) != 0 || !found) return FOIL_SHELL_NO_NETWORK;
    foil_shell_error_t why = FOIL_SHELL_NO_NETWORK;
    for (const struct addrinfo *a = found; a && sock < 0 && !(stop && stop()); a = a->ai_next) {
        sock = socket(a->ai_family, a->ai_socktype, a->ai_protocol);
        if (sock < 0) continue;
        fcntl(sock, F_SETFL, fcntl(sock, F_GETFL, 0) | O_NONBLOCK);
        int failed = connect(sock, a->ai_addr, a->ai_addrlen) == 0 ? 0 : errno;
        if (failed == EINPROGRESS) {
            socklen_t size = sizeof failed;
            if (!socket_ready(2, now_ms() + REACH_MS, stop)) failed = ETIMEDOUT;
            else if (getsockopt(sock, SOL_SOCKET, SO_ERROR, &failed, &size) != 0) failed = errno;
        }
        if (!failed) break;
        why = failed == ECONNREFUSED ? FOIL_SHELL_REFUSED : failed == ETIMEDOUT ? FOIL_SHELL_TIMEOUT : FOIL_SHELL_NO_NETWORK;
        close(sock);
        sock = -1;
    }
    freeaddrinfo(found);
    return sock < 0 ? why : FOIL_SHELL_OK;
}

static foil_shell_error_t link_connect(const char *host, int port, uint8_t key_hash[32], bool (*stop)(void))
{
    static bool library_ready;
    if (!library_ready && libssh2_init(0) != 0) return FOIL_SHELL_PROTOCOL;
    library_ready = true;
    const foil_shell_error_t why = reach(host, port, stop);
    if (why) return why;
    session = libssh2_session_init();
    if (!session) return FOIL_SHELL_PROTOCOL;
    libssh2_session_set_blocking(session, 0);
    const int64_t until = now_ms() + KEYS_MS;
    int result;
    PATIENT(result, libssh2_session_handshake(session, sock), until, stop);
    if (result == LIBSSH2_ERROR_EAGAIN) return FOIL_SHELL_TIMEOUT;
    if (result) return FOIL_SHELL_PROTOCOL;
    const char *hash = libssh2_hostkey_hash(session, LIBSSH2_HOSTKEY_HASH_SHA256);
    if (!hash) return FOIL_SHELL_PROTOCOL;
    memcpy(key_hash, hash, 32);
    return FOIL_SHELL_OK;
}

/* Some hosts ask for the password as a question instead of taking it outright. */
static void answer_questions(const char *name, int name_len, const char *instruction, int instruction_len,
                             int count, const LIBSSH2_USERAUTH_KBDINT_PROMPT *prompts,
                             LIBSSH2_USERAUTH_KBDINT_RESPONSE *responses, void **abstract)
{
    (void) name, (void) name_len, (void) instruction, (void) instruction_len, (void) prompts, (void) abstract;
    for (int i = 0; i < count; i++) {
        /* The library frees the answer, so it gets a copy. */
        responses[i].text = strdup(typed_password);
        responses[i].length = responses[i].text ? (unsigned int) strlen(typed_password) : 0;
    }
}

/* The library takes the signature over and frees it. */
static int sign(LIBSSH2_SESSION *of, unsigned char **out, size_t *size, const unsigned char *text, size_t length, void **unused)
{
    (void) of, (void) unused;
    *out = malloc(64);
    if (!*out) return -1;
    foil_shell_key_sign(text, length, *out);
    *size = 64;
    return 0;
}

static foil_shell_error_t link_login(const char *user, const char *password, int cols, int rows, bool (*stop)(void))
{
    const int64_t until = now_ms() + LOGIN_MS;
    int result = LIBSSH2_ERROR_AUTHENTICATION_FAILED;
    /* What the host takes; it may also let anyone in who only asks. */
    const char *takes;
    do takes = libssh2_userauth_list(session, user, (unsigned int) strlen(user));
    while (!takes && libssh2_session_last_errno(session) == LIBSSH2_ERROR_EAGAIN && again(until, stop));
    if (!takes && libssh2_userauth_authenticated(session)) result = 0;
    else if (!takes) result = libssh2_session_last_errno(session);
    const bool keys = takes && strstr(takes, "publickey"), words = takes && strstr(takes, "password"), questions = takes && strstr(takes, "keyboard-interactive");
    uint8_t blob[FOIL_SHELL_KEY_BLOB];
    if (keys && foil_shell_key_blob(blob)) {
        void *none = NULL;
        PATIENT(result, libssh2_userauth_publickey(session, user, blob, sizeof blob, sign, &none), until, stop);
    }
#define REFUSED (result && result != LIBSSH2_ERROR_EAGAIN && !libssh2_userauth_authenticated(session))
    if (REFUSED && words && password[0]) PATIENT(result, libssh2_userauth_password(session, user, password), until, stop);
    if (REFUSED && questions && password[0]) {
        typed_password = password;
        PATIENT(result, libssh2_userauth_keyboard_interactive(session, user, answer_questions), until, stop);
        typed_password = NULL;
    }
#undef REFUSED
    if (result == LIBSSH2_ERROR_EAGAIN) return FOIL_SHELL_TIMEOUT;
    if (result == LIBSSH2_ERROR_SOCKET_SEND || result == LIBSSH2_ERROR_SOCKET_RECV
        || result == LIBSSH2_ERROR_SOCKET_DISCONNECT)
        return FOIL_SHELL_PROTOCOL;
    if (result) return keys && !words && !questions ? FOIL_SHELL_KEYS_ONLY : FOIL_SHELL_AUTH;

    do channel = libssh2_channel_open_session(session);
    while (!channel && libssh2_session_last_errno(session) == LIBSSH2_ERROR_EAGAIN && again(until, stop));
    if (!channel) return libssh2_session_last_errno(session) == LIBSSH2_ERROR_EAGAIN ? FOIL_SHELL_TIMEOUT : FOIL_SHELL_PROTOCOL;
    PATIENT(result, libssh2_channel_request_pty_ex(channel, TERM_NAME, sizeof TERM_NAME - 1, NULL, 0, cols, rows, 0, 0),
            until, stop);
    if (!result) PATIENT(result, libssh2_channel_shell(channel), until, stop);
    if (result == LIBSSH2_ERROR_EAGAIN) return FOIL_SHELL_TIMEOUT;
    if (result) return FOIL_SHELL_PROTOCOL;
    /* A quiet session is kept open through routers that forget idle connections. */
    libssh2_keepalive_config(session, 0, ALIVE_SECONDS);
    return FOIL_SHELL_OK;
}

static int link_read(uint8_t *out, int max)
{
    const ssize_t count = libssh2_channel_read(channel, (char *) out, (size_t) max);
    if (count > 0) return (int) count;
    if (count < 0 && count != LIBSSH2_ERROR_EAGAIN) return -1;
    return libssh2_channel_eof(channel) ? -1 : 0;
}

static int link_write(const uint8_t *bytes, int count)
{
    const ssize_t sent = libssh2_channel_write(channel, (const char *) bytes, (size_t) count);
    if (sent >= 0) return (int) sent;
    return sent == LIBSSH2_ERROR_EAGAIN ? 0 : -1;
}

static void link_wait(int ms)
{
    int next = 0;
    libssh2_keepalive_send(session, &next);
    socket_ready(1, now_ms() + ms, NULL);
}

static void link_resize(int cols, int rows)
{
    const int64_t until = now_ms() + 2000;
    int result;
    PATIENT(result, libssh2_channel_request_pty_size(channel, cols, rows), until, NULL);
    (void) result;
}

static void link_close(void)
{
    if (session) {
        /* Saying goodbye may wait, but not for long: the other side may be gone. */
        libssh2_session_set_blocking(session, 1);
        libssh2_session_set_timeout(session, 1000);
        if (channel) libssh2_channel_free(channel);
        libssh2_session_disconnect(session, "bye");
        libssh2_session_free(session);
    }
    if (sock >= 0) close(sock);
    channel = NULL, session = NULL, sock = -1;
}

const foil_shell_link_t foil_shell_libssh2 = {
    .connect = link_connect,
    .login = link_login,
    .read = link_read,
    .write = link_write,
    .wait = link_wait,
    .resize = link_resize,
    .close = link_close,
    .key = FOIL_SHELL_KEY_KEPT,
};
