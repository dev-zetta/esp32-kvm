#include "link.h"
#include "management.h"
#include "tinyusb.h"
#include "tinyusb_default_config.h"
#include "class/hid/hid_device.h"
#include <stdatomic.h>
#include <string.h>

// Prototype-only VID/PID, replace with an allocated pair before distribution.
static const tusb_desc_device_t device = {.bLength = sizeof(tusb_desc_device_t),
                                          .bDescriptorType = TUSB_DESC_DEVICE,
                                          .bcdUSB = 0x0200,
                                          .bMaxPacketSize0 = CFG_TUD_ENDPOINT0_SIZE,
                                          .idVendor = 0xcafe,
                                          .idProduct = 0x4027,
                                          .bcdDevice = 0x0100,
                                          .iManufacturer = 1,
                                          .iProduct = 2,
                                          .iSerialNumber = 3,
                                          .bNumConfigurations = 1};
static const char *strings[] = {"\x09\x04", "KVM Lab", "Wireless Keyboard and Mouse", board_id};
static const uint8_t keyboard_desc[] = {TUD_HID_REPORT_DESC_KEYBOARD()};
static const uint8_t mouse_desc[] = {TUD_HID_REPORT_DESC_MOUSE()};
static const uint8_t consumer_desc[] = {TUD_HID_REPORT_DESC_CONSUMER()};
static const uint8_t config[] = {
    TUD_CONFIG_DESCRIPTOR(1, 3, 0, TUD_CONFIG_DESC_LEN + 3 * TUD_HID_DESC_LEN, 0, 500),
    TUD_HID_DESCRIPTOR(0, 0, HID_ITF_PROTOCOL_KEYBOARD, sizeof keyboard_desc, 0x81, 16, 1),
    TUD_HID_DESCRIPTOR(1, 0, HID_ITF_PROTOCOL_MOUSE, sizeof mouse_desc, 0x82, 16, 1),
    TUD_HID_DESCRIPTOR(2, 0, HID_ITF_PROTOCOL_NONE, sizeof consumer_desc, 0x83, 16, 1)};
static atomic_uchar leds;
static portMUX_TYPE guard = portMUX_INITIALIZER_UNLOCKED;
static report_t last;
static atomic_bool clear_pending = true;
uint8_t const *tud_hid_descriptor_report_cb(uint8_t instance) {
    return instance == 0 ? keyboard_desc : instance == 1 ? mouse_desc : consumer_desc;
}
uint16_t tud_hid_get_report_cb(uint8_t i, uint8_t id, hid_report_type_t type, uint8_t *buf, uint16_t len) {
    if (i > 2)
        return 0;
    if (type == HID_REPORT_TYPE_OUTPUT && !i && len) {
        *buf = leds;
        return 1;
    }
    if (type != HID_REPORT_TYPE_INPUT)
        return 0;
    uint8_t data[8] = {0};
    portENTER_CRITICAL(&guard);
    report_t s = last;
    portEXIT_CRITICAL(&guard);
    unsigned n;
    if (i == 0) {
        data[0] = s.modifiers;
        memcpy(data + 2, s.keys, 6);
        n = 8;
    } else if (i == 1) {
        data[0] = s.buttons;
        n = tud_hid_n_get_protocol(1) == HID_PROTOCOL_BOOT ? 3 : 5;
    } else {
        memcpy(data, &s.consumer, 2);
        n = 2;
    }
    if (n > len)
        n = len;
    memcpy(buf, data, n);
    return n;
}
void tud_hid_set_report_cb(uint8_t i, uint8_t id, hid_report_type_t type, const uint8_t *buf, uint16_t n) {
    if (!i && type == HID_REPORT_TYPE_OUTPUT && n)
        leds = buf[0] & 31;
}
static bool ready(void) {
    return tud_mounted() && !tud_suspended();
}
static uint8_t locks(void) {
    return leds;
}
static bool send_report(uint8_t i, const void *data, uint8_t n, uint32_t start) {
    while (ready() && now_ms() - start < 14) {
        if (tud_hid_n_ready(i) && tud_hid_n_report(i, 0, data, n))
            return true;
        vTaskDelay(1);
    }
    return false;
}
static int8_t delta(int n) {
    return n > 127 ? 127 : n < -127 ? -127 : n;
}
static bool deliver(const report_t *r) {
    uint32_t start = now_ms();
    if (!ready()) {
        clear_pending = true;
        return false;
    }
    report_t before = last;
    // Force neutral reports after reconnect, even if a partial transfer failed.
    bool force = atomic_exchange(&clear_pending, false);
    if (force || before.modifiers != r->modifiers || memcmp(before.keys, r->keys, 6)) {
        uint8_t kb[8] = {r->modifiers, 0};
        memcpy(kb + 2, r->keys, 6);
        if (!send_report(0, kb, sizeof kb, start))
            goto fail;
    }
    if (force || r->buttons != before.buttons || r->dx || r->dy || r->wheel || r->pan) {
        bool boot = tud_hid_n_get_protocol(1) == HID_PROTOCOL_BOOT;
        int x = r->dx, y = r->dy;
        int8_t mouse[5] = {boot ? r->buttons & 7 : r->buttons, 0, 0, delta(r->wheel), delta(r->pan)};
        do {
            mouse[1] = delta(x);
            mouse[2] = delta(y);
            if (!send_report(1, mouse, boot ? 3 : 5, start))
                goto fail;
            x -= mouse[1];
            y -= mouse[2];
            mouse[3] = mouse[4] = 0;
        } while (x || y);
    }
    if ((force || r->consumer != before.consumer) && !send_report(2, &r->consumer, 2, start))
        goto fail;
    portENTER_CRITICAL(&guard);
    last = *r;
    portEXIT_CRITICAL(&guard);
    return true;
fail:
    clear_pending = true;
    return false;
}
static const char *request(const cJSON *req, cJSON *out) {
    const char *cmd = cJSON_GetStringValue(cJSON_GetObjectItem(req, "cmd"));
    if (strcmp(cmd, "status"))
        return "Receiver supports status and configure";
    cJSON_AddBoolToObject(out, "usb", ready());
    cJSON_AddNumberToObject(out, "rssi", link_rssi());
    cJSON *online = cJSON_AddArrayToObject(out, "online");
    if (link_online())
        cJSON_AddItemToArray(online, cJSON_CreateNumber(settings.slot));
    return NULL;
}
static void usb_event(tinyusb_event_t *event, void *arg) {
    clear_pending = true;
}
void app_main(void) {
    management_init("receiver");
    tinyusb_config_t usb = TINYUSB_DEFAULT_CONFIG(usb_event);
    usb.descriptor.device = &device;
    usb.descriptor.full_speed_config = config;
    usb.descriptor.string = strings;
    usb.descriptor.string_count = 4;
    ESP_ERROR_CHECK(tinyusb_driver_install(&usb));
    link_start_receiver(ready, locks, deliver);
    management_start(request);
}
