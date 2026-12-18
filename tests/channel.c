#define _POSIX_C_SOURCE 200809L
#include "channel.h"
#include <assert.h>
#include <pthread.h>
#include <signal.h>
#include <stdio.h>
#include <string.h>
#include <sys/socket.h>
#include <time.h>
#include <unistd.h>
#include <fcntl.h>

typedef struct {
    bool server, bad_key, silent;
    int fd;
    unsigned count;
    channel_result_t result;
} endpoint_t;
static uint32_t millis(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (uint32_t)((uint64_t)t.tv_sec * 1000 + t.tv_nsec / 1000000);
}
static void pause_briefly(void) {
    nanosleep(&(struct timespec){.tv_nsec = 500000}, NULL);
}
static int entropy(void *ctx, unsigned char *out, size_t len) {
    (void)ctx;
    int fd = open("/dev/urandom", O_RDONLY);
    assert(fd >= 0);
    ssize_t n = read(fd, out, len);
    close(fd);
    return n == (ssize_t)len ? 0 : -1;
}
static bool emit(void *ctx, message_t *m, bool due) {
    endpoint_t *e = ctx;
    if (e->silent)
        return true;
    if (!e->server && due)
        m->kind = WIRE_STATUS;
    if (e->server && m->seq <= 1000) {
        m->kind = m->seq % 2 ? WIRE_INPUT : WIRE_RELEASE;
        m->report.dx = (int16_t)(-((int)m->seq));
    } else if (e->server && due)
        m->kind = WIRE_PING;
    return true;
}
static bool accept_frame(void *ctx, const message_t *m) {
    endpoint_t *e = ctx;
    assert(!e->bad_key);
    assert(m->seq == ++e->count);
    if (e->server)
        assert(m->kind == WIRE_STATUS);
    else {
        assert(m->kind == (m->seq % 2 ? WIRE_INPUT : WIRE_RELEASE));
        assert(m->report.dx == -(int)m->seq);
        if (m->seq == 1000)
            return false;
    }
    return true;
}
static void *run(void *arg) {
    endpoint_t *e = arg;
    uint8_t key[32];
    memset(key, e->bad_key ? 0x22 : 0x33, sizeof key);
    channel_ops_t ops = {millis, pause_briefly, entropy, accept_frame, emit};
    mbedtls_net_context net = {.fd = e->fd};
    e->result = channel_run(&net, e->server, key, &ops, e);
    mbedtls_net_free(&net);
    return NULL;
}
static void exchange(bool bad_key, bool silent) {
    int pair[2];
    assert(socketpair(AF_UNIX, SOCK_STREAM, 0, pair) == 0);
    endpoint_t server = {.server = true, .fd = pair[0], .silent = silent};
    endpoint_t client = {.fd = pair[1], .bad_key = bad_key};
    pthread_t tid;
    assert(pthread_create(&tid, NULL, run, &server) == 0);
    run(&client);
    assert(pthread_join(tid, NULL) == 0);
    if (bad_key) {
        assert(server.result == CHANNEL_AUTH_FAILED && client.result == CHANNEL_AUTH_FAILED);
        assert(!server.count && !client.count);
    } else if (silent) {
        assert(client.result == CHANNEL_EXPIRED && !client.count && server.count > 0);
    } else
        assert(client.count == 1000 && server.count > 0);
}
int main(void) {
    signal(SIGPIPE, SIG_IGN);
    exchange(false, false);
    exchange(true, false);
    exchange(false, true);
    puts("PASS native mbedTLS session, 1000 ordered frames, wrong key rejection, silent peer lease expiry");
}
