#include <stdio.h>
#include <string.h>

#include "verify.h"
#include "door_logger.h"   // <-- ADD: local event logger API

// Tag + name mapping
typedef struct {
    const char *uid;
    const char *name;
} RFIDTagName;

// Only 1 valid UID now
static const RFIDTagName valid_tags[] = {
    { "69DBAF05", "Panchami Satheesan" }
};

#define NUM_VALID_TAGS (sizeof(valid_tags) / sizeof(valid_tags[0]))

/* internal helper: find name + validity in one pass */
static const char *lookup_name_and_valid(const char *uid, int *out_valid)
{
    if (out_valid) *out_valid = 0;
    if (!uid) return NULL;

    for (unsigned int i = 0; i < NUM_VALID_TAGS; i++) {
        if (strcmp(uid, valid_tags[i].uid) == 0) {
            if (out_valid) *out_valid = 1;
            return valid_tags[i].name;
        }
    }
    return NULL;
}

int verify_rfid_tag(const char *uid)
{
    int valid = 0;
    const char *name = lookup_name_and_valid(uid, &valid);

    printf("[VERIFY] Verifying RFID tag: %s\r\n", uid ? uid : "(null)");

    if (valid) {
        printf("[VERIFY] Tag is VALID\r\n");
    } else {
        printf("[VERIFY] Tag is INVALID\r\n");
    }

    /* ✅ LOG LOCAL EVENT (UID + name + local validity) */
    /* This is the correct location because verify.c is where name mapping exists */
    door_send_local_event_to_logger(
        uid ? uid : "UNKNOWN",
        name ? name : "UNKNOWN",
        valid
    );

    return valid;
}

const char *get_rfid_name(const char *uid)
{
    int valid = 0;
    return lookup_name_and_valid(uid, &valid);
}
