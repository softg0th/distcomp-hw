#ifndef LOGGER_H
#define LOGGER_H

#include <stdio.h>
#include "ipc.h"
void logger_open_events_once(void);

void log_started(timestamp_t ts, local_id id, int pid, int ppid, int balance);
void log_received_all_started(timestamp_t ts, local_id id);
void log_done(timestamp_t ts, local_id id, int balance);
void log_received_all_done(timestamp_t ts, local_id id);

void log_loop_operation(local_id id, int iter, int total);

void write_pipes(int pipes[][2], int amount_of_pairs);

void log_event(const char *fmt, ...);

#endif
