#include <stdio.h>
#include <string.h>
#include <stdint.h>

#include <FreeRTOS.h>
#include <task.h>

#include <lwip/sockets.h>
#include <lwip/inet.h>
#include <lwip/netif.h>
#include <lwip/ip4_addr.h>

#include "door_udp.h"
#include "dilithium/api.h"
#include "mbedtls/sha256.h"

/* ===== Protocol constants (must match gateway) ===== */
#define PK_REQ_STR      "GETPK"
#define PK_RSP_MAGIC0   'P'
#define PK_RSP_MAGIC1   'K'

#define RSP_MAGIC0      'R'
#define RSP_MAGIC1      '1'

/* sizes */
#define PK_BYTES        PQCLEAN_MLDSA44_CLEAN_CRYPTO_PUBLICKEYBYTES
#define SIG_BYTES       PQCLEAN_MLDSA44_CLEAN_CRYPTO_BYTES

/* chunking must match gateway */
#define SIG_CHUNK_MAX   900

/* big enough for chunk packets */
#define UDP_RX_MAX      1600

/* ===== Header layout (unaligned-safe) ===== */
#define HDR_OFF_MAGIC0      0
#define HDR_OFF_MAGIC1      1
#define HDR_OFF_DECISION    2
#define HDR_OFF_CTR         3
#define HDR_OFF_UID         7
#define HDR_OFF_SIGLEN      11
#define HDR_OFF_CHUNKIDX    13
#define HDR_OFF_CHUNKTOTAL  14
#define HDR_OFF_CHUNKLEN    15
#define HDR_LEN             17

/* ===== cache ===== */
static uint8_t  g_pk[PK_BYTES];
static int      g_pk_ready = 0;
static uint32_t g_last_ctr = 0;

/* ===== globals ===== */
static int g_sock = -1;

/* We will discover gateway IP dynamically */
static uint32_t g_gw_ip = 0;      /* network order */
static uint16_t g_gw_port = 0;

/* broadcast target for discovery */
static struct sockaddr_in g_bcast;
static socklen_t g_bcast_len;

/* gateway target after discovery */
static struct sockaddr_in g_dst;
static socklen_t g_dst_len;

static uint8_t g_rx[UDP_RX_MAX];
static uint8_t g_sig[SIG_BYTES];
static uint8_t g_got_chunk[8];

/* ---------- endian helpers ---------- */
static uint16_t get_u16_le(const uint8_t *p)
{
    return (uint16_t)p[0] | ((uint16_t)p[1] << 8);
}
static uint32_t get_u32_le(const uint8_t *p)
{
    return ((uint32_t)p[0]) |
           ((uint32_t)p[1] << 8) |
           ((uint32_t)p[2] << 16) |
           ((uint32_t)p[3] << 24);
}

/* ---------- sha256 helper ---------- */
/* NOTE: BL602 SDK often provides non-_ret mbedtls sha256 calls */
static void sha256_32(const uint8_t *data, size_t len, uint8_t out32[32])
{
    mbedtls_sha256_context ctx;
    mbedtls_sha256_init(&ctx);
    mbedtls_sha256_starts(&ctx, 0);     /* 0 = SHA-256 */
    mbedtls_sha256_update(&ctx, data, len);
    mbedtls_sha256_finish(&ctx, out32);
    mbedtls_sha256_free(&ctx);
}

/* ---------- helpers ---------- */
static int hex_nibble(char c)
{
    if (c >= '0' && c <= '9') return (int)(c - '0');
    if (c >= 'a' && c <= 'f') return (int)(c - 'a' + 10);
    if (c >= 'A' && c <= 'F') return (int)(c - 'A' + 10);
    return -1;
}

static int uid_hex_to_bytes4(const char *hex8, uint8_t out_uid[4])
{
    if (!hex8 || !out_uid) return -1;
    if (strlen(hex8) < 8) return -2;

    for (int i = 0; i < 4; i++) {
        int hi = hex_nibble(hex8[i*2]);
        int lo = hex_nibble(hex8[i*2 + 1]);
        if (hi < 0 || lo < 0) return -3;
        out_uid[i] = (uint8_t)((hi << 4) | lo);
    }
    return 0;
}

/* Flush old UDP packets so next tap doesn't read stale chunks */
static void flush_socket_rx(void)
{
    if (g_sock < 0) return;
    while (1) {
        int n = lwip_recvfrom(g_sock, g_rx, (int)sizeof(g_rx), MSG_DONTWAIT, NULL, NULL);
        if (n <= 0) break;
    }
}

/* Calculate directed broadcast from current netif: bcast = ip | ~mask */
static uint32_t calc_broadcast_addr_nbo(void)
{
    struct netif *n = netif_default;
    if (!n) {
        /* fallback */
        return inet_addr("255.255.255.255");
    }

    /* lwIP stores these in network byte order already */
    uint32_t ip   = n->ip_addr.addr;     /* network byte order */
    uint32_t mask = n->netmask.addr; 

    uint32_t bcast = ip | ~mask;
    return bcast;
}

/* After discovery: configure g_dst (gateway) */
static void set_gateway_target(uint32_t gw_ip_nbo)
{
    g_gw_ip = gw_ip_nbo;

    memset(&g_dst, 0, sizeof(g_dst));
    g_dst.sin_family = AF_INET;
    g_dst.sin_port = htons(g_gw_port);
    g_dst.sin_addr.s_addr = g_gw_ip;
    g_dst_len = (socklen_t)sizeof(g_dst);

    printf("[DOOR_UDP] Gateway discovered: %s:%u\r\n",
           inet_ntoa(g_dst.sin_addr), (unsigned)g_gw_port);
}

/* ====== DISCOVERY + PK FETCH ======
 * Send GETPK to broadcast. Whichever gateway replies with "PK...." is our gateway.
 */
static int fetch_pk_from_gateway(void)
{
    if (g_pk_ready) return 0;
    if (g_sock < 0) return -1;

    printf("[DOOR_UDP] Discovering gateway via directed broadcast GETPK...\r\n");
    printf("[DOOR_UDP] Broadcast target = %s:%u\r\n",
           inet_ntoa(g_bcast.sin_addr), (unsigned)g_gw_port);

    for (int attempt = 0; attempt < 10; attempt++) {
        flush_socket_rx();

        (void)lwip_sendto(g_sock, PK_REQ_STR, (int)strlen(PK_REQ_STR), 0,
                          (const struct sockaddr *)&g_bcast, g_bcast_len);

        struct sockaddr_in src;
        socklen_t slen = (socklen_t)sizeof(src);
        memset(&src, 0, sizeof(src));

        int n = lwip_recvfrom(g_sock, g_rx, (int)sizeof(g_rx), 0,
                              (struct sockaddr *)&src, &slen);
        if (n <= 0) {
            printf("[DOOR_UDP] GETPK timeout (attempt %d)\r\n", attempt + 1);
            continue;
        }

        if (n < (2 + PK_BYTES)) {
            printf("[DOOR_UDP] PK short packet (n=%d)\r\n", n);
            continue;
        }
        if (g_rx[0] != (uint8_t)PK_RSP_MAGIC0 || g_rx[1] != (uint8_t)PK_RSP_MAGIC1) {
            printf("[DOOR_UDP] PK bad magic (0x%02X 0x%02X)\r\n", g_rx[0], g_rx[1]);
            continue;
        }

        set_gateway_target(src.sin_addr.s_addr);

        memcpy(g_pk, &g_rx[2], PK_BYTES);
        g_pk_ready = 1;

        printf("[DOOR_UDP] PK fetched OK (%d bytes)\r\n", PK_BYTES);
        return 0;
    }

    printf("[DOOR_UDP] Gateway discovery failed\r\n");
    return -1;
}

/* PUBLIC init
 * gw_ip is ignored now (we discover gateway by broadcast)
 */
void door_udp_init(const char *gw_ip, uint16_t gw_port)
{
    (void)gw_ip;

    if (g_sock >= 0) return;

    g_gw_port = gw_port;

    g_sock = lwip_socket(AF_INET, SOCK_DGRAM, 0);
    if (g_sock < 0) {
        printf("[DOOR_UDP] socket create failed\r\n");
        return;
    }

    /* Enable broadcast */
    int yes = 1;
    (void)lwip_setsockopt(g_sock, SOL_SOCKET, SO_BROADCAST, &yes, sizeof(yes));

    /* per-recv timeout */
    struct timeval tv;
    tv.tv_sec = 1;
    tv.tv_usec = 0;
    (void)lwip_setsockopt(g_sock, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));

    /* Use directed broadcast for the current subnet */
    uint32_t bcast_nbo = calc_broadcast_addr_nbo();

    memset(&g_bcast, 0, sizeof(g_bcast));
    g_bcast.sin_family = AF_INET;
    g_bcast.sin_port = htons(g_gw_port);
    g_bcast.sin_addr.s_addr = bcast_nbo;
    g_bcast_len = (socklen_t)sizeof(g_bcast);

    printf("[DOOR_UDP] init ok (directed broadcast), port=%u\r\n", (unsigned)g_gw_port);
}

/* PUBLIC blocking request */
door_decision_t door_request_access(const char *uid_hex8, uint32_t timeout_ms)
{
    if (g_sock < 0) return DOOR_DECISION_ERROR;
    if (!uid_hex8 || strlen(uid_hex8) < 8) return DOOR_DECISION_ERROR;

    uint8_t uid_bytes[4];
    if (uid_hex_to_bytes4(uid_hex8, uid_bytes) != 0) {
        printf("[DOOR_UDP] UID parse fail\r\n");
        return DOOR_DECISION_DENY;
    }

    /* Ensure PK + discover gateway IP */
    if (fetch_pk_from_gateway() != 0) {
        printf("[DOOR_UDP] PK fetch/discovery failed -> DENY\r\n");
        return DOOR_DECISION_DENY;
    }

    flush_socket_rx();

    /* Send UID request to the discovered gateway */
    char tx[32];
    snprintf(tx, sizeof(tx), "UID=%s", uid_hex8);
    printf("[DOOR_UDP] Sending %s to %s:%u\r\n",
           tx, inet_ntoa(g_dst.sin_addr), (unsigned)g_gw_port);

    (void)lwip_sendto(g_sock, tx, (int)strlen(tx), 0,
                      (struct sockaddr *)&g_dst, g_dst_len);

    memset(g_sig, 0, sizeof(g_sig));
    memset(g_got_chunk, 0, sizeof(g_got_chunk));

    uint8_t expected_total = 0;
    uint8_t decision = 0;
    uint32_t ctr = 0;
    uint8_t got_uid[4] = {0};

    TickType_t deadline = xTaskGetTickCount() + pdMS_TO_TICKS(timeout_ms);

    while (xTaskGetTickCount() < deadline) {
        struct sockaddr_in src;
        socklen_t slen = (socklen_t)sizeof(src);
        memset(&src, 0, sizeof(src));

        int n = lwip_recvfrom(g_sock, g_rx, (int)sizeof(g_rx), 0,
                              (struct sockaddr *)&src, &slen);
        if (n <= 0) continue;
        if (n < HDR_LEN) continue;

        /* only accept packets from our gateway IP */
        if (src.sin_addr.s_addr != g_gw_ip) continue;

        if (g_rx[HDR_OFF_MAGIC0] != (uint8_t)RSP_MAGIC0 ||
            g_rx[HDR_OFF_MAGIC1] != (uint8_t)RSP_MAGIC1) {
            continue;
        }

        uint8_t  hdr_decision    = g_rx[HDR_OFF_DECISION];
        uint32_t hdr_ctr         = get_u32_le(&g_rx[HDR_OFF_CTR]);
        const uint8_t *hdr_uid   = &g_rx[HDR_OFF_UID];
        uint16_t hdr_siglen      = get_u16_le(&g_rx[HDR_OFF_SIGLEN]);
        uint8_t  hdr_chunk_idx   = g_rx[HDR_OFF_CHUNKIDX];
        uint8_t  hdr_chunk_total = g_rx[HDR_OFF_CHUNKTOTAL];
        uint16_t hdr_chunk_len   = get_u16_le(&g_rx[HDR_OFF_CHUNKLEN]);

        if (hdr_siglen != SIG_BYTES || hdr_chunk_total == 0 || hdr_chunk_total > 8) {
            printf("[DOOR_UDP] bad header sizes\r\n");
            return DOOR_DECISION_DENY;
        }
        if ((HDR_LEN + (int)hdr_chunk_len) > n) {
            printf("[DOOR_UDP] bad chunk len\r\n");
            return DOOR_DECISION_DENY;
        }

        if (expected_total == 0) {
            expected_total = hdr_chunk_total;
            decision = hdr_decision;
            ctr = hdr_ctr;
            memcpy(got_uid, hdr_uid, 4);

            printf("[DOOR_UDP] hdr: decision=%u ctr=%lu total=%u\r\n",
                   (unsigned)decision, (unsigned long)ctr, (unsigned)expected_total);

            if (ctr <= g_last_ctr) {
                printf("[DOOR_UDP] replay ctr (%lu <= %lu)\r\n",
                       (unsigned long)ctr, (unsigned long)g_last_ctr);
                return DOOR_DECISION_DENY;
            }
            if (memcmp(got_uid, uid_bytes, 4) != 0) {
                printf("[DOOR_UDP] UID mismatch\r\n");
                return DOOR_DECISION_DENY;
            }
        } else {
            if (hdr_ctr != ctr || memcmp(hdr_uid, got_uid, 4) != 0 || hdr_chunk_total != expected_total) {
                printf("[DOOR_UDP] mixed response\r\n");
                return DOOR_DECISION_DENY;
            }
        }

        if (hdr_chunk_idx >= expected_total) {
            printf("[DOOR_UDP] chunk idx out of range\r\n");
            return DOOR_DECISION_DENY;
        }

        uint32_t off = (uint32_t)hdr_chunk_idx * SIG_CHUNK_MAX;
        if (off + hdr_chunk_len > SIG_BYTES) {
            printf("[DOOR_UDP] chunk overflow\r\n");
            return DOOR_DECISION_DENY;
        }

        memcpy(&g_sig[off], &g_rx[HDR_LEN], hdr_chunk_len);
        g_got_chunk[hdr_chunk_idx] = 1;

        printf("[DOOR_UDP] got chunk %u/%u len=%u\r\n",
               (unsigned)hdr_chunk_idx, (unsigned)expected_total, (unsigned)hdr_chunk_len);

        int all = 1;
        for (uint8_t i = 0; i < expected_total; i++) {
            if (!g_got_chunk[i]) { all = 0; break; }
        }
        if (!all) continue;

        /* Build same message as gateway, then hash it, then verify signature over HASH */
        char msg[96];
        snprintf(msg, sizeof(msg),
                 "%s|UID=%s|CTR=%lu",
                 (decision ? "ALLOW" : "DENY"),
                 uid_hex8,
                 (unsigned long)ctr);

        uint8_t msg_hash[32];
        sha256_32((const uint8_t*)msg, strlen(msg), msg_hash);

        int vr = PQCLEAN_MLDSA44_CLEAN_crypto_sign_verify(
            g_sig, SIG_BYTES,
            msg_hash, 32,
            g_pk
        );

        if (vr != 0) {
            printf("[DOOR_UDP] SIG VERIFY FAIL\r\n");
            return DOOR_DECISION_DENY;
        }

        g_last_ctr = ctr;
        printf("[DOOR_UDP] SIG OK ctr=%lu -> %s\r\n",
               (unsigned long)ctr, decision ? "ALLOW" : "DENY");

        return decision ? DOOR_DECISION_ALLOW : DOOR_DECISION_DENY;
    }

    printf("[DOOR_UDP] timeout waiting chunks -> DENY\r\n");
    return DOOR_DECISION_DENY;
}
