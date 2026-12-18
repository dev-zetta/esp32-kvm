// Linked into the isolated multi-board test only. ESP Emulator's built-in
// access point supports PMF, but its virtual client cannot join our SoftAP.
#include "esp_event.h"
#include "esp_netif.h"
#include "esp_wifi.h"
#include "esp_wifi_default.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

esp_err_t __real_esp_wifi_start(void);

static void connected(void *arg, esp_event_base_t base, int32_t event, void *data) {
    wifi_config_t ap, station;
    wifi_mode_t mode;
    ESP_ERROR_CHECK(esp_wifi_get_mode(&mode));
    ESP_ERROR_CHECK(esp_wifi_get_config(WIFI_IF_AP, &ap));
    ESP_ERROR_CHECK(esp_wifi_get_config(WIFI_IF_STA, &station));
    if (mode != WIFI_MODE_APSTA || !ap.ap.pmf_cfg.required || !station.sta.pmf_cfg.required ||
        ap.ap.authmode != WIFI_AUTH_WPA2_PSK || ap.ap.pairwise_cipher != WIFI_CIPHER_TYPE_CCMP ||
        station.sta.threshold.authmode < WIFI_AUTH_WPA2_PSK) {
        abort();
    }
    puts("KVM_LAB_AP_STA_PMF_REQUIRED");
}

esp_err_t __wrap_esp_wifi_start(void) {
    wifi_config_t ap;
    ESP_ERROR_CHECK(esp_wifi_get_config(WIFI_IF_AP, &ap));
    if (!ap.ap.pmf_cfg.required || !esp_netif_create_default_wifi_sta())
        abort();

    // Keep the production SoftAP running. Only this station joins the lab network.
    wifi_config_t station = {.sta = {.ssid = "KVM-lab-uplink",
                                     .threshold.authmode = WIFI_AUTH_WPA2_PSK,
                                     .pmf_cfg.required = true}};
    memcpy(station.sta.password, ap.ap.password, sizeof(station.sta.password));
    ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_APSTA));
    ESP_ERROR_CHECK(esp_wifi_set_config(WIFI_IF_STA, &station));
    ESP_ERROR_CHECK(esp_event_handler_register(IP_EVENT, IP_EVENT_STA_GOT_IP, connected, NULL));
    ESP_ERROR_CHECK(__real_esp_wifi_start());
    ESP_ERROR_CHECK(esp_wifi_set_ps(WIFI_PS_NONE));
    return esp_wifi_connect();
}
