/*
 * What the serial line says of a program's request that was refused: core/widget_net.c over ports/host/net.c, against a
 * server of its own. The program itself gets the number and nothing more.
 */
#include <arpa/inet.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <time.h>
#include <unistd.h>

#include "app.h"
#include "engine.h"
#include "foil_app.h"
#include "hub.h"
#include "port.h"
#include "port_net.h"
#include "widget_net.h"

int64_t port_us(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return t.tv_sec * 1000000LL + t.tv_nsec / 1000;
}

static int server;
static const char *volatile reply;

static void *serve(void *unused)
{
    (void) unused;
    for (int c; (c = accept(server, NULL, NULL)) >= 0; close(c)) {
        char in[2048];
        size_t n = 0;
        for (ssize_t got; n < sizeof in - 1 && (got = read(c, in + n, sizeof in - 1 - n)) > 0;) {
            in[n += (size_t) got] = 0;
            if (strstr(in, "\r\n\r\n")) break;
        }
        if (write(c, reply, strlen(reply)) < 0) break;
    }
    return NULL;
}

static int asked(const char *url, const char *auth, char *out, size_t size)
{
    FILE *kept = tmpfile();
    fflush(stdout);
    const int screen = dup(1);
    dup2(fileno(kept), 1);
    foil_fetch_t *f = foil_widget_net()->start("GET", url, "Accept: text/html", auth, NULL, 0, false);
    foil_http_res_t r = {.state = FOIL_HTTP_PENDING};
    for (int i = 0; f && i < 500 && r.state == FOIL_HTTP_PENDING; i++) {
        usleep(10000);
        foil_widget_net()->look(f, &r, NULL, 0);
    }
    if (f) foil_widget_net()->end(f);
    fflush(stdout);
    dup2(screen, 1);
    close(screen);
    rewind(kept);
    out[fread(out, 1, size - 1, kept)] = 0;
    fclose(kept);
    return r.status;
}

static int bad;
static void same(const char *what, int status, int want, const char *text, const char *line)
{
    const bool good = status == want && !strcmp(text, line);
    printf("%s %s\n", good ? "ok  " : "FAIL", what);
    if (!good) bad++, printf("  %d, not %d\n  [%s] and not\n  [%s]\n", status, want, text, line);
}

int main(void)
{
    struct sockaddr_in at = {.sin_family = AF_INET, .sin_addr.s_addr = htonl(INADDR_LOOPBACK)};
    socklen_t len = sizeof at;
    pthread_t t;
    char url[128], login[128], out[1024], line[512], page[1024];
    server = socket(AF_INET, SOCK_STREAM, 0);
    if (bind(server, (struct sockaddr *) &at, sizeof at) || listen(server, 4) || getsockname(server, (struct sockaddr *) &at, &len)) return 1;
    const int port = ntohs(at.sin_port);
    pthread_create(&t, NULL, serve, NULL);
    snprintf(url, sizeof url, "http://127.0.0.1:%d/book/7?key=abc", port);
    snprintf(login, sizeof login, "http://me:word@127.0.0.1:%d/book", port);

    reply = "HTTP/1.1 403 Forbidden\r\nContent-Length: 31\r\n\r\n<html>\r\n  <b>Not\tfrom</b> here\n";
    snprintf(line, sizeof line, "NET GET 127.0.0.1:%d refused 403: <html> <b>Not from</b> here \n", port);
    same("one line, without the address", asked(url, "", out, sizeof out), 403, out, line);
    same("without the name and the password", asked(login, "", out, sizeof out), 403, out, line);
    same("nothing of one with a token", asked(url, "Authorization: Bearer x", out, sizeof out), 403, out, "");

    char words[401];
    memset(words, 'a', 400), words[400] = 0;
    snprintf(page, sizeof page, "HTTP/1.1 500 No\r\nContent-Length: 400\r\n\r\n%s", words);
    reply = page;
    snprintf(line, sizeof line, "NET GET 127.0.0.1:%d refused 500: %.160s\n", port, words);
    same("no more than the beginning", asked(url, "", out, sizeof out), 500, out, line);

    reply = "HTTP/1.1 404 No\r\nContent-Length: 0\r\n\r\n";
    snprintf(line, sizeof line, "NET GET 127.0.0.1:%d refused 404: \n", port);
    same("one that says nothing", asked(url, "", out, sizeof out), 404, out, line);

    reply = "HTTP/1.1 200 OK\r\nContent-Length: 2\r\n\r\nhi";
    same("nothing of a good one", asked(url, "", out, sizeof out), 200, out, "");

    reply = "HTTP/1.1 302 Found\r\nLocation: https://two.example/list?key=abc&page=2&on#top\r\nSet-Cookie: seen=12345; Path=/\r\nSet-Cookie: pid=77\r\nContent-Length: 0\r\n\r\n";
    snprintf(line, sizeof line, "NET GET 127.0.0.1:%d 302: https://two.example/list?key=&page=&on | cookie seen,pid\n", port);
    same("one that sends elsewhere: no value of a key or a cookie", asked(url, "", out, sizeof out), 302, out, line);
    same("nothing of that with a token", asked(url, "Authorization: Bearer x", out, sizeof out), 302, out, "");
    reply = "HTTP/1.1 302 Found\r\nContent-Length: 0\r\n\r\n";
    snprintf(line, sizeof line, "NET GET 127.0.0.1:%d 302:  | cookie \n", port);
    same("one that does not say where", asked(url, "", out, sizeof out), 302, out, line);

    reply = "";
    snprintf(line, sizeof line, "NET GET 127.0.0.1:%d no answer: 0x0034\n", port);
    same("one that hangs up without a word", asked(url, "", out, sizeof out), 0, out, line);
    same("nothing of that with a token either", asked(url, "Authorization: Bearer x", out, sizeof out), 0, out, "");
    snprintf(url, sizeof url, "http://127.0.0.1:1/book?key=abc");
    same("nobody there", asked(url, "", out, sizeof out), 0, out, "NET GET 127.0.0.1:1 no answer: 0x0007\n");
    return bad != 0;
}
