#include "management.h"
#include <stdlib.h>
#include <string.h>
void serial_start(uart_port_t port, int tx, int rx, int baud) {
    const uart_config_t cfg = {.baud_rate = baud,
                               .data_bits = UART_DATA_8_BITS,
                               .parity = UART_PARITY_DISABLE,
                               .stop_bits = UART_STOP_BITS_1,
                               .flow_ctrl = UART_HW_FLOWCTRL_DISABLE,
                               .source_clk = UART_SCLK_DEFAULT};
    ESP_ERROR_CHECK(uart_driver_install(port, port == UART_NUM_2 ? 1024 : 4096, 2048, 0, NULL, 0));
    ESP_ERROR_CHECK(uart_param_config(port, &cfg));
    ESP_ERROR_CHECK(uart_set_pin(port, tx, rx, UART_PIN_NO_CHANGE, UART_PIN_NO_CHANGE));
}
void serial_lines(uart_port_t port, line_fn handle) {
    const size_t capacity = port == UART_NUM_2 ? 512 : 4096;
    char *buf = malloc(capacity);
    assert(buf);
    size_t used = 0;
    uint8_t chunk[180];
    while (true) {
        // A blocking multi-byte read waits for the entire requested length.
        // Wake on the first byte, then drain only bytes already received.
        if (uart_read_bytes(port, chunk, 1, portMAX_DELAY) != 1)
            continue;
        int n = 1 + uart_read_bytes(port, chunk + 1, sizeof chunk - 1, 0);
        for (int i = 0; i < n; ++i) {
            if (chunk[i] == '\n') {
                if (used && used < capacity) {
                    buf[used] = 0;
                    handle(buf);
                }
                used = 0;
            } else if (!chunk[i])
                used = capacity;
            else if (used < capacity)
                buf[used++] = chunk[i];
        }
    }
}
void serial_json(uart_port_t port, cJSON *obj) {
    char *text = cJSON_PrintUnformatted(obj);
    if (text) {
        // One driver write keeps status and companion events atomic on the wire.
        size_t len = strlen(text);
        text[len] = '\n';
        uart_write_bytes(port, text, len + 1);
        cJSON_free(text);
    }
}
