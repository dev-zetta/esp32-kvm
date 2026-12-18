#include "management.h"
#include "nvs_flash.h"
#include "esp_mac.h"
#include "esp_system.h"
#include "esp_app_desc.h"
#include <string.h>

settings_t settings;
char board_id[13];
static const char *role;
static request_fn callback;
static nvs_handle_t store;
void management_init(const char *name) {
    role = name;
    uint8_t mac[6];
    ESP_ERROR_CHECK(esp_efuse_mac_get_default(mac));
    for (int i = 0; i < 6; i++)
        snprintf(board_id + i * 2, 3, "%02x", mac[i]);
    ESP_ERROR_CHECK(nvs_flash_init());
    // Both S3 roles use the same flash layout. Never interpret a master's
    // credentials (slot zero, four keys) as a receiver profile after reflashing.
    ESP_ERROR_CHECK(nvs_open(role, NVS_READWRITE, &store));
    size_t len = sizeof settings;
    if (nvs_get_blob(store, "config", &settings, &len) != ESP_OK || len != sizeof settings ||
        settings.schema != 1 || (!strcmp(role, "receiver") && (settings.slot < 1 || settings.slot > 4)))
        settings_default(&settings);
    serial_start(UART_NUM_0, UART_PIN_NO_CHANGE, UART_PIN_NO_CHANGE, 115200);
}
static void request(const char *line) {
    cJSON *req = cJSON_ParseWithOpts(line, NULL, true), *res = cJSON_CreateObject();
    char *cmd = cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(req, "cmd"));
    const char *err = NULL;
    bool reboot = false, companion = !strcmp(role, "bluetooth");
    if (!cmd)
        err = "Invalid command";
    else if (!strcmp(cmd, "configure") && !companion) {
        settings_t next = settings;
        if (!settings_edit(&next, cJSON_GetObjectItemCaseSensitive(req, "config"), !strcmp(role, "master")))
            err = "Invalid configuration. Provision the group before editing settings.";
        else if (memcmp(&next, &settings, sizeof next)) {
            if (nvs_set_blob(store, "config", &next, sizeof next) != ESP_OK || nvs_commit(store) != ESP_OK)
                err = "Could not save configuration";
            else {
                reboot = true;
                cJSON_AddItemToObject(res, "config", settings_public(&next));
                cJSON_AddBoolToObject(res, "restarting", true);
            }
        }
    } else
        err = callback(req, res);
    cJSON_AddBoolToObject(res, "ok", !err);
    if (err)
        cJSON_AddStringToObject(res, "error", err);
    cJSON_AddStringToObject(res, "id", board_id);
    cJSON_AddStringToObject(res, "role", role);
    cJSON_AddStringToObject(res, "version", esp_app_get_description()->version);
    cJSON_AddBoolToObject(res, "configured", companion || settings.schema || reboot);
    if (!companion && !reboot)
        cJSON_AddItemToObject(res, "config", settings_public(&settings));
    serial_json(UART_NUM_0, res);
    cJSON_Delete(req);
    cJSON_Delete(res);
    if (reboot) {
        uart_wait_tx_done(UART_NUM_0, pdMS_TO_TICKS(700));
        vTaskDelay(pdMS_TO_TICKS(60));
        esp_restart();
    }
}
static void serve(void *arg) {
    serial_lines(UART_NUM_0, request);
}
void management_start(request_fn handler) {
    callback = handler;
    ESP_ERROR_CHECK(xTaskCreate(serve, "management", 8192, NULL, 4, NULL) == pdPASS ? ESP_OK
                                                                                    : ESP_ERR_NO_MEM);
}
