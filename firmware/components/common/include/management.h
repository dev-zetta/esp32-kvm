#pragma once
#include "settings.h"
#include "driver/uart.h"
#include "esp_timer.h"
static inline uint32_t now_ms(void) {
    return (uint32_t)(esp_timer_get_time() / 1000);
}
typedef const char *(*request_fn)(const cJSON *req, cJSON *out);
extern settings_t settings;
extern char board_id[13];
void management_init(const char *role);
void management_start(request_fn handler);
void serial_start(uart_port_t port, int tx, int rx, int baud);
typedef void (*line_fn)(const char *line);
void serial_lines(uart_port_t port, line_fn handle);
void serial_json(uart_port_t port, cJSON *obj);
