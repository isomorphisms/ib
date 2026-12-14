#define _GNU_SOURCE
#include "ib_reader_writeback.h"
#include <fcntl.h>
#include <pthread.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

/* A single writer preserves order, including Back followed immediately by
 * Forward. Bound in-flight metadata even when storage stalls indefinitely.
 * No frame, browser session, source body or JNI object enters this queue. */
#define CURSOR_SLOTS 8U
typedef struct {
    ib_reader_index index;
    uint32_t navigation;
    uint64_t epoch;
    int directory;
    ib_reader_written notice;
    char visit[IB_VISIT_FIELDS + 1U];
} cursor;

static struct {
    pthread_mutex_t lock;
    pthread_cond_t drained;
    unsigned head, count;
    cursor items[CURSOR_SLOTS];
} writes = { .lock = PTHREAD_MUTEX_INITIALIZER, .drained = PTHREAD_COND_INITIALIZER };

static int64_t micros(void) {
    struct timespec now;
    return !clock_gettime(CLOCK_MONOTONIC, &now) ?
        (int64_t)now.tv_sec * 1000000 + now.tv_nsec / 1000 : -1;
}

static void *write_cursors(void *unused) {
    (void)unused;
    for (;;) {
        pthread_mutex_lock(&writes.lock);
        /* This slot remains owned and visible through rename + fsync. */
        const cursor *entry = &writes.items[writes.head];
        pthread_mutex_unlock(&writes.lock);
        int64_t started = micros();
        int durable = ib_reader_index_publish(entry->directory, &entry->index) == 0;
        if (durable && entry->visit[0])
            durable = ib_visit_append(entry->directory, &entry->index, entry->visit) == 0;
        int64_t finished = micros();
        close(entry->directory);
        if (entry->notice) entry->notice(entry->navigation, entry->epoch,
            durable, started < 0 || finished < started ? -1 : finished - started);
        pthread_mutex_lock(&writes.lock);
        writes.head = (writes.head + 1) % CURSOR_SLOTS;
        int idle = --writes.count == 0;
        if (idle) pthread_cond_broadcast(&writes.drained);
        pthread_mutex_unlock(&writes.lock);
        if (idle) return NULL;
    }
}

int ib_reader_submit_cursor(int root, const ib_reader_index *index,
                            uint32_t navigation, uint64_t epoch, ib_reader_written notice,
                            const char *new_visit) {
    if (root < 0 || !index || !navigation || !epoch || !new_visit ||
        strnlen(new_visit, IB_VISIT_FIELDS + 1U) > IB_VISIT_FIELDS) return -1;
    int directory = fcntl(root, F_DUPFD_CLOEXEC, 0);
    if (directory < 0) return -1;
    pthread_mutex_lock(&writes.lock);
    int ok = writes.count < CURSOR_SLOTS;
    if (ok && !writes.count) {
        pthread_attr_t settings;
        pthread_t writer;
        ok = pthread_attr_init(&settings) == 0;
        if (ok) {
            ok = !pthread_attr_setdetachstate(&settings, PTHREAD_CREATE_DETACHED) &&
                 !pthread_create(&writer, &settings, write_cursors, NULL);
            pthread_attr_destroy(&settings);
        }
    }
    if (ok) {
        unsigned slot = (writes.head + writes.count) % CURSOR_SLOTS;
        writes.items[slot] = (cursor){ *index, navigation, epoch, directory, notice, {0} };
        strcpy(writes.items[slot].visit, new_visit);
        ++writes.count;
    }
    pthread_mutex_unlock(&writes.lock);
    if (!ok) close(directory);
    return ok ? 0 : -1;
}

int ib_reader_queued_cursor(ib_reader_index *out) {
    pthread_mutex_lock(&writes.lock);
    int queued = writes.count != 0;
    if (queued) *out = writes.items[(writes.head + writes.count - 1) % CURSOR_SLOTS].index;
    pthread_mutex_unlock(&writes.lock);
    return queued;
}

void ib_reader_wait_for_cursors(void) {
    pthread_mutex_lock(&writes.lock);
    while (writes.count) pthread_cond_wait(&writes.drained, &writes.lock);
    pthread_mutex_unlock(&writes.lock);
}
