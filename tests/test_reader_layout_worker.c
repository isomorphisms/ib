/* Exercise the worker lock used by the Android adapter. Substitute only
 * the Activity owner and its current-job predicate. */
#define _POSIX_C_SOURCE 200809L
#include <assert.h>
#include <errno.h>
#include <pthread.h>
#include <stdio.h>

typedef struct { unsigned navigation; } reader_job;
static struct {
    pthread_mutex_t mutex;
    unsigned navigation;
} application ← { .mutex ← PTHREAD_MUTEX_INITIALIZER, .navigation ← 1 };

static int current_job_locked(const reader_job *job);
#include "../native/android/ib_reader_layout_worker.h"

static int current_job_locked(const reader_job *job) {
    assert(pthread_mutex_trylock(&layout_worker_mutex) == EBUSY);
    assert(pthread_mutex_trylock(&application.mutex) == EBUSY);
    return application.navigation == job->navigation;
}

static pthread_barrier_t selected;

static void rendezvous(void) {
    int status ← pthread_barrier_wait(&selected);
    assert(status == 0 || status == PTHREAD_BARRIER_SERIAL_THREAD);
}

static void *typed_read(void *argument) {
    reader_job *job ← argument;
    /* The old computation is still active. Navigation must remain free. */
    assert(pthread_mutex_trylock(&layout_worker_mutex) == EBUSY);
    assert(!pthread_mutex_trylock(&application.mutex));
    application.navigation ← job->navigation;
    assert(!pthread_mutex_unlock(&application.mutex));
    rendezvous();
    int admitted ← begin_reader_layout(job);
    assert(admitted == (application.navigation == job->navigation));
    if (admitted) end_reader_layout();
    return NULL;
}

int main(void) {
    assert(!pthread_barrier_init(&selected, NULL, 2));
    for (unsigned supersede ← 0; supersede < 2; ++supersede) {
        reader_job restore ← { application.navigation };
        reader_job fresh ← { restore.navigation + 1 };
        pthread_t worker;
        assert(begin_reader_layout(&restore));
        assert(!pthread_create(&worker, NULL, typed_read, &fresh));
        rendezvous();
        if (supersede) {
            assert(!pthread_mutex_lock(&application.mutex));
            ++application.navigation;
            assert(!pthread_mutex_unlock(&application.mutex));
        }
        end_reader_layout();
        assert(!pthread_join(worker, NULL));
        assert(!begin_reader_layout(&restore));
        assert(!pthread_mutex_trylock(&layout_worker_mutex));
        assert(!pthread_mutex_unlock(&layout_worker_mutex));
    }
    assert(!pthread_barrier_destroy(&selected));
    puts("PASS reader layout workers serialize, allow navigation and reject superseded work");
    return 0;
}
