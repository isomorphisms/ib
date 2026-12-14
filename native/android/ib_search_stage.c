#define _GNU_SOURCE
#define _FILE_OFFSET_BITS 64
#include "ib_search_stage.h"
#include "ib_arena_capacity.h"
#include "ib_google_discovery.h"
#include "ib_shizuku_arena_ingress.h"

#include <dirent.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <unistd.h>

static int private_dir(int fd) {
    struct stat info;
    return fd >= 0 && !fstat(fd, &info) && S_ISDIR(info.st_mode) &&
        info.st_uid == geteuid() && !(info.st_mode & 077U);
}

/* This fixed, exclusively locked child is disposable. Never recurse, follow
 * a link or traverse any sibling of the staging directory. A killed process
 * releases the lock, so its scratch files are reclaimed on the next search. */
static int empty_scratch(int parent, const char *child, int directories) {
    int fd = openat(parent, child, O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
    if (fd < 0) return errno == ENOENT ? 0 : -1;
    DIR *entries = private_dir(fd) ? fdopendir(fd) : NULL;
    if (!entries) { close(fd); return -1; }
    int status = 0;
    for (;;) {
        errno = 0;
        struct dirent *entry = readdir(entries);
        if (!entry) { if (errno) status = -1; break; }
        const char *name = entry->d_name;
        if (!strcmp(name, ".") || !strcmp(name, "..")) continue;
        if (!strcmp(child, ".") && (!strcmp(name, "locks") || !strcmp(name, "receipts"))) continue;
        if (!strcmp(child, ".") && strncmp(name, "responses.arena", 15U)) { status = -1; break; }
        if (unlinkat(fd, name, directories ? AT_REMOVEDIR : 0)) { status = -1; break; }
    }
    closedir(entries);
    return status;
}

static int reset_scratch(int fd) {
    if (empty_scratch(fd, "locks", 1) || empty_scratch(fd, "receipts", 0) ||
        empty_scratch(fd, ".", 0)) return -1;
    return 0;
}

int ib_search_stage_end(ib_search_stage *stage) {
    if (!stage || stage->directory < 0) return -1;
    free(stage->frame);
    stage->frame = NULL;
    int status = reset_scratch(stage->directory);
    close(stage->directory);
    stage->directory = -1;
    return status;
}

int ib_search_stage_begin(ib_search_stage *stage, const char *root,
                          uint64_t navigation, size_t dom_bytes) {
    if (!stage || !root || !navigation || !dom_bytes || dom_bytes > IB_DOM_MAX_BYTES) return -1;
    memset(stage, 0, sizeof(*stage));
    stage->directory = -1;
    char path[IB_INGRESS_ARENA_ROOT_CAP], arena[IB_INGRESS_ARENA_ROOT_CAP + 32U];
    int n = snprintf(path, sizeof(path), "%s/discovery-v1", root);
    if (n <= 0 || (size_t)n >= sizeof(path)) return -1;
    n = snprintf(arena, sizeof(arena), "%s/responses.arena", path);
    if (n <= 0 || (size_t)n >= sizeof(arena)) return -1;
    int parent = open(root, O_RDONLY | O_DIRECTORY | O_CLOEXEC | O_NOFOLLOW);
    if (parent < 0) return -1;
    int allowed = private_dir(parent) && (!mkdirat(parent, "discovery-v1", 0700) || errno == EEXIST);
    int fd = allowed ? openat(parent, "discovery-v1", O_RDONLY | O_DIRECTORY | O_CLOEXEC | O_NOFOLLOW) : -1;
    int error = errno;
    close(parent);
    if (fd < 0) return ib_arena_error(error);
    if (!private_dir(fd) || flock(fd, LOCK_EX | LOCK_NB)) { close(fd); return -1; }
    stage->directory = fd;
    if (reset_scratch(fd) ||
        (mkdirat(fd, "locks", 0700) && errno != EEXIST) ||
        (mkdirat(fd, "receipts", 0700) && errno != EEXIST) ||
        ib_arena_room(fd, dom_bytes + IB_GOOGLE_DISCOVERY_MAX_BYTES) ||
        appendfat_arena_create(arena, dom_bytes) ||
        ib_ingress_arena_init(&stage->writes, path) ||
        ib_arena_source_owner_init(&stage->reads, path)) {
        int result = ib_arena_error(errno);
        (void)ib_search_stage_end(stage);
        return result;
    }
    ib_arena_source_owner_want(&stage->reads, navigation);
    return 0;
}

int ib_search_stage_capture(ib_search_stage *stage, const char *id, uint64_t generation,
                            const char *url, const unsigned char *frame, size_t length,
                            const char digest[65]) {
    if (!stage || stage->directory < 0) return -1;
    free(stage->frame);
    stage->frame = NULL;
    if (length > IB_GOOGLE_DISCOVERY_MAX_BYTES + IB_INGRESS_FRAME_HEADER_BYTES +
            IB_INGRESS_METADATA_MAX_BYTES) return -1;
    int status = ib_ingress_arena_publish_bounded_frame(&stage->writes, id, generation,
        url, frame, length, digest, IB_GOOGLE_DISCOVERY_MAX_BYTES);
    if (status) return status;
    /* Retain only this bounded, validated frame in memory for promotion.
     * Preserve all original ICU metadata, including its redirect chain. */
    stage->frame = malloc(length);
    if (!stage->frame) return -1;
    memcpy(stage->frame, frame, length);
    stage->length = length;
    stage->generation = generation;
    memcpy(stage->digest, digest, 65U);
    memcpy(stage->request, id, strlen(id) + 1U);
    memcpy(stage->url, url, strlen(url) + 1U);
    return 0;
}

int ib_search_promote(ib_search_stage *stage, ib_ingress_arena *writes,
                      ib_arena_source_owner *reads, uint64_t navigation,
                      ib_browser_dom_metadata *dom, const ib_reader_source *source) {
    if (!stage || !writes || !reads || stage->directory < 0 || !stage->frame ||
        !dom || dom->target_count != 1 || dom->source_generation != stage->generation ||
        strcmp(dom->targets[0].request_id, stage->request) ||
        strcmp(dom->targets[0].requested_url, stage->url) ||
        !source || !source->bytes || source->byte_count != dom->byte_count ||
        source->published_navigation_generation != navigation ||
        strcmp(source->request_id, dom->request_id) ||
        navigation != atomic_load(&stage->reads.wanted_navigation_generation) ||
        navigation != atomic_load(&reads->wanted_navigation_generation) ||
        strcmp(reads->private_root, writes->private_root)) return -1;
    char hash[65];
    ib_reader_sha256_hex(source->bytes, source->byte_count, hash);
    if (strcmp(hash, dom->sha256)) return -1;
    int status = ib_ingress_arena_publish_frame(writes, stage->request, stage->generation,
        stage->url, stage->frame, stage->length, stage->digest);
    if (!status) status = ib_browser_dom_append(reads, navigation, dom, source->bytes, source->byte_count);
    if (!status) status = ib_browser_dom_seal(reads, navigation, dom);
    return status;
}
