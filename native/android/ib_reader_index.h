#ifndef IB_READER_INDEX_H
#define IB_READER_INDEX_H
#include <stdint.h>

#define IB_READER_JOURNAL_CAP 12288U
typedef struct {
    char source_id[65];
    uint32_t source_generation;
    char journal[IB_READER_JOURNAL_CAP + 1U];
    int previous;
} ib_reader_index;

/* Ordinary-file metadata only. Idriç owns the journal's navigation semantics;
 * canonical Arena receipts and independent byte readback grant admission. */
/* Return 0 for a verified head, 1 if both heads are absent, -1 on refusal. */
int ib_reader_index_read(int root_fd, unsigned first, ib_reader_index *out);
/* A reported sync failure can leave a valid but durability-uncertain head.
 * Previous committed sources are never removed by this adapter. */
int ib_reader_index_publish(int root_fd, const ib_reader_index *index);

/* One private IBWORK1 record, independent of the last readable source.
 * The reader host serializes updates. Longview owns allowed transitions.
 * Absent returns 1, corrupt or unsafe returns -1 and cannot be overwritten.
 * A failed write after rename requires readback, just like the index. */
typedef struct {
    char task[49], result[49], attempt[49], url[2049];
    uint32_t generation, attempts;
    char phase[16];
} ib_reader_checkpoint;
int ib_reader_checkpoint_read(int root_fd, ib_reader_checkpoint *out);
int ib_reader_checkpoint_write(int root_fd, const ib_reader_checkpoint *value);
#endif
