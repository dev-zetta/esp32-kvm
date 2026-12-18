#include "inputs.h"
#include "wire.h"
#include "management.h"
#include <stdatomic.h>
#include <string.h>

static QueueHandle_t events;
static atomic_bool lost;
static atomic_uint last_seq;
static atomic_bool urgent;
static bool command(const cJSON *req) {
    const char *action = cJSON_GetStringValue(cJSON_GetObjectItem(req, "action"));
    const char *address = cJSON_GetStringValue(cJSON_GetObjectItem(req, "address"));
    if (!action)
        return false;
    bool ok = bt_command(action, address ? address : "", cJSON_IsTrue(cJSON_GetObjectItem(req, "confirm")));
    urgent = true;
    return ok;
}
static const char *request(const cJSON *req, cJSON *res) {
    const char *cmd = cJSON_GetStringValue(cJSON_GetObjectItem(req, "cmd"));
    if (!strcmp(cmd, "bt")) {
        if (!command(req))
            return "Bluetooth action rejected";
    } else if (strcmp(cmd, "status"))
        return "Invalid companion command";
    bt_status(cJSON_AddObjectToObject(res, "bt"));
    return NULL;
}
static void relay(const char *line) {
    cJSON *req = cJSON_ParseWithOpts(line, NULL, true);
    const char *cmd = cJSON_GetStringValue(cJSON_GetObjectItem(req, "cmd"));
    if (cmd && !strcmp(cmd, "bt")) {
        bool ok = command(req);
        cJSON *ack = cJSON_CreateObject();
        cJSON_AddBoolToObject(ack, "accepted", ok);
        cJSON_AddNumberToObject(ack, "ticket", cJSON_GetNumberValue(cJSON_GetObjectItem(req, "ticket")));
        serial_json(UART_NUM_2, ack);
        cJSON_Delete(ack);
    }
    cJSON_Delete(req);
}
static void rx(void *arg) {
    serial_lines(UART_NUM_2, relay);
}
static void on_input(const kvm_input_t *e) {
    if (!xQueueSend(events, e, 0))
        lost = true;
}
static void tx(void *arg) {
    uint32_t last_status = now_ms() - 500, last_beat = now_ms() - 70;
    for (;;) {
        kvm_input_t event;
        if (atomic_exchange(&lost, false)) {
            xQueueReset(events);
            ++last_seq; // master detects sequence gap even if the lost event was key-up
        }
        if (xQueueReceive(events, &event, pdMS_TO_TICKS(10))) {
            char hex[2 * WIRE_LEN + 1], packet[2 * WIRE_LEN + 16];
            event_hex(hex, &event, ++last_seq);
            int n = snprintf(packet, sizeof packet, "{\"e\":\"%s\"}\n", hex);
            uart_write_bytes(UART_NUM_2, packet, n);
        }
        if (now_ms() - last_beat >= 65) {
            char packet[40];
            int n = snprintf(packet, sizeof packet, "{\"beat\":%lu}\n", (unsigned long)last_seq);
            uart_write_bytes(UART_NUM_2, packet, n);
            last_beat = now_ms();
        }
        if (atomic_exchange(&urgent, false) || now_ms() - last_status >= 500) {
            cJSON *status = cJSON_CreateObject();
            bt_status(cJSON_AddObjectToObject(status, "bt"));
            serial_json(UART_NUM_2, status);
            cJSON_Delete(status);
            last_status = now_ms();
        }
    }
}
void app_main(void) {
    management_init("bluetooth");
    serial_start(UART_NUM_2, 17, 16, 921600);
    events = xQueueCreate(96, sizeof(kvm_input_t));
    assert(events);
    bt_inputs_start(on_input);
    ESP_ERROR_CHECK(xTaskCreate(rx, "commands", 6144, NULL, 5, NULL) == pdPASS ? ESP_OK : ESP_ERR_NO_MEM);
    ESP_ERROR_CHECK(xTaskCreate(tx, "reports", 6144, NULL, 6, NULL) == pdPASS ? ESP_OK : ESP_ERR_NO_MEM);
    management_start(request);
}
