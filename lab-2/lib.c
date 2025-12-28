#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <fcntl.h>
#include <errno.h>
#include <stdio.h>
#include <stdbool.h>

#include "lib.h"
#include "ipc.h"
#include "pa2345.h"

Message build_message(int msg_type, char *payload, timestamp_t lamport_time) {
    MessageHeader msg_h;
    msg_h.s_magic = MESSAGE_MAGIC;

    size_t L = strlen(payload);
    if (L > MAX_PAYLOAD_LEN) L = MAX_PAYLOAD_LEN;
    msg_h.s_payload_len = (uint16_t)L;

    msg_h.s_type = msg_type;
    msg_h.s_local_time = lamport_time;

    Message msg;
    msg.s_header = msg_h;
    if (L) memcpy(msg.s_payload, payload, L);
    if (L < MAX_PAYLOAD_LEN) msg.s_payload[L] = '\0';
    return msg;
}
