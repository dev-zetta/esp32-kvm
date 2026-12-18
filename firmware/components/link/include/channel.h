#pragma once
#include "wire.h"
#include "mbedtls/net_sockets.h"

// Callbacks run on the connection's worker. The channel owns framing, the
// session deadline and sequence numbers, independently of FreeRTOS and USB.
typedef struct {
    uint32_t (*millis)(void);
    void (*idle)(void);
    int (*entropy)(void *, unsigned char *, size_t);
    bool (*receive)(void *ctx, const message_t *message);
    bool (*prepare)(void *ctx, message_t *message, bool heartbeat_due);
} channel_ops_t;
typedef enum { CHANNEL_AUTH_FAILED, CHANNEL_CLOSED, CHANNEL_EXPIRED } channel_result_t;
channel_result_t channel_run(mbedtls_net_context *net, bool server, const uint8_t key[32],
                             const channel_ops_t *ops, void *ctx);
