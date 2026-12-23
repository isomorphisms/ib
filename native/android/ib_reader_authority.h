#ifndef IB_READER_AUTHORITY_H
#define IB_READER_AUTHORITY_H

#include <stdint.h>

/* Protected by the Shizuku client mutex. A status read can share the
 * current check. A server callback arriving mid-check needs one more
 * pass, even if the old check has not returned yet. Only an explicit
 * tap may set a prompt epoch. Attached servers have nonzero epochs. */
typedef enum {
    IB_AUTHORITY_IDLE,
    IB_AUTHORITY_POLL,
    IB_AUTHORITY_CHANGED,
    IB_AUTHORITY_REQUEST
} ib_authority_event;

typedef struct {
    int running;
    ib_authority_event pending;
    uint64_t prompt, sending;
} ib_reader_authority;

/* True means the caller owns the single background drain. */
static inline int ib_authority_schedule(ib_reader_authority *queue,
                                        ib_authority_event event, uint64_t epoch) {
    if (event == IB_AUTHORITY_REQUEST) {
        if (!epoch || queue->sending == epoch) return 0;
        queue->prompt = epoch;
    }
    if (event == IB_AUTHORITY_POLL && queue->running) return 0;
    if (event > queue->pending) queue->pending = event;
    if (queue->running) return 0;
    queue->running = 1;
    return 1;
}

/* A provider replacement may inherit a check, never a permission tap. */
static inline ib_authority_event ib_authority_next(ib_reader_authority *queue,
                                                   uint64_t epoch, uint64_t *prompt) {
    queue->sending = *prompt = queue->prompt == epoch ? epoch : 0;
    queue->prompt = 0;
    ib_authority_event pending = queue->pending;
    queue->running = pending != IB_AUTHORITY_IDLE;
    queue->pending = IB_AUTHORITY_IDLE;
    return pending;
}

#endif
