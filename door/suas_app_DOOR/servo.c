#include "servo.h"
#include <stdio.h>

#include <bl_gpio.h>
#include <FreeRTOS.h>
#include <task.h>

/*
 * SIMPLE SOFTWARE-PWM SERVO DRIVER FOR BL602
 *
 * - Uses one GPIO pin (SERVO_GPIO from servo.h)
 * - Sends 1 ms pulse  => "locked"
 * - Sends 2 ms pulse  => "unlocked"
 * - Repeats pulses for a short time so the servo can move.
 */

#define SERVO_FRAME_MS         20     // ~50 Hz refresh
#define SERVO_MOVE_FRAMES      40     // number of frames per movement
#define SERVO_LOCK_PULSE_US    1000   // 1.0 ms
#define SERVO_UNLOCK_PULSE_US  2000   // 2.0 ms

/* crude busy-wait in microseconds (not perfect, but enough) */
static void busy_wait_us(uint32_t us)
{
    /* Tune the multiplier if needed; this just burns cycles */
    volatile uint32_t loops = us * 6;
    while (loops--) {
        __asm__ __volatile__("nop");
    }
}

/* Send a series of pulses with given high-time */
static void servo_send_pulses(uint16_t high_us)
{
    for (int i = 0; i < SERVO_MOVE_FRAMES; i++) {
        /* HIGH for high_us microseconds */
        bl_gpio_output_set(SERVO_GPIO, 1);
        busy_wait_us(high_us);

        /* LOW for the rest of the 20 ms frame */
        bl_gpio_output_set(SERVO_GPIO, 0);
        vTaskDelay(pdMS_TO_TICKS(SERVO_FRAME_MS));
    }
}

void servo_init(void)
{
    /* Configure servo pin as output and start in LOW (locked) */
    bl_gpio_enable_output(SERVO_GPIO, 0, 0);
    bl_gpio_output_set(SERVO_GPIO, 0);

    /* Move to locked position on startup */
    servo_lock();
}

void servo_unlock(void)
{
    servo_send_pulses(SERVO_UNLOCK_PULSE_US);
}

void servo_lock(void)
{
    servo_send_pulses(SERVO_LOCK_PULSE_US);
}
