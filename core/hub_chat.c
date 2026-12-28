#include "hub_chat.h"

#include "hangul.h"
#include "hub_internal.h"

#define MESSAGE_MAX 500
#define REPLY_MAX 2048 /* 600 characters of Korean are 1800 bytes */
#define PAST_MAX 3600  /* with the message inside the 8 KB the hub reads */
#define PAST_TURNS 8
#define ANSWER_MS 65000 /* the hub itself gives up after 60 s */
#define PAST_TURN 600  /* the hub takes no more; the start of a long answer tells what it was about */

static pthread_mutex_t chat_lock = PTHREAD_MUTEX_INITIALIZER;
static FOIL_FAR struct {
    foil_chat_state_t state;
    bool korean, sent;
    int64_t since;
    char message[MESSAGE_MAX * 3 + 1];
    char reply[REPLY_MAX];
    char partial[REPLY_MAX];
    char past[PAST_MAX]; /* the turns before, as the inside of a JSON array */
} chat;

/* Puts the newest turns that fit in front of each other, so the array ends up oldest first. */
static void remember(const foil_said_t *before, int count)
{
    char *cut = malloc(PAST_TURN + 1), *one = malloc(PAST_TURN * 2 + 60);
    size_t have = 0;
    chat.past[0] = 0;
    for (int i = count - 1; cut && one && i >= 0 && i >= count - PAST_TURNS; i--) {
        const char *text = before[i].text + strspn(before[i].text, " \r\n\t");
        if (!*text) continue;
        snprintf(cut, PAST_TURN + 1, "%s", text);
        foil_whole_letters(cut);
        size_t n = (size_t) sprintf(one, "{\"role\":\"%s\",\"text\":\"", before[i].mine ? "user" : "assistant");
        json_quote(cut, one + n, PAST_TURN * 2);
        strcat(one, have ? "\"}," : "\"}");
        n = strlen(one);
        if (have + n >= sizeof chat.past) break;
        memmove(chat.past + n, chat.past, have + 1);
        memcpy(chat.past, one, n);
        have += n;
    }
    free(cut);
    free(one);
}

bool foil_chat_ask(const char *message, bool korean, const foil_said_t *before, int count)
{
    bool taken = false;
    pthread_mutex_lock(&chat_lock);
    if (chat.state != FOIL_CHAT_ASKING && message[0]) {
        snprintf(chat.message, sizeof chat.message, "%s", message);
        chat.korean = korean;
        remember(before, count);
        chat.sent = false;
        chat.since = port_us();
        chat.partial[0] = 0;
        chat.state = FOIL_CHAT_ASKING;
        taken = true;
    }
    pthread_mutex_unlock(&chat_lock);
    return taken;
}

foil_chat_state_t foil_chat_state(void)
{
    pthread_mutex_lock(&chat_lock);
    const foil_chat_state_t state = chat.state;
    pthread_mutex_unlock(&chat_lock);
    return state;
}

int foil_chat_partial(char *out, int size)
{
    pthread_mutex_lock(&chat_lock);
    const int n = snprintf(out, (size_t) size, "%s", chat.partial);
    pthread_mutex_unlock(&chat_lock);
    return n;
}

/* Read by the interface only after the state left ASKING, and not written again before foil_chat_taken(). */
const char *foil_chat_reply(void) { return chat.reply; }

void foil_chat_taken(void)
{
    pthread_mutex_lock(&chat_lock);
    if (chat.state != FOIL_CHAT_ASKING) chat.state = FOIL_CHAT_IDLE;
    pthread_mutex_unlock(&chat_lock);
}

static void finish(foil_chat_state_t state, const char *reply)
{
    pthread_mutex_lock(&chat_lock);
    snprintf(chat.reply, sizeof chat.reply, "%s", reply);
    chat.state = state;
    pthread_mutex_unlock(&chat_lock);
}

/* The hub writes one JSON object a line: {"delta"} for more words, {"clear"} when it goes to look
 * something up and starts over, and last the whole {"reply"} or {"error"}. An older hub sends the last alone. */
typedef struct {
    answer_t a; /* first, so that stop_stale() can read it */
    size_t line; /* where the line being received starts */
} flow_t;

static bool flow(void *ctx, const uint8_t *data, size_t size)
{
    flow_t *f = ctx;
    const size_t before = f->a.length;
    if (!collect(&f->a, data, size)) return false;
    for (size_t i = before; i < f->a.length; i++) {
        if (f->a.text[i] != '\n') continue;
        const char *line = f->a.text + f->line;
        char more[256];
        if (i == f->line) {
            f->line = i + 1; /* an empty line only keeps the connection awake */
            continue;
        }
        f->a.text[i] = 0;
        const char *delta = foil_json_member(line, "delta"), *clear = foil_json_member(line, "clear");
        const bool words = delta && foil_json_string(delta, more, sizeof more);
        if (words || clear) {
            pthread_mutex_lock(&chat_lock);
            const size_t have = clear ? 0 : strlen(chat.partial);
            snprintf(chat.partial + have, sizeof chat.partial - have, "%s", words ? more : "");
            pthread_mutex_unlock(&chat_lock);
            f->line = i + 1;
        }
    }
    return true;
}

/* The message as a JSON string: quotes, backslashes and control characters cannot pass as they are. */
void json_quote(const char *in, char *out, size_t size)
{
    size_t n = 0;
    for (const unsigned char *p = (const unsigned char *) in; *p && n + 7 < size; p++) {
        if (*p == '"' || *p == '\\') out[n++] = '\\', out[n++] = (char) *p;
        else if (*p < 0x20) n += (size_t) snprintf(out + n, size - n, "\\u%04x", *p);
        else out[n++] = (char) *p;
    }
    out[n] = 0;
}

bool step_chat(void)
{
    char message[sizeof chat.message];
    const char *why;
    pthread_mutex_lock(&chat_lock);
    const bool wanted = chat.state == FOIL_CHAT_ASKING && !chat.sent;
    const bool korean = chat.korean;
    const int64_t since = chat.since;
    pthread_mutex_unlock(&chat_lock);
    if (!wanted || hub_coming(since, &why)) return false;
    if (why) return finish(FOIL_CHAT_FAILED, why), false;
    /* Only foil_chat_ask() writes the message, and not while the state is ASKING. */
    pthread_mutex_lock(&chat_lock);
    chat.sent = true;
    memcpy(message, chat.message, sizeof message);
    pthread_mutex_unlock(&chat_lock);

    const call_t c = call_now();
    char *body = malloc(sizeof message * 2 + PAST_MAX + 100);
    if (!body) return finish(FOIL_CHAT_FAILED, SAY_BROKEN), false;
    const int head = sprintf(body, "{\"stream\":true,\"lang\":\"%s\",\"message\":\"", korean ? "ko" : "en");
    json_quote(message, body + head, sizeof message * 2);
    /* Nobody writes to chat.past while the state is ASKING. */
    strcat(body, chat.past[0] ? "\",\"history\":[" : "\"");
    strcat(body, chat.past);
    strcat(body, chat.past[0] ? "]}" : "}");
    flow_t f = {.a = {.epoch = c.epoch}};
    /* A hub that does not stream says nothing at all until the whole answer is there. */
    const hub_body_t question = {.data = body, .size = strlen(body), .type = "application/json", .wait_ms = ANSWER_MS};
    const int status = hub_send(&c, "POST", "/api/device/chat", &question, flow, stop_stale, &f);
    free(body);
    char reply[REPLY_MAX] = "";
    if (status == 200 && f.a.text && foil_json_string(foil_json_member(f.a.text + f.line, "reply"), reply, sizeof reply) && reply[0]) finish(FOIL_CHAT_DONE, reply);
    else if (status == 0) finish(FOIL_CHAT_FAILED, SAY_UNREACHABLE);
    else if (status == 404) finish(FOIL_CHAT_FAILED, "This hub cannot talk yet");
    else if (status == 503) finish(FOIL_CHAT_FAILED, "The hub has no model set up to talk");
    else if (status == 429) finish(FOIL_CHAT_FAILED, SAY_BUSY);
    else if (status == 401 || status == 403) finish(FOIL_CHAT_FAILED, SAY_DENIED);
    else finish(FOIL_CHAT_FAILED, "No answer came. Ask again in a moment");
    free(f.a.text);
    return true;
}
