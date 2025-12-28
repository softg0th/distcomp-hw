#include <unistd.h>
#include <stdio.h>

#include "pa2345.h"
#include "lib.h"
#include "logger.h"

int request_cs(const void * self) {
    struct IPCContext *ctx = (struct IPCContext *)self;
    ctx->lamport_time++;
    ctx->requesting = true;
    int replied = 0;
    for (int i = 1; i < ctx->proc_count; i++) {
        ctx->replied[i] = (i == ctx->id);
    }
    ctx->replied[0] = true;
    ctx->request_time = ctx->lamport_time;
    Message msg_request_cs = build_message(CS_REQUEST, "", ctx->lamport_time);
    for (int i = 1; i < ctx->proc_count; i++) {
        if (i == ctx->id) continue;
        send(ctx, i, &msg_request_cs);
    }
    return 0;
}

int release_cs(const void * self) {
    struct IPCContext *ctx = (struct IPCContext *)self;

    ctx->lamport_time++;
    ctx->in_cs = false;
    ctx->requesting = false;

    for (int i = 0; i < ctx->proc_count; i++) {
        if (ctx->deferred[i]) {
            Message msg_reply_cs = build_message(CS_REPLY, "", ctx->lamport_time);
            send(ctx, i, &msg_reply_cs);
            ctx->deferred[i] = false;
            /*
             log_event("[REQ-HANDLER] Sent deferred reply %d -> %d (Lamport=%u)\n",
                      ctx->id, i, ctx->lamport_time);
            */
        }
    }

    printf("Process with %d released section with %d time", ctx->id, ctx->lamport_time);
    /*
     log_event("[REL] Process %d released CS at Lamport=%u\n",
              ctx->id, ctx->lamport_time);
    */
    return 0;
}
