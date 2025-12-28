#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <fcntl.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <stdio.h>
#include <stdbool.h>

#include "lib.h"
#include "ipc.h"
#include "logger.h"
#include "pa2345.h"

#define max(a, b) ((a) > (b) ? (a) : (b))

static void set_nonblock(int fd) {
    int fl = fcntl(fd, F_GETFL, 0);
    if (fl >= 0) fcntl(fd, F_SETFL, fl | O_NONBLOCK);
}


static inline Message msg_of(int type, const struct IPCContext *ctx) {
    return build_message(type, "", ctx->lamport_time + 1);
}

static inline int have_all_forks(const struct IPCContext *ctx) {
    for (int j = 1; j < ctx->proc_count; j++) {
        if (!ctx->is_neighbor[j]) continue;
        if (!ctx->have_fork[j]) return 0;
    }
    return 1;
}

static void handle_fork_request(struct IPCContext *ctx, local_id from) {
    if (!ctx->is_neighbor[from]) return;
    ctx->pending_req[from] = true;
    try_satisfy_requests(ctx);
}

static void handle_fork_reply(struct IPCContext *ctx, local_id from) {
    if (!ctx->is_neighbor[from]) return;
    ctx->have_fork[from]  = true;
    ctx->fork_dirty[from] = false;

    if (!ctx->hungry && ctx->pending_req[from] && !ctx->in_cs) {
        Message m = msg_of(CS_REPLY, ctx);
        send(ctx, from, &m);
        ctx->have_fork[from]   = false;
        ctx->fork_dirty[from]  = false;
        ctx->pending_req[from] = false;
    }
}

void sync_started(struct IPCContext *ctx) {
    log_started(ctx->lamport_time, ctx->id, getpid(), getppid(), ctx->id);
    log_event("[SYNC] Process %d STARTED (pid=%d, ppid=%d, time=%u)\n",
              ctx->id, getpid(), getppid(), ctx->lamport_time);

    Message msg_started = build_message(STARTED, "", ctx->lamport_time);
    send_multicast(ctx, &msg_started);

    int expected = ctx->proc_count - 2;
    ctx->started_count = 0;

    bool seen[MAX_PROCESS_ID] = {0};

    while (ctx->started_count < expected) {
        Message msg;
        if (receive_any(ctx, &msg) != 0) continue;

        switch (msg.s_header.s_type) {
            case STARTED: {
                local_id s = ctx->last_sender;
                if (s > 0 && s != ctx->id && !seen[s]) {
                    seen[s] = true;
                    ctx->started_count++;
                }
                break;
            }
            case CS_REQUEST: handle_fork_request(ctx, ctx->last_sender); break;
            case CS_REPLY:   handle_fork_reply  (ctx, ctx->last_sender); break;
            case DONE:                     break;
            default: break;
        }
        try_satisfy_requests(ctx);
    }

    log_received_all_started(ctx->lamport_time, ctx->id);
    log_event("[SYNC] Process %d received all STARTED (%d total)\n",
              ctx->id, ctx->started_count);
}

void sync_done(IPCContext *ctx) {
    ctx->hungry = false;
    ctx->in_cs  = false;
    try_satisfy_requests(ctx);
    // 1) теперь лог/рассылка DONE
    log_done(ctx->lamport_time, ctx->id, ctx->id);
    Message msg_done = build_message(DONE, "", ctx->lamport_time);
    send_multicast(ctx, &msg_done);

    int expected = ctx->proc_count - 2;
    ctx->done_count = 0;
    bool seen[MAX_PROCESS_ID] = {0};

    for (int s = 1; s < ctx->proc_count; s++) {
        if (s == ctx->id) continue;
        if (ctx->done_seen[s]) {
            seen[s] = true;
            ctx->done_count++;
        }
    }

    while (ctx->done_count < expected) {
        Message msg;
        if (receive_any(ctx, &msg) != 0) continue;

        switch (msg.s_header.s_type) {
            case CS_REQUEST: handle_fork_request(ctx, ctx->last_sender); break;
            case CS_REPLY:   handle_fork_reply  (ctx, ctx->last_sender); break;
            case DONE: {
                local_id s = ctx->last_sender;
                if (s > 0 && s != ctx->id && !seen[s]) {
                    seen[s] = true;
                    ctx->done_count++;
                }
                break;
            }
            default: break;
        }
        try_satisfy_requests(ctx);
    }

    log_received_all_done(ctx->lamport_time, ctx->id);
}


int child_work(void *self, bool enable_mutexl) {
    struct IPCContext *ctx = self;
    sync_started(ctx);

    int N = ctx->id * 5;
    int done_iterations = 0;

    while (done_iterations < N) {
        Message msg;
        while (receive_any(ctx, &msg) == 0) {
            switch (msg.s_header.s_type) {
                case CS_REQUEST: handle_fork_request(ctx, ctx->last_sender); break;
                case CS_REPLY:   handle_fork_reply  (ctx, ctx->last_sender); break;
                case DONE: {
                    local_id s = ctx->last_sender;
                    if (s > 0 && s != ctx->id) {
                        ctx->done_seen[s] = true;
                    }
                    break;
                }

                default:         break;
            }
            try_satisfy_requests(ctx);
        }

        if (enable_mutexl) {
            if (!ctx->hungry && !ctx->in_cs) {
                request_cs(ctx);
            }
            if (ctx->hungry && !ctx->in_cs && have_all_forks(ctx)) {
                ctx->in_cs = true;
                for (int j = 1; j < ctx->proc_count; j++) {
                    if (!ctx->is_neighbor[j]) continue;
                    if (ctx->have_fork[j]) ctx->fork_dirty[j] = true;
                }

                log_event("[ENTER] Process %d entering CS (iter=%d/%d, time=%u)\n",
                          ctx->id, done_iterations + 1, N, ctx->lamport_time);

                char msgbuf[128];
                snprintf(msgbuf, sizeof(msgbuf),
                         "process %d is doing %d iteration out of %d\n",
                         ctx->id, done_iterations + 1, N);
                //Message m = build_message(CS_RELEASE, msgbuf, ctx->lamport_time);
                //send(ctx, PARENT_ID, &m);

                print(msgbuf);
                release_cs(ctx);
                done_iterations++;

                log_event("[EXIT] Process %d exited CS (iter=%d/%d, time=%u)\n",
                          ctx->id, done_iterations, N, ctx->lamport_time);
            }
        } else {
            char msgbuf[128];
            snprintf(msgbuf, sizeof(msgbuf),
                     "process %d is doing %d iteration out of %d\n",
                     ctx->id, done_iterations + 1, N);
            Message m = build_message(CS_RELEASE, msgbuf, ctx->lamport_time);
            send(ctx, PARENT_ID, &m);
            print(msgbuf);
            done_iterations++;
        }
    }

    sync_done(ctx);
    return 0;
}

struct IPCContext *split(struct IPCContext *ctx) {
    for (local_id i = 1 ; i < (local_id) ctx->proc_count; i++) {
        int cur_pid = fork();
        if (cur_pid != 0) {
            continue;
        } else {
            struct IPCContext *child = calloc(1, sizeof(struct IPCContext));
            child->parent_id = ctx->id;
            child->id = i;
            child->proc_count = ctx->proc_count;
            child->lamport_time = 0;
            return child;
        }
    }
    return ctx;
}

void phil_init(struct IPCContext *ctx) {
    int n = ctx->proc_count - 1;
    local_id i = ctx->id;

    ctx->hungry = false;
    ctx->in_cs  = false;

    memset(ctx->is_neighbor, 0, sizeof(ctx->is_neighbor));
    memset(ctx->have_fork,   0, sizeof(ctx->have_fork));
    memset(ctx->fork_dirty,  0, sizeof(ctx->fork_dirty));
    memset(ctx->pending_req, 0, sizeof(ctx->pending_req));

    if (i == 0) return;

    for (local_id j = 1; j <= n; ++j) {
        if (j == i) continue;
        ctx->is_neighbor[j] = true;
        if (i > j) ctx->have_fork[j] = true;
        ctx->fork_dirty[j] = true;
    }
}


int ipc_init(int proc_count, bool enable_mutexl) {
    if (proc_count <= 0) return -1;
    if (proc_count + 1 > MAX_PROCESS_ID) return -1;

    const int children = proc_count;
    const int total    = children + 1;

    logger_open_events_once();

    for (int i = 0; i < total; i++) {
        for (int j = 0; j < total; j++) {
            if (i == j) continue;
            int p[2];
            if (pipe(p) < 0) return -1;
            set_nonblock(p[0]);
            set_nonblock(p[1]);
            pipes[i][j][0] = p[0];
            pipes[i][j][1] = p[1];
        }
    }

    struct IPCContext ctx = (struct IPCContext){0};
    ctx.proc_count   = total;
    ctx.id           = 0;
    ctx.parent_id    = 0;
    ctx.lamport_time = 0;

    struct IPCContext *process = split(&ctx);
    memset(process->done_seen, 0, sizeof(process->done_seen));

    memset(process->rstate, 0, sizeof(process->rstate));
    phil_init(process);

    int self = process->id;
    for (int i = 0; i < total; i++) {
        for (int j = 0; j < total; j++) {
            if (i == j) continue;
            if (j != self) {
                if (pipes[i][j][0] >= 0) close(pipes[i][j][0]);
                pipes[i][j][0] = -1;
            }
            if (i != self) {
                if (pipes[i][j][1] >= 0) close(pipes[i][j][1]);
                pipes[i][j][1] = -1;
            }
        }
    }

    Message msg;
    int expected_procs_started = 0;
    int expected_procs_done    = 0;

    if (process->id == 0) {
        while (expected_procs_started != children || expected_procs_done != children) {
            if (receive_any(process, &msg) != 0) continue;
            switch (msg.s_header.s_type) {
                case STARTED: expected_procs_started++; break;
                case DONE:    expected_procs_done++;    break;
                default:
                    break;
            }
        }
        for (int i = 0; i < children; i++) wait(NULL);
        return 0;
    } else { // child
        child_work(process, enable_mutexl);
        _exit(0);
    }
}

int main(int argc, char *argv[]) {
    int p_count = -1;
    bool mutexl = false;

    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "-p") == 0) {
            if (i + 1 < argc)
                p_count = atoi(argv[++i]);
            else {
                fprintf(stderr, "Please provide number of processes\n");
                return 1;
            }
        } else if (strcmp(argv[i], "--mutexl") == 0) {
            mutexl = true;
        }
    }

    if (p_count == -1) {
        fprintf(stderr, "Please set number of processes\n");
        return 1;
    }

    if (ipc_init(p_count, mutexl) != 0) {
        fprintf(stderr, "IPC initialization failed\n");
        return 1;
    }

    return 0;
}
