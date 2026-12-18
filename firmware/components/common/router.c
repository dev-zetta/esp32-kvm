#include "router.h"
#include <string.h>

enum { IDLE, FIRST_DOWN, FIRST_UP, ARMED };
static bool has(const report_t *s, uint8_t k) {
    return k && memchr(s->keys, k, sizeof s->keys);
}
static void add(report_t *s, uint8_t k) {
    if (!k || has(s, k))
        return;
    uint8_t *free_key = memchr(s->keys, 0, sizeof s->keys);
    if (free_key)
        *free_key = k;
}
static void trim(report_t *held, const report_t *s) {
    held->buttons &= s->buttons;
    held->modifiers &= s->modifiers;
    if (held->consumer != s->consumer)
        held->consumer = 0;
    for (unsigned i = 0; i < 6; i++)
        if (!has(s, held->keys[i]))
            held->keys[i] = 0;
}
// Physical snapshots are independent. Unplugging one keyboard cannot release a
// modifier still held on the other. Relative movement is never stored or replayed.
static void publish(router_t *r, const kvm_input_t *move, bool tap) {
    if (!(r->online & (1u << (r->active - 1))))
        return;
    report_t out = {0};
    for (int i = 0; i < KVM_SOURCES; ++i) {
        report_t *p = &r->physical[i], *b = &r->blocked[i];
        out.modifiers |= p->modifiers & ~b->modifiers;
        out.buttons |= p->buttons & ~b->buttons;
        if (p->consumer && !b->consumer)
            out.consumer = p->consumer;
        for (int j = 0; j < 6; ++j) {
            uint8_t k = p->keys[j];
            if (i == r->owner && r->phase != IDLE && k == r->hot.trigger)
                continue;
            if (!has(b, k))
                add(&out, k);
        }
    }
    if (tap)
        add(&out, r->hot.trigger);
    if (!move && !memcmp(&out, &r->last, sizeof out))
        return;
    r->last = out;
    if (move) {
        out.dx = move->dx;
        out.dy = move->dy;
        out.wheel = move->wheel;
        out.pan = move->pan;
    }
    r->emit(r->active, &out, false);
}
void router_init(router_t *r, shortcuts_t hot, emit_fn emit) {
    *r = (router_t){.active = 1, .hot = hot, .emit = emit};
}
static void quarantine(router_t *r) {
    memcpy(r->blocked, r->physical, sizeof r->physical);
    r->last = (report_t){0};
    r->phase = IDLE;
}
void router_online(router_t *r, unsigned mask) {
    if ((r->online ^ mask) & (1u << (r->active - 1)))
        quarantine(r);
    r->online = mask;
}
bool router_select(router_t *r, unsigned slot) {
    if (!slot) {
        unsigned pos = 0;
        while (pos < KVM_SLOTS && r->hot.order[pos] != r->active)
            ++pos;
        for (unsigned n = 1; n <= KVM_SLOTS; n++) {
            unsigned next = r->hot.order[(pos + n) % KVM_SLOTS];
            if (r->online & (1u << (next - 1))) {
                slot = next;
                break;
            }
        }
    }
    if (!slot || slot > KVM_SLOTS || !(r->online & (1u << (slot - 1))))
        return false;
    if (slot == r->active)
        return true;
    if (r->online & (1u << (r->active - 1)))
        r->emit(r->active, &(report_t){0}, true);
    quarantine(r);
    r->active = slot;
    return true;
}
void router_tick(router_t *r, uint32_t ms) {
    if (r->phase == IDLE || ms - r->started < (r->phase == ARMED ? 2000u : r->hot.tap_ms))
        return;
    if (r->phase == FIRST_UP)
        publish(r, NULL, true);
    r->phase = IDLE;
    publish(r, NULL, false);
}
void router_reset_sources(router_t *r, unsigned from, unsigned to) {
    for (unsigned i = from; i < to && i < KVM_SOURCES; ++i) {
        r->physical[i] = r->blocked[i] = (report_t){0};
        if (r->owner == i)
            r->phase = IDLE;
    }
    publish(r, NULL, false);
}
void router_input(router_t *r, const kvm_input_t *e, uint32_t ms) {
    unsigned src = e->source;
    if (src >= KVM_SOURCES)
        return;
    if (e->fields & KVM_DISCONNECT) {
        router_reset_sources(r, src, src + 1);
        return;
    }
    router_tick(r, ms);
    report_t *s = &r->physical[src], *b = &r->blocked[src], prev = *s;
    const kvm_input_t *move = NULL;
    if (e->fields & KVM_MOUSE) {
        s->buttons = e->buttons & 31;
        if (e->dx || e->dy || e->wheel || e->pan)
            move = e;
    }
    if (e->fields & KVM_CONSUMER)
        s->consumer = e->consumer;
    if (e->fields & KVM_KEYBOARD) {
        s->modifiers = e->modifiers;
        memcpy(s->keys, e->keys, 6);
    }
    trim(b, s);
    uint8_t trigger = r->hot.trigger;
    if ((e->fields & KVM_KEYBOARD) && (r->phase == IDLE || r->owner == src)) {
        bool down = has(s, trigger), was = has(&prev, trigger);
        if (down && !was && !has(b, trigger) && r->phase != ARMED) {
            r->owner = src;
            r->started = ms;
            if (r->phase == FIRST_UP) {
                r->phase = ARMED;
                add(b, trigger);
            } else
                r->phase = FIRST_DOWN;
        }
        if (!down && was && r->phase == FIRST_DOWN)
            r->phase = FIRST_UP;
        for (unsigned i = 0; i < 6; i++) {
            uint8_t k = s->keys[i];
            if (!k || k == trigger || has(&prev, k))
                continue;
            if (r->phase == ARMED) {
                bool direct = (k >= 30 && k <= 33);
                r->phase = IDLE;
                if (direct || k == 40 || k == 41) {
                    add(b, k);
                    if (k != 41)
                        router_select(r, direct ? k - 29 : 0);
                }
            } else if (r->phase != IDLE) {
                // A normal key interrupted a single tap. Emit it in its original order.
                if (r->phase == FIRST_UP) {
                    report_t now = *s;
                    *s = prev;
                    publish(r, NULL, true);
                    publish(r, NULL, false);
                    *s = now;
                }
                r->phase = IDLE;
            }
        }
    }
    publish(r, move, false);
}
