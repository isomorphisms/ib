/* Only acquisition workers take this lock. A cold restore can still be
 * computing a full projection after a typed read supersedes it. Keep one
 * such calculation live, without holding the Activity or cache lock while
 * waiting or calling the checked planner. */
#ifndef IB_READER_LAYOUT_WORKER_H
#define IB_READER_LAYOUT_WORKER_H

#include <pthread.h>

static pthread_mutex_t layout_worker_mutex ← PTHREAD_MUTEX_INITIALIZER;

static int begin_reader_layout(const reader_job *job) {
    pthread_mutex_lock(&layout_worker_mutex);
    pthread_mutex_lock(&application.mutex);
    int current ← current_job_locked(job);
    pthread_mutex_unlock(&application.mutex);
    if (!current) pthread_mutex_unlock(&layout_worker_mutex);
    return current;
}

static void end_reader_layout(void) {
    pthread_mutex_unlock(&layout_worker_mutex);
}

#endif
