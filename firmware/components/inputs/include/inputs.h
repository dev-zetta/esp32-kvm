#pragma once

#include <stdbool.h>
#include <stdint.h>
#include "cJSON.h"
#include "kvm_input.h"

// Emit callbacks in task context. Each USB interface or BT peripheral owns a
// separate source so unplugging it cannot clear another device's held keys.
void usb_inputs_start(kvm_input_cb cb);
bool usb_inputs_connected(void);
void usb_inputs_leds(uint8_t leds);

void bt_inputs_start(kvm_input_cb cb);
bool bt_command(const char *action, const char *address, bool confirm);
void bt_status(cJSON *obj);
