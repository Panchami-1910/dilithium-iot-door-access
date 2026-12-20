#ifndef DOOR_UDP_H
#define DOOR_UDP_H

#include <stdint.h>

typedef enum {
    DOOR_DECISION_DENY  = 0,
    DOOR_DECISION_ALLOW = 1,
    DOOR_DECISION_ERROR = -1
} door_decision_t;

/* init once after WiFi GOT IP */
void door_udp_init(const char *gw_ip, uint16_t gw_port);

/* blocking request: sends UID=XXXXXXXX and waits up to timeout_ms for chunks */
door_decision_t door_request_access(const char *uid_hex8, uint32_t timeout_ms);

#endif
