#pragma once
#include <stdint.h>

void door_send_local_event_to_logger(const char *uid8,
                                     const char *local_name,
                                     int local_valid);
