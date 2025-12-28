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

int handle_request(void *self, local_id sender, Message *msg) {
    IPCContext *ctx = self;
    timestamp_t their_time = msg->s_header.s_local_time;
    ctx->lamport_time = max(ctx->lamport_time, their_time) + 1;
    timestamp_t our_time = ctx->request_time;

    if (ctx->in_cs ||
    (ctx->requesting &&
     ((our_time < their_time) ||
      (our_time == their_time && ctx->id < sender)))) {
        ctx->deferred[sender] = true;
      } else {
          Message msg_reply_cs = build_message(CS_REPLY, "", ctx->lamport_time);
          send(ctx, sender, &msg_reply_cs);
      }

    return 0;
}

int handle_reply(void *self, local_id sender) {
    IPCContext *ctx = self;
    ctx->replied[sender] = true;
    return 0;
}

bool all_replied(void *self) {
    IPCContext *ctx = self;
    for (int i = 1; i < ctx->proc_count; i++) {
        if (i == ctx->id) continue;
        if (!ctx->replied[i]) return false;
    }
    return true;
}

void sync_started(IPCContext *ctx) {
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
        if (receive_any(ctx, &msg) != 0) {
            continue;
        }
        switch (msg.s_header.s_type) {
            case STARTED: {
                local_id s = ctx->last_sender;
                if (s > 0 && s != ctx->id && !seen[s]) {
                    seen[s] = true;
                    ctx->started_count++;
                }
                break;
            }
            case CS_REQUEST: handle_request(ctx, ctx->last_sender, &msg); break;
            case CS_REPLY:   handle_reply(ctx, ctx->last_sender);         break;
            case DONE:       ctx->done_count++;                           break;
            default: break;
        }
    }

    log_received_all_started(ctx->lamport_time, ctx->id);

    log_event("[SYNC] Process %d received all STARTED (%d total)\n",
               ctx->id, ctx->started_count);

}

void sync_done(IPCContext *ctx) {
    log_done(ctx->lamport_time, ctx->id, ctx->id);
    Message msg_done = build_message(DONE, "", ctx->lamport_time);
    send_multicast(ctx, &msg_done);

    int expected = ctx->proc_count - 2;

    ctx->done_count = 0;
    bool seen[MAX_PROCESS_ID] = {0};

    while (ctx->done_count < expected) {
        Message msg;
        if (receive_any(ctx, &msg) != 0) continue;

        switch (msg.s_header.s_type) {
            case CS_REQUEST:
                handle_request(ctx, ctx->last_sender, &msg);
                break;
            case CS_REPLY:
                handle_reply(ctx, ctx->last_sender);
                break;
            case DONE: {
                local_id s = ctx->last_sender;
                if (s > 0 && s != ctx->id && !seen[s]) {
                    seen[s] = true;
                    ctx->done_count++;
                }
                break;
            }
            default:
                break;
        }
    }
    log_received_all_done(ctx->lamport_time, ctx->id);
}

int child_work(void *self, bool enable_mutexl) {
    IPCContext *ctx = self;
    sync_started(ctx);

    int N = ctx->id * 5;
    int done_iterations = 0;

    while (done_iterations < N) {
        Message msg;
        while (receive_any(ctx, &msg) == 0) {

            switch (msg.s_header.s_type) {
                case CS_REQUEST: handle_request(ctx, ctx->last_sender, &msg); break;
                case CS_REPLY:   handle_reply(ctx, ctx->last_sender); break;
                case DONE:       ctx->done_count++; break;
                default:         break;
            }
        }

        if (enable_mutexl) {
            if (!ctx->requesting && !ctx->in_cs) {
                request_cs(ctx);
            }
            if (ctx->requesting && all_replied(ctx)) {
                ctx->in_cs = true;

                 log_event("[ENTER] Process %d entering CS (iter=%d/%d, time=%u)\n",
                           ctx->id, done_iterations + 1, N, ctx->lamport_time);

                char msgbuf[128];
                snprintf(msgbuf, sizeof(msgbuf),
                     "process %d is doing %d iteration out of %d\n",
                     ctx->id, done_iterations + 1, N);
                print(msgbuf);

                release_cs(ctx);
                ctx->in_cs = false;
                done_iterations++;

                log_event("[EXIT] Process %d exited CS (iter=%d/%d, time=%u)\n",
                           ctx->id, done_iterations, N, ctx->lamport_time);

            }
        } else {
            char msgbuf[128];
            snprintf(msgbuf, sizeof(msgbuf),
                     "process %d is doing %d iteration out of %d\n",
                     ctx->id, done_iterations + 1, N);
            print(msgbuf);
            done_iterations++;
        }
    }
    sync_done(ctx);
    return 0;
}

IPCContext *split(IPCContext *ctx) {
    for (local_id i = 1 ; i < (local_id) ctx->proc_count; i++) {
        int cur_pid = fork();
        if (cur_pid != 0) {
            continue;
        } else {
            IPCContext *child = calloc(1, sizeof(IPCContext));
            child->parent_id = ctx->id;
            child->id = i;
            child->proc_count = ctx->proc_count;
            child->lamport_time = 0;
            return child;
        }
    }
    return ctx;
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

    IPCContext ctx = (IPCContext){0};
    ctx.proc_count   = total;
    ctx.id           = 0;
    ctx.parent_id    = 0;
    ctx.lamport_time = 0;
    memset(ctx.replied,  0, sizeof(ctx.replied));
    memset(ctx.deferred, 0, sizeof(ctx.deferred));

    IPCContext *process = split(&ctx);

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
                default: break;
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
