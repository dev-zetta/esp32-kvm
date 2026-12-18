#include "channel.h"
#include "mbedtls/ssl.h"

static bool retry(int rc) {
    return rc == MBEDTLS_ERR_SSL_WANT_READ || rc == MBEDTLS_ERR_SSL_WANT_WRITE;
}
static channel_result_t transfer(mbedtls_ssl_context *tls, const channel_ops_t *ops, void *ctx) {
    uint8_t in[WIRE_LEN], out[WIRE_LEN];
    size_t have = 0, sent = WIRE_LEN;
    uint32_t last_rx = ops->millis(), last_tx = last_rx - 60, rx = 0, tx = 0;
    while (ops->millis() - last_rx < KVM_LEASE_MS) {
        bool work = false;
        int n = mbedtls_ssl_read(tls, in + have, WIRE_LEN - have);
        if (n > 0) {
            work = true;
            have += n;
            if (have == WIRE_LEN) {
                message_t m;
                if (!wire_read(&m, in) || m.seq != ++rx || !ops->receive(ctx, &m))
                    return CHANNEL_CLOSED;
                last_rx = ops->millis();
                have = 0;
            }
        } else if (!retry(n))
            return CHANNEL_CLOSED;
        if (sent == WIRE_LEN) {
            message_t m = {.seq = tx + 1};
            if (!ops->prepare(ctx, &m, ops->millis() - last_tx >= 60))
                return CHANNEL_CLOSED;
            if (m.kind) {
                m.seq = ++tx;
                wire_write(out, &m);
                sent = 0;
            }
        }
        // mbedTLS requires identical buffer and length on a WANT_WRITE retry.
        if (sent < WIRE_LEN) {
            n = mbedtls_ssl_write(tls, out + sent, WIRE_LEN - sent);
            if (n > 0) {
                work = true;
                sent += n;
                last_tx = ops->millis();
            } else if (!retry(n))
                return CHANNEL_CLOSED;
        }
        if (!work)
            ops->idle();
    }
    return CHANNEL_EXPIRED;
}
channel_result_t channel_run(mbedtls_net_context *net, bool server, const uint8_t key[32],
                             const channel_ops_t *ops, void *ctx) {
    mbedtls_ssl_context tls;
    mbedtls_ssl_config cfg;
    mbedtls_ssl_init(&tls);
    mbedtls_ssl_config_init(&cfg);
    channel_result_t result = CHANNEL_AUTH_FAILED;
    const unsigned char identity[] = "kvm-v1";
    static const int suites[] = {MBEDTLS_TLS_PSK_WITH_AES_128_GCM_SHA256, 0};
    if (mbedtls_net_set_nonblock(net) ||
        mbedtls_ssl_config_defaults(&cfg, server ? MBEDTLS_SSL_IS_SERVER : MBEDTLS_SSL_IS_CLIENT,
                                    MBEDTLS_SSL_TRANSPORT_STREAM, MBEDTLS_SSL_PRESET_DEFAULT))
        goto done;
    mbedtls_ssl_conf_rng(&cfg, ops->entropy, NULL);
    mbedtls_ssl_conf_min_tls_version(&cfg, MBEDTLS_SSL_VERSION_TLS1_2);
    mbedtls_ssl_conf_max_tls_version(&cfg, MBEDTLS_SSL_VERSION_TLS1_2);
    mbedtls_ssl_conf_ciphersuites(&cfg, suites);
    if (mbedtls_ssl_conf_psk(&cfg, key, 32, identity, sizeof identity - 1) || mbedtls_ssl_setup(&tls, &cfg))
        goto done;
    mbedtls_ssl_set_bio(&tls, net, mbedtls_net_send, mbedtls_net_recv, NULL);
    uint32_t begin = ops->millis();
    while (ops->millis() - begin < 4000) {
        int rc = mbedtls_ssl_handshake(&tls);
        if (rc == 0) {
            result = transfer(&tls, ops, ctx);
            break;
        }
        if (!retry(rc))
            break;
        ops->idle();
    }
done:
    mbedtls_ssl_free(&tls);
    mbedtls_ssl_config_free(&cfg);
    return result;
}
