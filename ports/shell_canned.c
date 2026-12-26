/*
 * A shell that is not there: the same few lines every time, so that pictures of the
 * terminal can be compared and the page in a browser, which cannot open a connection,
 * still has something to show. It answers a handful of commands so that typing works.
 *
 * Two things can be made to fail on purpose: the password "wrong" is not accepted, and a
 * host whose name starts with "down" is never reached.
 */
#include <stdio.h>
#include <string.h>
#include <unistd.h>

#include "shell_link.h"

#define PROMPT "\033[1;32mfoil@demo\033[0m:\033[1;34m~\033[0m$ "
#define LISTING                                                                           \
    "\033[0m\033[01;34mgames\033[0m  \033[01;34m\xec\x82\xac\xec\xa7\x84\033[0m  "        \
    "\033[01;32mhello.sh\033[0m  notes.txt\r\n"                                           \
    "\033[01;36mlatest\033[0m  \033[01;31msaves.tar.gz\033[0m  \033[01;35mtitle.png\033[0m\r\n"

static char pending[1024];
static int pending_size;
static char line[80];
static int line_size, skip;
static bool over;

static void say(const char *text)
{
    const int size = (int) strlen(text);
    if (pending_size + size > (int) sizeof pending) return;
    memcpy(pending + pending_size, text, (size_t) size);
    pending_size += size;
}

static void pause_ms(int ms, bool (*stop)(void))
{
    for (int waited = 0; waited < ms && !(stop && stop()); waited += 20) usleep(20000);
}

static foil_shell_error_t canned_connect(const char *host, int port, uint8_t key_hash[32], bool (*stop)(void))
{
    (void) port;
    pending_size = line_size = skip = 0;
    over = false;
    pause_ms(300, stop);
    if (!strncmp(host, "down", 4)) return FOIL_SHELL_TIMEOUT;
    for (int i = 0; i < 32; i++) key_hash[i] = (uint8_t) (i * 37 + 11);
    return FOIL_SHELL_OK;
}

static foil_shell_error_t canned_login(const char *user, const char *password, int cols, int rows, bool (*stop)(void))
{
    (void) user, (void) cols, (void) rows;
    pause_ms(200, stop);
    if (!strcmp(password, "wrong")) return FOIL_SHELL_AUTH;
    say("Welcome to the CookingFoil demo host.\r\n" PROMPT "ls --color\r\n" LISTING PROMPT);
    return FOIL_SHELL_OK;
}

static void run_line(void)
{
    line[line_size] = 0;
    line_size = 0;
    say("\r\n");
    if (!strcmp(line, "exit")) {
        say("logout\r\n");
        over = true;
        return;
    }
    if (!strncmp(line, "ls", 2)) say(LISTING);
    else if (!strcmp(line, "clear")) say("\033[H\033[2J");
    else if (line[0]) {
        say("sh: ");
        say(line);
        say(": not found\r\n");
    }
    say(PROMPT);
}

static int canned_write(const uint8_t *bytes, int count)
{
    for (int i = 0; i < count; i++) {
        const uint8_t c = bytes[i];
        /* Arrow keys and the like arrive as ESC [ and a letter; this shell has no use for them. */
        if (skip == 1) {
            skip = c == '[' || c == 'O' ? 2 : 0;
        } else if (skip == 2) {
            if (c >= '@') skip = 0;
        } else if (c == 27) {
            skip = 1;
        } else if (c == '\r' || c == '\n') {
            run_line();
        } else if (c == 3) {
            line_size = 0;
            say("^C\r\n" PROMPT);
        } else if (c == 4 && !line_size) {
            say("logout\r\n");
            over = true;
        } else if (c == 8 || c == 127) {
            /* One character may be several bytes; all of them go. */
            if (line_size) {
                while (line_size > 1 && (line[line_size - 1] & 0xc0) == 0x80) line_size--;
                const bool wide = (uint8_t) line[line_size - 1] >= 0xe0;
                line_size--;
                say(wide ? "\b\b  \b\b" : "\b \b");
            }
        } else if (c >= 32 && line_size < (int) sizeof line - 1) {
            const char echo[2] = {(char) c, 0};
            line[line_size++] = (char) c;
            say(echo);
        }
    }
    return count;
}

static int canned_read(uint8_t *out, int max)
{
    const int count = pending_size < max ? pending_size : max;
    memcpy(out, pending, (size_t) count);
    memmove(pending, pending + count, (size_t) (pending_size - count));
    pending_size -= count;
    return count ? count : over ? -1 : 0;
}

static void canned_wait(int ms) { usleep((useconds_t) ms * 1000); }
static void canned_resize(int cols, int rows) { (void) cols, (void) rows; }
static void canned_close(void) {}

const foil_shell_link_t foil_shell_canned = {
    .connect = canned_connect,
    .login = canned_login,
    .read = canned_read,
    .write = canned_write,
    .wait = canned_wait,
    .resize = canned_resize,
    .close = canned_close,
    .key = FOIL_SHELL_KEY_NONE,
};

const foil_shell_link_t foil_shell_canned_first_visit = {
    .connect = canned_connect,
    .login = canned_login,
    .read = canned_read,
    .write = canned_write,
    .wait = canned_wait,
    .resize = canned_resize,
    .close = canned_close,
    .key = FOIL_SHELL_KEY_ASK,
};
