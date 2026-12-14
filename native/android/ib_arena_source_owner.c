#define _GNU_SOURCE
#define _FILE_OFFSET_BITS 64
#include "ib_arena_source_owner.h"
#include "ib_redirect_observations.h"

#include <errno.h>
#include <fcntl.h>
#include <inttypes.h>
#include <limits.h>
#include <poll.h>
#include <pthread.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <sys/types.h>
#include <time.h>
#include <unistd.h>

/* ICU #35/IB #152 v2 receipts carry both committed byte provenance and
 * explicit HTML admission. No v1 UNOBSERVED receipt can be delivered to
 * a visible reader. Retained source and current navigation generations are
 * checked independently; neither field is rewritten during history reads. */
enum receipt_key {
    RK_SCHEMA, RK_REQUEST, RK_SOURCE_KEY, RK_SOURCE_GENERATION,
    RK_REQUESTED_URL, RK_RESOLVED_URL, RK_STATUS, RK_MIME, RK_CHARSET,
    RK_CONTENT_ENCODING, RK_UTF8, RK_REDIRECT_COUNT,
    RK_DECLARED_LENGTH, RK_RECEIVED_LENGTH, RK_TRANSPORT,
    RK_ARENA, RK_OFFSET, RK_END, RK_LENGTH, RK_SHA256,
    RK_REOPEN, RK_ACQUISITION, RK_NAVIGATION, RK_REDIRECT_CHAIN,
    RK_TRANSFER_DECODING, RK_COUNT
};
static const char *const receipt_names[RK_COUNT] = {
    "schema", "request_id", "source_key", "source_generation",
    "requested_url", "resolved_url", "http_status", "mime_type",
    "charset", "content_encoding", "utf8", "redirect_count",
    "declared_length", "received_length", "transport",
    "arena_name", "arena_offset", "arena_end", "byte_count",
    "sha256", "reopen_check", "acquisition_complete",
    "navigation_admitted", "redirect_chain", "transfer_decoding"
};
#define RECEIPT_MAX_BYTES 16384U
#define SOURCE_WRITER_DEADLINE_MS 5000
#define SOURCE_MAX_CONCURRENT_WRITERS 2U
static atomic_uint source_writers = 0;

typedef struct {
    unsigned char *bytes;
    uint32_t length;
    int writer_fd;
} source_writer;

static int64_t time_milliseconds(void) {
    struct timespec now;
    if (clock_gettime(CLOCK_MONOTONIC, &now) != 0) return -1;
    return (int64_t)now.tv_sec * 1000 + now.tv_nsec / 1000000;
}

static int safe_request_id(const char *id) {
    if (!id) return 0;
    size_t length = strnlen(id, IB_READER_REQUEST_ID_CAP + 1U);
    if (length == 0 || length > IB_READER_REQUEST_ID_CAP) return 0;
    for (size_t i = 0; i < length; ++i) {
        unsigned char ch = (unsigned char)id[i];
        if (!((ch >= 'a' && ch <= 'z') ||
              (ch >= 'A' && ch <= 'Z') ||
              (ch >= '0' && ch <= '9') ||
              ch == '.' || ch == '_' || ch == '-')) return 0;
    }
    return strcmp(id, ".") != 0 && strcmp(id, "..") != 0;
}

static int parse_uint(const char *value, uint64_t *out) {
    if (!value || !*value || !out) return -1;
    for (const char *ch = value; *ch; ++ch) {
        if (*ch < '0' || *ch > '9') return -1;
    }
    errno = 0;
    char *end = NULL;
    uintmax_t parsed = strtoumax(value, &end, 10);
    if (errno != 0 || !end || *end != '\0' || parsed > INT64_MAX)
        return -1;
    *out = (uint64_t)parsed;
    return 0;
}

static int allowed_url(const char *value) {
    if (!value) return 0;
    size_t length = strnlen(value, 2049U);
    if (length < 9U || length > 2048U) return 0;
    if (strncmp(value, "https://", 8) != 0 &&
        strncmp(value, "http://", 7) != 0) return 0;
    for (size_t i = 0; i < length; ++i) {
        const unsigned char octet = (unsigned char)value[i];
        if (octet <= 32U || octet >= 127U || octet == '\'') return 0;
    }
    return 1;
}

static int bounded_observation(const char *value, size_t capacity) {
    size_t amount = strlen(value);
    if (!amount || amount >= capacity) return 0;
    for (size_t i = 0; i < amount; ++i)
        if ((unsigned char)value[i] <= 32U || (unsigned char)value[i] >= 127U)
            return 0;
    return 1;
}

static int parse_receipt(char *text, size_t size, const char *request_id,
                         uint64_t wanted_generation, uint64_t *offset,
                         uint32_t *length, char sha256[65],
                         ib_arena_source_observations *observations,
                         int decode_input) {
    char *fields[RK_COUNT] = {0};
    size_t found = 0;
    char *position = text, *end = text + size;
    while (position < end) {
        char *newline = memchr(position, '\n', (size_t)(end - position));
        if (!newline) return -1;
        char *separator = memchr(position, '\t',
                                 (size_t)(newline - position));
        if (!separator || separator == position ||
            separator == newline - 1) return -1;
        if (memchr(separator + 1, '\t',
                   (size_t)(newline - separator - 1)) != NULL)
            return -1;
        if (memchr(position, '\r', (size_t)(newline - position)) ||
            memchr(position, '\0', (size_t)(newline - position)))
            return -1;
        *separator = '\0';
        *newline = '\0';
        int matched = 0;
        for (size_t i = 0; i < RK_COUNT; ++i) {
            if (strcmp(receipt_names[i], position) == 0) {
                if (fields[i]) return -1;
                fields[i] = separator + 1;
                matched = 1;
                break;
            }
        }
        if (!matched || ++found > RK_COUNT) return -1;
        position = newline + 1;
    }

    /* A body-only v1 receipt is not a proof of response identity/charset,
     * and cannot authorize reader publication even with a valid byte hash. */
    for (size_t i = 0; i < RK_REDIRECT_CHAIN; ++i)
        if (!fields[i]) return -1;
    if (found != (size_t)RK_REDIRECT_CHAIN + (fields[RK_REDIRECT_CHAIN] != NULL) +
            (fields[RK_TRANSFER_DECODING] != NULL) ||
        strcmp(fields[RK_SCHEMA], "ib-icu-arena-v2") != 0 ||
        strcmp(fields[RK_REQUEST], request_id) != 0 ||
        strcmp(fields[RK_TRANSPORT], "icu-app-process-via-binder-shizuku") != 0 ||
        strcmp(fields[RK_ARENA], "responses.arena") != 0 ||
        strcmp(fields[RK_REOPEN], "MATCH") != 0 ||
        strcmp(fields[RK_ACQUISITION], "YES") != 0 ||
        (strcmp(fields[RK_NAVIGATION], "YES") != 0 &&
         strcmp(fields[RK_NAVIGATION], "NO") != 0) ||
        strcmp(fields[RK_CONTENT_ENCODING], "identity") != 0 ||
        (strcmp(fields[RK_UTF8], "valid") != 0 &&
         strcmp(fields[RK_UTF8], "invalid") != 0) ||
        !allowed_url(fields[RK_REQUESTED_URL]) ||
        !allowed_url(fields[RK_RESOLVED_URL]))
        return -1;

    if (fields[RK_TRANSFER_DECODING] &&
        strcmp(fields[RK_TRANSFER_DECODING], "identity") != 0 &&
        strcmp(fields[RK_TRANSFER_DECODING], "chunked") != 0) return -1;

    /* The raw snapshot has no representation authority. Reject malformed or
     * unbounded metadata before copying it; leave encoding/MIME/status policy
     * to the checked decoder. Existing readers still require original UTF-8
     * admission and cannot silently acquire this broader input contract. */
    if (strlen(fields[RK_STATUS]) != 3U ||
        fields[RK_STATUS][0] < '1' || fields[RK_STATUS][0] > '5' ||
        fields[RK_STATUS][1] < '0' || fields[RK_STATUS][1] > '9' ||
        fields[RK_STATUS][2] < '0' || fields[RK_STATUS][2] > '9' ||
        !bounded_observation(fields[RK_MIME], 64U) ||
        !bounded_observation(fields[RK_CHARSET], 64U))
        return -1;
    if (!decode_input &&
        (strcmp(fields[RK_NAVIGATION], "YES") != 0 ||
         strcmp(fields[RK_STATUS], "200") != 0 ||
         strcmp(fields[RK_MIME], "text/html") != 0 ||
         strcmp(fields[RK_CHARSET], "utf-8") != 0 ||
         strcmp(fields[RK_UTF8], "valid") != 0)) return -1;

    char expected_key[IB_READER_REQUEST_ID_CAP + 7U];
    int printed = snprintf(expected_key, sizeof(expected_key),
                           "arena:%s", request_id);
    if (printed < 0 || (size_t)printed >= sizeof(expected_key) ||
        strcmp(fields[RK_SOURCE_KEY], expected_key) != 0)
        return -1;

    uint64_t generation = 0, redirects = 0;
    if (parse_uint(fields[RK_SOURCE_GENERATION], &generation) != 0 ||
        generation == 0 || generation != wanted_generation ||
        parse_uint(fields[RK_REDIRECT_COUNT], &redirects) != 0 ||
        redirects > 8U)
        return -1;
    /* Preserve already retained v2 records. When a new response-owner chain
     * is present it is mandatory evidence, never an ignored extension. */
    if (fields[RK_REDIRECT_CHAIN] &&
        !ib_redirect_chain_valid(fields[RK_REDIRECT_CHAIN], fields[RK_REQUESTED_URL],
                                 fields[RK_RESOLVED_URL], (unsigned)redirects))
        return -1;
    if (decode_input && strcmp(fields[RK_NAVIGATION], "NO") == 0 &&
        !fields[RK_REDIRECT_CHAIN] &&
        (redirects != 0 || strcmp(fields[RK_REQUESTED_URL], fields[RK_RESOLVED_URL]) != 0))
        return -1;

    uint64_t begin = 0, finish = 0, amount = 0, received = 0;
    if (parse_uint(fields[RK_OFFSET], &begin) != 0 ||
        parse_uint(fields[RK_END], &finish) != 0 ||
        parse_uint(fields[RK_LENGTH], &amount) != 0 ||
        parse_uint(fields[RK_RECEIVED_LENGTH], &received) != 0 ||
        amount == 0 || amount > IB_READER_SOURCE_MAX_BYTES ||
        received != amount || begin > finish ||
        finish - begin != amount)
        return -1;

    if (strcmp(fields[RK_DECLARED_LENGTH], "-1") != 0) {
        uint64_t declared = 0;
        if (parse_uint(fields[RK_DECLARED_LENGTH], &declared) != 0 ||
            declared != amount) return -1;
    }

    const char *hash = fields[RK_SHA256];
    if (strlen(hash) != 64U) return -1;
    for (size_t i = 0; i < 64; ++i)
        if (!((hash[i] >= '0' && hash[i] <= '9') ||
              (hash[i] >= 'a' && hash[i] <= 'f'))) return -1;

    *offset = begin;
    *length = (uint32_t)amount;
    memcpy(sha256, hash, 65U);
    if (observations) {
        memset(observations, 0, sizeof(*observations));
        observations->source_generation = generation;
        observations->utf8_valid = strcmp(fields[RK_UTF8], "valid") == 0;
        observations->navigation_admitted = strcmp(fields[RK_NAVIGATION], "YES") == 0;
        memcpy(observations->source_key, expected_key, strlen(expected_key) + 1U);
        memcpy(observations->requested_url, fields[RK_REQUESTED_URL], strlen(fields[RK_REQUESTED_URL]) + 1U);
        memcpy(observations->resolved_url, fields[RK_RESOLVED_URL], strlen(fields[RK_RESOLVED_URL]) + 1U);
        memcpy(observations->mime_type, fields[RK_MIME], strlen(fields[RK_MIME]) + 1U);
        memcpy(observations->charset, fields[RK_CHARSET], strlen(fields[RK_CHARSET]) + 1U);
        memcpy(observations->http_status, fields[RK_STATUS], strlen(fields[RK_STATUS]) + 1U);
        if (fields[RK_TRANSFER_DECODING])
            memcpy(observations->transfer_decoding, fields[RK_TRANSFER_DECODING],
                   strlen(fields[RK_TRANSFER_DECODING]) + 1U);
        if (fields[RK_REDIRECT_CHAIN]) {
            size_t chain_bytes = strlen(fields[RK_REDIRECT_CHAIN]);
            if (chain_bytes >= sizeof(observations->redirect_chain)) return -1;
            memcpy(observations->redirect_chain, fields[RK_REDIRECT_CHAIN], chain_bytes + 1U);
        }
    }
    return 0;
}

static int read_manifest(int root_fd, const char *request_id,
                         uint64_t navigation_generation, uint64_t *offset,
                         uint32_t *length, char sha256[65],
                         ib_arena_source_observations *observations,
                         int decode_input) {
    int dir = -1, manifest = -1, result = -1;
    char filename[IB_READER_REQUEST_ID_CAP + 5U];
    struct stat info;
    char content[RECEIPT_MAX_BYTES + 1U];
    int n = snprintf(filename, sizeof(filename), "%s.tsv", request_id);
    if (n < 1 || (size_t)n >= sizeof(filename)) return -1;
    dir = openat(root_fd, "receipts",
                 O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
    if (dir < 0) goto done;
    manifest = openat(dir, filename, O_RDONLY | O_NOFOLLOW | O_CLOEXEC);
    if (manifest < 0 || fstat(manifest, &info) != 0 ||
        !S_ISREG(info.st_mode) || info.st_size <= 0 ||
        info.st_size > RECEIPT_MAX_BYTES ||
        info.st_uid != geteuid() || info.st_nlink != 1)
        goto done;
    size_t size = (size_t)info.st_size;
    size_t got = 0;
    while (got < size) {
        ssize_t amount = pread(manifest, content + got, size - got, (off_t)got);
        if (amount < 0 && errno == EINTR) continue;
        if (amount <= 0) goto done;
        got += (size_t)amount;
    }
    content[size] = '\0';
    result = parse_receipt(content, size, request_id, navigation_generation,
                           offset, length, sha256, observations, decode_input);
done:
    if (manifest >= 0) close(manifest);
    if (dir >= 0) close(dir);
    return result;
}

static int read_committed_bytes(int root_fd, uint64_t offset, uint32_t length,
                                unsigned char *bytes) {
    int lock = -1, used = -1, arena = -1, result = -1;
    struct stat info;
    char pointer[64];
    lock = openat(root_fd, "responses.arena.lock",
                  O_RDONLY | O_NOFOLLOW | O_CLOEXEC);
    if (lock < 0 || flock(lock, LOCK_SH | LOCK_NB) != 0) goto done;
    used = openat(root_fd, "responses.arena.used",
                  O_RDONLY | O_NOFOLLOW | O_CLOEXEC);
    arena = openat(root_fd, "responses.arena",
                   O_RDONLY | O_NOFOLLOW | O_CLOEXEC);
    if (used < 0 || arena < 0 ||
        fstat(used, &info) != 0 || !S_ISREG(info.st_mode))
        goto done;
    ssize_t pointer_bytes = pread(used, pointer, sizeof(pointer) - 1U, 0);
    if (pointer_bytes <= 1 || pointer_bytes >= (ssize_t)sizeof(pointer) - 1 ||
        pointer[pointer_bytes - 1] != '\n')
        goto done;
    pointer[pointer_bytes - 1] = '\0';
    uint64_t committed = 0;
    if (parse_uint(pointer, &committed) != 0 ||
        fstat(arena, &info) != 0 || !S_ISREG(info.st_mode) ||
        info.st_uid != geteuid() || info.st_size < 0 ||
        committed > (uint64_t)info.st_size ||
        offset > committed || length > committed - offset)
        goto done;

    size_t filled = 0;
    while (filled < length) {
        size_t remaining = (size_t)length - filled;
        if (remaining > 65536U) remaining = 65536U;
        ssize_t amount = pread(arena, bytes + filled, remaining,
                               (off_t)(offset + filled));
        if (amount < 0 && errno == EINTR) continue;
        if (amount <= 0) goto done;
        filled += (size_t)amount;
    }
    result = 0;
done:
    if (arena >= 0) close(arena);
    if (used >= 0) close(used);
    if (lock >= 0) close(lock);
    return result;
}

static void *write_source(void *argument) {
    source_writer *writer = argument;
    sigset_t blocked;
    sigemptyset(&blocked);
    sigaddset(&blocked, SIGPIPE);
    (void)pthread_sigmask(SIG_BLOCK, &blocked, NULL);

    int64_t now = time_milliseconds();
    int64_t deadline = now < 0 ? 0 : now + SOURCE_WRITER_DEADLINE_MS;
    size_t sent = 0;
    while (sent < writer->length) {
        now = time_milliseconds();
        if (now < 0 || now >= deadline) break;
        struct pollfd poll_fd = { writer->writer_fd, POLLOUT, 0 };
        int remaining = (int)(deadline - now);
        int status = poll(&poll_fd, 1, remaining);
        if (status < 0 && errno == EINTR) continue;
        if (status <= 0 || (poll_fd.revents & (POLLERR | POLLNVAL | POLLHUP)))
            break;
        size_t chunk = writer->length - sent;
        if (chunk > 65536U) chunk = 65536U;
        ssize_t count = write(writer->writer_fd, writer->bytes + sent, chunk);
        if (count < 0 && (errno == EINTR || errno == EAGAIN)) continue;
        if (count <= 0) break;
        sent += (size_t)count;
    }
    int completed_fd = writer->writer_fd;
    free(writer->bytes);
    free(writer);
    /* A reader that observes EOF can request the next retained range now.
     * Release this transfer's slot before publishing that completion. */
    atomic_fetch_sub(&source_writers, 1U);
    close(completed_fd);
    return NULL;
}

int ib_arena_source_owner_init(ib_arena_source_owner *owner,
                               const char *trusted_private_root) {
    if (!owner || !trusted_private_root || trusted_private_root[0] != '/')
        return -1;
    size_t length = strnlen(trusted_private_root,
                            IB_ARENA_PRIVATE_ROOT_CAP);
    if (length == 0 || length >= IB_ARENA_PRIVATE_ROOT_CAP)
        return -1;
    memcpy(owner->private_root, trusted_private_root, length + 1U);
    atomic_init(&owner->wanted_navigation_generation, 0);
    return 0;
}

void ib_arena_source_owner_want(ib_arena_source_owner *owner,
                                uint64_t navigation_generation) {
    if (owner)
        atomic_store(&owner->wanted_navigation_generation,
                     navigation_generation);
}

int ib_arena_source_owner_open_representation_range(ib_arena_source_owner *owner,
                                       const char *request_id,
                                       uint64_t navigation_generation,
                                       uint64_t offset, uint32_t length,
                                       const char expected_sha256[65],
                                       ib_reader_source_ticket *ticket,
                                       int *read_fd) {
    if (read_fd) *read_fd = -1;
    if (!owner || !ticket || !read_fd || !safe_request_id(request_id) ||
        !navigation_generation || !length || length > IB_READER_SOURCE_MAX_BYTES ||
        !expected_sha256 || strnlen(expected_sha256, 65U) != 64U ||
        navigation_generation != atomic_load(&owner->wanted_navigation_generation)) return -1;
    int root = -1, descriptor[2] = {-1, -1}, result = -1;
    unsigned char *bytes = NULL;
    struct stat info;
    root = open(owner->private_root, O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
    if (root < 0 || fstat(root, &info) != 0 || !S_ISDIR(info.st_mode) ||
        info.st_uid != geteuid() || (info.st_mode & 077U) != 0) goto done;
    bytes = malloc(length);
    if (!bytes || read_committed_bytes(root, offset, length, bytes) != 0) goto done;
    char observed[65];
    ib_reader_sha256_hex(bytes, length, observed);
    if (strcmp(expected_sha256, observed) != 0 || navigation_generation !=
        atomic_load(&owner->wanted_navigation_generation)) goto done;
    /* Preserve the reader's finite, read-only FIFO contract. A sealed memfd
     * would be a different capability and is deliberately not admitted. */
    if (atomic_fetch_add(&source_writers, 1U) >= SOURCE_MAX_CONCURRENT_WRITERS) {
        atomic_fetch_sub(&source_writers, 1U); goto done;
    }
    if (pipe2(descriptor, O_CLOEXEC | O_NONBLOCK) != 0) {
        atomic_fetch_sub(&source_writers, 1U); goto done;
    }
    int flags = fcntl(descriptor[0], F_GETFL);
    if (flags < 0 || fcntl(descriptor[0], F_SETFL, flags & ~O_NONBLOCK) != 0) {
        atomic_fetch_sub(&source_writers, 1U); goto done;
    }
    source_writer *writer = calloc(1, sizeof(*writer));
    if (!writer) { atomic_fetch_sub(&source_writers, 1U); goto done; }
    writer->bytes = bytes; writer->length = length; writer->writer_fd = descriptor[1];
    pthread_t thread;
    if (pthread_create(&thread, NULL, write_source, writer) != 0) {
        free(writer); atomic_fetch_sub(&source_writers, 1U); goto done;
    }
    (void)pthread_detach(thread);
    bytes = NULL; descriptor[1] = -1;
    memset(ticket, 0, sizeof(*ticket));
    memcpy(ticket->request_id, request_id, strlen(request_id) + 1U);
    ticket->navigation_generation = navigation_generation;
    ticket->byte_count = length;
    memcpy(ticket->sha256_hex, observed, sizeof(observed));
    *read_fd = descriptor[0];
    descriptor[0] = -1;
    result = 0;
done:
    if (descriptor[0] >= 0) close(descriptor[0]);
    if (descriptor[1] >= 0) close(descriptor[1]);
    if (root >= 0) close(root);
    free(bytes);
    return result;
}

static int open_source_snapshot(ib_arena_source_owner *owner,
                                       const char *request_id,
                                       uint64_t retained_source_generation,
                                       uint64_t navigation_generation,
                                       ib_reader_source_ticket *ticket,
                                       ib_arena_source_observations *observations,
                                       int *read_fd, int decode_input, size_t max_bytes,
                                       const char *verified_sha256, const char *verified_url) {
    if (observations) memset(observations, 0, sizeof(*observations));
    if (read_fd) *read_fd = -1;
    if (!owner || !read_fd || !safe_request_id(request_id) ||
        retained_source_generation == 0 || navigation_generation == 0 ||
        navigation_generation !=
            atomic_load(&owner->wanted_navigation_generation))
        return -1;

    int root = -1, result = -1, descriptor[2] = {-1, -1};
    uint64_t offset = 0;
    uint32_t length = 0;
    char expected[65], observed[65];
    unsigned char *bytes = NULL;
    source_writer *writer = NULL;
    pthread_t thread;
    struct stat info;

    root = open(owner->private_root,
                O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
    if (root < 0 || fstat(root, &info) != 0 ||
        !S_ISDIR(info.st_mode) || info.st_uid != geteuid() ||
        (info.st_mode & 077U) != 0) goto done;
    if (read_manifest(root, request_id, retained_source_generation,
                      &offset, &length, expected, observations, decode_input) != 0 || length > max_bytes)
        goto done;
    /* A retained link cannot override a denied native UTF-8 response.
     * Legacy octet inputs still need the separate checked decoder. */
    if (verified_sha256 && (strcmp(expected, verified_sha256) ||
        strcmp(observations->resolved_url, verified_url) ||
        strcmp(observations->http_status, "200") ||
        (!strcmp(observations->charset, "utf-8") && !observations->navigation_admitted))) goto done;
    bytes = malloc(length);
    if (!bytes || read_committed_bytes(root, offset, length, bytes) != 0)
        goto done;
    ib_reader_sha256_hex(bytes, length, observed);
    if (strcmp(expected, observed) != 0) goto done;
    if (navigation_generation !=
        atomic_load(&owner->wanted_navigation_generation)) goto done;

    if (atomic_fetch_add(&source_writers, 1U) >=
        SOURCE_MAX_CONCURRENT_WRITERS) {
        atomic_fetch_sub(&source_writers, 1U);
        goto done;
    }
    if (pipe2(descriptor, O_CLOEXEC | O_NONBLOCK) != 0) {
        atomic_fetch_sub(&source_writers, 1U);
        goto done;
    }
    /* The consumer receives a blocking read descriptor but the writer
     * stays nonblocking so unresponsive readers cannot accumulate threads. */
    int flags = fcntl(descriptor[0], F_GETFL);
    if (flags < 0 ||
        fcntl(descriptor[0], F_SETFL, flags & ~O_NONBLOCK) != 0) {
        atomic_fetch_sub(&source_writers, 1U);
        goto done;
    }
    writer = calloc(1, sizeof(*writer));
    if (!writer) {
        atomic_fetch_sub(&source_writers, 1U);
        goto done;
    }
    writer->bytes = bytes;
    writer->length = length;
    writer->writer_fd = descriptor[1];
    if (pthread_create(&thread, NULL, write_source, writer) != 0) {
        writer->bytes = NULL; /* caller still owns bytes */
        free(writer);
        writer = NULL;
        atomic_fetch_sub(&source_writers, 1U);
        goto done;
    }
    (void)pthread_detach(thread);
    bytes = NULL;
    writer = NULL;
    descriptor[1] = -1;
    if (ticket) {
        memset(ticket, 0, sizeof(*ticket));
        memcpy(ticket->request_id, request_id, strlen(request_id) + 1U);
        ticket->navigation_generation = navigation_generation;
        ticket->byte_count = length;
        memcpy(ticket->sha256_hex, expected, sizeof(expected));
    }
    *read_fd = descriptor[0];
    descriptor[0] = -1;
    result = 0;
done:
    if (descriptor[0] >= 0) close(descriptor[0]);
    if (descriptor[1] >= 0) close(descriptor[1]);
    if (root >= 0) close(root);
    free(bytes);
    if (result != 0 && observations) memset(observations, 0, sizeof(*observations));
    return result;
}

int ib_arena_source_owner_open_observed(ib_arena_source_owner *owner,
                                       const char *request_id,
                                       uint64_t retained_source_generation,
                                       uint64_t navigation_generation,
                                       ib_reader_source_ticket *ticket,
                                       ib_arena_source_observations *observations,
                                       int *read_fd) {
    return open_source_snapshot(owner, request_id, retained_source_generation,
        navigation_generation, ticket, observations, read_fd, 0, IB_READER_SOURCE_MAX_BYTES, NULL, NULL);
}

int ib_arena_source_owner_open_verified(ib_arena_source_owner *owner, const char *request_id,
                                       uint64_t source_generation, uint64_t navigation_generation,
                                       const char *expected_sha256, const char *expected_resolved_url,
                                       ib_reader_source_ticket *ticket,
                                       ib_arena_source_observations *observations, int *read_fd) {
    if (!ticket || !observations || !expected_sha256 || !expected_resolved_url) {
        if (read_fd) *read_fd = -1;
        if (observations) memset(observations, 0, sizeof(*observations));
        return -1;
    }
    return open_source_snapshot(owner, request_id, source_generation, navigation_generation,
        ticket, observations, read_fd, 1, IB_READER_SOURCE_MAX_BYTES, expected_sha256, expected_resolved_url);
}

int ib_arena_source_owner_open_decode_input(ib_arena_source_owner *owner,
                                       const char *request_id,
                                       uint64_t retained_source_generation,
                                       uint64_t navigation_generation,
                                       ib_reader_source_ticket *ticket,
                                       ib_arena_source_observations *observations,
                                       int *read_fd) {
    return ib_arena_source_owner_open_bounded_decode_input(owner, request_id,
        retained_source_generation, navigation_generation, IB_READER_SOURCE_MAX_BYTES,
        ticket, observations, read_fd);
}

int ib_arena_source_owner_open_bounded_decode_input(ib_arena_source_owner *owner,
                                       const char *request_id,
                                       uint64_t retained_source_generation,
                                       uint64_t navigation_generation, size_t max_bytes,
                                       ib_reader_source_ticket *ticket,
                                       ib_arena_source_observations *observations,
                                       int *read_fd) {
    if (!observations) { if (read_fd) *read_fd = -1; return -1; }
    return open_source_snapshot(owner, request_id, retained_source_generation,
        navigation_generation, ticket, observations, read_fd, 1, max_bytes, NULL, NULL);
}

int ib_arena_source_owner_open_retained(ib_arena_source_owner *owner,
                                       const char *request_id,
                                       uint64_t retained_source_generation,
                                       uint64_t navigation_generation,
                                       ib_reader_source_ticket *ticket,
                                       int *read_fd) {
    return ib_arena_source_owner_open_observed(owner, request_id,
        retained_source_generation, navigation_generation, ticket, NULL, read_fd);
}

int ib_arena_source_owner_open(ib_arena_source_owner *owner,
                               const char *request_id,
                               uint64_t navigation_generation,
                               ib_reader_source_ticket *ticket,
                               int *read_fd) {
    return ib_arena_source_owner_open_retained(owner, request_id,
        navigation_generation, navigation_generation, ticket, read_fd);
}

int ib_arena_source_owner_open_binder(void *owner, const char *request_id,
                                      uint64_t navigation_generation,
                                      ib_reader_source_ticket *verified_ticket,
                                      int *read_fd) {
    return ib_arena_source_owner_open((ib_arena_source_owner *)owner,
                                      request_id, navigation_generation,
                                      verified_ticket, read_fd);
}
