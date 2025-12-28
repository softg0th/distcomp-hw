#include <stdbool.h>
#include "ipc.h"
#include "pa2345.h"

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
    timestamp_t lamport_time;
    bool requesting;
    bool in_cs;
    bool hungry;
    bool replied[MAX_PROCESS_ID];
    timestamp_t request_time;
    bool deferred[MAX_PROCESS_ID];

    bool is_neighbor[MAX_PROCESS_ID];
    bool have_fork[MAX_PROCESS_ID];
    bool fork_dirty[MAX_PROCESS_ID];
    bool pending_req[MAX_PROCESS_ID];

    local_id last_sender;
    RecvState rstate[MAX_PROCESS_ID];
    bool done_seen[MAX_PROCESS_ID];
} IPCContext;

extern int pipes[MAX_PROCESS_ID ][MAX_PROCESS_ID ][2];

Message build_message(int msg_type, char *payload, timestamp_t lamport_time);
void request_missing_forks(IPCContext *ctx);
void try_satisfy_requests(IPCContext *ctx);
