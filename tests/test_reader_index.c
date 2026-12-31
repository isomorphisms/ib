/* Real ordinary-file metadata owner with compiled write/sync/rename faults.
 * No simulated Arena publication or Android/physical claim is made here. */
#define _GNU_SOURCE
#include "ib_reader_index.h"
#include "ib_reader_pfd.h"
#include <assert.h>
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

enum fault { NONE, SHORT_WRITES, FULL, PARTIAL_FULL, FILE_SYNC, DIRECTORY_SYNC, RENAME_DENIED };
static enum fault fault;
static unsigned writes;
ssize_t __real_write(int, const void *, size_t);
int __real_fsync(int);
int __real_renameat(int, const char *, int, const char *);
ssize_t __wrap_write(int fd, const void *bytes, size_t size) {
    if (fault == FULL || (fault == PARTIAL_FULL && writes++ > 0)) { errno = ENOSPC; return -1; }
    if (fault == SHORT_WRITES && size > 7) size = 7;
    if (fault == PARTIAL_FULL && size > 3) size = 3;
    return __real_write(fd, bytes, size);
}
int __wrap_fsync(int fd) {
    struct stat s;
    assert(fstat(fd, &s) == 0);
    if ((fault == FILE_SYNC && S_ISREG(s.st_mode)) || (fault == DIRECTORY_SYNC && S_ISDIR(s.st_mode))) {
        errno = EIO; return -1;
    }
    return __real_fsync(fd);
}
int __wrap_renameat(int oldfd, const char *old, int newfd, const char *name) {
    if (fault == RENAME_DENIED) { errno = EACCES; return -1; }
    return __real_renameat(oldfd, old, newfd, name);
}

static ib_reader_index occurrence(const char *identity, unsigned generation) {
    ib_reader_index result = {0};
    assert(strlen(identity) < sizeof(result.source_id));
    strcpy(result.source_id, identity);
    result.source_generation = generation;
    int n = snprintf(result.journal, sizeof(result.journal), "IBH1\n0\n%s\t%u\n", identity, generation);
    assert(n > 0 && (size_t)n < sizeof(result.journal));
    return result;
}
static void current(int root, const char *identity, unsigned generation, int previous) {
    ib_reader_index observed;
    assert(ib_reader_index_read(root, 0, &observed) == 0);
    assert(!strcmp(observed.source_id, identity));
    assert(observed.source_generation == generation);
    assert(observed.previous == previous);
}
static void leaf(int root, const char *name, const char *bytes, size_t size) {
    int fd = openat(root, name, O_WRONLY | O_TRUNC | O_CREAT | O_CLOEXEC | O_NOFOLLOW, 0600);
    assert(fd >= 0);
    assert(__real_write(fd, bytes, size) == (ssize_t)size);
    assert(close(fd) == 0);
}

static void checkpoint_matches(int root, const ib_reader_checkpoint *expected) {
    ib_reader_checkpoint found;
    assert(ib_reader_checkpoint_read(root, &found) == 0);
    assert(!strcmp(found.task, expected->task) && !strcmp(found.result, expected->result));
    assert(!strcmp(found.attempt, expected->attempt) && !strcmp(found.url, expected->url));
    assert(found.generation == expected->generation && found.attempts == expected->attempts);
    assert(!strcmp(found.phase, expected->phase));
}

static void checkpoint_refused(int root, const ib_reader_checkpoint *replacement) {
    ib_reader_checkpoint found;
    memset(&found, 0xab, sizeof(found));
    assert(ib_reader_checkpoint_read(root, &found) == -1);
    for (size_t i = 0; i < sizeof(found); ++i) assert(((unsigned char *)&found)[i] == 0);
    assert(ib_reader_checkpoint_write(root, replacement) == -1);
}

static void checkpoint_cases(int root) {
    puts("STAGE investigation roundtrip and interruption before and after rename");
    ib_reader_checkpoint planned = {0};
    assert(ib_reader_checkpoint_read(root, &planned) == 1);
    memset(planned.task, 'a', 48);
    memset(planned.result, 'b', 48);
    strcpy(planned.attempt, "-");
    planned.generation = 701;
    strcpy(planned.phase, "planned");
    strcpy(planned.url, "https://example.org/held#part2");
    fault = SHORT_WRITES;
    mode_t previous_mask = umask(0777);
    assert(ib_reader_checkpoint_write(root, &planned) == 0);
    umask(previous_mask);
    fault = NONE;
    checkpoint_matches(root, &planned);
    ib_reader_checkpoint running = planned;
    strcpy(running.phase, "running");
    memset(running.attempt, '9', 48);
    running.attempts = 1;
    const enum fault faults[] = {FULL, PARTIAL_FULL, FILE_SYNC, RENAME_DENIED};
    for (size_t i = 0; i < sizeof(faults)/sizeof(faults[0]); ++i) {
        fault = faults[i]; writes = 0;
        assert(ib_reader_checkpoint_write(root, &running) == -1);
        fault = NONE;
        checkpoint_matches(root, &planned);
    }
    fault = DIRECTORY_SYNC;
    assert(ib_reader_checkpoint_write(root, &running) == -1);
    fault = NONE;
    checkpoint_matches(root, &running);
    ib_reader_checkpoint download = running;
    strcpy(download.phase, "saving");
    char content[65];
    ib_reader_sha256_hex((const unsigned char *)"page", 4, content);
    ib_visit_page downloads;
    fault = PARTIAL_FULL;
    writes = 0;
    assert(ib_download_append(root, &download, content, download.url) == -1);
    fault = NONE;
    assert(!ib_download_find(root, "", 0, &downloads) && !downloads.count);
    fault = FILE_SYNC;
    assert(ib_download_append(root, &download, content, download.url) == -1);
    fault = NONE;
    assert(!ib_download_append(root, &download, content, download.url));
    assert(!ib_download_find(root, "", 0, &downloads) && downloads.count == 1);
    for (unsigned i = 1; i <= IB_VISIT_ROWS; ++i) {
        download.generation++;
        download.task[0] = (char)('0' + i);
        assert(!ib_download_append(root, &download, content, download.url));
    }
    assert(!ib_download_find(root, "", 0, &downloads) && downloads.count == IB_VISIT_ROWS && downloads.next == 1);
    assert(!ib_download_find(root, "", 1, &downloads) && downloads.count == 1 && !downloads.next);
    assert(!unlinkat(root, "reader-downloads", 0));
    ib_reader_checkpoint maximum = running;
    maximum.attempts = maximum.generation = INT32_MAX;
    strcpy(maximum.phase, "cancelled");
    memset(maximum.url + 20, 'x', sizeof(maximum.url) - 21);
    assert(ib_reader_checkpoint_write(root, &maximum) == 0);
    checkpoint_matches(root, &maximum);
    maximum.url[2048] = 'x';
    assert(ib_reader_checkpoint_write(root, &maximum) == -1);
    maximum = running;
    maximum.attempts = 0;
    assert(ib_reader_checkpoint_write(root, &maximum) == -1);
    maximum = running;
    maximum.task[48] = 'x';
    assert(ib_reader_checkpoint_write(root, &maximum) == -1);
    puts("STAGE investigation unsafe paths and malformed checkpoints fail closed");
    assert(linkat(root, "investigation", root, "alias", 0) == 0);
    checkpoint_refused(root, &planned);
    assert(unlinkat(root, "alias", 0) == 0);
    assert(fchmodat(root, "investigation", 0700, 0) == 0);
    checkpoint_refused(root, &planned);
    assert(fchmodat(root, "investigation", 0600, 0) == 0);
    assert(unlinkat(root, "investigation", 0) == 0);
    assert(symlinkat("last-source", root, "investigation") == 0);
    checkpoint_refused(root, &planned);
    assert(unlinkat(root, "investigation", 0) == 0);
    assert(ib_reader_checkpoint_write(root, &running) == 0);
    int fd = openat(root, "investigation", O_RDWR | O_CLOEXEC | O_NOFOLLOW);
    assert(fd >= 0 && pwrite(fd, "c", 1, 8) == 1 && close(fd) == 0);
    checkpoint_refused(root, &planned);
    char bytes[2400] = {0}, digest[65];
    leaf(root, "investigation", bytes, sizeof(bytes));
    checkpoint_refused(root, &planned);
    leaf(root, "investigation", "IBWORK1\n", 8);
    checkpoint_refused(root, &planned);
    /* These have valid digests. The structural checks must refuse them. */
    const char *bad[] = {
        "-\n0\n0\nplanned\nhttps://example.org/\n",
        "-\n02\n0\nplanned\nhttps://example.org/\n",
        "-\n1\n2147483648\nwaiting\nhttps://example.org/\n",
        "-\n1\n1\nrunning\nhttps://example.org/\n",
        "-\n1\n0\nretry\nhttps://example.org/\n",
        "-\n1\n0\nplanned\nfile:///data/\n",
        "-\n1\n0\nplanned\nhttps://name@example.org/\n",
        "-\n1\n0\nplanned\nhttps://example.org/ two\n",
        "-\n1\n0\nplanned\nhttps://example.org/\nextra\n",
        "0123456789abcdef0123456789abcdef0123456789abcdef0\n1\n1\nrunning\nhttp://example.org/\n"
    };
    for (size_t i = 0; i < sizeof(bad)/sizeof(bad[0]); ++i) {
        int n = snprintf(bytes, sizeof(bytes), "IBWORK1\n%s\n%s\n%s", planned.task, planned.result, bad[i]);
        assert(n > 0 && (size_t)n + 65U < sizeof(bytes));
        ib_reader_sha256_hex((unsigned char *)bytes, (size_t)n, digest);
        memcpy(bytes + n, digest, 64);
        bytes[n + 64] = '\n';
        leaf(root, "investigation", bytes, (size_t)n + 65U);
        checkpoint_refused(root, &planned);
    }
    current(root, "legacy", 1, 0);
    puts("PASS independent investigation checkpoint durability, bounds and refusal");
}

static void visit_cases(int root) {
    ib_visit_page page ← {0};
    ib_reader_index a ← occurrence("A", 1), b ← occurrence("B", 2), c ← occurrence("C", 3);
    const char *moon ← "Same title\thttps://harbor.example/\tOld verse 東京";
    assert(!ib_visit_find(root, "", 0, &page) && page.count == 0);
    assert(!ib_visit_append(root, &a, "Other\thttps://other.example/\tIntroduction"));
    assert(!ib_visit_append(root, &b, moon));
    assert(!ib_visit_append(root, &c, "Same title\thttps://second.example/\tNew verse"));
    for (unsigned i ← 0; i < 131; ++i) {
        ib_reader_index newer ← occurrence("B", 4 + i);
        assert(!ib_visit_append(root, &newer, "More\thttps://later.example/\tNew revision"));
    }
    for (unsigned i ← 0; i < 3; ++i) {
        const char *query ← i == 0 ? "HARBOR" : i == 1 ? "old VERSE" : "東京";
        assert(!ib_visit_find(root, query, 0, &page) && page.count == 1 && !page.next);
        assert(!strcmp(page.rows, "2\tB\t2\tSame title\thttps://harbor.example/\tOld verse 東京\n"));
    }
    assert(!ib_visit_find(root, "same title", 0, &page) && page.count == 2);
    assert(!strncmp(page.rows, "3\tC\t3\t", 6) && strstr(page.rows, "\n2\tB\t2\t"));
    uint32_t cursor ← 0, counted ← 0;
    do {
        assert(!ib_visit_find(root, "", cursor, &page));
        assert(page.count && page.count <= IB_VISIT_ROWS && (!cursor || page.next < cursor));
        counted ← counted + page.count;
        cursor ← page.next;
    } while (cursor);
    assert(counted == 134);
    assert(ib_visit_append(root, &a, "title\tsite\ttext\nforged") == -1);
    fault ← PARTIAL_FULL;
    writes ← 0;
    assert(ib_visit_append(root, &b, moon) == -1);
    fault ← NONE;
    assert(!ib_visit_find(root, "harbor", 0, &page) && page.count == 1);
    assert(!ib_visit_append(root, &b, moon));
    assert(!ib_visit_find(root, "harbor", 0, &page) && page.count == 2);
    assert(!strncmp(page.rows, "135\tB\t2\t", 8));
    assert(!linkat(root, "reader-visits", root, "visit-alias", 0));
    assert(ib_visit_find(root, "harbor", 0, &page) == -1 && !page.count && !*page.rows);
    assert(!unlinkat(root, "visit-alias", 0));
    assert(!fchmodat(root, "reader-visits", 0644, 0));
    assert(ib_visit_find(root, "", 0, &page) == -1);
    assert(!fchmodat(root, "reader-visits", 0600, 0));
    int fd ← openat(root, "reader-visits", O_RDWR | O_CLOEXEC | O_NOFOLLOW);
    assert(fd >= 0 && pwrite(fd, "x", 1, IB_VISIT_FRAME + 10) == 1 && !close(fd));
    assert(ib_visit_find(root, "harbor", 0, &page) == -1 && !page.count && !*page.rows);
    current(root, "legacy", 1, 0);
    puts("PASS 135 archived visits, repeated generations, pagination, torn tail, unsafe files and corruption");
}

static void passage_cases(int root) {
    ib_reader_passage outer = {"paper", 5, 1234, 17}, inner = {"notes", 2, 0, 1}, loaded;
    assert(ib_reader_passage_read(root, "paper", 5, &loaded) == 1);
    assert(ib_reader_passage_write(root, &outer) == 0);
    assert(ib_reader_passage_write(root, &inner) == 0);
    assert(ib_reader_passage_read(root, "paper", 6, &loaded) == 1);
    assert(ib_reader_passage_read(root, "notes", 2, &loaded) == 0);
    assert(loaded.codepoint == 0 && loaded.block == 1);
    assert(ib_reader_passage_read(root, "../secret", 5, &loaded) < 0);
    assert(ib_reader_passage_read(root, "paper", 5, &loaded) == 0);
    assert(loaded.codepoint == 1234 && loaded.block == 17);
    fault = FILE_SYNC;
    outer.codepoint = 4567;
    assert(ib_reader_passage_write(root, &outer) < 0);
    fault = NONE;
    assert(ib_reader_passage_read(root, "paper", 5, &loaded) == 0 && loaded.codepoint == 1234);
    assert(ib_reader_passage_write(root, &outer) == 0);
    assert(ib_reader_passage_read(root, "paper", 5, &loaded) == 0 && loaded.codepoint == 4567);
    assert(renameat(root, "passage.paper.5", root, "passage.paper.6") == 0);
    assert(ib_reader_passage_read(root, "paper", 6, &loaded) < 0 && !loaded.block);
    assert(symlinkat("last-source", root, "passage.paper.5") == 0);
    assert(ib_reader_passage_write(root, &outer) < 0);
    int fd = openat(root, "passage.notes.2", O_RDWR | O_CLOEXEC | O_NOFOLLOW);
    assert(fd >= 0 && pwrite(fd, "X", 1, 1) == 1 && close(fd) == 0);
    assert(ib_reader_passage_read(root, "notes", 2, &loaded) < 0 && !loaded.block);
    current(root, "legacy", 1, 0);
    puts("PASS reader passage nesting, generation identity, restart and faults");
}

int main(void) {
    setvbuf(stdout, NULL, _IONBF, 0);
    char directory[] = "/tmp/ib-reader-index-test.XXXXXX";
    assert(mkdtemp(directory));
    int root = open(directory, O_RDONLY | O_CLOEXEC | O_DIRECTORY | O_NOFOLLOW);
    assert(root >= 0 && fchmod(root, 0700) == 0);
    ib_reader_index observed;
    assert(ib_reader_index_read(root, 0, &observed) == 1);
    ib_reader_index first = occurrence("first", 1), second = occurrence("second", 2), third = occurrence("third", 3);
    puts("STAGE index short-write completion");
    fault = SHORT_WRITES;
    assert(ib_reader_index_publish(root, &first) == 0);
    fault = NONE;
    current(root, "first", 1, 0);
    assert(ib_reader_index_publish(root, &second) == 0);
    assert(ib_reader_index_read(root, 1, &observed) == 0 && !strcmp(observed.source_id, "first"));
    puts("STAGE index no-space interrupted-write sync and rename refusal");
    const enum fault faults[] = {FULL, PARTIAL_FULL, FILE_SYNC, RENAME_DENIED};
    for (size_t i = 0; i < sizeof(faults)/sizeof(faults[0]); ++i) {
        fault = faults[i]; writes = 0;
        assert(ib_reader_index_publish(root, &third) == -1);
        fault = NONE;
        current(root, "second", 2, 0);
    }
    puts("STAGE index digest refusal and previous recovery");
    int fd = openat(root, "last-source", O_RDWR | O_CLOEXEC | O_NOFOLLOW);
    assert(fd >= 0);
    /* Change a valid generation without repairing its full-prefix SHA. */
    char changed = '3';
    assert(pwrite(fd, &changed, 1, 8 + (off_t)strlen("second") + 1) == 1);
    assert(close(fd) == 0);
    assert(ib_reader_index_read(root, 0, &observed) == 0);
    assert(observed.previous == 1 && !strcmp(observed.source_id, "first") && observed.source_generation == 1);
    observed.journal[0] = 'I';
    assert(ib_reader_index_publish(root, &observed) == 0);
    current(root, "first", 1, 0);
    assert(ib_reader_index_publish(root, &second) == 0);
    puts("STAGE index unsafe aliases and permissions refused");
    assert(linkat(root, "last-source", root, "alias", 0) == 0);
    current(root, "first", 1, 1);
    assert(ib_reader_index_publish(root, &third) == -1);
    assert(unlinkat(root, "alias", 0) == 0);
    assert(fchmodat(root, "last-source", 0644, 0) == 0);
    current(root, "first", 1, 1);
    assert(ib_reader_index_publish(root, &third) == -1);
    assert(fchmodat(root, "last-source", 0600, 0) == 0);
    assert(renameat(root, "last-source", root, "saved") == 0);
    assert(symlinkat("last-source.previous", root, "last-source") == 0);
    current(root, "first", 1, 1);
    assert(ib_reader_index_publish(root, &third) == -1);
    assert(unlinkat(root, "last-source", 0) == 0);
    assert(renameat(root, "saved", root, "last-source") == 0);
    assert(fchmod(root, 0755) == 0);
    assert(ib_reader_index_read(root, 0, &observed) == -1);
    assert(ib_reader_index_publish(root, &third) == -1);
    assert(fchmod(root, 0700) == 0);
    puts("STAGE index directory sync failure is an uncertain commit");
    /* Keep the same body occurrence, change only the opaque cursor journal.
     * A failure after backup rename leaves current intact. If the head rename
     * already happened, both complete digests still verify independently. */
    first.previous = 1;
    fault = DIRECTORY_SYNC;
    assert(ib_reader_index_publish(root, &first) == -1);
    fault = NONE;
    current(root, "first", 1, 0);
    assert(ib_reader_index_read(root, 1, &observed) == 0 && !strcmp(observed.source_id, "first"));
    puts("STAGE index torn metadata and unpublished temporary ignored");
    leaf(root, "last-source", "torn", 4);
    leaf(root, "last-source.new.unpublished", "not a committed head", 20);
    current(root, "first", 1, 1);
    leaf(root, "last-source.previous", "torn", 4);
    memset(&observed, 0xab, sizeof(observed));
    assert(ib_reader_index_read(root, 0, &observed) == -1);
    for (size_t i = 0; i < sizeof(observed); ++i) assert(((unsigned char *)&observed)[i] == 0);
    puts("STAGE index legacy migration");
    char legacy[200], digest[65];
    int count = snprintf(legacy, sizeof(legacy), "IBLAST1\nlegacy\n1\n");
    ib_reader_sha256_hex((unsigned char *)legacy, (size_t)count, digest);
    memcpy(legacy + count, digest, 64); legacy[count + 64] = '\n';
    leaf(root, "last-source", legacy, (size_t)count + 65U);
    assert(ib_reader_index_read(root, 0, &observed) == 0 && !strcmp(observed.source_id, "legacy") && !observed.journal[0]);
    ib_reader_index migrated = occurrence("legacy", 1);
    assert(ib_reader_index_publish(root, &migrated) == 0);
    assert(ib_reader_index_read(root, 0, &observed) == 0 && !strcmp(observed.journal, migrated.journal));
    assert(ib_reader_index_read(root, 1, &observed) == 0 && !observed.journal[0]);
    checkpoint_cases(root);
    visit_cases(root);
    passage_cases(root);
    close(root);
    puts("PASS actual reader index durability faults and previous-head recovery");
    return 0;
}
