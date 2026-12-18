#include "wire.h"
#include <string.h>

static void put(uint8_t *b, uint16_t n) {
    b[0] = n;
    b[1] = n >> 8;
}
static uint16_t get(const uint8_t *b) {
    return b[0] | (b[1] << 8);
}
// CRC protects the local companion UART. Network authentication is provided by TLS.
static uint16_t crc(const uint8_t *b) {
    uint16_t c = 0xffff;
    for (int i = 0; i < WIRE_LEN - 2; i++) {
        c ^= b[i] << 8;
        for (int j = 0; j < 8; j++)
            c = (c << 1) ^ ((c & 0x8000) ? 0x1021 : 0);
    }
    return c;
}
void wire_write(uint8_t b[WIRE_LEN], const message_t *m) {
    const report_t *r = &m->report;
    b[0] = 0xA1;
    b[1] = m->kind;
    put(b + 2, m->seq);
    put(b + 4, m->seq >> 16);
    b[6] = m->source;
    b[7] = m->fields;
    b[8] = r->modifiers;
    memcpy(b + 9, r->keys, 6);
    b[15] = r->buttons;
    put(b + 16, r->consumer);
    put(b + 18, r->dx);
    put(b + 20, r->dy);
    b[22] = r->wheel;
    b[23] = r->pan;
    put(b + 24, crc(b));
}
bool wire_read(message_t *m, const uint8_t b[WIRE_LEN]) {
    if (b[0] != 0xA1 || b[1] < WIRE_INPUT || b[1] > WIRE_ACK || get(b + 24) != crc(b))
        return false;
    *m = (message_t){.kind = b[1],
                     .seq = get(b + 2) | ((uint32_t)get(b + 4) << 16),
                     .source = b[6],
                     .fields = b[7],
                     .report = {.modifiers = b[8],
                                .buttons = b[15],
                                .consumer = get(b + 16),
                                .dx = (int16_t)get(b + 18),
                                .dy = (int16_t)get(b + 20),
                                .wheel = (int8_t)b[22],
                                .pan = (int8_t)b[23]}};
    memcpy(m->report.keys, b + 9, 6);
    return true;
}
static const char digits[] = "0123456789abcdef";
void event_hex(char out[2 * WIRE_LEN + 1], const kvm_input_t *e, uint32_t seq) {
    message_t m = {.kind = WIRE_BT,
                   .seq = seq,
                   .source = e->source,
                   .fields = e->fields,
                   .report = {.modifiers = e->modifiers,
                              .buttons = e->buttons,
                              .consumer = e->consumer,
                              .dx = e->dx,
                              .dy = e->dy,
                              .wheel = e->wheel,
                              .pan = e->pan}};
    memcpy(m.report.keys, e->keys, 6);
    uint8_t b[WIRE_LEN];
    wire_write(b, &m);
    for (int i = 0; i < WIRE_LEN; i++) {
        out[2 * i] = digits[b[i] >> 4];
        out[2 * i + 1] = digits[b[i] & 15];
    }
    out[2 * WIRE_LEN] = 0;
}
bool event_unhex(kvm_input_t *e, uint32_t *seq, const char *in) {
    if (!in || strlen(in) != 2 * WIRE_LEN)
        return false;
    uint8_t b[WIRE_LEN];
    for (int i = 0; i < WIRE_LEN; i++) {
        const char *hi = strchr(digits, in[2 * i]), *lo = strchr(digits, in[2 * i + 1]);
        if (!hi || !lo)
            return false;
        b[i] = ((hi - digits) << 4) | (lo - digits);
    }
    message_t m;
    if (!wire_read(&m, b) || m.kind != WIRE_BT || m.source < 8 || m.source >= 16)
        return false;
    *seq = m.seq;
    *e = (kvm_input_t){.source = m.source,
                       .fields = m.fields,
                       .modifiers = m.report.modifiers,
                       .buttons = m.report.buttons,
                       .consumer = m.report.consumer,
                       .dx = m.report.dx,
                       .dy = m.report.dy,
                       .wheel = m.report.wheel,
                       .pan = m.report.pan};
    memcpy(e->keys, m.report.keys, 6);
    return true;
}
