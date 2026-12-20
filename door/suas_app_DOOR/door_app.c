#include <stdio.h>
#include <FreeRTOS.h>
#include <task.h>

#include "door_app.h"
#include "servo.h"
#include "rc522.h"

extern void servo_init(void);
extern void servo_lock(void);
extern void servo_unlock(void);

extern void task_rc522(void *pvParameters);

/* Stack sizes are in WORDS (not bytes) on FreeRTOS BL602 */
#define DOOR_CTRL_STACK_SIZE   2048   /* was 512 -> safer */
#define RC522_STACK_SIZE       12288   /* was 1024 -> FIX stack overflow */

static StaticTask_t rc522_task_tcb;
static StackType_t  rc522_stack[RC522_STACK_SIZE];

static TaskHandle_t g_door_ctrl_task = NULL;

void door_trigger_open(void)
{
    if (g_door_ctrl_task) {
        xTaskNotifyGive(g_door_ctrl_task);
    }
}

static void door_control_task(void *pvParameters)
{
    (void)pvParameters;

    printf("[DOOR_CTRL] Task started\r\n");

    servo_init();
    servo_lock();
    printf("[DOOR_CTRL] Door LOCKED (initial)\r\n");

    while (1) {
        ulTaskNotifyTake(pdTRUE, portMAX_DELAY);

        printf("[DOOR_CTRL] Opening door\r\n");
        servo_unlock();

        vTaskDelay(pdMS_TO_TICKS(5000));

        printf("[DOOR_CTRL] Closing door\r\n");
        servo_lock();
    }
}

void door_app_start(void)
{
    printf("[DOOR_APP] Starting door tasks...\r\n");

    /* Door control task */
    if (xTaskCreate(door_control_task, "DOOR_CTRL",
                    DOOR_CTRL_STACK_SIZE, NULL, 7, &g_door_ctrl_task) != pdPASS) {
        printf("[DOOR_APP] ERROR: DOOR_CTRL task create failed\r\n");
        return;
    }

    /* RC522 task (STATIC) */
    TaskHandle_t h = xTaskCreateStatic(
        task_rc522,
        "RC522",
        RC522_STACK_SIZE,
        NULL,
        10,
        rc522_stack,
        &rc522_task_tcb
    );

    if (h == NULL) {
        printf("[DOOR_APP] ERROR: RC522 task create failed\r\n");
    }
}
