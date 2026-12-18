#include "report.h"
#include <limits.h>
#include <string.h>

#define COUNT(a) (sizeof(a) / sizeof((a)[0]))

static kvm_report_size_t *size_for(kvm_report_map_t *map, uint8_t id) {
    for (unsigned i = 0; i < map->size_count; ++i) {
        if (map->sizes[i].id == id)
            return &map->sizes[i];
    }
    if (map->size_count == COUNT(map->sizes))
        return NULL;
    kvm_report_size_t *size = &map->sizes[map->size_count++];
    size->id = id;
    return size;
}

static bool media_usage(uint32_t code) {
    switch (code) {
    case 0xb0:
    case 0xb1:
    case 0xb5:
    case 0xb6:
    case 0xb7:
    case 0xcd:
    case 0xe2:
    case 0xe9:
    case 0xea: // mute, volume
    case 0x6f:
    case 0x70: // brightness
    case 0x224:
    case 0x225: // back, forward
        return true;
    default:
        return false;
    }
}

// The upstream decoder handles keyboard and pointer layouts. Read the other
// short items here for media controls, report length checks and keyboard LEDs.
// An array names its usage by value. A variable names it in the descriptor.
static bool read_controls(kvm_report_map_t *map, const uint8_t *desc, size_t len) {
    typedef struct {
        uint32_t page, count, width;
        uint8_t id;
    } globals_t;
    globals_t g = {0}, push[4];
    uint32_t usages[32] = {0}, first = 0;
    unsigned n = 0, depth = 0;
    bool range = false;
    for (size_t i = 0; i < len;) {
        const uint8_t prefix = desc[i++];
        unsigned bytes = prefix & 3;
        if (bytes == 3)
            bytes = 4;
        if (prefix == 0xfe || bytes > len - i)
            return false;
        uint32_t value = 0;
        for (unsigned j = 0; j < bytes; ++j)
            value |= (uint32_t)desc[i++] << (8 * j);
        const uint8_t tag = prefix & 0xfc;
        switch (tag) {
        case 0x04:
            g.page = value;
            break;
        case 0x08:
            if (n < COUNT(usages))
                usages[n++] = value;
            break;
        case 0x18:
            first = value;
            range = true;
            break;
        case 0x74:
            g.width = value;
            break;
        case 0x84:
            if (!value || value > 255)
                return false;
            g.id = value;
            map->numbered = true;
            break;
        case 0x94:
            g.count = value;
            break;
        case 0xa4:
            if (depth == COUNT(push))
                return false;
            push[depth++] = g;
            break;
        case 0xb4:
            if (!depth)
                return false;
            g = push[--depth];
            break;
        case 0x80:   // Input
        case 0x90: { // Output
            if (!g.count || g.count > 4096 || !g.width || g.width > 255)
                return false;
            kvm_report_size_t *s = size_for(map, g.id);
            if (!s)
                return false;
            uint16_t *bits = tag == 0x80 ? &s->input_bits : &s->output_bits;
            const uint32_t end = *bits + g.width * g.count;
            if (end > 4096)
                return false;
            if (!(value & 1) && tag == 0x80 && g.page == 12 && g.width <= 16) {
                for (unsigned j = 0; j < g.count && map->media_count < COUNT(map->media); ++j) {
                    uint32_t usage = range ? first + j : (j < n ? usages[j] : 0);
                    if (!(value & 2))
                        usage = 0;
                    else if (!media_usage(usage))
                        continue;
                    map->media[map->media_count++] = (kvm_consumer_field_t){
                        .offset = *bits + j * g.width, .width = g.width, .usage = usage, .id = g.id};
                }
            }
            // Only write standard one-byte keyboard lock LED reports.
            if (tag == 0x90 && (value & 3) == 2 && g.page == 8 && g.width == 1 && !*bits && g.count >= 3 &&
                range && first == 1) {
                map->led_output = true;
                map->led_id = g.id;
            }
            *bits = end;
            break;
        }
        }
        if (!(prefix & 12)) { // main items consume local state
            n = 0;
            range = false;
        }
    }
    if (map->led_output) {
        map->led_output = size_for(map, map->led_id)->output_bits == 8;
    }
    return depth == 0;
}

static bool has_pointer(const hid_layout_t *p) {
    return (p->x.present && p->x.relative) || (p->y.present && p->y.relative) || p->wheel.present ||
           p->pan.present;
}

// USB HID 1.11, Appendix B. Only use these fixed layouts after the keyboard
// or mouse explicitly acknowledged switching into boot protocol.
void report_boot(kvm_report_map_t *map, bool keyboard) {
    memset(map, 0, sizeof(*map));
    map->size_count = 1;
    if (keyboard) {
        hid_keyboard_open_boot(&map->keyboard);
        map->sizes[0].input_bits = 64;
        map->led_output = true;
    } else {
        map->sizes[0].input_bits = 24;
        map->keyboard.layouts.count = 1;
        hid_layout_t *p = &map->keyboard.layouts.report[0];
        p->valid = true;
        p->buttons = (hid_field_t){.present = true, .bit_size = 1, .logical_max = 1};
        p->button_count = 3;
        p->x = (hid_field_t){.present = true,
                             .relative = true,
                             .bit_size = 8,
                             .bit_offset = 8,
                             .logical_min = -127,
                             .logical_max = 127};
        p->y = p->x;
        p->y.bit_offset = 16;
    }
}

bool report_parse(kvm_report_map_t *map, const uint8_t *descriptor, size_t length) {
    memset(map, 0, sizeof(*map));
    if (!descriptor || !length || length > 4096 || !read_controls(map, descriptor, length))
        return false;
    hid_layouts_t *layouts = &map->keyboard.layouts;
    hid_layout_parse_all(descriptor, length, layouts);
    bool pointer = false;
    for (unsigned i = 0; i < layouts->count; ++i) {
        const hid_layout_t *p = &layouts->report[i];
        map->keyboard.open |= p->keys.present || p->key_bits.present;
        pointer |= has_pointer(p);
    }
    return map->keyboard.open || pointer || map->media_count;
}

static int32_t clamp(int32_t value, int32_t limit) {
    return value < -limit ? -limit : value > limit ? limit : value;
}

bool report_decode(const kvm_report_map_t *map, const uint8_t *data, size_t length, uint8_t source,
                   kvm_input_t *out) {
    if (!data || !length || length > 513)
        return false;
    const uint8_t id = map->numbered ? data[0] : 0;
    const uint8_t *payload = data + map->numbered;
    const int bytes = length - map->numbered;
    unsigned bits = 0;
    for (unsigned i = 0; i < map->size_count; ++i) {
        if (map->sizes[i].id == id)
            bits = map->sizes[i].input_bits;
    }
    if (!bits || (unsigned)bytes * 8 < bits)
        return false;
    *out = (kvm_input_t){.source = source};
    const hid_layout_t *p = hid_layouts_find(&map->keyboard.layouts, id);
    if (p && (p->keys.present || p->key_bits.present)) {
        hid_keyboard_state_t state;
        if (!hid_keyboard_decode(&map->keyboard, data, length, &state))
            return false;
        out->fields |= KVM_KEYBOARD;
        out->modifiers = state.modifiers;
        uint16_t key = 0;
        unsigned n = 0;
        while (hid_keyboard_next_down(&state, &key)) {
            if (key >= 0xe0 && key <= 0xe7)
                continue;
            if (n == COUNT(out->keys))
                return false; // keep last valid 6KRO state
            out->keys[n++] = key;
        }
    }
    if (p && has_pointer(p)) {
        out->fields |= KVM_MOUSE;
        if (p->x.relative)
            out->dx = clamp(hid_layout_read(payload, bytes, &p->x), INT16_MAX);
        if (p->y.relative)
            out->dy = clamp(hid_layout_read(payload, bytes, &p->y), INT16_MAX);
        out->wheel = clamp(hid_layout_read(payload, bytes, &p->wheel), INT8_MAX);
        out->pan = clamp(hid_layout_read(payload, bytes, &p->pan), INT8_MAX);
        for (unsigned i = 0; i < p->button_count && i < COUNT(p->button_usage); ++i) {
            unsigned button = p->button_usage[i] ? p->button_usage[i] : i + 1;
            if (button <= 5 && hid_layout_read_button(payload, bytes, p, i)) {
                out->buttons |= 1u << (button - 1);
            }
        }
    }
    for (unsigned i = 0; i < map->media_count; ++i) {
        const kvm_consumer_field_t *field = &map->media[i];
        if (field->id != id)
            continue;
        out->fields |= KVM_CONSUMER;
        hid_field_t position = {.present = true, .bit_offset = field->offset, .bit_size = field->width};
        uint32_t value = hid_layout_read(payload, bytes, &position);
        if (value) {
            uint32_t code = field->usage ? field->usage : value;
            if (media_usage(code)) {
                out->consumer = code;
                break;
            }
        }
    }
    return out->fields != 0;
}
