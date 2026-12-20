#ifndef RC522_H
#define RC522_H

#include <stdint.h>

/* Pin mapping for PineCone BL602 */
#define RC522_SCK_PIN   3   /* SCK  */
#define RC522_MISO_PIN  1   /* MISO */
#define RC522_MOSI_PIN  4   /* MOSI */
#define RC522_CS_PIN    14  /* SDA / CS */
#define RC522_RST_PIN   2   /* RESET (IO10 not exposed, so use IO2) */

/* RC522 registers */
#define RC522_COMMAND_REG      0x01
#define RC522_COMM_IEN_REG     0x02
#define RC522_COMM_IRQ_REG     0x04
#define RC522_ERROR_REG        0x06
#define RC522_FIFO_DATA_REG    0x09
#define RC522_FIFO_LEVEL_REG   0x0A
#define RC522_CONTROL_REG      0x0C
#define RC522_BIT_FRAMING_REG  0x0D
#define RC522_MODE_REG         0x11
#define RC522_TX_CONTROL_REG   0x14
#define RC522_TX_ASK_REG       0x15
#define RC522_T_MODE_REG       0x2A
#define RC522_T_PRESCALER_REG  0x2B
#define RC522_T_RELOAD_H_REG   0x2C
#define RC522_T_RELOAD_L_REG   0x2D
#define RC522_VERSION_REG      0x37

/* Commands */
#define RC522_CMD_IDLE         0x00
#define RC522_CMD_TRANSCEIVE   0x0C
#define RC522_CMD_SOFT_RESET   0x0F

/* PICC commands */
#define PICC_REQIDL            0x26
#define PICC_ANTICOLL          0x93

/* Status codes */
#define RC522_OK        0
#define RC522_ERR       1
#define RC522_TIMEOUT   2
#define RC522_NO_CARD   3

void rc522_init(void);
int  rc522_read_version(void);
int  rc522_check_for_card(uint8_t *uid, uint8_t *uid_len);
void task_rc522(void *pvParameters);

#endif