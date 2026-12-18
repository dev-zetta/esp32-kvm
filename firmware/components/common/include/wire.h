#pragma once
#include "router.h"

enum { WIRE_INPUT = 1, WIRE_RELEASE, WIRE_PING, WIRE_STATUS, WIRE_BT, WIRE_ACK };
enum { WIRE_LEN = 26 };
typedef struct {
    uint8_t kind, source, fields;
    uint32_t seq;
    report_t report;
} message_t;
void wire_write(uint8_t buf[WIRE_LEN], const message_t *msg);
bool wire_read(message_t *msg, const uint8_t buf[WIRE_LEN]);
void event_hex(char out[2 * WIRE_LEN + 1], const kvm_input_t *e, uint32_t seq);
bool event_unhex(kvm_input_t *e, uint32_t *seq, const char *in);
