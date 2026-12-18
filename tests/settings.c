#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "settings.h"

static bool edit(settings_t *s, const char *json, bool master) {
    cJSON *o = cJSON_Parse(json);
    assert(o);
    settings_t before = *s;
    bool ok = settings_edit(s, o, master);
    if (!ok)
        assert(!memcmp(s, &before, sizeof before));
    cJSON_Delete(o);
    return ok;
}
int main(void) {
    settings_t s;
    settings_default(&s);
    assert(!edit(&s, "{}", true));
    cJSON *cfg = cJSON_CreateObject();
    cJSON_AddStringToObject(cfg, "ssid", "KVM-ABC");
    cJSON_AddStringToObject(cfg, "password", "0123456789abcdef0123456789abcdef");
    cJSON *keys = cJSON_AddArrayToObject(cfg, "keys");
    for (int i = 0; i < 4; i++) {
        char k[65];
        memset(k, 'a' + i, 64);
        k[64] = 0;
        cJSON_AddItemToArray(keys, cJSON_CreateString(k));
    }
    assert(settings_edit(&s, cfg, true));
    assert(s.schema == 1 && s.keys[3][31] == 0xdd && !s.slot);
    assert(edit(
        &s,
        "{\"order\":[4,3,1,2],\"trigger\":115,\"tapMs\":112,\"names\":[\"Work\",\"Home\",\"TV\",\"Test\"]}",
        true));
    assert(!edit(&s, "{\"order\":[4,3,2,2]}", true));
    assert(!edit(&s, "{\"trigger\":3}", true));
    assert(!edit(&s, "{\"tapMs\":400.1}", true));
    assert(!edit(&s, "{\"names\":[\"a\",\"b\",\"c\",\"1234567890123456789012345\"]}", true));
    assert(!edit(&s, "{\"ssid\":\"different\"}", true));
    cJSON *public = settings_public(&s);
    char *text = cJSON_PrintUnformatted(public);
    assert(!strstr(text, "password") && !strstr(text, "keys") && !strstr(text, "aaaa") &&
           strstr(text, "Home"));
    cJSON_free(text);
    cJSON_Delete(public);
    settings_default(&s);
    assert(!settings_edit(&s, cfg, false));
    cJSON_AddNumberToObject(cfg, "slot", 4);
    for (int i = 0; i < 3; i++)
        cJSON_DeleteItemFromArray(keys, 0);
    assert(settings_edit(&s, cfg, false));
    assert(s.slot == 4 && s.keys[0][31] == 0xdd && !s.keys[1][0]);
    assert(!edit(&s, "{\"slot\":1}", false));
    cJSON_Delete(cfg);
    puts("PASS role-specific provisioning, invalid settings, secret redaction");
}
