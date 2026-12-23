#ifndef IB_READER_WRITEBACK_H
#define IB_READER_WRITEBACK_H

#include "ib_reader_index.h"

/* Private process cursor for the ordinary retained-source reader. Each
 * accepted entry has a distinct visible navigation, even on the same URL.
 * Returning zero from submit means queued, never proof of durability. */
typedef void (*ib_reader_written)(uint32_t navigation, uint64_t epoch,
                                  int durable, int64_t elapsed_us);
int ib_reader_submit_cursor(int root, const ib_reader_index *index,
                            uint32_t navigation, uint64_t epoch, ib_reader_written notice,
                            const char *new_visit);
/* 1 means a presented cursor is newer than the head on disk. */
int ib_reader_queued_cursor(ib_reader_index *out);
/* Acquisition worker only. No subsequent fresh publication may overtake
 * outstanding retained navigations. */
void ib_reader_wait_for_cursors(void);
#endif
