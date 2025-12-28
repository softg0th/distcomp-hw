#include <unistd.h>
#include <stdio.h>

#include "pa2345.h"
#include "lib.h"
#include "logger.h"

int request_cs(const void *self) {
    IPCContext *ctx = (IPCContext *)self;
    ctx->lamport_time++;
    ctx->hungry = true;
    request_missing_forks(ctx);
    return 0;
}

int release_cs(const void *self) {
    IPCContext *ctx = (IPCContext *)self;
    ctx->lamport_time++;

    ctx->in_cs  = false;
    ctx->hungry = false;

    try_satisfy_requests(ctx);
    return 0;
}