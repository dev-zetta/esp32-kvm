#include "settings.h"
#include <string.h>
#define GET(o, k) cJSON_GetObjectItemCaseSensitive(o, k)
void settings_default(settings_t *s) {
    *s = (settings_t){.hot = {.trigger = 71, .order = {1, 2, 3, 4}, .tap_ms = 400},
                      .names = {"PC 1", "PC 2", "PC 3", "PC 4"}};
}
static bool number(const cJSON *v, int from, int to) {
    return cJSON_IsNumber(v) && v->valuedouble == v->valueint && v->valueint >= from && v->valueint <= to;
}
static bool copy_name(char *dest, const cJSON *v, unsigned limit, bool ascii) {
    if (!cJSON_IsString(v))
        return false;
    size_t n = strlen(v->valuestring);
    if (!n || n > limit)
        return false;
    for (size_t i = 0; i < n; ++i) {
        uint8_t c = v->valuestring[i];
        if (c < 32 || c == 127 || (ascii && c > 126))
            return false;
    }
    memcpy(dest, v->valuestring, n + 1);
    return true;
}
static int nibble(char c) {
    if (c >= '0' && c <= '9')
        return c - '0';
    if (c >= 'a' && c <= 'f')
        return c - 'a' + 10;
    if (c >= 'A' && c <= 'F')
        return c - 'A' + 10;
    return -1;
}
bool settings_edit(settings_t *s, const cJSON *patch, bool master) {
    if (!cJSON_IsObject(patch))
        return false;
    settings_t next = *s;
    const cJSON *p = GET(patch, "password"), *keys = GET(patch, "keys"), *ssid = GET(patch, "ssid");
    if (p || keys || !next.schema) {
        if (!copy_name(next.ssid, ssid, 32, true) || !copy_name(next.password, p, 32, true) ||
            strlen(next.password) != 32 || !cJSON_IsArray(keys) ||
            cJSON_GetArraySize(keys) != (master ? 4 : 1))
            return false;
        for (int i = 0; i < 32; ++i)
            if (nibble(next.password[i]) < 0)
                return false;
        for (int i = 0; i < (master ? 4 : 1); ++i) {
            const cJSON *k = cJSON_GetArrayItem(keys, i);
            if (!cJSON_IsString(k) || strlen(k->valuestring) != 64)
                return false;
            for (int j = 0; j < 32; j++) {
                int a = nibble(k->valuestring[j * 2]), b = nibble(k->valuestring[j * 2 + 1]);
                if (a < 0 || b < 0)
                    return false;
                next.keys[i][j] = (a << 4) | b;
            }
            for (int j = 0; j < i; j++)
                if (!memcmp(next.keys[i], next.keys[j], 32))
                    return false;
        }
    } else if (ssid && (!cJSON_IsString(ssid) || strcmp(ssid->valuestring, s->ssid)))
        return false;
    const cJSON *v = GET(patch, "slot");
    if (!master && (v || !next.schema)) {
        if (!number(v, 1, 4) || (s->schema && s->slot != v->valueint && !keys))
            return false;
        next.slot = v->valueint;
    }
    if ((v = GET(patch, "trigger"))) {
        if (!number(v, 104, 115) && !number(v, 71, 72) && !number(v, 69, 69) && !number(v, 101, 101))
            return false;
        next.hot.trigger = v->valueint;
    }
    if ((v = GET(patch, "tapMs"))) {
        if (!number(v, 100, 1000))
            return false;
        next.hot.tap_ms = v->valueint;
    }
    if ((v = GET(patch, "order"))) {
        if (!cJSON_IsArray(v) || cJSON_GetArraySize(v) != 4)
            return false;
        unsigned seen = 0;
        for (int i = 0; i < 4; i++) {
            const cJSON *item = cJSON_GetArrayItem(v, i);
            if (!number(item, 1, 4) || (seen & (1u << item->valueint)))
                return false;
            next.hot.order[i] = item->valueint;
            seen |= 1u << item->valueint;
        }
    }
    if ((v = GET(patch, "names"))) {
        if (!cJSON_IsArray(v) || cJSON_GetArraySize(v) != 4)
            return false;
        for (int i = 0; i < 4; i++)
            if (!copy_name(next.names[i], cJSON_GetArrayItem(v, i), 24, false))
                return false;
    }
    next.schema = 1;
    *s = next;
    return true;
}
cJSON *settings_public(const settings_t *s) {
    cJSON *o = cJSON_CreateObject(), *names = cJSON_AddArrayToObject(o, "names"),
          *order = cJSON_AddArrayToObject(o, "order");
    cJSON_AddNumberToObject(o, "slot", s->slot);
    cJSON_AddNumberToObject(o, "trigger", s->hot.trigger);
    cJSON_AddNumberToObject(o, "tapMs", s->hot.tap_ms);
    cJSON_AddStringToObject(o, "ssid", s->ssid);
    for (int i = 0; i < 4; ++i) {
        cJSON_AddItemToArray(names, cJSON_CreateString(s->names[i]));
        cJSON_AddItemToArray(order, cJSON_CreateNumber(s->hot.order[i]));
    }
    return o;
}
