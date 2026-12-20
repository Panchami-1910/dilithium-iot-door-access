#include <stdio.h>
#include <stdint.h>
#include <string.h>
#include <stdbool.h>

#include <FreeRTOS.h>
#include <task.h>

#include <bl_gpio.h>
#include <blog.h>

#include "rc522.h"
#include "verify.h"
#include "servo.h"
#include "door_udp.h"
#include "gateway_config.h"

extern void door_trigger_open(void);

/* -------- Bit-banged SPI helpers -------- */

static void spi_delay(void)
{
    for (volatile int i = 0; i < 40; i++) {
        __asm__ volatile("nop");
    }
}

static void cs_low(void)  { bl_gpio_output_set(RC522_CS_PIN, 0); }
static void cs_high(void) { bl_gpio_output_set(RC522_CS_PIN, 1); }
static void sck_low(void) { bl_gpio_output_set(RC522_SCK_PIN, 0); }
static void sck_high(void){ bl_gpio_output_set(RC522_SCK_PIN, 1); }

static void mosi_write(int bit)
{
    bl_gpio_output_set(RC522_MOSI_PIN, bit ? 1 : 0);
}

static int miso_read(void)
{
    uint8_t val = 0;
    bl_gpio_input_get(RC522_MISO_PIN, &val);
    return (val != 0) ? 1 : 0;
}

static uint8_t spi_transfer_byte(uint8_t out)
{
    uint8_t in = 0;

    for (int i = 7; i >= 0; i--) {
        int bit = (out >> i) & 0x01;

        sck_low();
        mosi_write(bit);
        spi_delay();

        sck_high();
        spi_delay();

        in <<= 1;
        if (miso_read()) in |= 0x01;
    }

    sck_low();
    return in;
}

/* -------- GPIO init for RC522 pins -------- */

static void rc522_gpio_init(void)
{
    bl_gpio_enable_output(RC522_SCK_PIN,  0, 0);
    bl_gpio_enable_output(RC522_MOSI_PIN, 0, 0);
    bl_gpio_enable_output(RC522_CS_PIN,   0, 0);
    bl_gpio_enable_output(RC522_RST_PIN,  0, 0);

    bl_gpio_enable_input(RC522_MISO_PIN, 0, 0);

    cs_high();
    sck_low();
    mosi_write(0);
    bl_gpio_output_set(RC522_RST_PIN, 1);
}

/* -------- RC522 register access -------- */

static uint8_t rc522_read_reg(uint8_t reg)
{
    uint8_t addr = (uint8_t)((reg << 1) | 0x80);
    uint8_t val;

    cs_low();
    spi_transfer_byte(addr);
    val = spi_transfer_byte(0x00);
    cs_high();

    return val;
}

static void rc522_write_reg(uint8_t reg, uint8_t value)
{
    uint8_t addr = (uint8_t)((reg << 1) & 0x7E);

    cs_low();
    spi_transfer_byte(addr);
    spi_transfer_byte(value);
    cs_high();
}

static void rc522_set_bits(uint8_t reg, uint8_t mask)
{
    uint8_t v = rc522_read_reg(reg);
    rc522_write_reg(reg, (uint8_t)(v | mask));
}

static void rc522_clear_bits(uint8_t reg, uint8_t mask)
{
    uint8_t v = rc522_read_reg(reg);
    rc522_write_reg(reg, (uint8_t)(v & (uint8_t)(~mask)));
}

/* -------- Chip reset & antenna -------- */

static void rc522_reset_chip(void)
{
    rc522_write_reg(RC522_COMMAND_REG, RC522_CMD_SOFT_RESET);
    vTaskDelay(pdMS_TO_TICKS(50));
}

static void rc522_antenna_on(void)
{
    uint8_t v = rc522_read_reg(RC522_TX_CONTROL_REG);
    if ((v & 0x03) != 0x03) {
        rc522_set_bits(RC522_TX_CONTROL_REG, 0x03);
    }
}

static void uid_to_hex4(const uint8_t uid[4], char out[9])
{
    snprintf(out, 9, "%02X%02X%02X%02X", uid[0], uid[1], uid[2], uid[3]);
}

/* -------- Public init & version -------- */

void rc522_init(void)
{
    blog_info("[RC522] Initialising...\r\n");

    rc522_gpio_init();
    rc522_reset_chip();

    rc522_write_reg(RC522_T_MODE_REG,      0x8D);
    rc522_write_reg(RC522_T_PRESCALER_REG, 0x3E);
    rc522_write_reg(RC522_T_RELOAD_L_REG,  30);
    rc522_write_reg(RC522_T_RELOAD_H_REG,  0);
    rc522_write_reg(RC522_TX_ASK_REG,      0x40);
    rc522_write_reg(RC522_MODE_REG,        0x3D);

    rc522_antenna_on();
    blog_info("[RC522] Init done\r\n");
}

int rc522_read_version(void)
{
    uint8_t ver = rc522_read_reg(RC522_VERSION_REG);
    printf("[RC522] VersionReg = 0x%02X\r\n", ver);
    return (int)ver;
}

int rc522_check_for_card(uint8_t *uid, uint8_t *uid_len)
{
    rc522_write_reg(RC522_BIT_FRAMING_REG, 0x07);
    rc522_write_reg(RC522_FIFO_LEVEL_REG,  0x80);

    rc522_write_reg(RC522_FIFO_DATA_REG, PICC_REQIDL);
    rc522_write_reg(RC522_COMMAND_REG, RC522_CMD_TRANSCEIVE);
    rc522_set_bits(RC522_BIT_FRAMING_REG, 0x80);

    vTaskDelay(pdMS_TO_TICKS(5));
    rc522_clear_bits(RC522_BIT_FRAMING_REG, 0x80);

    uint8_t fifo_level = rc522_read_reg(RC522_FIFO_LEVEL_REG);
    if (fifo_level < 2) return RC522_NO_CARD;

    (void)rc522_read_reg(RC522_FIFO_DATA_REG);
    (void)rc522_read_reg(RC522_FIFO_DATA_REG);

    rc522_write_reg(RC522_BIT_FRAMING_REG, 0x00);
    rc522_write_reg(RC522_FIFO_LEVEL_REG,  0x80);

    rc522_write_reg(RC522_FIFO_DATA_REG, PICC_ANTICOLL);
    rc522_write_reg(RC522_FIFO_DATA_REG, 0x20);
    rc522_write_reg(RC522_COMMAND_REG,   RC522_CMD_TRANSCEIVE);
    rc522_set_bits(RC522_BIT_FRAMING_REG, 0x80);

    vTaskDelay(pdMS_TO_TICKS(5));
    rc522_clear_bits(RC522_BIT_FRAMING_REG, 0x80);

    fifo_level = rc522_read_reg(RC522_FIFO_LEVEL_REG);
    if (fifo_level < 4) return RC522_ERR;

    for (uint8_t i = 0; i < 4; i++) uid[i] = rc522_read_reg(RC522_FIFO_DATA_REG);
    *uid_len = 4;

    return RC522_OK;
}

/* wait until the card is removed (prevents repeated re-scan spam) */
static void wait_card_removed(void)
{
    uint8_t u[4], len;
    for (int i = 0; i < 50; i++) {               /* ~5s max */
        int st = rc522_check_for_card(u, &len);
        if (st != RC522_OK) return;
        vTaskDelay(pdMS_TO_TICKS(100));
    }
}

/* -------- Task -------- */
void task_rc522(void *pvParameters)
{
    (void)pvParameters;

    printf("\r\n[RC522] Task starting...\r\n");
    fflush(stdout);

    rc522_init();
    rc522_read_version();

    /* Init UDP once (stores gw addr + opens socket once) */
    door_udp_init(GATEWAY_IP, (uint16_t)GATEWAY_UDP_PORT);

    uint8_t uid[4];
    uint8_t uid_len;

    while (1) {
        int st = rc522_check_for_card(uid, &uid_len);

        if (st == RC522_OK && uid_len == 4) {
            char uid_str[9];
            uid_to_hex4(uid, uid_str);

            printf("[RC522] UID: %s\r\n", uid_str);

            bool local_valid = verify_rfid_tag(uid_str);
            const char *name = get_rfid_name(uid_str);

            printf("[VERIFY] Local=%s Name=%s\r\n",
                   local_valid ? "VALID" : "INVALID",
                   name ? name : "UNKNOWN");

            /* Blocking decision from gateway (bounded by timeout) */
            door_decision_t d = door_request_access(uid_str, 3500);

            printf("[DOOR] Gateway decision: %s\r\n",
                   (d == DOOR_DECISION_ALLOW) ? "ALLOW" :
                   (d == DOOR_DECISION_DENY)  ? "DENY"  : "ERROR");

            if (d == DOOR_DECISION_ALLOW) {
                printf("[DOOR] Access granted -> open\r\n");
                door_trigger_open();
            } else {
                printf("[DOOR] Access denied -> lock\r\n");
                servo_lock();
            }

            printf("[LOG] EVENT;UID=%s;LOCAL=%s;GW=%s;NAME=%s\r\n",
                   uid_str,
                   local_valid ? "VALID" : "INVALID",
                   (d == DOOR_DECISION_ALLOW) ? "ALLOW" : "DENY",
                   name ? name : "UNKNOWN");

            wait_card_removed();
            vTaskDelay(pdMS_TO_TICKS(300));
        }

        vTaskDelay(pdMS_TO_TICKS(120));
    }
}
