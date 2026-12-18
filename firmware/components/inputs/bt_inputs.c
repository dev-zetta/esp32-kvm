// Dual-mode HID host on an original ESP32. Bluedroid owns the bond keys.
// Our allowlist binds a user-approved HID peripheral to a Bluedroid bond.
#include "inputs.h"
#include "report.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "esp_bt.h"
#include "esp_bt_main.h"
#include "esp_gap_ble_api.h"
#include "esp_gap_bt_api.h"
#include "esp_gattc_api.h"
#include "esp_hidh.h"
#include "esp_random.h"
#include "esp_timer.h"
#include "nvs.h"

#define DEVICE_COUNT 12
#define MAP_COUNT 3
#define SECOND 1000000LL
#define LOCK() xSemaphoreTake(mutex, portMAX_DELAY)
#define UNLOCK() xSemaphoreGive(mutex)

typedef struct {
    esp_bd_addr_t addr;
    uint8_t ble, addr_type;
    char name[41];
} identity_t;

typedef struct {
    identity_t id;
    bool used, approved;
    int64_t retry_at;
    uint8_t source;
    esp_hidh_dev_t *dev;
    kvm_report_map_t *map[MAP_COUNT];
} peer_t;

static kvm_input_cb deliver;
static SemaphoreHandle_t mutex;
static peer_t peers[DEVICE_COUNT];
static nvs_handle_t store;
static struct {
    int64_t until;
    peer_t *selected;
    bool open_requested, confirm;
    char code[7];
    const char *error;
} pairing;

static bool pairing_open(void) {
    return esp_timer_get_time() < pairing.until;
}

static peer_t *find(const uint8_t *addr) {
    if (!addr)
        return NULL;
    for (unsigned i = 0; i < DEVICE_COUNT; ++i) {
        if (peers[i].used && memcmp(peers[i].id.addr, addr, 6) == 0)
            return &peers[i];
    }
    return NULL;
}

static bool selected(const uint8_t *addr, bool ble) {
    return pairing.selected && pairing_open() && pairing.selected->id.ble == ble &&
           memcmp(pairing.selected->id.addr, addr, 6) == 0;
}

static void format_address(const peer_t *p, char address[18]) {
    snprintf(address, 18, ESP_BD_ADDR_STR, ESP_BD_ADDR_HEX(p->id.addr));
}

static bool bonded(const identity_t *id) {
    int count = DEVICE_COUNT;
    if (id->ble) {
        esp_ble_bond_dev_t *list = calloc(count, sizeof(*list));
        if (!list)
            return false;
        bool found = false;
        if (esp_ble_get_bond_device_list(&count, list) == ESP_OK) {
            for (int i = 0; i < count; ++i) {
                if (!memcmp(id->addr, list[i].bd_addr, 6))
                    found = true;
            }
        }
        free(list);
        return found;
    }
    esp_bd_addr_t list[DEVICE_COUNT];
    if (esp_bt_gap_get_bond_device_list(&count, list) != ESP_OK)
        return false;
    for (int i = 0; i < count; ++i)
        if (!memcmp(id->addr, list[i], 6))
            return true;
    return false;
}

static bool save_approved(void) {
    identity_t ids[DEVICE_COUNT];
    unsigned n = 0;
    for (unsigned i = 0; i < DEVICE_COUNT; ++i) {
        if (peers[i].approved)
            ids[n++] = peers[i].id;
    }
    esp_err_t result =
        n ? nvs_set_blob(store, "peers", ids, n * sizeof(identity_t)) : nvs_erase_key(store, "peers");
    return (result == ESP_OK || result == ESP_ERR_NVS_NOT_FOUND) && nvs_commit(store) == ESP_OK;
}

static void restore_approved(void) {
    identity_t ids[DEVICE_COUNT];
    size_t bytes = sizeof(ids);
    if (nvs_get_blob(store, "peers", ids, &bytes) != ESP_OK || bytes % sizeof(ids[0]))
        return;
    for (unsigned i = 0; i < bytes / sizeof(ids[0]); ++i) {
        if (ids[i].ble > 1 || !bonded(&ids[i]))
            continue;
        peers[i].id = ids[i];
        peers[i].id.name[40] = 0;
        peers[i].used = peers[i].approved = true;
    }
}

static void discover(const uint8_t *addr, bool ble, uint8_t addr_type, const uint8_t *name, size_t length,
                     bool hid) {
    if (!pairing_open() || pairing.selected)
        return;
    peer_t *p = find(addr);
    if (p && (p->approved || p->dev))
        return;
    if (!p && !hid)
        return;
    if (!p) {
        for (unsigned i = 0; i < DEVICE_COUNT; ++i) {
            if (!peers[i].used) {
                p = &peers[i];
                break;
            }
        }
    }
    if (!p)
        return;
    p->used = true;
    p->id.ble = ble;
    p->id.addr_type = addr_type;
    memcpy(p->id.addr, addr, 6);
    // Remote names are untrusted bytes, including terminal escape sequences.
    if (name && length) {
        unsigned i = 0;
        while (i < 40 && i < length && name[i]) {
            p->id.name[i] = name[i] >= 32 && name[i] < 127 ? name[i] : '?';
            ++i;
        }
        p->id.name[i] = 0;
    }
}

static void classic_result(esp_bt_gap_cb_param_t *event) {
    const uint8_t *name = NULL;
    size_t length = 0;
    bool hid = false;
    for (int i = 0; i < event->disc_res.num_prop; ++i) {
        const esp_bt_gap_dev_prop_t *prop = &event->disc_res.prop[i];
        if (!prop->val || prop->len <= 0)
            continue;
        if (prop->type == ESP_BT_GAP_DEV_PROP_COD && prop->len >= 4) {
            uint32_t cod;
            memcpy(&cod, prop->val, 4);
            hid = ((cod >> 8) & 31) == ESP_BT_COD_MAJOR_DEV_PERIPHERAL;
        } else if (prop->type == ESP_BT_GAP_DEV_PROP_BDNAME) {
            name = prop->val;
            length = prop->len;
        } else if (prop->type == ESP_BT_GAP_DEV_PROP_EIR && !name) {
            uint8_t len = 0;
            name = esp_bt_gap_resolve_eir_data(prop->val, ESP_BT_EIR_TYPE_CMPL_LOCAL_NAME, &len);
            length = len;
        }
    }
    discover(event->disc_res.bda, false, 0, name, length, hid);
}

static void ble_result(esp_ble_gap_cb_param_t *event) {
    const uint8_t *adv = event->scan_rst.ble_adv, *name = NULL;
    size_t length = 0, size = event->scan_rst.adv_data_len + event->scan_rst.scan_rsp_len;
    bool hid = false;
    if (size > sizeof(event->scan_rst.ble_adv))
        return;
    for (size_t i = 0; i < size;) {
        uint8_t len = adv[i++];
        if (!len || len > size - i)
            break;
        uint8_t type = adv[i];
        if (type == ESP_BLE_AD_TYPE_16SRV_CMPL || type == ESP_BLE_AD_TYPE_16SRV_PART) {
            for (unsigned j = 1; j + 1 < len; j += 2) {
                if (adv[i + j] == 0x12 && adv[i + j + 1] == 0x18)
                    hid = true;
            }
        } else if (type == ESP_BLE_AD_TYPE_NAME_CMPL || type == ESP_BLE_AD_TYPE_NAME_SHORT) {
            name = adv + i + 1;
            length = len - 1;
        } else if (type == ESP_BLE_AD_TYPE_APPEARANCE && len >= 3) {
            uint16_t appearance = adv[i + 1] | (adv[i + 2] << 8);
            if ((appearance >> 6) == 15)
                hid = true;
        }
        i += len;
    }
    discover(event->scan_rst.bda, true, event->scan_rst.ble_addr_type, name, length, hid);
}

static void reply(peer_t *p, bool accept) {
    if (p->id.ble)
        esp_ble_confirm_reply(p->id.addr, accept);
    else
        esp_bt_gap_ssp_confirm_reply(p->id.addr, accept);
    pairing.confirm = false;
    pairing.code[0] = 0;
}

static void end_pairing(const char *error) {
    peer_t *p = pairing.selected;
    if (p) {
        if (pairing.confirm)
            reply(p, false);
        if (!p->approved && p->dev)
            esp_hidh_dev_close(p->dev);
    }
    memset(&pairing, 0, sizeof(pairing));
    pairing.error = error;
    esp_ble_gap_stop_scanning();
    esp_bt_gap_cancel_discovery();
}

static void passkey(uint32_t key, bool confirm) {
    snprintf(pairing.code, sizeof(pairing.code), "%06u", (unsigned)(key % 1000000));
    pairing.confirm = confirm;
}

static void classic_gap(esp_bt_gap_cb_event_t event, esp_bt_gap_cb_param_t *e) {
    LOCK();
    switch (event) {
    case ESP_BT_GAP_DISC_RES_EVT:
        classic_result(e);
        break;
    case ESP_BT_GAP_KEY_NOTIF_EVT:
        if (selected(e->key_notif.bda, false))
            passkey(e->key_notif.passkey, false);
        break;
    case ESP_BT_GAP_CFM_REQ_EVT:
        if (selected(e->cfm_req.bda, false))
            passkey(e->cfm_req.num_val, true);
        else
            esp_bt_gap_ssp_confirm_reply(e->cfm_req.bda, false);
        break;
    case ESP_BT_GAP_PIN_REQ_EVT: {
        bool accept = selected(e->pin_req.bda, false) && !e->pin_req.min_16_digit;
        esp_bt_pin_code_t pin = {0};
        if (accept) {
            passkey(esp_random(), false);
            memcpy(pin, pairing.code, 6);
        }
        esp_bt_gap_pin_reply(e->pin_req.bda, accept, accept ? 6 : 0, pin);
        break;
    }
    case ESP_BT_GAP_KEY_REQ_EVT:
        esp_bt_gap_ssp_passkey_reply(e->key_req.bda, false, 0);
        break;
    case ESP_BT_GAP_AUTH_CMPL_EVT:
        if (selected(e->auth_cmpl.bda, false) && e->auth_cmpl.stat != ESP_BT_STATUS_SUCCESS)
            end_pairing("Classic authentication failed");
        break;
    default:
        break;
    }
    UNLOCK();
}

static void ble_gap(esp_gap_ble_cb_event_t event, esp_ble_gap_cb_param_t *e) {
    LOCK();
    switch (event) {
    case ESP_GAP_BLE_SCAN_PARAM_SET_COMPLETE_EVT:
        if (pairing_open() && !pairing.selected)
            esp_ble_gap_start_scanning(5);
        break;
    case ESP_GAP_BLE_SCAN_RESULT_EVT:
        if (e->scan_rst.search_evt == ESP_GAP_SEARCH_INQ_RES_EVT)
            ble_result(e);
        if (e->scan_rst.search_evt == ESP_GAP_SEARCH_INQ_CMPL_EVT && pairing_open() && !pairing.selected) {
            esp_bt_gap_start_discovery(ESP_BT_INQ_MODE_GENERAL_INQUIRY, 5, 0);
        }
        break;
    case ESP_GAP_BLE_SEC_REQ_EVT: {
        uint8_t *addr = e->ble_security.ble_req.bd_addr;
        peer_t *p = find(addr);
        esp_ble_gap_security_rsp(addr, selected(addr, true) || (p && p->id.ble && p->approved));
        break;
    }
    case ESP_GAP_BLE_PASSKEY_NOTIF_EVT:
    case ESP_GAP_BLE_NC_REQ_EVT: {
        uint8_t *addr = e->ble_security.key_notif.bd_addr;
        if (selected(addr, true))
            passkey(e->ble_security.key_notif.passkey, event == ESP_GAP_BLE_NC_REQ_EVT);
        else if (event == ESP_GAP_BLE_NC_REQ_EVT)
            esp_ble_confirm_reply(addr, false);
        break;
    }
    case ESP_GAP_BLE_PASSKEY_REQ_EVT:
        esp_ble_passkey_reply(e->ble_security.ble_req.bd_addr, false, 0);
        break;
    case ESP_GAP_BLE_AUTH_CMPL_EVT:
        if (selected(e->ble_security.auth_cmpl.bd_addr, true) && !e->ble_security.auth_cmpl.success)
            end_pairing("BLE authentication failed");
        break;
    default:
        break;
    }
    UNLOCK();
}

static void opened(esp_hidh_dev_t *dev, esp_err_t status) {
    const uint8_t *addr = dev ? esp_hidh_dev_bda_get(dev) : NULL;
    peer_t *p = find(addr);
    if (status != ESP_OK || !dev) {
        if (p && p == pairing.selected)
            end_pairing("HID connection failed");
        return;
    }
    if (p && p->dev == dev)
        return; // Classic descriptor and add-device notifications can race
    bool ble = esp_hidh_dev_transport_get(dev) == ESP_HID_TRANSPORT_BLE;
    if (!p || p->dev || p->id.ble != ble || (!p->approved && !selected(addr, ble))) {
        esp_hidh_dev_close(dev);
        return;
    }
    uint8_t used = 0;
    for (unsigned i = 0; i < DEVICE_COUNT; ++i) {
        if (peers[i].dev)
            used |= 1u << (peers[i].source - 8);
    }
    if (used == 255) {
        pairing.error = "No free Bluetooth input slots";
        esp_hidh_dev_close(dev);
        return;
    }
    p->source = 8 + __builtin_ctz((unsigned)~used);
    esp_hid_raw_report_map_t *maps = NULL;
    size_t count = 0;
    bool supported = false;
    if (esp_hidh_dev_report_maps_get(dev, &count, &maps) == ESP_OK && maps) {
        for (size_t i = 0; i < count && i < MAP_COUNT; ++i) {
            kvm_report_map_t *map = calloc(1, sizeof(*map));
            if (map && report_parse(map, maps[i].data, maps[i].len)) {
                p->map[i] = map;
                supported = true;
            } else
                free(map);
        }
    }
    if (!supported) {
        if (pairing.selected == p)
            end_pairing("No supported HID reports");
        esp_hidh_dev_close(dev);
        return;
    }
    // GAP may still be authenticating the link. The worker admits reports
    // only after confirming a bond with the explicitly selected address.
    p->dev = dev;
}

static void closed(esp_hidh_dev_t *dev) {
    for (unsigned i = 0; i < DEVICE_COUNT; ++i) {
        peer_t *p = &peers[i];
        if (!p->dev || p->dev != dev)
            continue;
        deliver(&(kvm_input_t){.source = p->source, .fields = KVM_DISCONNECT});
        for (unsigned j = 0; j < MAP_COUNT; ++j) {
            free(p->map[j]);
            p->map[j] = NULL;
        }
        p->dev = NULL;
        p->retry_at = esp_timer_get_time() + SECOND;
        if (pairing.selected == p)
            end_pairing("Peripheral disconnected");
        if (!p->approved)
            memset(p, 0, sizeof(*p));
    }
    esp_hidh_dev_free(dev);
}

static void received(const esp_hidh_event_data_t *e) {
    const unsigned idx = e->input.map_index;
    const size_t len = e->input.length;
    if (idx >= MAP_COUNT || !len || len > 512 || !e->input.data)
        return;
    for (unsigned i = 0; i < DEVICE_COUNT; ++i) {
        const peer_t *p = &peers[i];
        if (!p->approved || !p->dev || p->dev != e->input.dev || !p->map[idx])
            continue;
        // Both Espressif HID transports deliver ID and payload separately.
        uint8_t packet[513];
        unsigned prefix = p->map[idx]->numbered;
        packet[0] = e->input.report_id;
        memcpy(packet + prefix, e->input.data, len);
        kvm_input_t input;
        if (report_decode(p->map[idx], packet, len + prefix, p->source, &input))
            deliver(&input);
        return;
    }
}

static void hid_event(void *arg, esp_event_base_t base, int32_t event, void *data) {
    const esp_hidh_event_data_t *e = data;
    LOCK();
    switch (event) {
    case ESP_HIDH_OPEN_EVENT:
        opened(e->open.dev, e->open.status);
        break;
    case ESP_HIDH_CLOSE_EVENT:
        closed(e->close.dev);
        break;
    case ESP_HIDH_INPUT_EVENT:
        received(e);
        break;
    default:
        break;
    }
    UNLOCK();
}

// Only this task calls esp_hidh_dev_open. BLE service discovery can block,
// so never hold the state mutex while opening a device. GAP remains able to
// process pairing requests, commands and input from other peripherals.
static void connect_loop(void *arg) {
    unsigned next = 0;
    for (;;) {
        vTaskDelay(pdMS_TO_TICKS(250));
        LOCK();
        if (pairing.until && !pairing_open())
            end_pairing("Pairing timed out");
        peer_t *open = NULL;
        if (pairing.selected) {
            peer_t *p = pairing.selected;
            if (pairing.open_requested) {
                pairing.open_requested = false;
                open = p;
            } else if (p->dev && !pairing.confirm && bonded(&p->id)) {
                p->approved = true;
                if (!save_approved())
                    p->approved = false;
                end_pairing(p->approved ? NULL : "Cannot store Bluetooth device");
            }
        } else if (!pairing_open()) {
            int64_t now = esp_timer_get_time();
            for (unsigned i = 0; i < DEVICE_COUNT; ++i) {
                peer_t *p = &peers[next++ % DEVICE_COUNT];
                if (!p->approved || p->dev || now < p->retry_at)
                    continue;
                p->retry_at = now + 15 * SECOND;
                open = p;
                break;
            }
        }
        identity_t id;
        if (open)
            id = open->id;
        UNLOCK();
        if (open && !esp_hidh_dev_open(id.addr, id.ble ? ESP_HID_TRANSPORT_BLE : ESP_HID_TRANSPORT_BT,
                                       id.addr_type)) {
            LOCK();
            if (selected(id.addr, id.ble) && !open->dev)
                end_pairing("Cannot open peripheral");
            UNLOCK();
        }
    }
}

static bool scan(void) {
    if (pairing.selected)
        return false;
    for (unsigned i = 0; i < DEVICE_COUNT; ++i) {
        peer_t *p = &peers[i];
        if (!p->approved && !p->dev)
            memset(p, 0, sizeof(*p));
    }
    esp_ble_scan_params_t params = {.scan_type = BLE_SCAN_TYPE_ACTIVE,
                                    .own_addr_type = BLE_ADDR_TYPE_PUBLIC,
                                    .scan_filter_policy = BLE_SCAN_FILTER_ALLOW_ALL,
                                    .scan_interval = 0x50,
                                    .scan_window = 0x30,
                                    .scan_duplicate = BLE_SCAN_DUPLICATE_ENABLE};
    if (pairing.until)
        end_pairing(NULL);
    if (esp_ble_gap_set_scan_params(&params) != ESP_OK)
        return false;
    pairing.error = NULL;
    pairing.until = esp_timer_get_time() + 60 * SECOND;
    return true;
}

static bool forget(peer_t *p) {
    if (!p->approved)
        return false;
    p->approved = false;
    if (!save_approved()) {
        p->approved = true;
        return false;
    }
    if (p->dev) {
        deliver(&(kvm_input_t){.source = p->source, .fields = KVM_DISCONNECT});
        esp_hidh_dev_close(p->dev);
    }
    esp_err_t result =
        p->id.ble ? esp_ble_remove_bond_device(p->id.addr) : esp_bt_gap_remove_bond_device(p->id.addr);
    if (!p->dev)
        memset(p, 0, sizeof(*p));
    if (result != ESP_OK)
        pairing.error = "Access revoked but bond removal failed";
    return result == ESP_OK;
}

bool bt_command(const char *action, const char *address, bool confirm) {
    if (!action || !mutex)
        return false;
    LOCK();
    bool ok = false;
    peer_t *p = NULL;
    if (address) {
        for (unsigned i = 0; i < DEVICE_COUNT; ++i) {
            if (!peers[i].used)
                continue;
            char text[18];
            format_address(&peers[i], text);
            if (!strcasecmp(text, address)) {
                p = &peers[i];
                break;
            }
        }
    }
    if (!strcmp(action, "scan"))
        ok = scan();
    else if (!strcmp(action, "cancel")) {
        end_pairing(NULL);
        ok = true;
    } else if (p && !strcmp(action, "forget"))
        ok = forget(p);
    else if (p && !strcmp(action, "pair") && !p->dev && !pairing.selected) {
        if (p->approved) {
            p->retry_at = 0;
            ok = true;
        } else if (pairing_open()) {
            esp_ble_gap_stop_scanning();
            esp_bt_gap_cancel_discovery();
            pairing.selected = p;
            pairing.open_requested = true;
            ok = true;
        }
    } else if (!strcmp(action, "confirm") && pairing.confirm && pairing_open() && p &&
               p == pairing.selected) {
        reply(p, confirm);
        if (!confirm)
            end_pairing("Pairing declined");
        ok = true;
    }
    UNLOCK();
    return ok;
}

void bt_status(cJSON *obj) {
    LOCK();
    bool active = pairing_open();
    cJSON_AddBoolToObject(obj, "pairing", active);
    if (pairing.error)
        cJSON_AddStringToObject(obj, "error", pairing.error);
    if (active && pairing.selected) {
        char address[18];
        format_address(pairing.selected, address);
        cJSON_AddStringToObject(obj, "address", address);
        if (*pairing.code)
            cJSON_AddStringToObject(obj, "passkey", pairing.code);
        cJSON_AddBoolToObject(obj, "needsConfirm", pairing.confirm);
    }
    cJSON *list = cJSON_AddArrayToObject(obj, "devices");
    for (unsigned i = 0; list && i < DEVICE_COUNT; ++i) {
        peer_t *p = &peers[i];
        if (!p->used || (!p->approved && !active))
            continue;
        cJSON *device = cJSON_CreateObject();
        if (!device)
            break;
        char address[18];
        format_address(p, address);
        cJSON_AddItemToArray(list, device);
        cJSON_AddStringToObject(device, "address", address);
        cJSON_AddStringToObject(device, "name", p->id.name[0] ? p->id.name : "HID peripheral");
        cJSON_AddStringToObject(device, "transport", p->id.ble ? "ble" : "classic");
        cJSON_AddBoolToObject(device, "bonded", p->approved);
        cJSON_AddBoolToObject(device, "connected", p->dev && p->approved);
    }
    UNLOCK();
}

void bt_inputs_start(kvm_input_cb cb) {
    deliver = cb;
    mutex = xSemaphoreCreateMutex();
    if (!mutex)
        abort();
    ESP_ERROR_CHECK(nvs_open("kvm_bt", NVS_READWRITE, &store));
    esp_bt_controller_config_t config = BT_CONTROLLER_INIT_CONFIG_DEFAULT();
    ESP_ERROR_CHECK(esp_bt_controller_init(&config));
    ESP_ERROR_CHECK(esp_bt_controller_enable(ESP_BT_MODE_BTDM));
    esp_bluedroid_config_t host = BT_BLUEDROID_INIT_CONFIG_DEFAULT();
    host.ssp_en = true;
    ESP_ERROR_CHECK(esp_bluedroid_init_with_cfg(&host));
    ESP_ERROR_CHECK(esp_bluedroid_enable());
    restore_approved();
    ESP_ERROR_CHECK(esp_bt_gap_register_callback(classic_gap));
    ESP_ERROR_CHECK(esp_ble_gap_register_callback(ble_gap));
    uint8_t ssp = ESP_BT_IO_CAP_IO, io = ESP_IO_CAP_IO, auth = ESP_LE_AUTH_REQ_SC_MITM_BOND;
    uint8_t keys = ESP_BLE_ENC_KEY_MASK | ESP_BLE_ID_KEY_MASK;
    esp_bt_pin_code_t unused_pin = {0};
    ESP_ERROR_CHECK(esp_bt_gap_set_pin(ESP_BT_PIN_TYPE_VARIABLE, 0, unused_pin));
    ESP_ERROR_CHECK(esp_bt_gap_set_security_param(ESP_BT_SP_IOCAP_MODE, &ssp, 1));
    ESP_ERROR_CHECK(esp_ble_gap_set_security_param(ESP_BLE_SM_IOCAP_MODE, &io, 1));
    ESP_ERROR_CHECK(esp_ble_gap_set_security_param(ESP_BLE_SM_AUTHEN_REQ_MODE, &auth, 1));
    ESP_ERROR_CHECK(esp_ble_gap_set_security_param(ESP_BLE_SM_SET_INIT_KEY, &keys, 1));
    ESP_ERROR_CHECK(esp_ble_gap_set_security_param(ESP_BLE_SM_SET_RSP_KEY, &keys, 1));
    ESP_ERROR_CHECK(esp_bt_gap_set_scan_mode(ESP_BT_CONNECTABLE, ESP_BT_NON_DISCOVERABLE));
    ESP_ERROR_CHECK(esp_ble_gattc_register_callback(esp_hidh_gattc_event_handler));
    const esp_hidh_config_t hid = {.callback = hid_event, .event_stack_size = 6144};
    ESP_ERROR_CHECK(esp_hidh_init(&hid));
    if (xTaskCreate(connect_loop, "bt_link", 6144, NULL, 4, NULL) != pdPASS)
        abort();
}
