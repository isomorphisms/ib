/* Host regression for an explicit Read while an automatic reopen is in flight.
 * Uses the reader's actual generation checks, private checkpoint and PFD.
 * The Android observer separately exercises tapping Read and screen contents. */
#define _GNU_SOURCE
#include "../native/android/ib_reader_investigation.h"
#include "../native/android/ib_reader_pfd.h"
#include <assert.h>
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

int main(int argc, char **argv) {
    assert(argc == 2 && mkdir(argv[1], 0700) == 0);
    int root ← open(argv[1], O_RDONLY | O_DIRECTORY | O_NOFOLLOW);
    assert(root >= 0);
    uint32_t restoring ← ib_reader_next_navigation(0, IB_READER_IDLE, IB_READER_RESTORE);
    uint32_t requested ← ib_reader_next_navigation(restoring, IB_READER_RESTORE, IB_READER_ACQUIRE);
    assert(restoring == 1 && requested == 2);
    assert(!ib_reader_next_navigation(restoring, IB_READER_RESTORE, IB_READER_RESTORE));
    assert(!ib_reader_next_navigation(restoring, IB_READER_RESTORE, IB_READER_RECOVER));
    assert(ib_reader_next_navigation(restoring, IB_READER_IDLE, IB_READER_RECOVER) == 2);
    for (int kind ← IB_READER_ACQUIRE; kind <= IB_READER_RECOVER; ++kind) {
        assert(ib_reader_next_navigation(restoring, IB_READER_ACQUIRE, kind) ==
            (kind == IB_READER_DESTINATION ? 2U : 0U));
        assert(!ib_reader_next_navigation(restoring, IB_READER_DESTINATION, kind));
        assert(!ib_reader_next_navigation(INT32_MAX, IB_READER_IDLE, kind));
    }
    /* The same HTTP worker handles newly committed and retained documents.
     * Browser and failure cases may never be handed to that layout path. */
    assert(ib_reader_worker_layout(0, 0, 0, 0));
    assert(!ib_reader_worker_layout(-1, 0, 0, 0));
    assert(!ib_reader_worker_layout(0, 1, 0, 0));
    assert(!ib_reader_worker_layout(0, 0, 1, 0));
    assert(!ib_reader_worker_layout(0, 0, 0, 1));

    ib_reader_checkpoint work ← {0}, prior;
    memset(work.task, 'a', 48);
    memset(work.result, 'b', 48);
    strcpy(work.url, "https://example.com/new-article");
    strcpy(work.attempt, "-");
    strcpy(work.phase, "planned");
    work.generation ← requested;
    assert(!ib_reader_plan(root, &work));
    assert(!ib_reader_checkpoint_read(root, &prior) && ib_reader_matches(&prior, &work));
    assert(!ib_reader_may_present(5, 5, restoring, requested));
    assert(ib_reader_may_present(5, 5, requested, requested));
    assert(!ib_reader_may_present(5, 6, requested, requested));
    assert(ib_reader_restore_before_notice(IB_READER_ACQUIRE, 1, IB_WORK_MANUAL, 0));
    assert(!ib_reader_restore_before_notice(IB_READER_ACQUIRE, 0, IB_WORK_MANUAL, 0));
    assert(!ib_reader_restore_before_notice(IB_READER_ACQUIRE, 1, IB_WORK_WAIT, 0));
    assert(!ib_reader_restore_before_notice(IB_READER_ACQUIRE, 1, IB_WORK_READY, 0));
    assert(!ib_reader_restore_before_notice(IB_READER_ACQUIRE, 1, IB_WORK_MANUAL, 1));
    assert(!ib_reader_restore_before_notice(IB_READER_RESTORE, 1, IB_WORK_MANUAL, 0));
    uint32_t fallback ← ib_reader_next_navigation(requested, IB_READER_IDLE, IB_READER_RESTORE);
    uint32_t newer ← ib_reader_next_navigation(fallback, IB_READER_RESTORE, IB_READER_ACQUIRE);
    assert(fallback == 3 && newer == 4 && ib_reader_may_present(5, 5, fallback, fallback));
    assert(!ib_reader_may_present(5, 5, fallback, newer));
    assert(!ib_reader_may_present(5, 6, fallback, fallback));
    puts("PASS failed replacement restores before reporting and yields to newer choices");

    ib_reader_source old;
    ib_reader_source_init(&old);
    ib_reader_source_want(&old, restoring);
    ib_reader_source_ticket ticket ← {"earlier", restoring, 3, ""};
    ib_reader_sha256_hex((const unsigned char *)"old", 3, ticket.sha256_hex);
    int fds[2];
    assert(!pipe(fds) && write(fds[1], "old", 3) == 3 && !close(fds[1]));
    ib_reader_source_want(&old, 0);
    assert(ib_reader_source_accept_fd(&old, &ticket, fds[0]) == IB_READER_PFD_STALE);
    assert(!old.bytes && !old.byte_count && !close(fds[0]));
    ib_reader_source_clear(&old);

    /* A real waiting read still owns the checkpoint during offline restore. */
    assert(!ib_reader_set_phase(root, &prior, "waiting"));
    uint32_t resuming ← ib_reader_next_navigation(requested, IB_READER_IDLE, IB_READER_RESTORE);
    uint32_t back ← ib_reader_next_navigation(resuming, IB_READER_RESTORE, IB_READER_DESTINATION);
    assert(resuming == 3 && back == 4);
    assert(!ib_reader_may_present(6, 6, resuming, back));
    assert(ib_reader_may_present(6, 6, back, back));
    ib_reader_checkpoint waiting;
    assert(!ib_reader_checkpoint_read(root, &waiting) && ib_reader_matches(&prior, &waiting));
    puts("PASS offline history supersedes resume without losing the waiting read");
    memset(work.task, 'c', 48);
    work.generation ← requested + 1;
    assert(ib_reader_plan(root, &work) != 0);
    assert(!ib_reader_checkpoint_read(root, &work) && ib_reader_matches(&prior, &work));
    ib_reader_checkpoint next ← work;
    memset(next.task, 'd', 48);
    memset(next.result, 'e', 48);
    strcpy(next.phase, "planned");
    strcpy(next.url, "https://example.com/next");
    next.generation ← back + 1;
    assert(ib_reader_save_download(root, &work, ticket.sha256_hex, work.url, "available"));
    assert(ib_reader_plan(root, &next));
    memset(work.attempt, 'c', 48);
    work.attempts ← 1;
    strcpy(work.phase, "committed");
    assert(!ib_reader_checkpoint_write(root, &work));
    assert(ib_reader_plan(root, &next));
    assert(ib_reader_save_download(root, &work, ticket.sha256_hex, work.url, "presented"));
    assert(!mkdirat(root, "reader-downloads", 0700));
    assert(ib_reader_save_download(root, &work, ticket.sha256_hex, work.url, "available"));
    assert(!strcmp(work.phase, "saving"));
    assert(ib_reader_plan(root, &next));
    assert(!unlinkat(root, "reader-downloads", AT_REMOVEDIR));
    /* Simulate a stop between download publication and checkpoint release. */
    assert(!ib_download_append(root, &work, ticket.sha256_hex, work.url));
    assert(ib_download_saved(root, &work) == 1 && !ib_download_saved(root, &next));
    assert(!ib_reader_save_download(root, &work, ticket.sha256_hex, work.url, "available"));
    assert(!ib_reader_pending(&work) && !strcmp(work.phase, "available"));
    assert(!ib_reader_plan(root, &next));
    assert(ib_reader_save_download(root, &work, ticket.sha256_hex, work.url, "available"));
    ib_visit_page page;
    assert(!ib_visit_find(root, "", 0, &page) && !page.count);
    assert(!ib_download_find(root, "ARTICLE", 0, &page) && page.count == 1 && !page.next);
    assert(strstr(page.rows, work.task) && strstr(page.rows, work.result) &&
        strstr(page.rows, work.url) && strstr(page.rows, ticket.sha256_hex));
    assert(!ib_reader_set_phase(root, &next, "cancelled"));
    assert(ib_reader_save_download(root, &next, ticket.sha256_hex, next.url, "available"));
    assert(!ib_download_find(root, "", 0, &page) && page.count == 1);
    puts("PASS hidden receipt frees Read without a visit, waiting and cancelled work fenced");
    assert(!close(root));
    puts("PASS explicit Read during restore, late PFD and presentation refused, waiting read protected");
    return 0;
}
