#define _POSIX_C_SOURCE 200809L
#include "../native/android/ib_arena_source_owner.h"

#include <assert.h>
#include <fcntl.h>
#include <pthread.h>
#include <stdio.h>
#include <sys/stat.h>
#include <unistd.h>

/* Schedule real transfers on either side of EOF without depending on timing. */
static enum { BEFORE_WRITE, AFTER_CLOSE, FINISHED } pause_at = BEFORE_WRITE;
static pthread_mutex_t mutex = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t changed = PTHREAD_COND_INITIALIZER;

static int writer_fd(int fd) {
    struct stat info;
    int flags = fcntl(fd, F_GETFL);
    return flags >= 0 && (flags & O_ACCMODE) == O_WRONLY &&
        fstat(fd, &info) == 0 && S_ISFIFO(info.st_mode);
}

ssize_t __real_write(int fd, const void *bytes, size_t size);
ssize_t __wrap_write(int fd, const void *bytes, size_t size) {
    if (writer_fd(fd)) {
        pthread_mutex_lock(&mutex);
        while (pause_at == BEFORE_WRITE) pthread_cond_wait(&changed, &mutex);
        pthread_mutex_unlock(&mutex);
    }
    return __real_write(fd, bytes, size);
}

int __real_close(int fd);
int __wrap_close(int fd) {
    int writer = writer_fd(fd);
    int result = __real_close(fd);
    if (writer) {
        pthread_mutex_lock(&mutex);
        while (pause_at == AFTER_CLOSE) pthread_cond_wait(&changed, &mutex);
        pthread_mutex_unlock(&mutex);
    }
    return result;
}

int main(int argc, char **argv) {
    assert(argc == 2);
    ib_arena_source_owner owner;
    assert(ib_arena_source_owner_init(&owner, argv[1]) == 0);
    ib_arena_source_owner_want(&owner, 1);
    ib_reader_source reader;
    ib_reader_source_init(&reader);
    ib_reader_source_want(&reader, 1);
    ib_reader_source_ticket tickets[3];
    int pipes[3];

    for (int i = 0; i < 2; ++i)
        assert(ib_arena_source_owner_open(&owner, "verified", 1, &tickets[i], &pipes[i]) == 0);
    assert(ib_arena_source_owner_open(&owner, "verified", 1, &tickets[2], &pipes[2]) != 0);
    assert(pipes[2] == -1);

    pthread_mutex_lock(&mutex);
    pause_at = AFTER_CLOSE;
    pthread_cond_broadcast(&changed);
    pthread_mutex_unlock(&mutex);
    for (int i = 0; i < 2; ++i) {
        assert(ib_reader_source_accept_fd(&reader, &tickets[i], pipes[i]) == IB_READER_PFD_ACCEPTED);
        close(pipes[i]);
    }
    int reopened = ib_arena_source_owner_open(&owner, "verified", 1, &tickets[2], &pipes[2]);
    pthread_mutex_lock(&mutex);
    pause_at = FINISHED;
    pthread_cond_broadcast(&changed);
    pthread_mutex_unlock(&mutex);
    assert(reopened == 0);
    assert(ib_reader_source_accept_fd(&reader, &tickets[2], pipes[2]) == IB_READER_PFD_ACCEPTED);
    close(pipes[2]);
    ib_reader_source_clear(&reader);
    puts("PASS: two active writers bound admissions and completed pipes immediately release their slots");
    return 0;
}
