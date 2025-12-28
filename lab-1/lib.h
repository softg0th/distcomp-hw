#include <stdbool.h>
#include "ipc.h"
#include "pa2345.h"

typedef struct IPCContext {
    int state;
    int proc_count;
    int started_count;
    int done_count;
    local_id id;
    local_id parent_id;
    timestamp_t lamport_time;
    bool requesting;
    bool in_cs;
    bool replied[MAX_PROCESS_ID];
    timestamp_t request_time;
    bool deferred[MAX_PROCESS_ID];

    local_id last_sender;
} IPCContext;

extern int pipes[MAX_PROCESS_ID ][MAX_PROCESS_ID ][2];

Message build_message(int msg_type, char *payload, timestamp_t lamport_time);
