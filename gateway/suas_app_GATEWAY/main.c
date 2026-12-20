/*
 * SUAS GATEWAY (BL602) – STABLE / RAM-SAFE (CHUNK-LOSS FIXED)
 *
 * - Door sends "GETPK" => reply "PK" + public key bytes
 * - Door sends "UID=XXXXXXXX"
 * - Gateway replies: header bytes + signature chunk(s)
 *
 * Logger (UDP):
 * - Gateway sends UDP log to laptop:
 *   EVENT|UID=...|GW_NAME=...|DEC=...|CTR=...|TIME_MS=...
 *
 * NOTE:
 * - Firebase HTTPS from BL602 failed due to TLS handshake rejection by server.
 * - Use a laptop/RPi bridge to receive UDP and push to Firebase.
 */

#include <FreeRTOS.h>
#include <task.h>
#include <stdio.h>
#include <stdint.h>
#include <string.h>

#include <vfs.h>
#include <aos/kernel.h>
#include <aos/yloop.h>
#include <event_device.h>

#include <lwip/tcpip.h>
#include <lwip/sockets.h>
#include <lwip/inet.h>

#include <easyflash.h>
#include <wifi_mgmr_ext.h>
#include <blog.h>

#include <hal_wifi.h>
#include <hal_boot2.h>
#include <hal_board.h>
#include <bl_irq.h>
#include <bl_sec.h>
#include <bl_dma.h>
#include <bl_uart.h>

#include "dilithium/api.h"
#include "mbedtls/sha256.h"

/* WiFi ENV keys */
#define WIFI_AP_PSM_INFO_SSID           "conf_ap_ssid"
#define WIFI_AP_PSM_INFO_PASSWORD       "conf_ap_psk"
#define WIFI_AP_PSM_INFO_PMK            "conf_ap_pmk"
#define WIFI_AP_PSM_INFO_BSSID          "conf_ap_bssid"
#define WIFI_AP_PSM_INFO_CHANNEL        "conf_ap_channel"

/* Laptop/RPi logger (CHANGE THIS to your laptop WiFi IP from `ip a`) */
#define LOGGER_IP   "192.168.1.100"
#define LOGGER_PORT 9000

/* UDP listen port (door <-> gateway) */
#define UDP_LISTEN_PORT 12345

/* PQ sizes */
#define SIG_BYTES   PQCLEAN_MLDSA44_CLEAN_CRYPTO_BYTES
#define PK_BYTES    PQCLEAN_MLDSA44_CLEAN_CRYPTO_PUBLICKEYBYTES
#define SK_BYTES    PQCLEAN_MLDSA44_CLEAN_CRYPTO_SECRETKEYBYTES

/* Protocol */
#define PK_REQ_STR      "GETPK"
#define PK_RSP_MAGIC0   'P'
#define PK_RSP_MAGIC1   'K'
#define RSP_MAGIC0      'R'
#define RSP_MAGIC1      '1'

/* Chunking */
#define SIG_CHUNK_MAX   900
#define UDP_RX_MAX      256   /* UID messages are tiny */

/* Header layout (manual, unaligned-safe) */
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

/* ====== Globals (avoid stack use) ====== */
static uint8_t g_pk[PK_BYTES];
static uint8_t g_sk[SK_BYTES];
static uint8_t g_sig[SIG_BYTES];

static uint8_t g_rxbuf[UDP_RX_MAX];
static uint8_t g_pk_packet[2 + PK_BYTES];
static uint8_t g_tx_packet[HDR_LEN + SIG_CHUNK_MAX];
static char    g_msg[96];

static volatile uint32_t g_ctr = 1;

/* WiFi objects */
static wifi_conf_t conf = { .country_code = "CN" };
static wifi_interface_t wifi_interface;

/* heaps from linker */
extern uint8_t _heap_start;
extern uint8_t _heap_size;
extern uint8_t _heap_wifi_start;
extern uint8_t _heap_wifi_size;

static HeapRegion_t xHeapRegions[] = {
    { &_heap_start,      (unsigned int)&_heap_size },
    { &_heap_wifi_start, (unsigned int)&_heap_wifi_size },
    { NULL, 0 },
    { NULL, 0 }
};

/* ====== Big Gateway Task Stack ====== */
#define GATEWAY_STACK_WORDS  16384

/* Event loop (small, static) */
#define EVENT_STACK_WORDS    4096
static StackType_t event_stack[EVENT_STACK_WORDS];
static StaticTask_t event_tcb;

/* ---------- endian helpers ---------- */
static void put_u16_le(uint8_t *p, uint16_t v)
{
    p[0] = (uint8_t)(v & 0xFF);
    p[1] = (uint8_t)((v >> 8) & 0xFF);
}
static void put_u32_le(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)(v & 0xFF);
    p[1] = (uint8_t)((v >> 8) & 0xFF);
    p[2] = (uint8_t)((v >> 16) & 0xFF);
    p[3] = (uint8_t)((v >> 24) & 0xFF);
}

/* ---------- allow list ---------- */
/* Set this to the UID of your authorised RFID card (8 hex chars, printed by the door on scan) */
#define ALLOWED_UID   "AABBCCDD"
#define ALLOWED_NAME  "Authorized User"

static int uid_is_allowed_hex8(const char *uid8)
{
    return (uid8 && (strcmp(uid8, ALLOWED_UID) == 0));
}

/* ---------- helpers ---------- */
static int hex_nibble(char c)
{
    if (c >= '0' && c <= '9') return (int)(c - '0');
    if (c >= 'a' && c <= 'f') return (int)(c - 'a' + 10);
    if (c >= 'A' && c <= 'F') return (int)(c - 'A' + 10);
    return -1;
}

static int uid_hex_to_bytes(const char *hex8, uint8_t out_uid[4])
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

/* Accept: "UID=XXXXXXXX", "UID:XXXXXXXX", "UIDXXXXXXXX" */
static void extract_uid8_any(const char *in, char out9[9])
{
    out9[0] = 0;
    if (!in) return;

    const char *p = in;

    if (strncmp(p, "UID=", 4) == 0 || strncmp(p, "UID:", 4) == 0) {
        p += 4;
    } else if (strncmp(p, "UID", 3) == 0) {
        p += 3;
    } else {
        return;
    }

    for (int i = 0; i < 8; i++) {
        if (!p[i]) { out9[0] = 0; return; }
        out9[i] = p[i];
    }
    out9[8] = 0;
}

/* ---------- wifi helpers (SDK demo style) ---------- */
static unsigned char char_to_hex(char asccode)
{
    if ('0'<=asccode && asccode<='9') return (unsigned char)(asccode-'0');
    if ('a'<=asccode && asccode<='f') return (unsigned char)(asccode-'a'+10);
    if ('A'<=asccode && asccode<='F') return (unsigned char)(asccode-'A'+10);
    return 0;
}

static void _chan_str_to_hex(uint8_t *chan_band, uint16_t *chan_freq, char *chan)
{
    if (!chan) return;
    char *p = strchr(chan, '|');
    if (!p) return;
    p++;

    *chan_band = char_to_hex(p[0]);

    int freq_len = (int)(p - chan) - 1;
    if (freq_len <= 0) return;

    uint16_t freq = 0;
    int base = 1;
    for (int i = 0; i < freq_len; i++) {
        freq = (uint16_t)(freq + char_to_hex(chan[freq_len - 1 - i]) * base);
        base *= 10;
    }
    *chan_freq = freq;
}

static void bssid_str_to_mac(uint8_t *hex, char *bssid, int len)
{
    if (!hex || !bssid) return;

    int lenstr = len;
    if (lenstr % 2) lenstr -= (lenstr % 2);
    if (lenstr <= 0) return;

    for (int i = 0; i < lenstr; i += 2) {
        unsigned char h4 = char_to_hex(bssid[i]);
        unsigned char l4 = char_to_hex(bssid[i+1]);
        hex[i/2] = (uint8_t)((h4 << 4) + l4);
    }
}

static void _connect_wifi(void)
{
    char pmk[66], bssid[32], chan[10];
    char ssid[33], password[66];
    char val_buf[66];
    int  val_len = (int)sizeof(val_buf) - 1;
    uint8_t mac[6] = {0};
    uint8_t band = 0;
    uint16_t freq = 0;

    wifi_interface = wifi_mgmr_sta_enable();

    memset(pmk, 0, sizeof(pmk));
    memset(ssid, 0, sizeof(ssid));
    memset(password, 0, sizeof(password));
    memset(bssid, 0, sizeof(bssid));
    memset(chan, 0, sizeof(chan));
    memset(val_buf, 0, sizeof(val_buf));

    ef_get_env_blob(WIFI_AP_PSM_INFO_SSID, val_buf, val_len, NULL);
    if (!val_buf[0]) {
        puts("[APP] Empty Config. Set conf_ap_ssid/conf_ap_psk with psm_set then reboot\r\n");
        return;
    }
    strncpy(ssid, val_buf, sizeof(ssid) - 1);

    memset(val_buf, 0, sizeof(val_buf));
    ef_get_env_blob(WIFI_AP_PSM_INFO_PASSWORD, val_buf, val_len, NULL);
    if (val_buf[0]) strncpy(password, val_buf, sizeof(password) - 1);

    memset(val_buf, 0, sizeof(val_buf));
    ef_get_env_blob(WIFI_AP_PSM_INFO_PMK, val_buf, val_len, NULL);
    if (val_buf[0]) strncpy(pmk, val_buf, sizeof(pmk) - 1);

    if (0 == pmk[0]) {
        wifi_mgmr_psk_cal(password, ssid, strlen(ssid), pmk);
        ef_set_env(WIFI_AP_PSM_INFO_PMK, pmk);
        ef_save_env();
    }

    memset(val_buf, 0, sizeof(val_buf));
    ef_get_env_blob(WIFI_AP_PSM_INFO_CHANNEL, val_buf, val_len, NULL);
    if (val_buf[0]) {
        strncpy(chan, val_buf, sizeof(chan) - 1);
        _chan_str_to_hex(&band, &freq, chan);
    }

    memset(val_buf, 0, sizeof(val_buf));
    ef_get_env_blob(WIFI_AP_PSM_INFO_BSSID, val_buf, val_len, NULL);
    if (val_buf[0]) {
        strncpy(bssid, val_buf, sizeof(bssid) - 1);
        bssid_str_to_mac(mac, bssid, (int)strlen(bssid));
    }

    printf("[APP] Connecting SSID=%s\r\n", ssid);
    wifi_mgmr_sta_connect(wifi_interface, ssid, password, pmk, mac, band, freq);
}

/* -------- UID -> Name mapping on Gateway -------- */
static const char* gw_name_for_uid(const char *uid8)
{
    if (!uid8) return "UNKNOWN";
    if (strcmp(uid8, ALLOWED_UID) == 0) return ALLOWED_NAME;
    return "UNKNOWN";
}

/* -------- UPDATED logger: includes CTR + TIME_MS -------- */
static void send_event_to_logger(const char *uid_hex8, int decision_allow, uint32_t ctr, uint32_t time_ms)
{
    int s = lwip_socket(AF_INET, SOCK_DGRAM, 0);
    if (s < 0) return;

    struct sockaddr_in dst;
    memset(&dst, 0, sizeof(dst));
    dst.sin_family = AF_INET;
    dst.sin_port = htons(LOGGER_PORT);
    dst.sin_addr.s_addr = inet_addr(LOGGER_IP);

    char msg[256];
    snprintf(msg, sizeof(msg),
             "EVENT|UID=%s|GW_NAME=%s|DEC=%s|CTR=%lu|TIME_MS=%lu",
             uid_hex8 ? uid_hex8 : "UNKNOWN",
             gw_name_for_uid(uid_hex8),
             decision_allow ? "ALLOW" : "DENY",
             (unsigned long)ctr,
             (unsigned long)time_ms);

    lwip_sendto(s, msg, (int)strlen(msg), 0, (struct sockaddr *)&dst, sizeof(dst));
    lwip_close(s);
}

/* -------- SHA-256 helper -------- */
static void sha256_32(const uint8_t *data, size_t len, uint8_t out32[32])
{
    mbedtls_sha256_context ctx;
    mbedtls_sha256_init(&ctx);
    mbedtls_sha256_starts(&ctx, 0);
    mbedtls_sha256_update(&ctx, data, len);
    mbedtls_sha256_finish(&ctx, out32);
    mbedtls_sha256_free(&ctx);
}

/* ---------- ONE big task: keygen + udp loop ---------- */
static void gateway_task(void *arg)
{
    (void)arg;

    printf("[GW] gateway_task start\r\n");
    printf("[SYS] Heap left (before keygen): %lu\r\n", (unsigned long)xPortGetFreeHeapSize());

    /* 1) Keygen */
    printf("[PQSIG] Keygen started\r\n");
    int r = PQCLEAN_MLDSA44_CLEAN_crypto_sign_keypair(g_pk, g_sk);
    printf("[PQSIG] keypair returned %d\r\n", r);

    if (r != 0) {
        printf("[PQSIG] Keygen FAILED -> stop\r\n");
        vTaskDelete(NULL);
        return;
    }

    g_ctr = 1;

    printf("[PQSIG] Keypair READY (pk=%d sk=%d sig=%d)\r\n", PK_BYTES, SK_BYTES, SIG_BYTES);
    printf("[SYS] Heap left (after keygen): %lu\r\n", (unsigned long)xPortGetFreeHeapSize());

    /* 2) UDP socket */
    int sock = lwip_socket(AF_INET, SOCK_DGRAM, 0);
    if (sock < 0) {
        printf("[UDP] socket failed\r\n");
        vTaskDelete(NULL);
        return;
    }

    struct sockaddr_in local_addr;
    memset(&local_addr, 0, sizeof(local_addr));
    local_addr.sin_family = AF_INET;
    local_addr.sin_port = htons(UDP_LISTEN_PORT);
    local_addr.sin_addr.s_addr = PP_HTONL(INADDR_ANY);

    if (lwip_bind(sock, (struct sockaddr *)&local_addr, sizeof(local_addr)) < 0) {
        printf("[UDP] bind failed\r\n");
        lwip_close(sock);
        vTaskDelete(NULL);
        return;
    }

    printf("[UDP] Listening on %d\r\n", UDP_LISTEN_PORT);

    /* 3) Serve requests forever */
    while (1) {
        struct sockaddr_in src_addr;
        socklen_t src_len = (socklen_t)sizeof(src_addr);
        memset(&src_addr, 0, sizeof(src_addr));

        int n = lwip_recvfrom(sock, g_rxbuf, (int)sizeof(g_rxbuf) - 1, 0,
                              (struct sockaddr *)&src_addr, &src_len);
        if (n <= 0) continue;

        g_rxbuf[n] = 0;

        /* GETPK */
        if (strncmp((char*)g_rxbuf, PK_REQ_STR, (int)strlen(PK_REQ_STR)) == 0) {
            g_pk_packet[0] = (uint8_t)PK_RSP_MAGIC0;
            g_pk_packet[1] = (uint8_t)PK_RSP_MAGIC1;
            memcpy(&g_pk_packet[2], g_pk, PK_BYTES);

            lwip_sendto(sock, g_pk_packet, (int)sizeof(g_pk_packet), 0,
                        (struct sockaddr *)&src_addr, src_len);

            printf("[UDP] Sent PK to %s:%d\r\n",
                   inet_ntoa(src_addr.sin_addr), ntohs(src_addr.sin_port));
            continue;
        }

        /* UID=XXXXXXXX */
        char uid8[9];
        extract_uid8_any((char*)g_rxbuf, uid8);
        if (!uid8[0]) continue;

        uint8_t uid_bytes[4];
        if (uid_hex_to_bytes(uid8, uid_bytes) != 0) continue;

        uint8_t decision = uid_is_allowed_hex8(uid8) ? 1 : 0;
        uint32_t ctr = g_ctr++;

        const char *dec_str = decision ? "ALLOW" : "DENY";

        /* Signed message includes CTR */
        snprintf(g_msg, sizeof(g_msg), "%s|UID=%s|CTR=%lu",
                 dec_str, uid8, (unsigned long)ctr);

        uint8_t msg_hash[32];
        sha256_32((const uint8_t*)g_msg, (size_t)strlen(g_msg), msg_hash);

        printf("[HASH] %02X%02X%02X%02X...\r\n",
               msg_hash[0], msg_hash[1], msg_hash[2], msg_hash[3]);

        size_t siglen = 0;
        int sr = PQCLEAN_MLDSA44_CLEAN_crypto_sign_signature(
            g_sig, &siglen,
            msg_hash, 32,
            g_sk
        );

        if (sr != 0 || siglen != SIG_BYTES) {
            printf("[PQSIG] sign failed\r\n");
            continue;
        }

        printf("[SIG]  %02X%02X%02X%02X...\r\n",
               g_sig[0], g_sig[1], g_sig[2], g_sig[3]);

        /* Send signature in chunks */
        uint8_t total = (uint8_t)((SIG_BYTES + SIG_CHUNK_MAX - 1) / SIG_CHUNK_MAX);

        for (uint8_t idx = 0; idx < total; idx++) {
            uint32_t off = (uint32_t)idx * SIG_CHUNK_MAX;
            uint16_t clen = (uint16_t)((SIG_BYTES - off) > SIG_CHUNK_MAX ? SIG_CHUNK_MAX : (SIG_BYTES - off));

            g_tx_packet[HDR_OFF_MAGIC0]   = (uint8_t)RSP_MAGIC0;
            g_tx_packet[HDR_OFF_MAGIC1]   = (uint8_t)RSP_MAGIC1;
            g_tx_packet[HDR_OFF_DECISION] = decision;

            put_u32_le(&g_tx_packet[HDR_OFF_CTR], ctr);
            memcpy(&g_tx_packet[HDR_OFF_UID], uid_bytes, 4);
            put_u16_le(&g_tx_packet[HDR_OFF_SIGLEN], (uint16_t)SIG_BYTES);

            g_tx_packet[HDR_OFF_CHUNKIDX]   = idx;
            g_tx_packet[HDR_OFF_CHUNKTOTAL] = total;
            put_u16_le(&g_tx_packet[HDR_OFF_CHUNKLEN], clen);

            memcpy(&g_tx_packet[HDR_LEN], &g_sig[off], clen);

            lwip_sendto(sock, g_tx_packet, (int)(HDR_LEN + clen), 0,
                        (struct sockaddr *)&src_addr, src_len);

            vTaskDelay(pdMS_TO_TICKS(3));
        }

        /* UPDATED UDP EVENT LOG: includes CTR + TIME_MS */
        send_event_to_logger(uid8, (int)decision, ctr, (uint32_t)aos_now_ms());

        printf("[UDP] %s uid=%s ctr=%lu chunks=%u\r\n",
               dec_str, uid8, (unsigned long)ctr, (unsigned)total);
    }
}

/* wifi event callback */
static void event_cb_wifi_event(input_event_t *event, void *private_data)
{
    (void)private_data;
    static uint8_t started = 0;

    switch (event->code) {
        case CODE_WIFI_ON_INIT_DONE:
            printf("[APP][EVT] INIT DONE\r\n");
            wifi_mgmr_start_background(&conf);
            break;

        case CODE_WIFI_ON_MGMR_DONE:
            printf("[APP][EVT] MGMR DONE\r\n");
            _connect_wifi();
            break;

        case CODE_WIFI_ON_GOT_IP:
            printf("[APP][EVT] GOT IP\r\n");
            printf("[SYS] Heap left: %lu bytes\r\n", (unsigned long)xPortGetFreeHeapSize());

            if (!started) {
                started = 1;
                xTaskCreate(gateway_task, "gateway", GATEWAY_STACK_WORDS, NULL, 14, NULL);
            }
            break;

        case CODE_WIFI_ON_DISCONNECT:
            started = 0;
            break;

        default:
            break;
    }
}

static void cmd_stack_wifi(char *buf, int len, int argc, char **argv)
{
    (void)buf; (void)len; (void)argc; (void)argv;
    static uint8_t stack_wifi_init = 0;
    if (stack_wifi_init) return;
    stack_wifi_init = 1;

    hal_wifi_start_firmware_task();
    aos_post_event(EV_WIFI, CODE_WIFI_ON_INIT_DONE, 0);
}

static void aos_loop_proc(void *pvParameters)
{
    (void)pvParameters;

    easyflash_init();
    vfs_init();
    vfs_device_init();
    aos_loop_init();

    aos_register_event_filter(EV_WIFI, event_cb_wifi_event, NULL);
    cmd_stack_wifi(NULL, 0, 0, NULL);

    aos_loop_run();
    vTaskDelete(NULL);
}

static void system_init(void)
{
    blog_init();
    bl_irq_init();
    bl_sec_init();
    bl_dma_init();
    hal_boot2_init();
    hal_board_cfg(0);
}

void bfl_main(void)
{
    bl_uart_init(0, 16, 7, 255, 255, 2 * 1000 * 1000);

    vPortDefineHeapRegions(xHeapRegions);
    system_init();
    tcpip_init(NULL, NULL);

    printf("\r\n[GATEWAY] BOOT OK\r\n");

    xTaskCreateStatic(aos_loop_proc, "event_loop",
                      EVENT_STACK_WORDS, NULL, 15,
                      event_stack, &event_tcb);

    vTaskStartScheduler();
}
