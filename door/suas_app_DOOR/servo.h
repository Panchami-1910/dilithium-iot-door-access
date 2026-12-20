#ifndef SERVO_H
#define SERVO_H

#include <stdint.h>

/* GPIO used for servo signal.
 * You told me you bridge IO0 <-> IO17 and connect servo signal to IO17,
 * so we keep 17 here. If your signal wire is on another IO, change this.
 */
#define SERVO_GPIO 17

void servo_init(void);
void servo_unlock(void);
void servo_lock(void);

#endif /* SERVO_H */
