#pragma once
#include <stdbool.h>
#include "kvm_input.h"

#define KVM_SOURCES 16
#define KVM_SLOTS 4
#define KVM_LEASE_MS 250
typedef struct {
    uint8_t modifiers, keys[6], buttons;
    uint16_t consumer;
    int16_t dx, dy;
    int8_t wheel, pan;
} report_t;
typedef struct {
    uint8_t trigger, order[KVM_SLOTS];
    uint16_t tap_ms;
} shortcuts_t;
typedef void (*emit_fn)(unsigned slot, const report_t *report, bool release);
typedef struct {
    report_t physical[KVM_SOURCES], blocked[KVM_SOURCES], last;
    shortcuts_t hot;
    emit_fn emit;
    unsigned active, online;
    uint32_t started;
    uint8_t phase, owner;
} router_t;
void router_init(router_t *r, shortcuts_t hot, emit_fn emit);
void router_online(router_t *r, unsigned mask);
bool router_select(router_t *r, unsigned slot); // 0 cycles through configured order
void router_input(router_t *r, const kvm_input_t *e, uint32_t ms);
void router_tick(router_t *r, uint32_t ms);
void router_reset_sources(router_t *r, unsigned from, unsigned to);
