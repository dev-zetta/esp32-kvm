#include "inputs.h"
#include "management.h"
#include "link.h"
#include "wire.h"
#include "status.h"
#include "driver/gpio.h"
#include "freertos/semphr.h"
#include "led_strip.h"
#include <stdatomic.h>
#include <string.h>

#define BUTTON GPIO_NUM_6
#define BT_PORT UART_NUM_1
#define GET(o, k) cJSON_GetObjectItemCaseSensitive(o, k)
static QueueHandle_t incoming;
static SemaphoreHandle_t router_lock, bt_lock, reply;
static router_t router;
static cJSON *bt_info;
static atomic_bool overflow, bt_gap, bt_alive, pairing, accepted;
static atomic_uint last_beat, ticket, active = 1;
static led_strip_handle_t rgb;

master_status_t master_status(void) {
    return (master_status_t){active, link_online(), usb_inputs_connected(), bt_alive, bt_alive && pairing};
}
static void input(const kvm_input_t *e) {
    if (!xQueueSend(incoming, e, 0))
        overflow = true;
}
static void bt_line(const char *line) {
    static uint32_t seq;
    cJSON *msg = cJSON_ParseWithOpts(line, NULL, true);
    cJSON *hex = GET(msg, "e"), *info = GET(msg, "bt"), *beat = GET(msg, "beat"), *id = GET(msg, "ticket");
    if (cJSON_IsString(hex)) {
        uint32_t next;
        kvm_input_t e;
        if (!event_unhex(&e, &next, hex->valuestring))
            bt_gap = true;
        else {
            if (next != seq + 1)
                bt_gap = true;
            seq = next;
            if (bt_alive && !bt_gap)
                input(&e);
        }
    } else if (cJSON_IsNumber(beat)) {
        if (beat->valuedouble != seq) {
            bt_gap = true;
            seq = (uint32_t)beat->valuedouble;
        }
        last_beat = now_ms();
        bt_alive = true;
    } else if (cJSON_IsObject(info)) {
        xSemaphoreTake(bt_lock, portMAX_DELAY);
        cJSON_Delete(bt_info);
        bt_info = cJSON_DetachItemFromObjectCaseSensitive(msg, "bt");
        pairing = cJSON_IsTrue(GET(bt_info, "pairing"));
        xSemaphoreGive(bt_lock);
    } else if (cJSON_IsNumber(id) && id->valuedouble == ticket && ticket != 0) {
        accepted = cJSON_IsTrue(GET(msg, "accepted"));
        xSemaphoreGive(reply);
    }
    cJSON_Delete(msg);
}
static void bt_rx(void *arg) {
    serial_lines(BT_PORT, bt_line);
}
static const char *bt_request(const cJSON *req) {
    if (!bt_alive)
        return "Bluetooth companion offline";
    cJSON *cmd = cJSON_Duplicate(req, true);
    cJSON_DeleteItemFromObjectCaseSensitive(cmd, "ticket");
    xSemaphoreTake(reply, 0);
    cJSON_AddNumberToObject(cmd, "ticket", ++ticket);
    serial_json(BT_PORT, cmd);
    cJSON_Delete(cmd);
    if (!xSemaphoreTake(reply, pdMS_TO_TICKS(700)))
        return "Bluetooth command timed out";
    return accepted ? NULL : "Bluetooth action rejected";
}
static const char *request(const cJSON *req, cJSON *out) {
    const char *cmd = cJSON_GetStringValue(GET(req, "cmd"));
    if (!strcmp(cmd, "select")) {
        cJSON *slot = GET(req, "slot");
        if (!cJSON_IsNumber(slot) || slot->valuedouble != slot->valueint || slot->valueint < 1 ||
            slot->valueint > 4)
            return "Invalid slot";
        xSemaphoreTake(router_lock, portMAX_DELAY);
        router_online(&router, link_online());
        bool ok = router_select(&router, slot->valueint);
        active = router.active;
        xSemaphoreGive(router_lock);
        if (!ok)
            return "Computer offline";
    } else if (!strcmp(cmd, "bt")) {
        const char *error = bt_request(req);
        if (error)
            return error;
    } else if (strcmp(cmd, "status"))
        return "Unknown command";
    master_status_t s = master_status();
    cJSON_AddNumberToObject(out, "active", s.online_mask & (1u << (s.active - 1)) ? s.active : 0);
    cJSON_AddBoolToObject(out, "usb", s.usb);
    cJSON_AddBoolToObject(out, "btConnected", s.companion);
    cJSON *online = cJSON_AddArrayToObject(out, "online");
    for (int i = 0; i < 4; i++)
        if (s.online_mask & (1u << i))
            cJSON_AddItemToArray(online, cJSON_CreateNumber(i + 1));
    if (s.companion) {
        xSemaphoreTake(bt_lock, portMAX_DELAY);
        if (bt_info)
            cJSON_AddItemToObject(out, "bt", cJSON_Duplicate(bt_info, true));
        xSemaphoreGive(bt_lock);
    }
    return NULL;
}
static void show(uint32_t now) {
    static unsigned prev = 99;
    static const uint8_t colors[][3] = {{0, 0, 0},   {0, 0, 20},  {0, 18, 0}, {16, 0, 16},
                                        {0, 16, 16}, {24, 13, 0}, {24, 0, 0}};
    master_status_t s = master_status();
    unsigned idx = s.active;
    if (s.pairing)
        idx = 5;
    else if (!(s.online_mask & (1u << (s.active - 1))))
        idx = 6;
    if (idx >= 5 && (now / 320) % 2)
        idx = 0;
    if (rgb && prev != idx) {
        prev = idx;
        led_strip_set_pixel(rgb, 0, colors[idx][0], colors[idx][1], colors[idx][2]);
        led_strip_refresh(rgb);
    }
}
static void button(uint32_t now) {
    static bool down, long_press, raw;
    static uint32_t changed, pressed;
    bool sample = !gpio_get_level(BUTTON);
    if (sample != raw) {
        raw = sample;
        changed = now;
    }
    if (now - changed >= 30 && down != raw) {
        down = raw;
        if (down) {
            pressed = now;
            long_press = false;
        } else if (!long_press)
            router_select(&router, 0);
    }
    if (down && !long_press && now - pressed >= 2000) {
        long_press = true;
        const char scan[] = "{\"cmd\":\"bt\",\"action\":\"scan\",\"ticket\":0}\n";
        uart_write_bytes(BT_PORT, scan, sizeof scan - 1);
    }
}
static void dispatch(void *arg) {
    uint32_t last_ui = 0;
    for (;;) {
        kvm_input_t event = {0};
        bool have = xQueueReceive(incoming, &event, pdMS_TO_TICKS(5));
        xSemaphoreTake(router_lock, portMAX_DELAY);
        uint32_t now = now_ms();
        router_online(&router, link_online());
        if (bt_alive && (int32_t)(now - last_beat) >= KVM_LEASE_MS) {
            bt_alive = false;
            bt_gap = true;
        }
        if (atomic_exchange(&overflow, false)) {
            xQueueReset(incoming);
            router_reset_sources(&router, 0, KVM_SOURCES);
            have = false;
        }
        if (atomic_exchange(&bt_gap, false)) {
            router_reset_sources(&router, 8, KVM_SOURCES);
            if (event.source >= 8)
                have = false;
        }
        if (have && (event.source < 8 || bt_alive))
            router_input(&router, &event, now);
        router_tick(&router, now);
        button(now);
        active = router.active;
        xSemaphoreGive(router_lock);
        if (now - last_ui >= 20) {
            last_ui = now;
            usb_inputs_leds(link_leds(active));
            show(now);
        }
    }
}
void app_main(void) {
    management_init("master");
    incoming = xQueueCreate(192, sizeof(kvm_input_t));
    router_lock = xSemaphoreCreateMutex();
    bt_lock = xSemaphoreCreateMutex();
    reply = xSemaphoreCreateBinary();
    assert(incoming && router_lock && bt_lock && reply);
    router_init(&router, settings.hot, link_emit);
    if (CONFIG_KVM_RGB_PIN == 38 || CONFIG_KVM_RGB_PIN == 48) {
        led_strip_config_t strip = {.strip_gpio_num = CONFIG_KVM_RGB_PIN,
                                    .max_leds = 1,
                                    .led_model = LED_MODEL_WS2812,
                                    .color_component_format = LED_STRIP_COLOR_COMPONENT_FMT_GRB};
        led_strip_rmt_config_t rmt = {.resolution_hz = 10000000};
        if (led_strip_new_rmt_device(&strip, &rmt, &rgb) != ESP_OK)
            rgb = NULL;
    }
    gpio_config_t button_cfg = {
        .mode = GPIO_MODE_INPUT, .pin_bit_mask = 1ULL << BUTTON, .pull_up_en = GPIO_PULLUP_ENABLE};
    ESP_ERROR_CHECK(gpio_config(&button_cfg));
    serial_start(BT_PORT, 17, 18, 921600);
    ESP_ERROR_CHECK(xTaskCreate(bt_rx, "companion", 6144, NULL, 6, NULL) == pdPASS ? ESP_OK : ESP_ERR_NO_MEM);
    link_start_master();
    ESP_ERROR_CHECK(xTaskCreate(dispatch, "routing", 6144, NULL, 7, NULL) == pdPASS ? ESP_OK
                                                                                    : ESP_ERR_NO_MEM);
    usb_inputs_start(input);
    management_start(request);
}
