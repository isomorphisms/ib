#ifndef IB_READER_INVESTIGATION_H
#define IB_READER_INVESTIGATION_H

#include "ib_reader_index.h"
#include <pthread.h>

/* The app process is the only writer. The lock also orders revocation
 * against the final ingress publication. Never hold it across Binder RPC. */
typedef struct {
    int root;
    pthread_mutex_t *lock;
    void *context;
    int (*authorized)(void *);
    int (*next)(void *, const ib_reader_checkpoint *, int);
    int (*accept)(void *, const ib_reader_checkpoint *, const ib_reader_checkpoint *);
    int (*mint)(char *);
    void (*dispatch)(void *, const ib_reader_checkpoint *);
} ib_reader_driver;

enum { IB_WORK_ERROR = -1, IB_WORK_READY = 0, IB_WORK_WAIT = 1,
       IB_WORK_MANUAL = 2, IB_WORK_STALE = 3 };

/* Caller holds the reader lock for these file operations. */
int ib_reader_pending(const ib_reader_checkpoint *work);
int ib_reader_may_present(uint64_t original_epoch, uint64_t attached_epoch,
                          uint32_t original_navigation, uint32_t selected_navigation);
int ib_reader_matches(const ib_reader_checkpoint *a, const ib_reader_checkpoint *b);
int ib_reader_set_phase(int root, ib_reader_checkpoint *work, const char *phase);
int ib_reader_plan(int root, const ib_reader_checkpoint *work);

/* Called on the acquisition thread with no lock held. */
int ib_reader_run(const ib_reader_driver *driver, ib_reader_checkpoint *work);
#endif
