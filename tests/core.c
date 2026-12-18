#include "router.h"
#include "wire.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

static router_t r;
static report_t pc[5];
static unsigned writes, releases;
static uint32_t clock_ms;
static void observe(unsigned slot, const report_t *in, bool release) {
    assert(slot == r.active && (r.online & (1u << (slot - 1))));
    assert(!memchr(in->keys, 71, 6) || r.phase != 3);
    if (release) {
        assert(!memcmp(in, &(report_t){0}, sizeof *in));
        releases++;
    }
    // Exercise the bytes each USB receiver consumes, rather than passing structs.
    message_t message = {.kind = release ? WIRE_RELEASE : WIRE_INPUT, .seq = ++writes, .report = *in},
              decoded;
    uint8_t bytes[WIRE_LEN];
    wire_write(bytes, &message);
    assert(wire_read(&decoded, bytes) && decoded.seq == writes && decoded.kind == message.kind);
    pc[slot] = decoded.report;
    assert(!memcmp(&pc[slot], in, sizeof *in));
}
static void reset(void) {
    memset(pc, 0, sizeof pc);
    writes = releases = 0;
    clock_ms = 1;
    router_init(&r, (shortcuts_t){.trigger = 71, .order = {1, 2, 3, 4}, .tap_ms = 400}, observe);
    router_online(&r, 3);
}
static void input(kvm_input_t e) {
    router_input(&r, &e, clock_ms += 10);
}
static void key(uint8_t k) {
    input((kvm_input_t){.fields = KVM_KEYBOARD, .keys = {k}});
}
static void tap(uint8_t k) {
    key(k);
    key(0);
}
static void shortcut(uint8_t command) {
    tap(r.hot.trigger);
    tap(r.hot.trigger);
    tap(command);
}
static bool neutral(unsigned i) {
    return !memcmp(&pc[i], &(report_t){0}, sizeof(report_t));
}
static void cycle_test(void) {
    reset();
    for (int i = 0; i < 1000; i++) {
        unsigned a = r.active, b = 3 - a, base = writes;
        input((kvm_input_t){.fields = KVM_KEYBOARD, .source = 9, .keys = {5, 6}, .modifiers = 2});
        input((kvm_input_t){
            .fields = KVM_MOUSE, .source = 1, .buttons = 17, .dx = -200, .wheel = -2, .pan = 1});
        input((kvm_input_t){.fields = KVM_CONSUMER, .source = 3, .consumer = 0xe9});
        assert(pc[a].keys[0] == 5 && pc[a].buttons == 17 && pc[a].consumer == 0xe9 && neutral(b));
        shortcut(i % 2 ? 40 : 29 + b);
        assert(r.active == b && neutral(a) && neutral(b) && writes == base + 4);
        input((kvm_input_t){.fields = KVM_KEYBOARD, .source = 9, .keys = {5, 6}, .modifiers = 2});
        input((kvm_input_t){.fields = KVM_MOUSE, .source = 1, .buttons = 17});
        assert(neutral(b) && writes == base + 4);
        router_reset_sources(&r, 1, 16);
        tap(10);
        assert(writes == base + 6 && neutral(a) && neutral(b));
    }
    assert(releases == 1000);
}
static void shortcuts(void) {
    reset();
    shortcut(33);
    shortcut(41);
    assert(r.active == 1 && !writes);
    tap(71);
    assert(!writes);
    router_tick(&r, clock_ms += 401);
    assert(writes == 2 && neutral(1));
    tap(71);
    tap(5);
    assert(writes == 6);
    key(71);
    router_tick(&r, clock_ms += 401);
    assert(pc[1].keys[0] == 71);
    key(0);
    tap(71);
    tap(71);
    router_tick(&r, clock_ms += 2001);
    key(31);
    assert(r.active == 1 && pc[1].keys[0] == 31);
    key(0);
    clock_ms = UINT32_MAX - 25;
    shortcut(31);
    assert(r.active == 2);
    r.hot = (shortcuts_t){.trigger = 104, .order = {1, 3, 4, 2}, .tap_ms = 150};
    router_online(&r, 15);
    shortcut(40);
    assert(r.active == 1);
    shortcut(40);
    assert(r.active == 3);
    shortcut(33);
    assert(r.active == 4);
    router_online(&r, 2);
    assert(router_select(&r, 0) && r.active == 2);
    assert(!router_select(&r, 5));
}
static void sources(void) {
    reset();
    key(8);
    input((kvm_input_t){.fields = KVM_KEYBOARD, .source = 8, .keys = {8, 12}, .modifiers = 1});
    key(0);
    assert(pc[1].keys[0] == 8 && pc[1].keys[1] == 12 && pc[1].modifiers == 1);
    input((kvm_input_t){.fields = KVM_MOUSE, .source = 2, .dx = -300, .dy = 300, .wheel = 2, .buttons = 3});
    assert(pc[1].dx == -300 && pc[1].wheel == 2);
    input((kvm_input_t){.fields = KVM_DISCONNECT, .source = 8});
    assert(!pc[1].keys[0] && !pc[1].modifiers && !pc[1].dx && pc[1].buttons == 3);
    input((kvm_input_t){.fields = KVM_DISCONNECT, .source = 2});
    assert(neutral(1));
    router_online(&r, 2);
    key(4);
    router_online(&r, 3);
    key(4);
    assert(neutral(1));
    key(0);
    key(4);
    assert(pc[1].keys[0] == 4);
    assert(router_select(&r, 2) && neutral(1));
    key(4);
    assert(neutral(2));
    key(0);
    key(4);
    assert(pc[2].keys[0] == 4);
}
static void wire(void) {
    kvm_input_t e = {.source = 15,
                     .fields = 7,
                     .modifiers = 7,
                     .keys = {1, 2, 3, 4, 5, 6},
                     .buttons = 31,
                     .consumer = 0x225,
                     .dx = -32767,
                     .dy = 32767,
                     .wheel = -127,
                     .pan = 127},
                out;
    char line[2 * WIRE_LEN + 1];
    uint32_t seq = 0;
    event_hex(line, &e, UINT32_MAX);
    assert(event_unhex(&out, &seq, line) && seq == UINT32_MAX);
    assert(out.dx == e.dx && out.dy == e.dy && out.consumer == 0x225 && out.wheel == -127 && out.pan == 127);
    for (int i = 0; i < WIRE_LEN * 2; i++) {
        char c = line[i];
        line[i] = c == 'a' ? 'b' : 'a';
        assert(!event_unhex(&out, &seq, line));
        line[i] = c;
    }
    assert(!event_unhex(&out, &seq, "00"));
    e.source = 0;
    event_hex(line, &e, 13);
    assert(!event_unhex(&out, &seq, line));
}
int main(void) {
    cycle_test();
    shortcuts();
    sources();
    wire();
    puts("PASS 1000 simulated handoffs, shortcut/hold/disconnect/rollover and wire corruption cases");
}
