#pragma once
#include "router.h"
#include "cJSON.h"
typedef struct {
    uint32_t schema;
    shortcuts_t hot;
    char ssid[33], password[33], names[4][25];
    uint8_t slot, keys[4][32];
} settings_t;
void settings_default(settings_t *s);
bool settings_edit(settings_t *s, const cJSON *patch, bool master);
cJSON *settings_public(const settings_t *s);
