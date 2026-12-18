#include "report.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

// Three report IDs on one interface. They must never release one another.
static const unsigned char combined[] = {
    0x05, 1,    0x09, 6,    0xa1, 1,    0x85, 1,    0x05, 7,    0x19, 0xe0, 0x29, 0xe7, 0x15, 0,
    0x25, 1,    0x75, 1,    0x95, 8,    0x81, 2,    0x95, 1,    0x75, 8,    0x81, 1,    0x05, 8,
    0x19, 1,    0x29, 5,    0x95, 5,    0x75, 1,    0x91, 2,    0x95, 1,    0x75, 3,    0x91, 1,
    0x05, 7,    0x19, 0,    0x29, 0x65, 0x15, 0,    0x25, 0x65, 0x95, 6,    0x75, 8,    0x81, 0,
    0xc0, 0x05, 1,    0x09, 2,    0xa1, 1,    0x85, 2,    0x05, 9,    0x19, 1,    0x29, 5,    0x15,
    0,    0x25, 1,    0x95, 5,    0x75, 1,    0x81, 2,    0x95, 1,    0x75, 3,    0x81, 1,    0x05,
    1,    0x09, 0x30, 0x09, 0x31, 0x16, 1,    0x80, 0x26, 0xff, 0x7f, 0x75, 16,   0x95, 2,    0x81,
    6,    0x09, 0x38, 0x15, 0x81, 0x25, 0x7f, 0x75, 8,    0x95, 1,    0x81, 6,    0x05, 12,   0x0a,
    0x38, 2,    0x81, 6,    0xc0, 0x05, 12,   0x09, 1,    0xa1, 1,    0x85, 3,    0x15, 0,    0x26,
    0xff, 3,    0x19, 0,    0x2a, 0xff, 3,    0x75, 16,   0x95, 1,    0x81, 0,    0xc0,
};
static const unsigned char bitmap[] = {
    0x05, 12, 0x09, 1,    0xa1, 1,    0x15, 0,    0x25, 1, 0x75, 1, 0x95, 2, 0x81, 1,
    0x95, 3,  0x09, 0xcd, 0x09, 0xe9, 0x09, 0xea, 0x81, 2, 0x95, 3, 0x81, 1, 0xc0,
};

#define DECODE(m, s, ...)                                                                                    \
    report_decode((m), (uint8_t[]){__VA_ARGS__}, sizeof((uint8_t[]){__VA_ARGS__}), (s), &out)

int main(void) {
    kvm_report_map_t m;
    kvm_input_t out;
    assert(report_parse(&m, combined, sizeof(combined)));
    assert(m.numbered && m.led_output && m.led_id == 1);
    assert(DECODE(&m, 4, 1, 0x82, 0, 8, 4, 0, 5, 6, 7));
    assert(out.fields == KVM_KEYBOARD && out.source == 4 && out.modifiers == 0x82);
    assert(!memcmp(out.keys, (uint8_t[]){4, 5, 6, 7, 8, 0}, 6));
    assert(!DECODE(&m, 4, 1, 0, 0, 1, 1, 1, 1, 1, 1));  // rollover
    assert(!DECODE(&m, 4, 1, 0, 0, 4));                 // partial
    assert(!DECODE(&m, 4, 77, 1, 2, 3, 4, 5, 6, 7, 8)); // unknown id
    assert(DECODE(&m, 8, 2, 0x19, 0x12, 1, 0x88, 0xff, 0xff, 1));
    assert(out.fields == KVM_MOUSE && out.source == 8 && out.buttons == 0x19);
    assert(out.dx == 274 && out.dy == -120 && out.wheel == -1 && out.pan == 1);
    assert(!DECODE(&m, 8, 2, 0, 1, 0, 2, 0, 1));
    assert(DECODE(&m, 8, 3, 0xe9, 0));
    assert(out.fields == KVM_CONSUMER && out.consumer == 0xe9);
    assert(DECODE(&m, 8, 3, 0, 0) && !out.consumer);
    assert(report_parse(&m, bitmap, sizeof(bitmap)) && !m.numbered);
    assert(DECODE(&m, 0, 4) && out.consumer == 0xcd);
    assert(DECODE(&m, 0, 16) && out.consumer == 0xea);
    assert(DECODE(&m, 0, 0) && out.fields == KVM_CONSUMER && !out.consumer);
    assert(!report_parse(&m, NULL, 0));
    assert(!report_parse(&m, (uint8_t[]){0x85, 0}, 2));
    assert(!report_parse(&m, (uint8_t[]){0x76, 0xff}, 2));
    assert(!report_parse(&m, (uint8_t[]){0xb4}, 1));
    assert(!report_parse(&m, (uint8_t[]){0x75, 32, 0x96, 0xff, 0xff, 0x81, 0}, 7));
    report_boot(&m, true);
    assert(m.led_output && DECODE(&m, 1, 0x40, 0, 0x47, 0, 0, 0, 0, 0));
    assert(out.fields == KVM_KEYBOARD && out.modifiers == 0x40 && out.keys[0] == 0x47);
    report_boot(&m, false);
    assert(DECODE(&m, 2, 5, 0xfc, 8) && out.buttons == 5 && out.dx == -4 && out.dy == 8);
    assert(!DECODE(&m, 2, 1, 2));
    puts("PASS HID descriptor, mixed reports, LEDs, rollover, rejected frames, five buttons, wheels and "
         "media");
}
