#include "inputs.h"
#include "report.h"
#include <stdatomic.h>
#include <stdlib.h>
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/queue.h"
#include "usb/hid_host.h"

// The USB library and HID client each process their own events. A separate
// worker owns opening, closing and SET_REPORT, which wait for those clients.
typedef struct {
    hid_host_device_handle_t dev;
    kvm_report_map_t *map;
    atomic_bool detached, failed;
    uint8_t last_leds;
    bool started;
} port_t;
static port_t ports[8];
static QueueHandle_t arrivals;
static kvm_input_cb deliver;
static atomic_uint connected, desired_leds;

bool usb_inputs_connected(void) {
    return atomic_load(&connected) != 0;
}
void usb_inputs_leds(uint8_t leds) {
    atomic_store(&desired_leds, leds & 7);
}

static void interface_event(hid_host_device_handle_t dev, hid_host_interface_event_t event, void *arg) {
    port_t *port = arg;
    const uint8_t source = port - ports;
    if (event == HID_HOST_INTERFACE_EVENT_INPUT_REPORT) {
        uint8_t data[64]; // full-speed interrupt endpoint max packet
        size_t length = 0;
        kvm_input_t input;
        if (hid_host_device_get_raw_input_report_data(dev, data, sizeof(data), &length) == ESP_OK &&
            report_decode(port->map, data, length, source, &input)) {
            deliver(&input);
        }
    } else if (event == HID_HOST_INTERFACE_EVENT_DISCONNECTED ||
               event == HID_HOST_INTERFACE_EVENT_TRANSFER_ERROR) {
        deliver(&(kvm_input_t){.source = source, .fields = KVM_DISCONNECT});
        if (event == HID_HOST_INTERFACE_EVENT_DISCONNECTED)
            atomic_store(&port->detached, true);
        else
            atomic_store(&port->failed, true);
    }
}

static void arrival(hid_host_device_handle_t dev, hid_host_driver_event_t event, void *arg) {
    if (event == HID_HOST_DRIVER_EVENT_CONNECTED && xQueueSend(arrivals, &dev, 0) != pdTRUE) {
        ESP_LOGW("usb", "Too many pending interfaces");
    }
}

static void attach(hid_host_device_handle_t dev) {
    port_t *port = ports;
    while (port < ports + 8 && port->dev)
        ++port;
    if (port == ports + 8)
        return;
    hid_host_device_config_t cfg = {.callback = interface_event, .callback_arg = port};
    if (hid_host_device_open(dev, &cfg) != ESP_OK)
        return;
    port->dev = dev;
    size_t len = 0;
    const uint8_t *desc = hid_host_get_report_descriptor(dev, &len);
    port->map = calloc(1, sizeof(*port->map));
    // Report protocol is the power-up default. Preserve report IDs and
    // consumer collections even on interfaces that also implement boot.
    if (port->map && !report_parse(port->map, desc, len)) {
        hid_host_dev_params_t params;
        if (hid_host_device_get_params(dev, &params) != ESP_OK ||
            params.sub_class != HID_SUBCLASS_BOOT_INTERFACE ||
            (params.proto != HID_PROTOCOL_KEYBOARD && params.proto != HID_PROTOCOL_MOUSE) ||
            hid_class_request_set_protocol(dev, HID_REPORT_PROTOCOL_BOOT) != ESP_OK) {
            hid_host_device_close(dev);
            return;
        }
        report_boot(port->map, params.proto == HID_PROTOCOL_KEYBOARD);
    }
    if (!port->map || hid_host_device_start(dev) != ESP_OK) {
        hid_host_device_close(dev);
        return;
    }
    port->last_leds = 0xff;
    port->started = true;
    atomic_fetch_add(&connected, 1);
}

static void maintain(port_t *port) {
    if (!port->dev)
        return;
    if (atomic_load(&port->detached)) {
        // Driver releases the transfer first. This second close acknowledges
        // removal and frees the handle after the disconnect callback.
        if (hid_host_device_close(port->dev) != ESP_OK)
            return;
        if (port->started)
            atomic_fetch_sub(&connected, 1);
        free(port->map);
        *port = (port_t){0};
    } else if (atomic_exchange(&port->failed, false)) {
        if (hid_host_device_stop(port->dev) != ESP_OK || hid_host_device_start(port->dev) != ESP_OK) {
            hid_host_device_close(port->dev);
        }
    } else if (port->started && port->map->led_output) {
        const uint8_t leds = atomic_load(&desired_leds);
        if (leds == port->last_leds)
            return;
        port->last_leds = leds;
        uint8_t bytes[] = {port->map->led_id, leds};
        unsigned skip = !port->map->led_id;
        hid_class_request_set_report(port->dev, HID_REPORT_TYPE_OUTPUT, port->map->led_id, bytes + skip,
                                     sizeof(bytes) - skip);
    }
}

static void control_loop(void *arg) {
    for (;;) {
        hid_host_device_handle_t dev = NULL;
        xQueueReceive(arrivals, &dev, pdMS_TO_TICKS(20));
        for (unsigned i = 0; i < 8; ++i)
            maintain(&ports[i]);
        if (dev)
            attach(dev);
    }
}

static void usb_daemon(void *arg) {
    for (;;) {
        uint32_t flags;
        ESP_ERROR_CHECK(usb_host_lib_handle_events(portMAX_DELAY, &flags));
    }
}

void usb_inputs_start(kvm_input_cb cb) {
    deliver = cb;
    arrivals = xQueueCreate(16, sizeof(hid_host_device_handle_t));
    if (!arrivals)
        abort();
    const usb_host_config_t usb = {.intr_flags = ESP_INTR_FLAG_LEVEL1};
    ESP_ERROR_CHECK(usb_host_install(&usb));
    if (xTaskCreate(usb_daemon, "usb", 4096, NULL, 6, NULL) != pdPASS)
        abort();
    const hid_host_driver_config_t hid = {.create_background_task = true,
                                          .task_priority = 6,
                                          .stack_size = 5120,
                                          .core_id = tskNO_AFFINITY,
                                          .callback = arrival};
    ESP_ERROR_CHECK(hid_host_install(&hid));
    if (xTaskCreate(control_loop, "usb_ctl", 5120, NULL, 4, NULL) != pdPASS)
        abort();
}
