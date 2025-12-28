#include <stdlib.h>
#include <unistd.h>
#include <errno.h>
#include <string.h>

#include "lib.h"

#define max(a, b) ((a) > (b) ? (a) : (b))

int pipes[MAX_PROCESS_ID][MAX_PROCESS_ID][2];

int send(void *self, local_id dst, const Message *msg) {
    IPCContext *ctx = self;
    int fd = pipes[ctx->id][dst][1];
    if (fd < 0) return -1;

    Message m = *msg;
    m.s_header.s_local_time = 0;

    size_t want = sizeof(MessageHeader) + m.s_header.s_payload_len;
    size_t off = 0;
    const char *p = (const char *)&m;

    bool is_snapshot_control =
    (msg->s_header.s_type == SNAPSHOT_VTIME) ||
    (msg->s_header.s_type == SNAPSHOT_ACK);

    if (!is_snapshot_control) {
        ctx->vc[ctx->id] += 1;
        for (int i = 0; i < ctx->proc_count; i++) {
            m.s_header.s_local_timevector[i] = ctx->vc[i];
        }
    }

    while (off < want) {
        ssize_t w = write(fd, p + off, want - off);
        if (w == -1) {
            if (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR) continue;
            return -1;
        }
        off += (size_t)w;
    }
    return 0;
}

int receive(void *self, local_id from, Message *out) {
    IPCContext *ctx = self;
    int fd = pipes[from][ctx->id][0];
    if (fd < 0) return -1;

    RecvState *st = &ctx->rstate[from];

    for (;;) {
        if (!st->have_header) {
            size_t need = sizeof(MessageHeader) - st->hdr_have;
            ssize_t r = read(fd, ((char *)&st->buf) + st->hdr_have, need);
            if (r == 0) {
                close(fd);
                pipes[from][ctx->id][0] = -1;
                memset(st, 0, sizeof(*st));
                return -1;
            }
            if (r < 0) {
                if (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR) break;
                return -1;
            }
            st->hdr_have += (size_t)r;
            if (st->hdr_have < sizeof(MessageHeader)) break;

            st->have_header = true;
            if (st->buf.s_header.s_payload_len > MAX_PAYLOAD_LEN) {
                memset(st, 0, sizeof(*st));
                return -1;
            }
            st->pay_need = st->buf.s_header.s_payload_len;
        }

        if (st->pay_have < st->pay_need) {
            ssize_t r = read(fd,
                             st->buf.s_payload + st->pay_have,
                             st->pay_need - st->pay_have);
            if (r == 0) {
                close(fd);
                pipes[from][ctx->id][0] = -1;
                *st = (RecvState){0};
                return -1;
            }
            if (r < 0) {
                if (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR) break;
                return -1;
            }
            st->pay_have += (size_t)r;
            if (st->pay_have < st->pay_need) break;
        }

        *out = st->buf;

        MessageHeader *h = &out->s_header;
        int type = h->s_type;
        if (type != SNAPSHOT_VTIME && type != SNAPSHOT_ACK) {
            // merge
            for (int i = 0; i < ctx->proc_count; i++) {
                ctx->vc[i] = max(ctx->vc[i], h->s_local_timevector[i]);
            }
            ctx->vc[ctx->id] += 1;
        }

        memset(st, 0, sizeof(*st));
        return 0;
    }

    return -1;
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
    IPCContext *ctx = self;
    for (int i = 0; i < ctx->proc_count; i++) {
        if (i == ctx->id) continue;
        if (pipes[i][ctx->id][0] < 0) continue;
        if (receive(self, i, msg) == 0) {
            ctx->last_sender = i;
            return 0;
        }
    }
    return -1;
}
