/* IFMO Distributed Class, autumn 2013
 *
 * bank_robbery.c
 * Provided for testing purposes only!
 * In tests another implementation is used.
 */


#include "banking.h"
#include <stdio.h>
#include "lib.h"

void total_sum_snapshot(void *parent_data)
{
    IPCContext *ctx = parent_data;

    // --- 1. Формируем момент будущего времени T ---
    timestamp_t T[MAX_PROCESS_ID];
    for (int i = 0; i < ctx->proc_count; i++)
        T[i] = ctx->vc[i];

    T[ctx->id]++;

    // --- 2. Рассылаем SNAPSHOT_VTIME со встроенным T ---
    Message msg = {0};
    msg.s_header.s_magic = MESSAGE_MAGIC;
    msg.s_header.s_type = SNAPSHOT_VTIME;
    msg.s_header.s_payload_len = 0;

    for (int i = 0; i < ctx->proc_count; i++)
        msg.s_header.s_local_timevector[i] = T[i];

    send_multicast(ctx, &msg);

    // --- 3. Ждём SNAPSHOT_ACK от всех детей ---
    int need_ack = ctx->proc_count - 1;
    int got_ack = 0;

    Message in;
    while (got_ack < need_ack) {
        if (receive_any(ctx, &in) != 0)
            continue;

        if (in.s_header.s_type == SNAPSHOT_ACK) {
            got_ack++;
        }
    }

    // --- 4. Получаем BALANCE_STATE от всех детей ---
    int need_state = ctx->proc_count - 1;
    int got_state = 0;

    BalanceState states[MAX_PROCESS_ID];

    while (got_state < need_state) {
        if (receive_any(ctx, &in) != 0)
            continue;

        if (in.s_header.s_type == BALANCE_STATE) {
            local_id from = ctx->last_sender;

            BalanceState st;
            memcpy(&st, in.s_payload, sizeof(st));

            states[from] = st;
            got_state++;
        }
    }

    // --- 5. Складываем сумму ---
    int total_sum = 0;
    for (int i = 1; i < ctx->proc_count; i++) {
        total_sum += states[i].s_balance;
        total_sum += states[i].s_balance_pending_in;
    }

    printf("SNAPSHOT: total=%d\n", total_sum);
}


void bank_robbery(void * parent_data, local_id max_id)
{
    for (int i = 1; i < max_id; ++i) {
        transfer(parent_data, i, i + 1, i);
        if (i % 2) {
            total_sum_snapshot(parent_data);
        }
    }
    if (max_id > 1) {
        transfer(parent_data, max_id, 1, 1);
        total_sum_snapshot(parent_data);
    }
}
