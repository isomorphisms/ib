/* Narrow filesystem/byte ABI for reader history and investigation checkpoints. */
#define _GNU_SOURCE
#include "ib_reader_index.h"
#include "ib_reader_pfd.h"
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/random.h>
#include <sys/stat.h>
#include <unistd.h>

#define INDEX_CAP (IB_READER_JOURNAL_CAP + 256U)
#define CHECKPOINT_CAP 2304U
static const char *const names[] = {"last-source", "last-source.previous"};
static const char checkpoint_name[] = "investigation";

static int private_root(int fd) {
    struct stat s;
    return fd >= 0 && fstat(fd, &s) == 0 && S_ISDIR(s.st_mode) &&
        s.st_uid == geteuid() && (s.st_mode & 077U) == 0;
}

static int valid_identity(const char *id) {
    size_t n = strnlen(id, 65);
    if (!n || n > 64 || !strcmp(id, ".") || !strcmp(id, "..")) return 0;
    for (size_t i = 0; i < n; ++i) {
        unsigned char c = (unsigned char)id[i];
        if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
              (c >= '0' && c <= '9') || c == '.' || c == '_' || c == '-')) return 0;
    }
    return 1;
}

static int valid_journal(const char *journal) {
    size_t n = strnlen(journal, IB_READER_JOURNAL_CAP + 1U);
    if (!n || n > IB_READER_JOURNAL_CAP || journal[n - 1] != '\n') return 0;
    for (size_t i = 0; i < n; ++i) {
        unsigned char c = (unsigned char)journal[i];
        if (c != '\t' && c != '\n' && (c < 32 || c > 126)) return 0;
    }
    return 1;
}

/* Invalid ordinary contents differ from unsafe file authority. A torn owned
 * head can recover; an alias, symlink or permissive file cannot be replaced
 * as though it were a valid current head. 1 means absent, -2 unsafe. */
static int verified_leaf(int root, const char *name, char *bytes, size_t capacity,
                         int strict_mode, size_t *verified_size) {
    int fd = openat(root, name, O_RDONLY | O_CLOEXEC | O_NOFOLLOW | O_NONBLOCK);
    if (fd < 0) return errno == ENOENT ? 1 : -2;
    struct stat s;
    int safe = fstat(fd, &s) == 0 && S_ISREG(s.st_mode) && s.st_uid == geteuid() &&
        s.st_nlink == 1 && (s.st_mode & 077U) == 0 &&
        (!strict_mode || (s.st_mode & 07777U) == 0600);
    if (!safe) { close(fd); return -2; }
    int ok = s.st_size > 0 && (uint64_t)s.st_size <= capacity;
    size_t used = 0;
    while (ok && used < (size_t)s.st_size) {
        ssize_t n = read(fd, bytes + used, (size_t)s.st_size - used);
        if (n < 0 && errno == EINTR) continue;
        if (n <= 0) { ok = 0; break; }
        used += (size_t)n;
    }
    char extra;
    if (ok) ok = read(fd, &extra, 1) == 0;
    if (close(fd) != 0) ok = 0;
    if (!ok || used < 77 || memchr(bytes, 0, used) || bytes[used - 1] != '\n') return -1;
    bytes[used] = 0;
    size_t prefix = used - 65U;
    if (!prefix || bytes[prefix - 1] != '\n') return -1;
    char actual[65];
    ib_reader_sha256_hex((unsigned char *)bytes, prefix, actual);
    if (memcmp(actual, bytes + prefix, 64)) return -1;
    *verified_size = used;
    return 0;
}

static int read_leaf(int root, const char *name, ib_reader_index *out,
                     char bytes[INDEX_CAP + 1U], size_t *size) {
    memset(out, 0, sizeof(*out));
    *size = 0;
    size_t used;
    int status = verified_leaf(root, name, bytes, INDEX_CAP, 0, &used);
    if (status != 0) return status;
    size_t prefix = used - 65U;
    int legacy = !memcmp(bytes, "IBLAST1\n", 8);
    if (!legacy && memcmp(bytes, "IBLAST2\n", 8)) return -1;
    char *id_end = memchr(bytes + 8, '\n', prefix - 8U);
    if (!id_end || id_end - bytes - 8 < 1 || id_end - bytes - 8 > 64) return -1;
    memcpy(out->source_id, bytes + 8, (size_t)(id_end - bytes - 8));
    if (!valid_identity(out->source_id)) goto invalid;
    char *generation = id_end + 1;
    char *generation_end = memchr(generation, '\n', prefix - (size_t)(generation - bytes));
    if (!generation_end || generation_end == generation || *generation == '0' || generation_end - generation > 10) goto invalid;
    uint64_t value = 0;
    for (char *p = generation; p < generation_end; ++p) {
        if (*p < '0' || *p > '9') goto invalid;
        value = value * 10U + (unsigned)(*p - '0');
    }
    if (!value || value > INT32_MAX) goto invalid;
    out->source_generation = (uint32_t)value;
    size_t journal_size = prefix - (size_t)(generation_end + 1 - bytes);
    if (legacy ? journal_size != 0 : journal_size < 1 || journal_size > IB_READER_JOURNAL_CAP) goto invalid;
    if (!legacy) {
        memcpy(out->journal, generation_end + 1, journal_size);
        if (!valid_journal(out->journal)) goto invalid;
    }
    *size = used;
    return 0;
invalid:
    memset(out, 0, sizeof(*out));
    return -1;
}

int ib_reader_index_read(int root, unsigned first, ib_reader_index *out) {
    if (!out) return -1;
    memset(out, 0, sizeof(*out));
    if (!private_root(root) || first > 1) return -1;
    int absent = 1;
    char bytes[INDEX_CAP + 1U];
    size_t size;
    for (unsigned i = first; i < 2; ++i) {
        ib_reader_index candidate;
        int result = read_leaf(root, names[i], &candidate, bytes, &size);
        if (result == 0) { *out = candidate; out->previous = i == 1; return 0; }
        if (result != 1) absent = 0;
    }
    return absent ? 1 : -1;
}

static int write_all(int fd, const char *bytes, size_t size) {
    size_t used = 0;
    while (used < size) {
        ssize_t n = write(fd, bytes + used, size - used);
        if (n < 0 && errno == EINTR) continue;
        if (n <= 0) return -1;
        used += (size_t)n;
    }
    return 0;
}

static int atomic_leaf(int root, const char *name, const char *bytes, size_t size) {
    unsigned char random[24];
    size_t used = 0;
    while (used < sizeof(random)) {
        ssize_t n = getrandom(random + used, sizeof(random) - used, 0);
        if (n < 0 && errno == EINTR) continue;
        if (n <= 0) return -1;
        used += (size_t)n;
    }
    static const char hex[] = "0123456789abcdef";
    char identity[49], temporary[160];
    for (unsigned i = 0; i < sizeof(random); ++i) {
        identity[2*i] = hex[random[i] >> 4];
        identity[2*i+1] = hex[random[i] & 15];
    }
    identity[48] = 0;
    int n = snprintf(temporary, sizeof(temporary), "%s.new.%s", name, identity);
    if (n < 1 || (size_t)n >= sizeof(temporary)) return -1;
    int fd = openat(root, temporary, O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC | O_NOFOLLOW, 0600);
    if (fd < 0) return -1;
    int ok = fchmod(fd, 0600) == 0 && write_all(fd, bytes, size) == 0 && fsync(fd) == 0;
    if (close(fd) != 0) ok = 0;
    if (ok) ok = renameat(root, temporary, root, name) == 0 && fsync(root) == 0;
    if (!ok) (void)unlinkat(root, temporary, 0); /* Only this operation's leaf. */
    return ok ? 0 : -1;
}

int ib_reader_index_publish(int root, const ib_reader_index *index) {
    if (!index || !private_root(root) || !valid_identity(index->source_id) ||
        !index->source_generation || index->source_generation > INT32_MAX || !valid_journal(index->journal)) return -1;
    char bytes[INDEX_CAP + 1U], old_bytes[INDEX_CAP + 1U], digest[65];
    int prefix = snprintf(bytes, sizeof(bytes), "IBLAST2\n%s\n%u\n%s", index->source_id,
        index->source_generation, index->journal);
    if (prefix < 1 || (size_t)prefix > sizeof(bytes) - 66U) return -1;
    ib_reader_sha256_hex((unsigned char *)bytes, (size_t)prefix, digest);
    memcpy(bytes + prefix, digest, 64); bytes[prefix + 64] = '\n';
    ib_reader_index old;
    size_t old_size;
    int previous = read_leaf(root, names[0], &old, old_bytes, &old_size);
    if (previous == -2) return -1;
    if (previous == 0 && !index->previous &&
        (old_size != (size_t)prefix + 65U || memcmp(old_bytes, bytes, old_size)) &&
        atomic_leaf(root, names[1], old_bytes, old_size) != 0) return -1;
    return atomic_leaf(root, names[0], bytes, (size_t)prefix + 65U);
}

static int checkpoint_identity(const char id[49]) {
    if (id[48] != 0) return 0;
    for (size_t i = 0; i < 48; ++i)
        if (!((id[i] >= '0' && id[i] <= '9') || (id[i] >= 'a' && id[i] <= 'f'))) return 0;
    return 1;
}

static int valid_checkpoint(const ib_reader_checkpoint *value) {
    if (!checkpoint_identity(value->task) || !checkpoint_identity(value->result) ||
        !value->generation || value->generation > INT32_MAX || value->attempts > INT32_MAX ||
        (value->attempts ? !checkpoint_identity(value->attempt) :
            (value->attempt[0] != '-' || value->attempt[1] != 0))) return 0;
    const char *phase = value->phase;
    if (!memchr(phase, 0, sizeof(value->phase)) ||
        (strcmp(phase, "planned") && strcmp(phase, "running") && strcmp(phase, "waiting") &&
         strcmp(phase, "committed") && strcmp(phase, "presented") && strcmp(phase, "cancelled") &&
         strcmp(phase, "refused") && strcmp(phase, "manual") && strcmp(phase, "saving") &&
         strcmp(phase, "available"))) return 0;
    const char *url = value->url;
    size_t length = strnlen(url, sizeof(value->url));
    size_t start = !strncmp(url, "https://", 8) ? 8U : !strncmp(url, "http://", 7) ? 7U : 0U;
    if (!start || length <= start || length == sizeof(value->url) || strchr("/?#", url[start])) return 0;
    for (size_t i = start; i < length; ++i)
        if ((unsigned char)url[i] < 33 || (unsigned char)url[i] > 126) return 0;
    /* Never checkpoint URL credentials. Full navigation policy is checked separately. */
    return !memchr(url + start, '@', strcspn(url + start, "/?#"));
}

static int checkpoint_number(const char *text, uint32_t *out) {
    if (!*text || (*text == '0' && text[1])) return 0;
    uint64_t value = 0;
    for (; *text; ++text) {
        if (*text < '0' || *text > '9') return 0;
        value = value * 10U + (unsigned)(*text - '0');
        if (value > INT32_MAX) return 0;
    }
    *out = (uint32_t)value;
    return 1;
}

static int passage_name(char name[96], const char *id, uint32_t generation) {
    if (!id || !valid_identity(id) || !generation || generation > INT32_MAX) return -1;
    int n = snprintf(name, 96, "passage.%s.%u", id, generation);
    return n > 0 && n < 96 ? 0 : -1;
}

int ib_reader_passage_read(int root, const char *id, uint32_t generation, ib_reader_passage *out) {
    if (!out) return -1;
    memset(out, 0, sizeof(*out));
    char name[96], bytes[193], prefix[96];
    if (!private_root(root) || passage_name(name, id, generation)) return -1;
    size_t size;
    int status = verified_leaf(root, name, bytes, sizeof(bytes) - 1, 1, &size);
    if (status) return status == 1 ? 1 : -1;
    bytes[size - 66] = 0;
    int n = snprintf(prefix, sizeof(prefix), "IBPOS1\n%s\n%u\n", id, generation);
    if (n <= 0 || (size_t)n >= sizeof(prefix) || strncmp(bytes, prefix, (size_t)n)) return -1;
    char *position = bytes + n, *block = strchr(position, '\n');
    if (!block) return -1;
    *block++ = 0;
    uint32_t offset, label;
    if (!checkpoint_number(position, &offset) || !checkpoint_number(block, &label) ||
        offset >= 2097152U || !label || label > 65536U) return -1;
    strcpy(out->source_id, id);
    out->generation = generation;
    out->codepoint = offset;
    out->block = label;
    return 0;
}

int ib_reader_passage_write(int root, const ib_reader_passage *value) {
    char name[96], bytes[193], digest[65];
    ib_reader_passage prior;
    if (!value || passage_name(name, value->source_id, value->generation) ||
        value->codepoint >= 2097152U || !value->block || value->block > 65536U ||
        ib_reader_passage_read(root, value->source_id, value->generation, &prior) < 0) return -1;
    int n = snprintf(bytes, sizeof(bytes), "IBPOS1\n%s\n%u\n%u\n%u\n", value->source_id,
        value->generation, value->codepoint, value->block);
    if (n <= 0 || (size_t)n > sizeof(bytes) - 66U) return -1;
    ib_reader_sha256_hex((const unsigned char *)bytes, (size_t)n, digest);
    memcpy(bytes + n, digest, 64);
    bytes[n + 64] = '\n';
    return atomic_leaf(root, name, bytes, (size_t)n + 65U);
}

int ib_reader_checkpoint_read(int root, ib_reader_checkpoint *out) {
    if (!out) return -1;
    memset(out, 0, sizeof(*out));
    if (!private_root(root)) return -1;
    char bytes[CHECKPOINT_CAP + 1U];
    size_t used;
    int status = verified_leaf(root, checkpoint_name, bytes, CHECKPOINT_CAP, 1, &used);
    if (status != 0) return status == 1 ? 1 : -1;
    bytes[used - 65U] = 0;
    char *fields[8], *cursor = bytes;
    for (size_t i = 0; i < 8; ++i) {
        fields[i] = cursor;
        char *end = strchr(cursor, '\n');
        if (!end) return -1;
        *end = 0;
        cursor = end + 1;
    }
    ib_reader_checkpoint value = {0};
    if (*cursor || strcmp(fields[0], "IBWORK1") ||
        strlen(fields[1]) >= sizeof(value.task) || strlen(fields[2]) >= sizeof(value.result) ||
        strlen(fields[3]) >= sizeof(value.attempt) || strlen(fields[6]) >= sizeof(value.phase) ||
        strlen(fields[7]) >= sizeof(value.url) ||
        !checkpoint_number(fields[4], &value.generation) ||
        !checkpoint_number(fields[5], &value.attempts)) return -1;
    strcpy(value.task, fields[1]);
    strcpy(value.result, fields[2]);
    strcpy(value.attempt, fields[3]);
    strcpy(value.phase, fields[6]);
    strcpy(value.url, fields[7]);
    if (!valid_checkpoint(&value)) return -1;
    *out = value;
    return 0;
}

int ib_reader_checkpoint_write(int root, const ib_reader_checkpoint *value) {
    ib_reader_checkpoint previous;
    if (!value || !valid_checkpoint(value) || ib_reader_checkpoint_read(root, &previous) < 0) return -1;
    char bytes[CHECKPOINT_CAP + 1U], digest[65];
    int prefix = snprintf(bytes, sizeof(bytes), "IBWORK1\n%s\n%s\n%s\n%u\n%u\n%s\n%s\n",
        value->task, value->result, value->attempt, value->generation, value->attempts,
        value->phase, value->url);
    if (prefix < 1 || (size_t)prefix > CHECKPOINT_CAP - 65U) return -1;
    ib_reader_sha256_hex((unsigned char *)bytes, (size_t)prefix, digest);
    memcpy(bytes + prefix, digest, 64);
    bytes[prefix + 64] = '\n';
    return atomic_leaf(root, checkpoint_name, bytes, (size_t)prefix + 65U);
}

/* Separate fixed-size logs for visits and downloads. A partial final write
 * leaves every earlier complete record at its original offset. Log reads
 * take a length snapshot and never block publication on a long scan. */
#define VISIT_PREFIX (IB_VISIT_FRAME - 64U)
static int archive_file(int root, int writing, uint32_t *rows, int downloads) {
    if (!private_root(root)) return -1;
    size_t frame ← downloads ? IB_DOWNLOAD_FRAME : IB_VISIT_FRAME;
    int flags ← O_NONBLOCK | O_NOFOLLOW | O_CLOEXEC;
    int fd ← openat(root, downloads ? "reader-downloads" : "reader-visits",
                    flags | (writing ? O_CREAT | O_RDWR : O_RDONLY), 0600);
    if (fd < 0) return !writing && errno == ENOENT ? -2 : -1;
    struct stat info;
    if (fstat(fd, &info) || !S_ISREG(info.st_mode) || info.st_uid != geteuid() ||
        (info.st_mode & 07777U) != 0600 || info.st_nlink != 1 || info.st_size < 0 ||
        (uint64_t)info.st_size / frame >= INT32_MAX) {
        close(fd);
        return -1;
    }
    *rows ← (uint32_t)((uint64_t)info.st_size / frame);
    return fd;
}

static int valid_fields(const char *fields) {
    if (!fields || !*fields) return 0;
    unsigned columns ← 1;
    for (size_t i ← 0; fields[i]; ++i) {
        if (i >= IB_VISIT_FIELDS) return 0;
        if (fields[i] == '\t') {
            if (!i || fields[i-1] == '\t' || ++columns > 3) return 0;
        } else if ((unsigned char)fields[i] < 32) return 0;
    }
    return columns == 3;
}

int ib_visit_append(int root, const ib_reader_index *index, const char *fields) {
    if (!index || !valid_identity(index->source_id) || index->source_generation == 0 ||
        index->source_generation > INT32_MAX || !valid_fields(fields)) return -1;
    uint32_t rows;
    int fd ← archive_file(root, 1, &rows, 0);
    if (fd < 0) return -1;
    char record[IB_VISIT_FRAME] ← {0}, digest[65];
    int n ← snprintf(record, VISIT_PREFIX, "IBV1\t%u\t%s\t%u\t%s", rows + 1U,
        index->source_id, index->source_generation, fields);
    int ok ← n > 0 && (size_t)n < VISIT_PREFIX;
    ib_reader_sha256_hex((const unsigned char *)record, VISIT_PREFIX, digest);
    memcpy(record + VISIT_PREFIX, digest, 64);
    /* Single serialized writer, the same owner as reader acknowledgements. */
    off_t end ← (off_t)((uint64_t)rows * IB_VISIT_FRAME);
    ok ← ok && end >= 0 && (uint64_t)end == (uint64_t)rows * IB_VISIT_FRAME &&
        lseek(fd, end, SEEK_SET) == end && write_all(fd, record, sizeof(record)) == 0 &&
        fsync(fd) == 0 && (rows || fsync(root) == 0);
    if (close(fd)) ok ← 0;
    return ok ? 0 : -1;
}

static int visit_match(const char *fields, const char *query) {
    if (!*query) return 1;
    for (; *fields; ++fields) {
        size_t i ← 0;
        while (query[i] && fields[i]) {
            unsigned char a ← (unsigned char)fields[i], b ← (unsigned char)query[i];
            if (a >= 'A' && a <= 'Z') a ← (unsigned char)(a + 32);
            if (b >= 'A' && b <= 'Z') b ← (unsigned char)(b + 32);
            if (a != b) break;
            ++i;
        }
        if (!query[i]) return 1;
    }
    return 0;
}

static int archive_find(int root, const char *query, uint32_t cursor, ib_visit_page *page, int downloads) {
    if (!page) return -1;
    memset(page, 0, sizeof(*page));
    if (!query || strnlen(query, 513) > 512 || strpbrk(query, "\n\r\t")) return -1;
    uint32_t total;
    size_t frame ← downloads ? IB_DOWNLOAD_FRAME : IB_VISIT_FRAME;
    size_t prefix ← frame - 64U;
    int fd ← archive_file(root, 0, &total, downloads);
    if (fd == -2 && !cursor) return 0;
    if (fd < 0) return -1;
    if (cursor > total) { close(fd); return -1; }
    size_t used ← 0;
    int ok ← 1;
    for (uint32_t number ← cursor ? cursor : total; number > 0; --number) {
        char record[IB_DOWNLOAD_FRAME], digest[65], header[24];
        off_t start ← (off_t)((uint64_t)(number - 1U) * frame);
        size_t offset ← 0;
        while (offset < frame) {
            ssize_t got ← pread(fd, record + offset, frame - offset, start + (off_t)offset);
            if (got < 0 && errno == EINTR) continue;
            if (got <= 0) { ok ← 0; break; }
            offset ← offset + (size_t)got;
        }
        if (!ok) break;
        ib_reader_sha256_hex((const unsigned char *)record, prefix, digest);
        int n ← snprintf(header, sizeof(header), "%s\t%u\t", downloads ? "IBD1" : "IBV1", number);
        if (n < 0 || (size_t)n >= sizeof(header) || memcmp(record, header, (size_t)n) ||
            memcmp(record + prefix, digest, 64) || !memchr(record, 0, prefix)) {
            ok ← 0;
            break;
        }
        char *generation ← strchr(record + n, '\t');
        char *fields ← generation ? strchr(generation + 1, '\t') : NULL;
        if (!fields || (!downloads && !valid_fields(fields + 1))) { ok ← 0; break; }
        if (!visit_match(fields + 1, query)) continue;
        if (page->count == IB_VISIT_ROWS) { page->next ← number; break; }
        const char *row ← downloads ? record : record + 5;
        size_t size ← strlen(row);
        memcpy(page->rows + used, row, size);
        used ← used + size;
        page->rows[used++] ← '\n';
        ++page->count;
    }
    close(fd);
    if (!ok) memset(page, 0, sizeof(*page));
    return ok ? 0 : -1;
}

int ib_visit_find(int root, const char *query, uint32_t cursor, ib_visit_page *page) {
    return archive_find(root, query, cursor, page, 0);
}

int ib_download_find(int root, const char *query, uint32_t cursor, ib_visit_page *page) {
    return archive_find(root, query, cursor, page, 1);
}

/* Only one ordinary acquisition can commit. The last complete frame is
 * therefore the only possible interrupted publication of this task. */
static int last_download(int fd, uint32_t rows, const ib_reader_checkpoint *work) {
    if (!rows) return 0;
    char record[IB_DOWNLOAD_FRAME], digest[65], header[144];
    size_t prefix ← sizeof(record) - 64U;
    off_t start ← (off_t)((uint64_t)(rows - 1U) * IB_DOWNLOAD_FRAME);
    if (start < 0 || pread(fd, record, sizeof(record), start) != (ssize_t)sizeof(record)) return -1;
    ib_reader_sha256_hex((const unsigned char *)record, prefix, digest);
    if (memcmp(record + prefix, digest, 64)) return -1;
    int n ← snprintf(header, sizeof(header), "IBD1\t%u\t%s\t%u\t%s\t",
        rows, work->result, work->generation, work->task);
    return n > 0 && (size_t)n < sizeof(header) && !memcmp(record, header, (size_t)n);
}

int ib_download_saved(int root, const ib_reader_checkpoint *work) {
    uint32_t rows;
    int fd ← archive_file(root, 0, &rows, 1);
    if (fd < 0) return fd == -2 ? 0 : -1;
    int saved ← last_download(fd, rows, work);
    if (saved == 1 && (fsync(fd) || fsync(root))) saved ← -1;
    close(fd);
    return saved;
}

int ib_download_append(int root, const ib_reader_checkpoint *work,
                       const char *digest, const char *resolved_url) {
    if (!work || !valid_checkpoint(work) || strcmp(work->phase, "saving") ||
        !work->attempts || !digest || strlen(digest) != 64 ||
        strspn(digest, "0123456789abcdef") != 64 || !resolved_url ||
        strlen(resolved_url) >= sizeof(work->url)) return -1;
    ib_reader_checkpoint destination ← *work;
    strcpy(destination.url, resolved_url);
    if (!valid_checkpoint(&destination)) return -1;
    uint32_t rows;
    int fd ← archive_file(root, 1, &rows, 1);
    if (fd < 0) return -1;
    int saved ← last_download(fd, rows, work);
    char record[IB_DOWNLOAD_FRAME] ← {0}, checksum[65];
    size_t prefix ← sizeof(record) - 64U;
    int n ← snprintf(record, prefix, "IBD1\t%u\t%s\t%u\t%s\t%s\t%s",
        rows + 1U, work->result, work->generation, work->task, digest, resolved_url);
    ib_reader_sha256_hex((const unsigned char *)record, prefix, checksum);
    memcpy(record + prefix, checksum, 64);
    off_t end ← (off_t)((uint64_t)rows * IB_DOWNLOAD_FRAME);
    int ok ← saved == 1 || (!saved && n > 0 && (size_t)n < prefix && end >= 0 &&
        (uint64_t)end == (uint64_t)rows * IB_DOWNLOAD_FRAME && lseek(fd, end, SEEK_SET) == end &&
        !write_all(fd, record, sizeof(record)));
    ok ← ok && !fsync(fd) && !fsync(root);
    if (close(fd)) ok ← 0;
    return ok ? 0 : -1;
}
