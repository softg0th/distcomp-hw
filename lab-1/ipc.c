#include <stdlib.h>
#include <unistd.h>
#include <errno.h>

#include "lib.h"
#include "ipc.h"
#include "logger.h"

#define max(a, b) ((a) > (b) ? (a) : (b))

int pipes[MAX_PROCESS_ID][MAX_PROCESS_ID][2];

int send(void *self, local_id dst, const Message *msg) {
    struct IPCContext *ctx = self;
    ctx->lamport_time++;

    Message msg_to_send = *msg;

    size_t len = sizeof(MessageHeader) + msg_to_send.s_header.s_payload_len;

    ssize_t res = write(pipes[ctx->id][dst][1], &msg_to_send, len);

    if (res == -1) {
        if (errno == EAGAIN || errno == EWOULDBLOCK) return -1;
    }

    return 0;
}

int receive(void *self, local_id from, Message *msg) {
    struct IPCContext *ctx = self;
    ssize_t res = read(pipes[from][ctx->id][0], msg, sizeof(Message));

    if (res == -1) {
        if (errno == EAGAIN || errno == EWOULDBLOCK) return -1;
        return -1;
    }

    if (res == 0) {
        close(pipes[from][ctx->id][0]);
        pipes[from][ctx->id][0] = -1;
        ctx->done_count++;
        return -1;
    }

    if (res < 0) return -1;

    ctx->lamport_time = max(ctx->lamport_time, msg->s_header.s_local_time) + 1;
    return 0;
}

int send_multicast(void *self, const Message *msg) {
    struct IPCContext *ctx = self;
    int result = 0;

    for (int i = 0; i < ctx->proc_count; i++) {
        if (i == ctx->id) continue;
        if (send(self, i, msg) != 0) {
            result = -1;
        }
    }
    return result;
}

int receive_any(void *self, Message *msg) {
    struct IPCContext *ctx = self;

    for (int i = 0; i < ctx->proc_count; i++) {
        if (i == ctx->id) continue;
        if (receive(self, i, msg) == 0) {
            ctx->last_sender = i;
            /*
             log_event("[RECV-ANY] %d got type=%d from %d (Lamport=%u)\n",
                      ctx->id, msg->s_header.s_type, i, ctx->lamport_time);
            */
            return 0;
        }
    }
    return -1;
}
