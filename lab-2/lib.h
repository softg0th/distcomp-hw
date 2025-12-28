#include <stdbool.h>
#include "ipc.h"
#include "banking.h"

typedef struct {
    Message buf;
    size_t  hdr_have;
    size_t  pay_have;
    size_t  pay_need;
    bool    have_header;
} RecvState;

typedef struct IPCContext {
    int state;
    int proc_count;
    int started_count;
    int done_count;
    local_id id;
    local_id parent_id;

    balance_t balance;

    bool snapshot_active;
    timestamp_t snapshot_target[MAX_PROCESS_ID];
    bool snapshot_state_sent;
    balance_t pending;

    timestamp_t vc[MAX_PROCESS_ID];

    local_id last_sender;
    RecvState rstate[MAX_PROCESS_ID];

} IPCContext;

extern int pipes[MAX_PROCESS_ID ][MAX_PROCESS_ID ][2];
