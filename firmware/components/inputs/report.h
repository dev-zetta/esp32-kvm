#pragma once

#include "hid_keyboard.h"
#include "kvm_input.h"

// HID report IDs are local to a single interface or Bluetooth map.
typedef struct {
    uint8_t id;
    uint16_t input_bits;
    uint16_t output_bits;
} kvm_report_size_t;

typedef struct {
    uint16_t offset, usage;
    uint8_t id, width;
} kvm_consumer_field_t;

typedef struct {
    hid_keyboard_t keyboard;
    kvm_report_size_t sizes[16];
    kvm_consumer_field_t media[32];
    uint8_t size_count, media_count;
    bool numbered, led_output;
    uint8_t led_id;
} kvm_report_map_t;

// Input for decode() includes a leading ID when map->numbered is set.
// Invalid, partial, unrelated and rollover reports produce no event.
bool report_parse(kvm_report_map_t *map, const uint8_t *descriptor, size_t length);
void report_boot(kvm_report_map_t *map, bool keyboard);
bool report_decode(const kvm_report_map_t *map, const uint8_t *data, size_t length, uint8_t source,
                   kvm_input_t *out);
