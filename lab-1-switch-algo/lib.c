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

int have_all_forks(const IPCContext *ctx) {
    for (int j = 1; j < ctx->proc_count; j++) {
        if (!ctx->is_neighbor[j]) continue;
        if (!ctx->have_fork[j]) return 0;
    }
    return 1;
}

void request_missing_forks(IPCContext *ctx) {
    for (int j = 1; j < ctx->proc_count; j++) {
        if (!ctx->is_neighbor[j]) continue;
        if (!ctx->have_fork[j]) {
            ctx->lamport_time++;
            Message m = build_message(CS_REQUEST, "", ctx->lamport_time);
            send(ctx, j, &m);
        }
    }
}

void try_satisfy_requests(IPCContext *ctx) {
    if (ctx->in_cs) return;
    for (int j = 1; j < ctx->proc_count; j++) {
        if (!ctx->is_neighbor[j]) continue;
        if (!ctx->pending_req[j]) continue;
        if (!ctx->have_fork[j])   continue;

        // Чанди–Мисра:
        // если не голоден — отдать сразу;
        // если голоден — отдать только если вилка грязная.
        if (!ctx->hungry || (ctx->hungry && ctx->fork_dirty[j])) {

            // 1) Отдаём вилку (ИМЕННО CS_REPLY!)
            ctx->lamport_time++;
            Message m = build_message(CS_REPLY, "", ctx->lamport_time);
            send(ctx, j, &m);

            ctx->have_fork[j]   = false;
            ctx->fork_dirty[j]  = false;   // при передаче "очищается"
            ctx->pending_req[j] = false;

            // 2) Если мы всё ещё голодны — тут же просим её обратно
            if (ctx->hungry) {
                ctx->lamport_time++;
                Message rq = build_message(CS_REQUEST, "", ctx->lamport_time);
                send(ctx, j, &rq);
            }
        }
    }
}



