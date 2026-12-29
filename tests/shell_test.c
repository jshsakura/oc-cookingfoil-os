/*
 * The shell session from the interface's side: first the recorded session, then real SSH
 * against tests/fake_sshd.py on this machine. Run without arguments.
 *
 * The SSH part needs Python with asyncssh and is skipped without it. FOIL_SSHD names
 * another way to start the server, for instance through a tool that fetches asyncssh.
 */
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#include "port.h"
#include "shell.h"
#include "term.h"

static char data[200];
static int checks, failures;
static term_t screen;
static char heard[16384];
static int heard_size;

const char *port_data_dir(void) { return data; }
void port_random(void *out, size_t size) { for (size_t i = 0; i < size; i++) ((uint8_t *) out)[i] = (uint8_t) (i * 7 + 1); }

static void yes(const char *what, bool right)
{
    checks++;
    if (right) return;
    failures++;
    printf("FAIL %s\n", what);
}

static void number(const char *what, long got, long want)
{
    checks++;
    if (got == want) return;
    failures++;
    printf("FAIL %s: got %ld, wanted %ld\n", what, got, want);
}

static int64_t now_ms(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return t.tv_sec * 1000LL + t.tv_nsec / 1000000;
}

/* What an interface does every frame: takes what came and puts it on the terminal. */
static void frame(void)
{
    uint8_t piece[256];
    int count;
    while ((count = foil_shell_read(piece, sizeof piece)) > 0) {
        term_feed(&screen, piece, count);
        if (heard_size + count < (int) sizeof heard) {
            memcpy(heard + heard_size, piece, (size_t) count);
            heard_size += count;
            heard[heard_size] = 0;
        }
    }
    count = term_take_answer(&screen, piece, sizeof piece);
    if (count) foil_shell_write(piece, count);
    usleep(5000);
}

static bool reaches(foil_shell_state_t wanted, int ms)
{
    const int64_t until = now_ms() + ms;
    while (foil_shell_state() != wanted && now_ms() < until) frame();
    if (foil_shell_state() == wanted) return true;
    printf("  state %d, error %d, wanted state %d\n", foil_shell_state(), foil_shell_error(), wanted);
    return false;
}

static bool hears(const char *text, int ms)
{
    const int64_t until = now_ms() + ms;
    while (!strstr(heard, text) && now_ms() < until) frame();
    return strstr(heard, text) != NULL;
}

static void type(const char *text) { foil_shell_write((const uint8_t *) text, (int) strlen(text)); }

static bool opens(const char *host, int port, const char *user, const char *password)
{
    term_start(&screen, 40, 12);
    heard_size = 0, heard[0] = 0;
    return foil_shell_open(host, port, user, password, 40, 12);
}

static void closes(void)
{
    foil_shell_close();
    yes("a closed session comes to rest", reaches(FOIL_SHELL_IDLE, 3000));
}

/* The text of one row of the terminal, ASCII only. */
static const char *row(int r)
{
    static char text[TERM_COLS_MAX + 1];
    int end = 0;
    for (int col = 0; col < term_cols(&screen); col++) {
        const uint32_t ch = term_row(&screen, r)[col].ch;
        text[col] = ch >= 32 && ch < 127 ? (char) ch : ch ? '?' : ' ';
        if (text[col] != ' ') end = col + 1;
    }
    text[end] = 0;
    return text;
}

static bool known_has(const char *text)
{
    char path[300], all[4096] = "";
    snprintf(path, sizeof path, "%s/shell/known", data);
    FILE *file = fopen(path, "rb");
    if (!file) return false;
    all[fread(all, 1, sizeof all - 1, file)] = 0;
    fclose(file);
    return strstr(all, text) != NULL;
}

/* ------------------------------------------------------------------ the recording */

static void recorded(void)
{
    setenv("FOIL_FAKE_SHELL", "1", 1);
    yes("the recorded session starts", opens("demo.example.com", 22, "foil", "anything"));
    number("it is connecting at once", foil_shell_state(), FOIL_SHELL_CONNECTING);
    yes("a second session is turned away", !foil_shell_open("demo.example.com", 22, "foil", "x", 40, 12));
    yes("it opens without a question", reaches(FOIL_SHELL_OPEN, 3000));
    yes("the listing arrives", hears("title.png", 2000));
    yes("the welcome is on the first row", !strcmp(row(0), "Welcome to the CookingFoil demo host."));
    yes("the command is on the second", strstr(row(1), "$ ls --color") != NULL);
    const term_cell_t *cells = term_row(&screen, 2);
    yes("a folder is bold blue", cells[0].ch == 'g' && cells[0].fg == 4 && (cells[0].attr & TERM_BOLD));
    yes("hangul takes two cells", cells[7].ch == 0xc0ac && (cells[7].attr & TERM_WIDE));
    yes("a plain file has no colour", strstr(row(2), "notes.txt") && cells[23].ch == 'n' && cells[23].fg == TERM_DEFAULT);

    type("pwd\r");
    yes("typing is echoed and answered", hears("sh: pwd: not found", 2000));
    type("exit\r");
    yes("exit ends the session", reaches(FOIL_SHELL_CLOSED, 2000));
    closes();
    yes("the recording keeps no host key", !known_has("demo.example.com"));

    yes("a wrong password", opens("demo.example.com", 22, "foil", "wrong") && reaches(FOIL_SHELL_FAILED, 3000));
    number("is an authentication failure", foil_shell_error(), FOIL_SHELL_AUTH);
    yes("a failed session can be tried again", opens("down.example.com", 22, "foil", "x") && reaches(FOIL_SHELL_FAILED, 3000));
    number("a host that is not there times out", foil_shell_error(), FOIL_SHELL_TIMEOUT);
    closes();

    setenv("FOIL_FAKE_SHELL", "2", 1);
    yes("a first visit", opens("demo.example.com", 22, "foil", "x") && reaches(FOIL_SHELL_ASK_HOST_KEY, 3000));
    yes("shows a fingerprint", !strncmp(foil_shell_fingerprint(), "SHA256:", 7) && strlen(foil_shell_fingerprint()) == 50);
    yes("of a host not seen before", !foil_shell_key_changed());
    usleep(200000);
    number("and waits for the answer", foil_shell_state(), FOIL_SHELL_ASK_HOST_KEY);
    foil_shell_trust(false);
    yes("no ends it", reaches(FOIL_SHELL_FAILED, 2000));
    number("as a host key failure", foil_shell_error(), FOIL_SHELL_HOST_KEY);
    yes("asked again", opens("demo.example.com", 22, "foil", "x") && reaches(FOIL_SHELL_ASK_HOST_KEY, 3000));
    foil_shell_trust(true);
    yes("yes goes on", reaches(FOIL_SHELL_OPEN, 2000) && hears("title.png", 2000));
    closes();
    yes("giving up while it asks", opens("demo.example.com", 22, "foil", "x") && reaches(FOIL_SHELL_ASK_HOST_KEY, 3000));
    closes();
    unsetenv("FOIL_FAKE_SHELL");
}

/* ------------------------------------------------------------------ real SSH */

static pid_t server;
static FILE *server_says;

/* Starts the server and returns its port: 0 when it cannot run here. */
static int server_start(void)
{
    const char *command = getenv("FOIL_SSHD");
    int pipes[2];
    if (pipe(pipes) != 0) return 0;
    server = fork();
    if (server == 0) {
        setpgid(0, 0);
        dup2(pipes[1], 1);
        close(pipes[0]);
        execl("/bin/sh", "sh", "-c", command ? command : "exec python3 " FOIL_TESTS "/fake_sshd.py", (char *) NULL);
        _exit(127);
    }
    close(pipes[1]);
    server_says = fdopen(pipes[0], "r");
    int port = 0;
    char line[64];
    if (!fgets(line, sizeof line, server_says) || sscanf(line, "port %d", &port) != 1) return 0;
    return port;
}

static void server_stop(void)
{
    if (server > 0) {
        kill(-server, SIGTERM);
        kill(server, SIGTERM);
        waitpid(server, NULL, 0);
    }
}

static void real(void)
{
    const int port = server_start();
    if (!port) {
        printf("SKIPPED real SSH: tests/fake_sshd.py did not start (asyncssh missing?)\n");
        server_stop();
        return;
    }
    char name[64];
    snprintf(name, sizeof name, "127.0.0.1:%d SHA256:", port);

    yes("a first visit asks", opens("127.0.0.1", port, "foil", "demo-pass") && reaches(FOIL_SHELL_ASK_HOST_KEY, 10000));
    yes("about a host not seen before", !foil_shell_key_changed());
    char first[64];
    snprintf(first, sizeof first, "%s", foil_shell_fingerprint());
    yes("with a fingerprint", !strncmp(first, "SHA256:", 7) && strlen(first) == 50);
    yes("nothing is kept before the answer", !known_has(name));
    foil_shell_trust(false);
    yes("no ends it", reaches(FOIL_SHELL_FAILED, 3000));
    number("as a host key failure", foil_shell_error(), FOIL_SHELL_HOST_KEY);
    yes("and keeps nothing", !known_has(name));

    yes("asked again", opens("127.0.0.1", port, "foil", "demo-pass") && reaches(FOIL_SHELL_ASK_HOST_KEY, 10000));
    foil_shell_trust(true);
    yes("yes logs in", reaches(FOIL_SHELL_OPEN, 10000));
    yes("the key is kept", known_has(name) && known_has(first));
    yes("the server saw the terminal that was asked for", hears("term=" TERM_NAME " 40x12", 5000));
    yes("and its prompt is on the screen", hears("ready$ ", 5000) && !strcmp(row(1), "ready$"));
    type("hello\r");
    yes("a line goes there and its answer comes back", hears("you said: hello", 5000));
    foil_shell_resize(30, 8);
    yes("a new size reaches the server", hears("size 30x8", 5000));
    type("after\r");
    yes("and the session goes on", hears("you said: after", 5000));
    type("exit\r");
    yes("exit ends the session", reaches(FOIL_SHELL_CLOSED, 5000));
    closes();

    yes("a known host is not asked about", opens("127.0.0.1", port, "foil", "demo-pass") && reaches(FOIL_SHELL_OPEN, 10000));
    closes();

    yes("a wrong password", opens("127.0.0.1", port, "foil", "not-it") && reaches(FOIL_SHELL_FAILED, 15000));
    number("is an authentication failure", foil_shell_error(), FOIL_SHELL_AUTH);

    /* The server comes back with another key on the same port. */
    yes("the server is told to change its key", opens("127.0.0.1", port, "rekey", "demo-pass") && reaches(FOIL_SHELL_OPEN, 10000));
    closes();
    char line[64];
    yes("and does", fgets(line, sizeof line, server_says) && !strncmp(line, "rekeyed", 7));
    yes("a changed key asks", opens("127.0.0.1", port, "foil", "demo-pass") && reaches(FOIL_SHELL_ASK_HOST_KEY, 10000));
    yes("and says that it changed", foil_shell_key_changed());
    yes("with the new fingerprint", strcmp(first, foil_shell_fingerprint()) != 0);
    usleep(300000);
    number("it does not go on by itself", foil_shell_state(), FOIL_SHELL_ASK_HOST_KEY);
    yes("the old key is still the one kept", known_has(first));
    foil_shell_trust(true);
    yes("yes replaces it", reaches(FOIL_SHELL_OPEN, 10000) && !known_has(first) && known_has(name));
    closes();
    server_stop();

    yes("a port nobody listens on", opens("127.0.0.1", port, "foil", "demo-pass") && reaches(FOIL_SHELL_FAILED, 10000));
    number("refuses", foil_shell_error(), FOIL_SHELL_REFUSED);
    yes("a name that does not exist", opens("no-such-host.invalid", 22, "foil", "x") && reaches(FOIL_SHELL_FAILED, 15000));
    number("is no network", foil_shell_error(), FOIL_SHELL_NO_NETWORK);
    closes();
}

int main(void)
{
    /* A step that never ends should at least show which steps came before it. */
    setvbuf(stdout, NULL, _IOLBF, 0);
    snprintf(data, sizeof data, "/tmp/foil-shell-test-%d", (int) getpid());
    mkdir(data, 0777);
    recorded();
    printf("the recorded session: %d checks, %d failed\n", checks, failures);
    real();
    char command[300];
    snprintf(command, sizeof command, "rm -rf '%s'", data);
    if (system(command) != 0) printf("could not remove %s\n", data);
    printf("%d checks, %d failed\n", checks, failures);
    return failures ? 1 : 0;
}
