#pragma once
#include <stdint.h>
enum { KVM_KEYBOARD = 1, KVM_MOUSE = 2, KVM_CONSUMER = 4, KVM_DISCONNECT = 8 };
typedef struct {
    uint8_t source, fields, modifiers, keys[6], buttons;
    uint16_t consumer;
    int16_t dx, dy;
    int8_t wheel, pan;
} kvm_input_t;
typedef void (*kvm_input_cb)(const kvm_input_t *event);
