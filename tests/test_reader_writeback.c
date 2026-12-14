/* Real publisher with a blocked fsync. The navigation sender must return
 * before releasing that fsync, including when the next cursor is queued. */
#define _GNU_SOURCE
#include "ib_reader_writeback.h"
#include <assert.h>
#include <errno.h>
#include <fcntl.h>
#include <inttypes.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

static pthread_mutex_t gate = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t changed = PTHREAD_COND_INITIALIZER;
static int blocked = 1, inside, fail_next;
static unsigned notices, fsyncs;
static pthread_t sender;
static uint32_t ordered[16];
static int saved[16];
static int64_t times[16];

static int64_t micros(void) {
    struct timespec now;
    assert(clock_gettime(CLOCK_MONOTONIC, &now) == 0);
    return (int64_t)now.tv_sec * 1000000 + now.tv_nsec / 1000;
}

int __real_fsync(int);
int __wrap_fsync(int fd) {
    assert(!pthread_equal(pthread_self(), sender));
    pthread_mutex_lock(&gate);
    ++fsyncs;
    inside = 1;
    pthread_cond_broadcast(&changed);
    while (blocked) pthread_cond_wait(&changed, &gate);
    int fail = fail_next;
    fail_next = 0;
    pthread_mutex_unlock(&gate);
    if (fail) { errno = EIO; return -1; }
    return __real_fsync(fd);
}

static void notice(uint32_t navigation, uint64_t epoch, int durable, int64_t elapsed) {
    assert(epoch == 31 && notices < 16 && elapsed >= 0);
    ordered[notices] = navigation;
    saved[notices] = durable;
    times[notices++] = elapsed;
}

static void send_cursor(int root, unsigned navigation, int expected) {
    ib_reader_index item = {0};
    snprintf(item.source_id, sizeof(item.source_id), "source-%u", navigation);
    item.source_generation = navigation;
    snprintf(item.journal, sizeof(item.journal), "IBH1\n0\nsource-%u\t%u\n", navigation, navigation);
    char visit[] = "River song\tfixture.org\t  C     G7";
    assert(ib_reader_submit_cursor(root, &item, navigation, 31, notice,
        navigation == 2 || navigation == 10 ? visit : "") == expected);
    memset(visit, 'x', sizeof(visit));
    memset(&item, 0, sizeof(item));
}

int main(void) {
    alarm(15);
    sender = pthread_self();
    char directory[] = "/tmp/ib-writeback-XXXXXX";
    assert(mkdtemp(directory));
    int root = open(directory, O_RDONLY | O_CLOEXEC | O_DIRECTORY);
    assert(root >= 0);
    ib_reader_index seen;
    assert(!ib_reader_queued_cursor(&seen));
    int64_t started = micros();
    send_cursor(root, 1, 0);
    int64_t submitted = micros() - started;
    pthread_mutex_lock(&gate);
    while (!inside) pthread_cond_wait(&changed, &gate);
    pthread_mutex_unlock(&gate);
    for (unsigned i = 2; i <= 8; ++i) send_cursor(root, i, 0);
    send_cursor(root, 9, -1);
    assert(ib_reader_queued_cursor(&seen) && seen.source_generation == 8);
    assert(!strcmp(seen.source_id, "source-8"));
    assert(ib_reader_index_read(root, 0, &seen) == 1);
    usleep(50000);
    pthread_mutex_lock(&gate);
    blocked = 0;
    pthread_cond_broadcast(&changed);
    pthread_mutex_unlock(&gate);
    ib_reader_wait_for_cursors();
    assert(!ib_reader_queued_cursor(&seen) && notices == 8 && fsyncs == 32);
    ib_visit_page page;
    assert(!ib_visit_find(root, "river", 0, &page) && page.count == 1);
    assert(strstr(page.rows, "source-2\t2\tRiver song\tfixture.org\t  C     G7"));
    for (unsigned i = 0; i < 8; ++i) assert(ordered[i] == i + 1 && saved[i]);
    assert(ib_reader_index_read(root, 0, &seen) == 0 && seen.source_generation == 8);
    assert(ib_reader_index_read(root, 1, &seen) == 0 && seen.source_generation == 7);
    printf("sender_us\t%" PRId64 "\nheld_storage_us\t%" PRId64 "\n", submitted, times[0]);
    pthread_mutex_lock(&gate);
    fail_next = 1;
    pthread_mutex_unlock(&gate);
    send_cursor(root, 10, 0);
    ib_reader_wait_for_cursors();
    assert(notices == 9 && !saved[8] && ordered[8] == 10);
    assert(ib_reader_index_read(root, 0, &seen) == 0 && seen.source_generation == 8);
    send_cursor(root, 11, 0);
    ib_reader_wait_for_cursors();
    assert(notices == 10 && saved[9] && ordered[9] == 11);
    assert(ib_reader_index_read(root, 1, &seen) == 0 && seen.source_generation == 8);
    assert(ib_reader_index_read(root, 0, &seen) == 0 && seen.source_generation == 11);
    assert(!ib_visit_find(root, "", 0, &page) && page.count == 1);
    assert(!unlinkat(root, "reader-visits", 0));
    assert(!unlinkat(root, "last-source", 0) && !unlinkat(root, "last-source.previous", 0));
    assert(!close(root) && !rmdir(directory));
    puts("PASS ordered retained navigation, blocked sync, overflow, fault and recovery");
    return 0;
}
