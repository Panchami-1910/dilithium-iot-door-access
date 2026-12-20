#include <stdio.h>
#include <string.h>
#include <stdint.h>

#include <FreeRTOS.h>
#include <task.h>

#include <vfs.h>
#include <aos/kernel.h>
#include <aos/yloop.h>
#include <event_device.h>

#include <lwip/tcpip.h>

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

#include "door_app.h"   // door_app_start()

/* OPTIONAL: laptop logger IP (same as gateway) */
#define LOGGER_IP   "192.168.1.100"   /* set to your laptop/RPi logger IP */
#define LOGGER_PORT 9000

/* WiFi ENV keys */
#define WIFI_AP_PSM_INFO_SSID           "conf_ap_ssid"
#define WIFI_AP_PSM_INFO_PASSWORD       "conf_ap_psk"
#define WIFI_AP_PSM_INFO_PMK            "conf_ap_pmk"
#define WIFI_AP_PSM_INFO_BSSID          "conf_ap_bssid"
#define WIFI_AP_PSM_INFO_CHANNEL        "conf_ap_channel"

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
        puts("[DOOR] Empty Config. Set conf_ap_ssid/conf_ap_psk with psm_set then reboot\r\n");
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

    printf("[DOOR] Connecting SSID=%s\r\n", ssid);
    wifi_mgmr_sta_connect(wifi_interface, ssid, password, pmk, mac, band, freq);
}

/* correct callback signature */
static void event_cb_wifi_event(input_event_t *event, void *private_data)
{
    (void)private_data;

    static uint8_t door_started = 0;

    switch (event->code) {
        case CODE_WIFI_ON_INIT_DONE:
            printf("[DOOR][EVT] INIT DONE\r\n");
            wifi_mgmr_start_background(&conf);
            break;

        case CODE_WIFI_ON_MGMR_DONE:
            printf("[DOOR][EVT] MGMR DONE\r\n");
            _connect_wifi();
            break;

        case CODE_WIFI_ON_DISCONNECT:
            printf("[DOOR][EVT] DISCONNECT\r\n");
            door_started = 0;
            break;

        case CODE_WIFI_ON_GOT_IP:
            printf("[DOOR][EVT] GOT IP\r\n");
            printf("[DOOR] Heap left: %u bytes\r\n", (unsigned int)xPortGetFreeHeapSize());

            if (!door_started) {
                door_started = 1;
                printf("[DOOR] Wi-Fi IP OK -> starting door tasks (RC522 + servo)\r\n");
                door_app_start();
            }
            break;

        default:
            break;
    }
}

static void cmd_stack_wifi(void)
{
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
    cmd_stack_wifi();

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
    static StackType_t aos_loop_proc_stack[4096];
    static StaticTask_t aos_loop_proc_task;

    bl_uart_init(0, 16, 7, 255, 255, 2 * 1000 * 1000);

    vPortDefineHeapRegions(xHeapRegions);
    system_init();
    tcpip_init(NULL, NULL);

    printf("\r\n[DOOR] BOOT OK\r\n");

    xTaskCreateStatic(aos_loop_proc, "event_loop", 4096, NULL, 15,
                      aos_loop_proc_stack, &aos_loop_proc_task);

    vTaskStartScheduler();
}
