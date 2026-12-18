#include "link.h"
#include "management.h"
#include "wire.h"
#include "esp_event.h"
#include "esp_wifi.h"
#include "esp_random.h"
#include "freertos/queue.h"
#include "freertos/semphr.h"
#include "lwip/sockets.h"
#include "mbedtls/net_sockets.h"
#include "channel.h"
#include <stdatomic.h>
#include <string.h>

// One persistent TLS session per slot. Each listener uses a different 256-bit
// secret. Sharing the AP credentials confers no right to send or receive HID.
typedef struct {
    unsigned slot;
    QueueHandle_t tx;
    SemaphoreHandle_t ack;
    atomic_bool online, stop;
    atomic_uchar leds;
    uint32_t release_id, pending_ack;
    bool advertised;
} peer_t;
static peer_t peers[4];
static bool server;
static atomic_bool associated;
static bool (*usb_ready)(void);
static uint8_t (*usb_leds)(void);
static bool (*usb_deliver)(const report_t *);

unsigned link_online(void) {
    unsigned mask = 0;
    for (int i = 0; i < 4; i++)
        if (peers[i].online)
            mask |= 1u << i;
    return mask;
}
uint8_t link_leds(unsigned slot) {
    return peers[slot - 1].leds;
}
int link_rssi(void) {
    wifi_ap_record_t info;
    return !server && associated && esp_wifi_sta_get_ap_info(&info) == ESP_OK ? info.rssi : 0;
}
void link_emit(unsigned slot, const report_t *r, bool release) {
    peer_t *p = &peers[slot - 1];
    if (!p->online || p->stop)
        return;
    if (release)
        xSemaphoreTake(p->ack, 0);
    message_t m = {.kind = release ? WIRE_RELEASE : WIRE_INPUT, .report = *r};
    if (xQueueSend(p->tx, &m, 0) != pdTRUE) {
        p->stop = true;
        return;
    }
    // Serialize the handoff. A failed session expires at the receiver even
    // when the release or its acknowledgement cannot get through.
    if (release && !xSemaphoreTake(p->ack, pdMS_TO_TICKS(KVM_LEASE_MS + 20)))
        p->stop = true;
}
static int random_bytes(void *arg, unsigned char *out, size_t len) {
    esp_fill_random(out, len);
    return 0;
}
static bool consume(void *ctx, const message_t *m) {
    peer_t *p = ctx;
    if (p->stop)
        return false;
    if (server) {
        if (m->kind == WIRE_ACK) {
            uint32_t seq = (uint32_t)(uint16_t)m->report.dx | ((uint32_t)(uint16_t)m->report.dy << 16);
            if (seq && seq == p->release_id)
                xSemaphoreGive(p->ack);
            return true;
        }
        if (m->kind != WIRE_STATUS)
            return false;
        p->leds = m->fields;
        if (!m->source && p->online)
            return false;
        p->online = m->source != 0;
        return true;
    }
    p->online = true;
    if (m->kind == WIRE_PING)
        return true;
    if (m->kind == WIRE_RELEASE) {
        p->pending_ack = m->seq;
        return usb_deliver(&(report_t){0});
    }
    return m->kind == WIRE_INPUT && usb_ready() && usb_deliver(&m->report);
}
static bool prepare(void *ctx, message_t *m, bool due) {
    peer_t *p = ctx;
    if (p->stop)
        return false;
    if (server) {
        uint32_t next = m->seq;
        if (xQueueReceive(p->tx, m, 0) != pdTRUE) {
            if (due)
                m->kind = WIRE_PING;
        } else if (m->kind == WIRE_RELEASE)
            p->release_id = next;
    } else if (p->pending_ack) {
        m->kind = WIRE_ACK;
        m->report.dx = p->pending_ack & 0xffff;
        m->report.dy = p->pending_ack >> 16;
        p->pending_ack = 0;
    } else if (due) {
        bool ready = usb_ready();
        if (ready && !p->advertised && !usb_deliver(&(report_t){0}))
            return false;
        p->advertised = ready;
        m->kind = WIRE_STATUS;
        m->source = ready;
        m->fields = usb_leds();
    }
    return true;
}
static void idle(void) {
    vTaskDelay(1);
}
static void session(peer_t *p, mbedtls_net_context *net) {
    static const channel_ops_t ops = {now_ms, idle, random_bytes, consume, prepare};
    int one = 1;
    if (setsockopt(net->fd, IPPROTO_TCP, TCP_NODELAY, &one, sizeof one))
        return;
    if (server)
        xQueueReset(p->tx);
    p->stop = false;
    p->release_id = p->pending_ack = 0;
    p->advertised = false;
    channel_run(net, server, settings.keys[server ? p->slot - 1 : 0], &ops, p);
    p->online = false;
    if (!server)
        usb_deliver(&(report_t){0});
}
static void worker(void *arg) {
    peer_t *p = arg;
    char port[8];
    snprintf(port, sizeof port, "%u", 45800 + p->slot);
    mbedtls_net_context listener;
    mbedtls_net_init(&listener);
    if (server) {
        while (mbedtls_net_bind(&listener, "0.0.0.0", port, MBEDTLS_NET_PROTO_TCP)) {
            mbedtls_net_free(&listener);
            vTaskDelay(pdMS_TO_TICKS(1000));
        }
    }
    for (;;) {
        mbedtls_net_context socket;
        mbedtls_net_init(&socket);
        if (!server)
            while (!associated)
                vTaskDelay(pdMS_TO_TICKS(100));
        int rc = server ? mbedtls_net_accept(&listener, &socket, NULL, 0, NULL)
                        : mbedtls_net_connect(&socket, "192.168.4.1", port, MBEDTLS_NET_PROTO_TCP);
        if (!rc)
            session(p, &socket);
        mbedtls_net_free(&socket);
        vTaskDelay(pdMS_TO_TICKS(300));
    }
}
static void station_event(void *arg, esp_event_base_t base, int32_t id, void *data) {
    if (base == IP_EVENT && id == IP_EVENT_STA_GOT_IP)
        associated = true;
    if (base == WIFI_EVENT && (id == WIFI_EVENT_STA_START || id == WIFI_EVENT_STA_DISCONNECTED)) {
        associated = false;
        peers[settings.slot - 1].stop = true;
        esp_wifi_connect();
    }
}
static void start(bool master) {
    server = master;
    if (!settings.schema)
        return;
    ESP_ERROR_CHECK(esp_netif_init());
    ESP_ERROR_CHECK(esp_event_loop_create_default());
    if (master)
        esp_netif_create_default_wifi_ap();
    else {
        esp_netif_create_default_wifi_sta();
        ESP_ERROR_CHECK(esp_event_handler_register(WIFI_EVENT, ESP_EVENT_ANY_ID, station_event, NULL));
        ESP_ERROR_CHECK(esp_event_handler_register(IP_EVENT, IP_EVENT_STA_GOT_IP, station_event, NULL));
    }
    wifi_init_config_t init = WIFI_INIT_CONFIG_DEFAULT();
    ESP_ERROR_CHECK(esp_wifi_init(&init));
    ESP_ERROR_CHECK(esp_wifi_set_storage(WIFI_STORAGE_RAM));
    ESP_ERROR_CHECK(esp_wifi_set_mode(master ? WIFI_MODE_AP : WIFI_MODE_STA));
    wifi_config_t wifi = {0};
    if (master) {
        wifi.ap.ssid_len = strlen(settings.ssid);
        memcpy(wifi.ap.ssid, settings.ssid, wifi.ap.ssid_len);
        memcpy(wifi.ap.password, settings.password, 32);
        wifi.ap.max_connection = 4;
        wifi.ap.channel = 6;
        wifi.ap.authmode = WIFI_AUTH_WPA2_PSK;
        wifi.ap.pairwise_cipher = WIFI_CIPHER_TYPE_CCMP;
        wifi.ap.pmf_cfg.required = true;
    } else {
        memcpy(wifi.sta.ssid, settings.ssid, strlen(settings.ssid));
        memcpy(wifi.sta.password, settings.password, 32);
        wifi.sta.threshold.authmode = WIFI_AUTH_WPA2_PSK;
        wifi.sta.pmf_cfg.required = true;
    }
    ESP_ERROR_CHECK(esp_wifi_set_config(master ? WIFI_IF_AP : WIFI_IF_STA, &wifi));
    ESP_ERROR_CHECK(esp_wifi_start());
    if (!master)
        ESP_ERROR_CHECK(esp_wifi_set_ps(WIFI_PS_NONE));
    for (int i = 0; i < 4; i++) {
        if (!master && i + 1 != settings.slot)
            continue;
        peer_t *p = &peers[i];
        p->slot = i + 1;
        if (master) {
            p->tx = xQueueCreate(96, sizeof(message_t));
            p->ack = xSemaphoreCreateBinary();
            assert(p->tx && p->ack);
        }
        ESP_ERROR_CHECK(xTaskCreate(worker, "link", 9216, p, 6, NULL) == pdPASS ? ESP_OK : ESP_ERR_NO_MEM);
    }
}
void link_start_master(void) {
    start(true);
}
void link_start_receiver(bool (*ready)(void), uint8_t (*leds)(void), bool (*deliver)(const report_t *)) {
    usb_ready = ready;
    usb_leds = leds;
    usb_deliver = deliver;
    start(false);
}
