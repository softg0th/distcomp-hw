#include <stdio.h>
#include "common.h"
#include "pa2345.h"
#include "logger.h"

#include <stdarg.h>
#include <time.h>
#include <unistd.h>
#include <sys/stat.h>

static FILE *g_events = NULL;

void logger_open_events_once(void) {
    if (g_events) return;
    g_events = fopen(events_log, "w");
    if (g_events) {
        setvbuf(g_events, NULL, _IOLBF, 0);
    }
}

void logger_close_events(void) {
    if (g_events) { fclose(g_events); g_events = NULL; }
}

static inline void out_and_file(const char *msg) {
    if (g_events) {
        fputs(msg, g_events);
        fflush(g_events);
        return;
    }
    FILE *file = fopen(events_log, "a");
    if (file) {
        fputs(msg, file);
        fclose(file);
    }
}

void log_started(timestamp_t ts, local_id id, int pid, int ppid, int balance) {
    char buf[256];
    snprintf(buf, sizeof(buf), log_started_fmt, ts, id, pid, ppid, balance);
    out_and_file(buf);
}

void log_received_all_started(timestamp_t ts, local_id id) {
    char buf[128];
    snprintf(buf, sizeof(buf), log_received_all_started_fmt, ts, id);
    out_and_file(buf);
}

void log_done(timestamp_t ts, local_id id, int balance) {
    char buf[128];
    snprintf(buf, sizeof(buf), log_done_fmt, ts, id, balance);
    out_and_file(buf);
}

void log_received_all_done(timestamp_t ts, local_id id) {
    char buf[128];
    snprintf(buf, sizeof(buf), log_received_all_done_fmt, ts, id);
    out_and_file(buf);
}

void log_loop_operation(local_id id, int iter, int total) {
    printf(log_loop_operation_fmt, id, iter, total);
    if (g_events) {
        fprintf(g_events, log_loop_operation_fmt, id, iter, total);
        fflush(g_events);
    } else {
        FILE *file = fopen(events_log, "a");
        if (file) {
            fprintf(file, log_loop_operation_fmt, id, iter, total);
            fclose(file);
        }
    }
}

void write_pipes(int pipes_arr[][2], int amount_of_pairs) {
    FILE *file = fopen(pipes_log, "w");
    if (!file) return;
    for (int i = 0; i < amount_of_pairs; i++) {
        fprintf(file, "pipe %d: read_fd=%d, write_fd=%d\n",
                i, pipes_arr[i][0], pipes_arr[i][1]);
    }
    fclose(file);
}


void log_event(const char *fmt, ...) {
    va_list args;
    char buf[512];
    time_t now = time(NULL);
    struct tm *tm_info = localtime(&now);

    int prefix_len = snprintf(buf, sizeof(buf),
                              "[%02d:%02d:%02d pid=%d] ",
                              tm_info->tm_hour,
                              tm_info->tm_min,
                              tm_info->tm_sec,
                              getpid());

    va_start(args, fmt);
    vsnprintf(buf + prefix_len, sizeof(buf) - prefix_len, fmt, args);
    va_end(args);

    fputs(buf, stdout);
    fflush(stdout);

    FILE *file = fopen("./debug.log", "a");
    if (!file) {
        mkdir("./", 0755);
        file = fopen("./debug.log", "a");
    }

    if (file) {
        fputs(buf, file);
        fclose(file);
    } else {
        fprintf(stderr, "⚠️  log_event: cannot open debug.log for writing\n");
    }
}
