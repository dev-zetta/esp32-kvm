#pragma once
#include "router.h"
void link_start_master(void);
void link_start_receiver(bool (*ready)(void), uint8_t (*leds)(void), bool (*deliver)(const report_t *report));
void link_emit(unsigned slot, const report_t *report, bool release);
unsigned link_online(void);
uint8_t link_leds(unsigned slot);
int link_rssi(void);
