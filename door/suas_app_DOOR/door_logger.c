#include <stdio.h>
#include <string.h>

#include <lwip/sockets.h>
#include <lwip/inet.h>

/* CHANGE this to your laptop WiFi IP */
#define DOOR_LOGGER_IP   "10.186.235.222"
#define DOOR_LOGGER_PORT 9000

void door_send_local_event_to_logger(const char *uid8,
                                     const char *local_name,
                                     int local_valid)
{
    int s = lwip_socket(AF_INET, SOCK_DGRAM, 0);
    if (s < 0) return;

    struct sockaddr_in dst;
    memset(&dst, 0, sizeof(dst));
    dst.sin_family = AF_INET;
    dst.sin_port = htons(DOOR_LOGGER_PORT);
    dst.sin_addr.s_addr = inet_addr(DOOR_LOGGER_IP);

    char msg[220];
    snprintf(msg, sizeof(msg),
             "DOOR|UID=%s|LOCAL_NAME=%s|LOCAL_VALID=%d",
             uid8 ? uid8 : "UNKNOWN",
             (local_name && local_name[0]) ? local_name : "UNKNOWN",
             local_valid ? 1 : 0);

    lwip_sendto(s, msg, (int)strlen(msg), 0, (struct sockaddr *)&dst, sizeof(dst));
    lwip_close(s);
}
