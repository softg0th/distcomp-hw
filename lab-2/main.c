#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <fcntl.h>
#include <sys/types.h>
#include <stdio.h>
#include <stdbool.h>
#include <string.h>
#include <sys/wait.h>

#include "banking.h"
#include "lib.h"
#include "logger.h"

static void set_nonblock(int fd) {
    int fl = fcntl(fd, F_GETFL, 0);
    if (fl >= 0) fcntl(fd, F_SETFL, fl | O_NONBLOCK);
}


void transfer(void * parent_data, local_id src, local_id dst, balance_t amount) {
    IPCContext *ctx = parent_data;

    TransferOrder to;
    to.s_src = src;
    to.s_dst = dst;
    to.s_amount = amount;

    Message msg = {0};
    msg.s_header.s_magic = MESSAGE_MAGIC;
    msg.s_header.s_type = TRANSFER;
    msg.s_header.s_payload_len = sizeof(TransferOrder);

    memcpy(msg.s_payload, &to, sizeof(TransferOrder));

    send(ctx, src, &msg);
}

void handle_transfer(IPCContext *ctx, const Message *msg)
{
    TransferOrder order;
    memcpy(&order, msg->s_payload, sizeof(order));
    balance_t amount = order.s_amount;

    if (ctx->id == order.s_src) {
        // мы источник
        ctx->balance -= order.s_amount;

        // пересылаем дальше процессу dst
        Message out = {0};
        out.s_header.s_magic = MESSAGE_MAGIC;
        out.s_header.s_type = TRANSFER;
        out.s_header.s_payload_len = sizeof(TransferOrder);
        memcpy(out.s_payload, &order, sizeof(order));

        send(ctx, order.s_dst, &out);
    }
    if (ctx->id == order.s_dst) {
        ctx->balance += amount;

        // если идет snapshot, проверим pending
        if (ctx->snapshot_active) {

            bool sent_before_T = true;
            for (int i = 0; i < ctx->proc_count; i++) {
                if (msg->s_header.s_local_timevector[i] > ctx->snapshot_target[i]) {
                    sent_before_T = false;
                    break;
                }
            }

            bool received_after_T = true;
            for (int i = 0; i < ctx->proc_count; i++) {
                if (ctx->vc[i] < ctx->snapshot_target[i]) {
                    received_after_T = false;
                    break;
                }
            }

            if (sent_before_T && received_after_T) {
                ctx->pending += amount;
            }
        }
        Message ack = {0};
        ack.s_header.s_magic = MESSAGE_MAGIC;
        ack.s_header.s_type = ACK;
        ack.s_header.s_payload_len = 0;
        send(ctx, PARENT_ID, &ack);

        return;
    }
}

void handle_snapshot_vtime(IPCContext *ctx, const Message *msg) {
    ctx->snapshot_active = true;
    ctx->snapshot_state_sent = false;
    ctx->pending = 0;

    for (int i = 0; i < ctx->proc_count; i++) {
        ctx->snapshot_target[i] = msg->s_header.s_local_timevector[i];
    }

    // 2. отправить SNAPSHOT_ACK
    Message ack = {0};
    ack.s_header.s_magic = MESSAGE_MAGIC;
    ack.s_header.s_type = SNAPSHOT_ACK;
    ack.s_header.s_payload_len = 0;

    send(ctx, PARENT_ID, &ack);
}

void sync_started(IPCContext *ctx) {
    Message msg = {0};
    msg.s_header.s_magic = MESSAGE_MAGIC;
    msg.s_header.s_type = STARTED;
    msg.s_header.s_payload_len = 0;

    send_multicast(ctx, &msg);

    int need = ctx->proc_count - 2;
    int got = 0;
    bool seen[MAX_PROCESS_ID] = {0};

    Message in;
    while (got < need) {
        if (receive_any(ctx, &in) != 0)
            continue;

        if (in.s_header.s_type == STARTED) {
            local_id from = ctx->last_sender;
            if (from != 0 && from != ctx->id && !seen[from]) {
                seen[from] = true;
                got++;
            }
        }
    }
}

void sync_done(IPCContext *ctx) {
    Message msg = {0};
    msg.s_header.s_magic = MESSAGE_MAGIC;
    msg.s_header.s_type = DONE;
    msg.s_header.s_payload_len = 0;

    send_multicast(ctx, &msg);

    int need = ctx->proc_count - 1;
    int got = 0;
    bool seen[MAX_PROCESS_ID] = {0};

    Message in;
    while (got < need) {
        if (receive_any(ctx, &in) != 0)
            continue;

        if (in.s_header.s_type == DONE) {
            local_id from = ctx->last_sender;
            if (!seen[from]) {
                seen[from] = true;
                got++;
            }
        }
    }
}

void try_complete_snapshot(IPCContext *ctx)
{
    if (!ctx->snapshot_active)
        return;

    if (ctx->snapshot_state_sent)
        return;

    bool reached = true;
    for (int i = 0; i < ctx->proc_count; i++) {
        if (ctx->vc[i] < ctx->snapshot_target[i]) {
            reached = false;
            break;
        }
    }

    if (!reached)
        return;

    BalanceState state = {0};
    state.s_balance = ctx->balance;
    state.s_balance_pending_in = ctx->pending;

    for (int i = 0; i < ctx->proc_count; i++) {
        state.s_timevector[i] = ctx->vc[i];
    }

    Message msg = {0};
    msg.s_header.s_magic = MESSAGE_MAGIC;
    msg.s_header.s_type = BALANCE_STATE;
    msg.s_header.s_payload_len = sizeof(BalanceState);
    memcpy(msg.s_payload, &state, sizeof(state));

    send(ctx, PARENT_ID, &msg);

    ctx->snapshot_state_sent = true;
    ctx->snapshot_active = false;
}


int child_work(void *self) {
    IPCContext *ctx = self;
    printf("1");
    log_started(
        0,
        ctx->id,
        getpid(),
        getppid(),
        ctx->balance
    );
    sync_started(ctx);

    Message in;

    for (;;) {
        if (receive_any(ctx, &in) != 0) {
            continue;
        }

        switch (in.s_header.s_type) {

            case TRANSFER:
                handle_transfer(ctx, &in);
                break;

            case SNAPSHOT_VTIME:
                handle_snapshot_vtime(ctx, &in);
                break;

            case STOP: {
                log_done(0, ctx->id, ctx->balance);
                Message m = (Message){0};
                m.s_header.s_magic = MESSAGE_MAGIC;
                m.s_header.s_type = DONE;
                m.s_header.s_payload_len = 0;
                send(ctx, PARENT_ID, &m);
                return 0;
            }

            default:
                break;
        }

        try_complete_snapshot(ctx);
    }
}

IPCContext *split(IPCContext *ctx) {
    for (local_id i = 1 ; i < (local_id) ctx->proc_count; i++) {

        int pid = fork();

        if (pid != 0) {
            continue;
        } else {
            IPCContext *child = calloc(1, sizeof(IPCContext));
            *child = *ctx;
            child->id = i;
            child->parent_id = 0;
            return child;
        }
    }
    return ctx;
}

int ipc_init(int p_count, int *balances) {

    int total = p_count + 1;

    for (int i = 0; i < total; i++) {
        for (int j = 0; j < total; j++) {
            if (i == j) continue;
            int p[2];
            pipe(p);
            set_nonblock(p[0]);
            set_nonblock(p[1]);
            pipes[i][j][0] = p[0];
            pipes[i][j][1] = p[1];
        }
    }

    IPCContext root = (IPCContext){0};
    root.id = 0;
    root.parent_id = 0;
    root.proc_count = total;

    IPCContext *ctx = split(&root);

    int self = ctx->id;

    for (int i = 0; i < total; i++) {
        for (int j = 0; j < total; j++) {
            if (i == j) continue;

            if (j != self) {
                close(pipes[i][j][0]);
                pipes[i][j][0] = -1;
            }
            if (i != self) {
                close(pipes[i][j][1]);
                pipes[i][j][1] = -1;
            }
        }
    }

    if (ctx->id != 0) {
        ctx->balance = balances[ctx->id - 1];
        child_work(ctx);
        _exit(0);
    }

    Message msg;
    int started = 0;
    while (started < p_count) {
        printf("%d\n", started);
        if (receive_any(ctx, &msg) != 0)
            continue;

        if (msg.s_header.s_type == STARTED)
            started++;
    }
    log_received_all_started(0, 0);

    bank_robbery(ctx, p_count);

    Message stop = (Message){0};
    stop.s_header.s_magic = MESSAGE_MAGIC;
    stop.s_header.s_type = STOP;
    stop.s_header.s_payload_len = 0;
    send_multicast(ctx, &stop);

    int done = 0;
    while (done < p_count) {
        if (receive_any(ctx, &msg) != 0)
            continue;

        if (msg.s_header.s_type == DONE)
            done++;
    }
    log_received_all_done(0, 0);

    for (int i = 0; i < p_count; i++)
        printf("still waiting\n");
        wait(NULL);

    return 0;
}

int main(int argc, char *argv[]) {
    if (argc < 3) {
        fprintf(stderr, "Usage: %s -p N b1 b2 ... bN\n", argv[0]);
        return 1;
    }

    int p_count = 0;

    if (strcmp(argv[1], "-p") != 0) {
        fprintf(stderr, "Usage: %s -p N b1 b2 ... bN\n", argv[0]);
        return 1;
    }

    p_count = atoi(argv[2]);
    if (p_count <= 0) {
        fprintf(stderr, "Invalid process count: %d\n", p_count);
        return 1;
    }

    if (argc < 3 + p_count) {
        fprintf(stderr, "Expected %d balances, got %d\n",
                p_count, argc - 3);
        return 1;
    }

    int *balances = malloc(p_count * sizeof(int));
    if (!balances) {
        perror("malloc");
        return 1;
    }

    for (int i = 0; i < p_count; i++) {
        balances[i] = atoi(argv[3 + i]);
    }

    printf("start initting\n");
    ipc_init(p_count, balances);

    free(balances);
    return 0;
}
