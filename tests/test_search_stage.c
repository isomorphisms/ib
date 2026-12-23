#define _GNU_SOURCE
#define _FILE_OFFSET_BITS 64
#include "../native/android/ib_search_stage.h"
#include "../native/android/ib_arena_capacity.h"
#include "../native/android/ib_google_discovery.h"
#include <assert.h>
#include <dirent.h>
#include <fcntl.h>
#include <inttypes.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/wait.h>

static const char url[] = "https://example.org/music";
static const unsigned char dom_bytes[] = "<a href='/music'><h3>Music</h3></a>";
static char arena_path[4096];
static int quota, crash;

/* Faults affect only this test executable. No real volume is filled. */
int __real_fstatvfs64(int, struct statvfs64 *);
int __wrap_fstatvfs64(int fd, struct statvfs64 *space) {
    int result = __real_fstatvfs64(fd, space);
    if (!result && quota) space->f_bavail = 0;
    return result;
}
static void stop_at(int point) {
    if (crash == point) kill(getpid(), SIGKILL);
}
ssize_t __real_pwrite64(int, const void *, size_t, off64_t);
ssize_t __wrap_pwrite64(int fd, const void *data, size_t count, off64_t offset) {
    if (crash == 1 && count > 8192) {
        assert(__real_pwrite64(fd, data, 8192, offset) == 8192);
        stop_at(1);
    }
    return __real_pwrite64(fd, data, count, offset);
}
int __real_appendfat_arena_append(appendfat_arena *, const void *, size_t);
int __wrap_appendfat_arena_append(appendfat_arena *arena, const void *body, size_t count) {
    stop_at(2);
    int result = __real_appendfat_arena_append(arena, body, count);
    if (!result) stop_at(3);
    return result;
}
int __real_appendfat_arena_commit(appendfat_arena *);
int __wrap_appendfat_arena_commit(appendfat_arena *arena) {
    int result = __real_appendfat_arena_commit(arena);
    if (!result) stop_at(4);
    return result;
}

static int publish(ib_ingress_arena *writes, ib_search_stage *stage, const char *id, size_t count) {
    char metadata[512];
    int size = snprintf(metadata, sizeof(metadata),
        "http_status\t200\ncontent_type\ttext/html; charset=utf-8\ncontent_encoding\tidentity\n"
        "declared_length\t%zu\nreceived_length\t%zu\nutf8\tvalid\nresolved_url\t%s\nredirect_count\t0\n",
        count, count, url);
    assert(size > 0 && (size_t)size < sizeof(metadata));
    size_t length = 26U + (size_t)size + count;
    unsigned char *frame = malloc(length);
    assert(frame && snprintf((char *)frame, length, "IBICU01 %08d %08zu\n", size, count) == 26);
    memcpy(frame + 26, metadata, (size_t)size);
    memset(frame + 26 + size, 'x', count);
    char digest[65];
    ib_reader_sha256_hex(frame, length, digest);
    int result = stage ? ib_search_stage_capture(stage, id, 7, url, frame, length, digest) :
        ib_ingress_arena_publish_frame(writes, id, 7, url, frame, length, digest);
    free(frame);
    return result;
}

static void verify(ib_arena_source_owner *owner, const char *id, size_t size) {
    ib_reader_source source;
    ib_reader_source_ticket ticket;
    int fd = -1;
    ib_reader_source_init(&source);
    ib_reader_source_want(&source, 9);
    assert(!ib_arena_source_owner_open_retained(owner, id, 7, 9, &ticket, &fd));
    assert(ib_reader_source_accept_fd(&source, &ticket, fd) == IB_READER_PFD_ACCEPTED);
    close(fd);
    assert(source.byte_count == size);
    for (size_t i = 0; i < size; ++i) assert(source.bytes[i] == 'x');
    ib_reader_source_clear(&source);
}
static uint64_t used(const char *path) {
    appendfat_arena arena;
    assert(!appendfat_arena_open(&arena, path, 0));
    uint64_t count = appendfat_arena_committed(&arena);
    appendfat_arena_close(&arena);
    return count;
}
static unsigned receipts(int parent) {
    DIR *dir = fdopendir(openat(parent, "receipts", O_RDONLY | O_DIRECTORY));
    assert(dir);
    unsigned count = 0;
    struct dirent *entry;
    while ((entry = readdir(dir))) if (entry->d_name[0] != '.') ++count;
    closedir(dir);
    return count;
}
static void killed(pid_t child) {
    int status;
    assert(child > 0 && waitpid(child, &status, 0) == child);
    assert(WIFSIGNALED(status) && WTERMSIG(status) == SIGKILL);
}
int main(int argc, char **argv) {
    assert(argc == 2);
    const char *path = argv[1];
    int root = open(path, O_RDONLY | O_DIRECTORY);
    assert(root >= 0 && !mkdirat(root, "locks", 0700) && !mkdirat(root, "receipts", 0700));
    int size = snprintf(arena_path, sizeof(arena_path), "%s/responses.arena", path);
    assert(size > 0 && (size_t)size < sizeof(arena_path));
    const size_t initial = 4U * 1024U * 1024U;
    assert(!appendfat_arena_create(arena_path, initial));
    ib_ingress_arena writes;
    ib_arena_source_owner reads;
    assert(!ib_ingress_arena_init(&writes, path) && !ib_arena_source_owner_init(&reads, path));
    ib_arena_source_owner_want(&reads, 9);
    assert(!publish(&writes, NULL, "parent", 8));
    assert(!publish(&writes, NULL, "prior", initial - 8U));
    ib_search_stage stage;
    quota = 1;
    assert(publish(&writes, NULL, "retry", 24) == IB_ARENA_NO_SPACE);
    assert(ib_search_stage_begin(&stage, path, 9, 32) == IB_ARENA_NO_SPACE);
    quota = 0;
    assert(used(arena_path) == initial && receipts(root) == 2);
    for (int point = 1; point <= 5; ++point) {
        pid_t child = fork();
        if (!child) {
            char id[64];
            snprintf(id, sizeof(id), "crash-%d", point);
            crash = point;
            assert(!publish(&writes, NULL, id, 512U * 1024U));
            stop_at(5);
            _exit(10);
        }
        killed(child);
        assert(used(arena_path) == initial + (point < 4 ? 0 : point == 4 ? 524288U : 1048576U));
        assert(receipts(root) == (point == 5 ? 3U : 2U));
        verify(&reads, "prior", initial - 8U);
    }
    verify(&reads, "crash-5", 524288);
    pid_t abandoned = fork();
    if (!abandoned) {
        assert(!ib_search_stage_begin(&stage, path, 9, sizeof(dom_bytes)-1));
        assert(!publish(NULL, &stage, "abandoned", 4096));
        kill(getpid(), SIGKILL);
        _exit(11);
    }
    killed(abandoned);
    uint64_t before = used(arena_path);
    ib_browser_dom_metadata dom = {
        .request_id = "rendered", .source_generation = 7, .parent_id = "parent",
        .parent_generation = 7, .provider_package = "com.android.webview", .provider_version = "1"
    };
    strcpy(dom.requested_url, url);
    strcpy(dom.resolved_url, url);
    ib_reader_sha256_hex((const unsigned char *)"xxxxxxxx", 8, dom.parent_sha256);
    uint64_t peak = 0;
    for (int attempt = 0; attempt < 25; ++attempt) {
        assert(!ib_search_stage_begin(&stage, path, 9, sizeof(dom_bytes)-1));
        assert(receipts(stage.directory) == 0);
        ib_search_stage competing;
        assert(ib_search_stage_begin(&competing, path, 9, 32) != 0);
        assert(!ib_browser_dom_stage(&reads, &stage.reads, 9, &dom, dom_bytes, sizeof(dom_bytes)-1));
        assert(publish(NULL, &stage, "oversize", IB_GOOGLE_DISCOVERY_MAX_BYTES + 1U) != 0);
        assert(receipts(stage.directory) == 0);
        assert(!publish(NULL, &stage, "unselected", 210U * 1024U));
        assert(receipts(stage.directory) == 1);
        struct stat stat;
        assert(!fstatat(stage.directory, "responses.arena", &stat, 0));
        if ((uint64_t)stat.st_size > peak) peak = (uint64_t)stat.st_size;
        assert(used(arena_path) == before && receipts(root) == 3);
        if (attempt < 24) assert(!ib_search_stage_end(&stage));
    }
    assert(!publish(NULL, &stage, "selected", IB_GOOGLE_DISCOVERY_MAX_BYTES));
    verify(&stage.reads, "selected", IB_GOOGLE_DISCOVERY_MAX_BYTES);
    dom.target_count = 1;
    strcpy(dom.targets[0].request_id, "selected");
    strcpy(dom.targets[0].original_href, "/music");
    strcpy(dom.targets[0].requested_url, url);
    ib_reader_source source;
    ib_reader_source_init(&source);
    ib_reader_source_want(&source, 9);
    ib_reader_source_ticket ticket;
    int fd = -1;
    assert(!ib_arena_source_owner_open_representation_range(&stage.reads, dom.request_id,
        9, dom.arena_offset, dom.byte_count, dom.sha256, &ticket, &fd));
    assert(ib_reader_source_accept_fd(&source, &ticket, fd) == IB_READER_PFD_ACCEPTED);
    close(fd);
    assert(ib_search_promote(&stage, &writes, &reads, 8, &dom, &source) != 0);
    stage.frame[stage.length-1] ^= 1;
    assert(ib_search_promote(&stage, &writes, &reads, 9, &dom, &source) != 0);
    stage.frame[stage.length-1] ^= 1;
    assert(used(arena_path) == before && receipts(root) == 3);
    assert(!ib_search_promote(&stage, &writes, &reads, 9, &dom, &source));
    assert(!ib_search_stage_end(&stage));
    assert(used(arena_path) == before + dom.byte_count + IB_GOOGLE_DISCOVERY_MAX_BYTES);
    assert(receipts(root) == 5);
    assert(!publish(&writes, NULL, "retry", 24));
    assert(!ib_arena_source_owner_init(&reads, path));
    ib_arena_source_owner_want(&reads, 9);
    verify(&reads, "prior", initial - 8U);
    verify(&reads, "retry", 24);
    verify(&reads, "selected", IB_GOOGLE_DISCOVERY_MAX_BYTES);
    assert(!ib_browser_dom_open(&reads, "rendered", 7, 9, &dom, &ticket, &fd));
    assert(ib_reader_source_accept_fd(&source, &ticket, fd) == IB_READER_PFD_ACCEPTED);
    close(fd);
    assert(source.byte_count == sizeof(dom_bytes)-1 && !memcmp(source.bytes, dom_bytes, source.byte_count));
    ib_reader_source_clear(&source);
    struct statvfs space;
    assert(!fstatvfs(root, &space));
    printf("rejected_searches\t24\nrejected_durable_bytes\t0\nfailed_stage_peak_arena_bytes\t%" PRIu64
           "\nretained_bytes\t%" PRIu64 "\nreceipt_count\t%u\nfree_bytes\t%" PRIu64 "\n",
           peak, used(arena_path), receipts(root), (uint64_t)space.f_bavail * space.f_frsize);
    close(root);
    puts("PASS interrupted growth, quota refusal and retry, staged search and retained readback");
    return 0;
}
