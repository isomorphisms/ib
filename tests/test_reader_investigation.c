/* Exercise the real driver and Idriç decisions with a gated host transport.
 * The HTTP fixture and authority changes are synthetic. There is no Android
 * framework, Binder service or Shizuku process in this test. */
#define _GNU_SOURCE
/* The waiting-update test builds this fixture twice. Use the headers
 * belonging to the native implementation being compiled on each side. */
#include "ib_reader_investigation.h"
#include "ib_shizuku_arena_ingress.h"
#include "ib_shizuku_arena_publish.h"
#include "ib_arena_source_owner.h"
#include "appendfat_arena.h"

#include <assert.h>
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

static const char *policy, *path;
static char arena_path[4096];
static int root;
static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_mutex_t service = PTHREAD_MUTEX_INITIALIZER;
static pthread_barrier_t queued;
static pthread_barrier_t gate;
static ib_ingress_arena publisher;
static unsigned serial;
static uint64_t expected_bytes;
static ib_reader_index history;

typedef struct {
    ib_reader_checkpoint work;
    ib_shizuku_arena_ingress *live;
    int allowed, hold, losses, requests, outcome;
    enum { NORMAL, DIE_BEFORE_RESPONSE, DIE_AFTER_COMMIT } interruption;
} flight;

/* Exec the same checked decisions exported by the reader. A failed child,
 * malformed number or extra output must fail the test, never select a default. */
static int invoke(const char *args[]) {
    int pipefd[2];
    assert(pipe2(pipefd, O_CLOEXEC) == 0);
    pid_t pid = fork();
    assert(pid >= 0);
    if (!pid) {
        if (dup2(pipefd[1], STDOUT_FILENO) < 0) _exit(126);
        execv(policy, (char *const *)args);
        _exit(127);
    }
    assert(close(pipefd[1]) == 0);
    char line[16];
    size_t size = 0;
    for (;;) {
        assert(size < sizeof(line) - 1);
        ssize_t n = read(pipefd[0], line + size, sizeof(line) - size - 1);
        if (n < 0 && errno == EINTR) continue;
        assert(n >= 0);
        if (!n) break;
        size += (size_t)n;
    }
    assert(close(pipefd[0]) == 0);
    int status;
    assert(waitpid(pid, &status, 0) == pid && WIFEXITED(status) && WEXITSTATUS(status) == 0);
    line[size] = 0;
    char *end;
    long number = strtol(line, &end, 10);
    assert(end != line && *end == '\n' && end + 1 == line + size && number >= -1 && number <= INT32_MAX);
    return (int)number;
}

static int next(void *unused, const ib_reader_checkpoint *work, int allowed) {
    (void)unused;
    char attempts[16];
    snprintf(attempts, sizeof(attempts), "%u", work->attempts);
    return invoke((const char *[]){policy, "next", work->task, work->result,
        work->url, attempts, allowed ? "1" : "0", NULL});
}

static int accept_receipt(void *unused, const ib_reader_checkpoint *expected,
                          const ib_reader_checkpoint *observed) {
    (void)unused;
    char attempts[16];
    snprintf(attempts, sizeof(attempts), "%u", observed->attempts);
    return invoke((const char *[]){policy, "accept", expected->task, expected->result,
        expected->attempt, observed->task, observed->result, observed->attempt, attempts, NULL});
}

static int mint(char *out) {
    assert(snprintf(out, 49, "%048x", ++serial) == 48);
    return 0;
}

static int authorized(void *context) { return ((flight *)context)->allowed; }

static void rendezvous(void) {
    int result = pthread_barrier_wait(&gate);
    assert(result == 0 || result == PTHREAD_BARRIER_SERIAL_THREAD);
}

static void service_busy(void) {
    int result = pthread_barrier_wait(&queued);
    assert(result == 0 || result == PTHREAD_BARRIER_SERIAL_THREAD);
}

static ib_reader_checkpoint checkpoint(void) {
    ib_reader_checkpoint work;
    assert(ib_reader_checkpoint_read(root, &work) == 0);
    return work;
}

static size_t original(char body[128], const ib_reader_checkpoint *work) {
    int n = snprintf(body, 128, "<h1>Document %u</h1>\n<pre>caf\303\251  42\n</pre>\n", work->generation);
    assert(n > 0 && n < 128);
    return (size_t)n;
}

static int publish_locked(void *owner, const char *id, uint64_t generation, const char *url,
                          const unsigned char *frame, size_t length, const char digest[65]) {
    /* No other test thread is using the reader lock at this point. */
    assert(pthread_mutex_trylock(&lock) == EBUSY);
    return ib_ingress_arena_publish_frame(owner, id, generation, url, frame, length, digest);
}

static void dispatch(void *context, const ib_reader_checkpoint *work) {
    flight *f = context;
    ++f->requests;
    assert(f->requests <= 2 && f->allowed && !strcmp(work->phase, "running"));
    ib_reader_checkpoint saved = checkpoint();
    assert(ib_reader_matches(&saved, work));
    ib_shizuku_arena_ingress session;
    assert(ib_ingress_init(&session, publish_locked, &publisher) == 0);
    session.publication_lock = &lock;
    assert(ib_ingress_arm(&session, work->result, work->generation, work->url, 2000) == 0);
    assert(ib_ingress_claim_worker(&service, &session.cancelled, service_busy) == 0);
    int fd = -1;
    assert(ib_ingress_begin(&session, 2000, work->result, work->generation, &fd) == 0);
    if (f->interruption == DIE_BEFORE_RESPONSE) raise(SIGKILL);
    if (f->hold && f->requests == 1) {
        f->live = &session;
        rendezvous(); /* Ingress is armed, no response bytes yet. */
        rendezvous(); /* Release only after the caller's intervention. */
        f->live = NULL;
    }
    char body[128], metadata[4096], frame[4608];
    size_t size = original(body, work);
    int m = snprintf(metadata, sizeof(metadata),
        "http_status\t200\ncontent_type\ttext/html; charset=utf-8\ncontent_encoding\tidentity\n"
        "declared_length\t%zu\nreceived_length\t%zu\nutf8\tvalid\n"
        "resolved_url\t%s\nredirect_count\t0\n", size, size, work->url);
    assert(m > 0 && (size_t)m < sizeof(metadata));
    int n = snprintf(frame, sizeof(frame), "IBICU01 %08d %08zu\n%s%s", m, size, metadata, body);
    assert(n == (int)(26U + m + size) && (size_t)n < sizeof(frame));
    int revoked = atomic_load(&session.cancelled);
    ssize_t sent = write(fd, frame, (size_t)n);
    assert(sent == n || (revoked && sent == -1 && errno == EPIPE));
    assert(close(fd) == 0);
    int lost = f->requests <= f->losses;
    int result = ib_ingress_finish(&session, 2000, work->result, work->generation, lost ? 9 : 0);
    assert((result == 0) == (!lost && !revoked));
    if (f->interruption == DIE_AFTER_COMMIT) raise(SIGKILL);
    ib_ingress_revoke(&session);
    assert(ib_ingress_finish(&session, 2000, work->result, work->generation, 0) != 0);
    ib_ingress_dispose(&session);
    assert(pthread_mutex_unlock(&service) == 0);
}

static void *run(void *context) {
    flight *f = context;
    ib_reader_driver driver = { root, &lock, f, authorized, next, accept_receipt, mint, dispatch };
    f->outcome = ib_reader_run(&driver, &f->work);
    return NULL;
}

static flight fixture_request(unsigned generation) {
    flight f = {.allowed = 1};
    mint(f.work.task);
    mint(f.work.result);
    strcpy(f.work.phase, "planned");
    strcpy(f.work.attempt, "-");
    f.work.generation = generation;
    snprintf(f.work.url, sizeof(f.work.url), "https://example.com/doc/%u", generation);
    return f;
}

static flight plan(unsigned generation) {
    flight f = fixture_request(generation);
    pthread_mutex_lock(&lock);
    assert(ib_reader_plan(root, &f.work) == 0);
    pthread_mutex_unlock(&lock);
    return f;
}

static void check_size(void) {
    appendfat_arena arena;
    assert(appendfat_arena_open(&arena, arena_path, 0) == 0);
    assert(appendfat_arena_committed(&arena) == expected_bytes);
    appendfat_arena_close(&arena);
}

static void readback(const ib_reader_checkpoint *work) {
    /* A different consumer generation must read the exact original bytes. */
    uint32_t navigation = work->generation + 1000;
    ib_arena_source_owner owner;
    ib_reader_source_ticket ticket;
    ib_arena_source_observations observations;
    ib_reader_source source;
    int fd = -1;
    assert(ib_arena_source_owner_init(&owner, path) == 0);
    ib_arena_source_owner_want(&owner, navigation);
    assert(ib_arena_source_owner_open_decode_input(&owner, work->result, work->generation,
        navigation, &ticket, &observations, &fd) == 0);
    assert(!strcmp(observations.requested_url, work->url) && observations.navigation_admitted);
    assert(observations.source_generation == work->generation && ticket.navigation_generation == navigation);
    ib_reader_source_init(&source);
    ib_reader_source_want(&source, navigation);
    assert(ib_reader_source_accept_fd(&source, &ticket, fd) == IB_READER_PFD_ACCEPTED);
    assert(close(fd) == 0);
    char body[128], sha[65];
    size_t length = original(body, work);
    ib_reader_sha256_hex((unsigned char *)body, length, sha);
    assert(!strcmp(sha, ticket.sha256_hex) && source.byte_count == length);
    assert(!memcmp(source.bytes, body, length));
    ib_reader_source_clear(&source);
}

static ib_reader_checkpoint last_good;
static void offline(void) {
    ib_reader_index observed;
    assert(ib_reader_index_read(root, 0, &observed) == 0 && !observed.previous);
    assert(!strcmp(observed.source_id, last_good.result) &&
           observed.source_generation == last_good.generation &&
           !strcmp(observed.journal, history.journal));
    readback(&last_good);
    check_size();
}

/* Build the expected fixture history independently of the stored cursor.
 * On update the new process can reconstruct this expectation without
 * creating, publishing or repairing any of the old files. */
static void expect_visit(const ib_reader_checkpoint *work) {
    static unsigned cursor;
    static char rows[4096];
    size_t previous = strlen(rows);
    int n = snprintf(rows + previous, sizeof(rows) - previous, "%s\t%u\n", work->result, work->generation);
    assert(n > 0 && previous + (size_t)n < sizeof(rows));
    snprintf(history.journal, sizeof(history.journal), "IBH1\n%u\n%s", cursor++, rows);
    strcpy(history.source_id, work->result);
    history.source_generation = work->generation;
}

static void acknowledge(flight *f, unsigned requests, unsigned attempts) {
    assert(f->outcome == IB_WORK_READY && f->requests == (int)requests);
    ib_reader_checkpoint work = checkpoint();
    assert(ib_reader_matches(&f->work, &work) && !strcmp(work.phase, "committed"));
    assert(work.attempts == attempts);
    char body[128];
    expected_bytes += original(body, &work);
    check_size();
    readback(&work);
    /* Recovery before acknowledgement must never dispatch the GET again. */
    f->allowed = 0;
    run(f);
    assert(f->outcome == IB_WORK_READY && f->requests == (int)requests);
    check_size();
    /* The history fixture is opaque to this adapter. Android separately
     * exercises the checked layout and journal producer. */
    expect_visit(&work);
    assert(ib_reader_index_publish(root, &history) == 0);
    assert(ib_reader_set_phase(root, &work, "presented") == 0);
    last_good = work;
    run(f);
    assert(f->outcome == IB_WORK_STALE && f->requests == (int)requests);
    offline();
}

static pthread_t hold(flight *f) {
    pthread_t thread;
    f->hold = 1;
    assert(pthread_create(&thread, NULL, run, f) == 0);
    rendezvous();
    assert(f->live && f->requests == 1);
    return thread;
}

static void release(pthread_t thread) {
    rendezvous();
    assert(pthread_join(thread, NULL) == 0);
}

static void replace_caller(void) {
    flight f = plan(2);
    pthread_t thread = hold(&f);
    ib_reader_checkpoint obtained = checkpoint();
    assert(ib_reader_matches(&obtained, &f.work) && obtained.attempts == 1);
    offline();
    assert(ib_reader_may_present(10, 10, 2, 2));
    assert(!ib_reader_may_present(10, 11, 2, 2));
    release(thread);
    assert(!ib_reader_may_present(10, 11, 2, 2));
    assert(!ib_reader_may_present(11, 11, 2, 3));
    assert(ib_reader_may_present(11, 11, 2, 2));
    assert(accept_receipt(NULL, &obtained, &f.work) == 1);
    ib_reader_checkpoint wrong = obtained;
    mint(wrong.task);
    assert(accept_receipt(NULL, &wrong, &f.work) == 0);
    wrong = obtained;
    mint(wrong.result);
    assert(accept_receipt(NULL, &wrong, &f.work) == 0);
    acknowledge(&f, 1, 1);
    puts("PASS delayed response keeps task and attempt, rejects stale presentation, commits once");
}

static void cancel_and_retry(void) {
    flight old = plan(3);
    pthread_t thread = hold(&old);
    pthread_mutex_lock(&lock);
    ib_reader_checkpoint cancelled = checkpoint();
    assert(ib_reader_set_phase(root, &cancelled, "cancelled") == 0);
    ib_ingress_revoke(old.live);
    pthread_mutex_unlock(&lock);
    flight retry = plan(4); /* still held, before the old call returns */
    offline();
    pthread_t replacement;
    assert(pthread_create(&replacement, NULL, run, &retry) == 0);
    service_busy(); /* New attempt is durable, the cancelled RPC still owns the slot. */
    ib_reader_checkpoint admitted = checkpoint();
    assert(!strcmp(admitted.task, retry.work.task) && admitted.attempts == 1);
    release(thread);
    assert(pthread_join(replacement, NULL) == 0);
    assert(old.outcome == IB_WORK_STALE && old.requests == 1);
    assert(ib_reader_set_phase(root, &old.work, "committed") == -1);
    assert(!ib_reader_may_present(11, 11, 3, 4));
    assert(accept_receipt(NULL, &retry.work, &old.work) == 0);
    acknowledge(&retry, 1, 1);
    puts("PASS cancel while held, immediate replacement request, late response cannot publish");
}

static void revoke_and_restore(void) {
    flight f = plan(5);
    pthread_t thread = hold(&f);
    ib_reader_checkpoint first = checkpoint();
    pthread_mutex_lock(&lock);
    f.allowed = 0;
    ib_ingress_revoke(f.live);
    pthread_mutex_unlock(&lock);
    release(thread);
    assert(f.outcome == IB_WORK_WAIT && !strcmp(f.work.phase, "waiting"));
    assert(f.requests == 1 && f.work.attempts == 1 && !strcmp(f.work.attempt, first.attempt));
    offline();
    f.work = checkpoint();
    run(&f);
    assert(f.outcome == IB_WORK_WAIT && f.requests == 1 && f.work.attempts == 1);
    f.allowed = 1;
    run(&f);
    assert(!strcmp(f.work.task, first.task) && !strcmp(f.work.result, first.result));
    assert(strcmp(f.work.attempt, first.attempt) && accept_receipt(NULL, &f.work, &first) == 0);
    assert(ib_reader_set_phase(root, &first, "committed") == -1);
    acknowledge(&f, 2, 2);
    puts("PASS revoked ingress cannot publish, no offline redispatch, restored authority mints one retry");
}

/* Replay what happens below the UI if a request is admitted just before
 * losing the provider, or if a previous build saved it while offline.
 * Waiting is neither an HTTP failure nor a license to replace the task. */
static void unavailable_before_first_get(void) {
    flight pending = plan(10);
    ib_reader_checkpoint retry = pending.work;
    pending.allowed = 0;
    run(&pending);
    assert(pending.outcome == IB_WORK_WAIT && pending.requests == 0);
    ib_reader_checkpoint saved = checkpoint();
    assert(!strcmp(saved.phase, "waiting") && !saved.attempts && !strcmp(saved.attempt, "-"));
    mint(retry.task);
    mint(retry.result);
    assert(ib_reader_plan(root, &retry) != 0);
    ib_reader_checkpoint current = checkpoint();
    assert(ib_reader_matches(&saved, &current));
    offline();
    pending.allowed = 1;
    run(&pending);
    assert(!strcmp(pending.work.task, saved.task) && !strcmp(pending.work.result, saved.result));
    acknowledge(&pending, 1, 1);
    puts("PASS unavailable before first GET: zero requests, second plan blocked, one GET on recovery");
}

/* Drive the compiled Sources handler with host view bindings. Its navigate
 * call, if any, receives the real planner's reply before it updates the UI.
 * No Android scheduler, Binder service or HTTP connection is involved. */
enum submission { HELD, ACCEPTED, BUSY };
static enum submission tap_read(const char *address, int capability, flight *f) {
    int input[2], output[2];
    assert(!pipe2(input, O_CLOEXEC) && !pipe2(output, O_CLOEXEC));
    pid_t child ← fork();
    assert(child >= 0);
    if (!child) {
        if (dup2(input[0], STDIN_FILENO) < 0 || dup2(output[1], STDOUT_FILENO) < 0) _exit(126);
        execl(policy, policy, "read", (char *)NULL);
        _exit(127);
    }
    assert(!close(input[0]) && !close(output[1]));
    FILE *events ← fdopen(output[0], "r");
    assert(events && dprintf(input[1], "%s\n", address) > 0);
    enum submission result ← HELD;
    char line[2304];
    assert(fgets(line, sizeof(line), events) && !strcmp(line, "read 2130903041\n"));
    while (fgets(line, sizeof(line), events)) {
        assert(strchr(line, '\n'));
        fputs(line, stdout);
        if (!strcmp(line, "capability\n")) {
            assert(result == HELD && dprintf(input[1], "%d\n", capability) > 0);
        } else if (!strncmp(line, "navigate ", 9)) {
            line[strcspn(line, "\n")] ← 0;
            assert(result == HELD && !strcmp(line + 9, address));
            ib_reader_checkpoint *work ← &f->work;
            mint(work->task);
            mint(work->result);
            strcpy(work->phase, "planned");
            strcpy(work->attempt, "-");
            assert(strlen(address) < sizeof(work->url));
            strcpy(work->url, address);
            work->generation ← serial;
            int answer ← ib_reader_plan(root, work);
            result ← answer ? BUSY : ACCEPTED;
            assert(dprintf(input[1], "%d\n", answer) > 0);
        } else {
            assert(!strncmp(line, "text 2130903045 ", 16) ||
                   !strcmp(line, "visibility 2130903042 8\n") || !strcmp(line, "history 0\n"));
            if (result != ACCEPTED) assert(!strncmp(line, "text ", 5));
        }
    }
    int status;
    assert(feof(events) && !fclose(events) && !close(input[1]));
    assert(waitpid(child, &status, 0) == child && WIFEXITED(status) && !WEXITSTATUS(status));
    return result;
}

static void save_waiting(const char *address) {
    serial ← 1000;
    flight pending ← {0}, retry ← {0};
    puts("before");
    assert(tap_read(address, 0, &pending) == ACCEPTED);
    run(&pending);
    assert(pending.outcome == IB_WORK_WAIT && pending.requests == 0);
    ib_reader_checkpoint saved ← checkpoint();
    assert(!strcmp(saved.phase, "waiting") && !saved.attempts && !strcmp(saved.attempt, "-"));
    assert(ib_reader_matches(&pending.work, &saved));
    assert(tap_read(address, 0, &retry) == BUSY);
    ib_reader_checkpoint current ← checkpoint();
    assert(ib_reader_matches(&saved, &current));
    offline();
    printf("saved\t%s\t%s\t%u\t%s\n", saved.task, saved.result, saved.generation, saved.url);
}

static void reopen_waiting(const char *address) {
    /* This process did not run the original plan or its first GET. */
    last_good ← fixture_request(1).work;
    char body[128];
    expected_bytes ← original(body, &last_good);
    expect_visit(&last_good);
    offline();
    serial ← 2000;
    ib_reader_checkpoint saved ← checkpoint();
    assert(!strcmp(saved.phase, "waiting") && !saved.attempts && !strcmp(saved.attempt, "-"));
    assert(!strcmp(saved.url, address));
    printf("reopened\t%s\t%s\t%u\t%s\n", saved.task, saved.result, saved.generation, saved.url);
    puts("after");
    flight draft ← {0}, busy ← {0}, recovered ← {.work = saved};
    assert(tap_read(address, 0, &draft) == HELD);
    /* A different address must not replace a real unfinished task, even
     * when the display reports permission before recovery runs. */
    assert(tap_read("https://example.org/different", 3, &busy) == BUSY);
    run(&recovered);
    assert(recovered.outcome == IB_WORK_WAIT && !recovered.requests);
    ib_reader_checkpoint current ← checkpoint();
    assert(ib_reader_matches(&saved, &current));
    offline();
    recovered.allowed ← 1;
    run(&recovered);
    assert(!strcmp(recovered.work.task, saved.task) && !strcmp(recovered.work.result, saved.result));
    assert(!strcmp(recovered.work.url, saved.url) && recovered.work.generation == saved.generation);
    acknowledge(&recovered, 1, 1);
    puts("fresh");
    flight first ← {0}, second ← {0}, approved ← {.allowed = 1};
    assert(tap_read(address, 0, &first) == HELD && tap_read(address, 0, &second) == HELD);
    current ← checkpoint();
    assert(ib_reader_matches(&current, &last_good));
    offline();
    assert(tap_read(address, 3, &approved) == ACCEPTED);
    run(&approved);
    acknowledge(&approved, 1, 1);
    puts("PASS old request blocked before dispatch, recovered once after reopen, fresh retry dispatched once");
}

static void host_death(unsigned generation, int after_commit) {
    flight f = plan(generation);
    pid_t pid = fork();
    assert(pid >= 0);
    if (!pid) {
        serial = 1000U + generation;
        f.interruption = after_commit ? DIE_AFTER_COMMIT : DIE_BEFORE_RESPONSE;
        run(&f);
        _exit(1);
    }
    int status;
    assert(waitpid(pid, &status, 0) == pid && WIFSIGNALED(status) && WTERMSIG(status) == SIGKILL);
    assert(close(root) == 0);
    root = open(path, O_RDONLY | O_DIRECTORY | O_CLOEXEC | O_NOFOLLOW);
    assert(root >= 0);
    ib_reader_checkpoint recovered = checkpoint();
    assert(!strcmp(recovered.phase, "running") && recovered.attempts == 1);
    assert(!strcmp(f.work.task, recovered.task) && !strcmp(f.work.result, recovered.result));
    flight resumed = {.work = recovered, .allowed = 0};
    run(&resumed);
    if (after_commit) {
        assert(!strcmp(resumed.work.attempt, recovered.attempt));
        acknowledge(&resumed, 0, 1);
        puts("PASS killed host after receipt before reply reopens original result without redispatch");
    } else {
        assert(resumed.outcome == IB_WORK_WAIT && !resumed.requests && resumed.work.attempts == 1);
        offline();
        resumed.allowed = 1;
        run(&resumed);
        assert(strcmp(resumed.work.attempt, recovered.attempt));
        acknowledge(&resumed, 1, 2);
        puts("PASS killed host before response retains last source, waits offline and resumes same task");
    }
}

int main(int argc, char **argv) {
    assert((argc == 2 || argc == 3 || argc == 5) && argv[1][0] == '/' && access(argv[1], X_OK) == 0);
    policy = argv[1];
    setvbuf(stdout, NULL, _IONBF, 0);
    alarm(90); /* Deadlock guard only. The barrier orders all interventions. */
    assert(signal(SIGPIPE, SIG_IGN) != SIG_ERR);
    char temporary[] = "/tmp/ib-investigation.XXXXXX";
    int reopening = argc == 5 && !strcmp(argv[3], "reopen");
    assert(argc != 5 || reopening || !strcmp(argv[3], "save"));
    if (argc >= 3) {
        path = argv[2];
        assert(path[0] == '/' && (reopening || mkdir(path, 0700) == 0));
    } else {
        path = mkdtemp(temporary);
        assert(path);
    }
    root = open(path, O_RDONLY | O_DIRECTORY | O_CLOEXEC | O_NOFOLLOW);
    assert(root >= 0);
    int n = snprintf(arena_path, sizeof(arena_path), "%s/responses.arena", path);
    assert(n > 0 && (size_t)n < sizeof(arena_path));
    if (!reopening) {
        assert(mkdirat(root, "locks", 0700) == 0 && mkdirat(root, "receipts", 0700) == 0);
        assert(appendfat_arena_create(arena_path, 4194304U) == 0);
    }
    assert(ib_ingress_arena_init(&publisher, path) == 0);
    assert(pthread_barrier_init(&gate, NULL, 2) == 0);
    assert(pthread_barrier_init(&queued, NULL, 2) == 0);
    if (!reopening) {
        flight first = plan(1);
        run(&first);
        acknowledge(&first, 1, 1);
    }
    if (argc == 5) {
        if (reopening) reopen_waiting(argv[4]);
        else save_waiting(argv[4]);
        assert(!pthread_barrier_destroy(&queued) && !pthread_barrier_destroy(&gate) && !close(root));
        return 0;
    }
    replace_caller();
    cancel_and_retry();
    revoke_and_restore();
    host_death(6, 0);
    host_death(7, 1);
    flight lost = plan(8);
    lost.losses = 1;
    run(&lost);
    acknowledge(&lost, 2, 2);
    flight exhausted = plan(9);
    exhausted.losses = 2;
    run(&exhausted);
    assert(exhausted.outcome == IB_WORK_MANUAL && exhausted.requests == 2);
    exhausted.work = checkpoint();
    assert(!strcmp(exhausted.work.phase, "manual") && exhausted.work.attempts == 2);
    run(&exhausted);
    assert(exhausted.outcome == IB_WORK_MANUAL && exhausted.requests == 2);
    offline();
    unavailable_before_first_get();
    puts("PASS worker loss permits one bounded retry, exhausted task remains manual across reopen");
    assert(pthread_barrier_destroy(&queued) == 0);
    assert(pthread_barrier_destroy(&gate) == 0 && close(root) == 0);
    puts("PASS host investigation driver, Idric worker policy, canonical Arena v2, PFD bytes and history");
    puts("NOT_RUN Android Activity, Shizuku, Binder, network ICU and physical devices");
    return 0;
}
