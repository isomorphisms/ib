/* File and Binder adapter for IB.Reader.Investigation. The private Arena
 * receipt is the commit point. A successful RPC is never a substitute. */
#define _GNU_SOURCE
#include "ib_reader_investigation.h"
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

/* A launch or resume can still be preparing the old page when the user
 * presses Read, Back or Forward. A saved attempt may run when idle but
 * must never preempt a selection. An explicit local destination may take
 * the screen while the earlier acquisition retains its own checkpoint. */
uint32_t ib_reader_next_navigation(uint32_t selected, int active, int requested) {
    if (selected >= INT32_MAX || requested < IB_READER_ACQUIRE || requested > IB_READER_RECOVER) return 0;
    int explicit_selection ← requested == IB_READER_ACQUIRE || requested == IB_READER_DESTINATION;
    int local_during_read ← active == IB_READER_ACQUIRE && requested == IB_READER_DESTINATION;
    if (active != IB_READER_IDLE && !(explicit_selection && active == IB_READER_RESTORE) &&
        !local_during_read) return 0;
    return selected + 1U;
}

/* A failed transport can exhaust the automatic attempts before the user
 * ever saw the old page. Restore only the committed selection, never the
 * manual network request. A waiting read has its own recovery path. */
int ib_reader_restore_before_notice(int kind, int replaced_restore, int outcome, int storage_full) {
    return kind == IB_READER_ACQUIRE && replaced_restore && outcome == IB_WORK_MANUAL && !storage_full;
}

int ib_reader_worker_layout(int result, int is_dom, int needs_browser, int browser_started) {
    return result == 0 && !is_dom && !needs_browser && !browser_started;
}

int ib_reader_may_present(uint64_t original_epoch, uint64_t attached_epoch,
                          uint32_t original_navigation, uint32_t selected_navigation) {
    return original_epoch && original_epoch == attached_epoch &&
        original_navigation && original_navigation == selected_navigation;
}

int ib_reader_pending(const ib_reader_checkpoint *work) {
    return strcmp(work->phase, "cancelled") && strcmp(work->phase, "presented") &&
        strcmp(work->phase, "refused") && strcmp(work->phase, "available");
}

int ib_reader_matches(const ib_reader_checkpoint *a, const ib_reader_checkpoint *b) {
    return a->generation == b->generation && a->attempts == b->attempts &&
        !strcmp(a->task, b->task) && !strcmp(a->result, b->result) &&
        !strcmp(a->url, b->url) && !strcmp(a->attempt, b->attempt) &&
        !strcmp(a->phase, b->phase);
}

int ib_reader_set_phase(int root, ib_reader_checkpoint *work, const char *phase) {
    ib_reader_checkpoint current;
    if (ib_reader_checkpoint_read(root, &current) != 0 ||
        !ib_reader_matches(&current, work) || !ib_reader_pending(work) ||
        strlen(phase) >= sizeof(current.phase)) return -1;
    if (!strcmp(work->phase, phase)) return 0;
    strcpy(current.phase, phase);
    if (ib_reader_checkpoint_write(root, &current) != 0) return -1;
    *work = current;
    return 0;
}

int ib_reader_save_download(int root, ib_reader_checkpoint *work, const char *digest,
                            const char *url, const char *phase) {
    ib_reader_checkpoint current;
    if (strcmp(phase, "available") || ib_reader_checkpoint_read(root, &current) ||
        !ib_reader_matches(&current, work) ||
        (strcmp(work->phase, "committed") && strcmp(work->phase, "saving")) ||
        ib_reader_set_phase(root, work, "saving") || ib_download_append(root, work, digest, url))
        return -1;
    return ib_reader_set_phase(root, work, phase);
}

int ib_reader_plan(int root, const ib_reader_checkpoint *work) {
    ib_reader_checkpoint prior;
    int status = ib_reader_checkpoint_read(root, &prior);
    /* A fresh explicit read may supersede an exhausted observation. It
     * must never silently discard an eligible or waiting attempt. */
    if (status < 0 || (!status && ib_reader_pending(&prior) && strcmp(prior.phase, "manual")) ||
        strcmp(work->phase, "planned") || work->attempts || strcmp(work->attempt, "-")) return -1;
    return ib_reader_checkpoint_write(root, work);
}

/* Existence only prevents redispatch. Opening, hashing and validating the
 * source still go through the canonical Arena owner before presentation. */
static int presence(int root, const char *dir, const char *name, int directory) {
    int fd = openat(root, dir, O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
    if (fd < 0) return -1;
    struct stat st;
    int result = -1;
    if (fstatat(fd, name, &st, AT_SYMLINK_NOFOLLOW) == 0) {
        if (directory ? S_ISDIR(st.st_mode) : S_ISREG(st.st_mode)) result = 1;
    } else if (errno == ENOENT) result = 0;
    close(fd);
    return result;
}

static int pause_read(int root, ib_reader_checkpoint *work, int waiting) {
    if (ib_reader_set_phase(root, work, waiting ? "waiting" : "manual")) return IB_WORK_ERROR;
    return waiting ? IB_WORK_WAIT : IB_WORK_MANUAL;
}

enum { OBSERVE_AUTHORITY = 4, DISPATCH_ATTEMPT = 5 };

static int advance(const ib_reader_driver *driver, ib_reader_checkpoint *work, int authority) {
    ib_reader_checkpoint current;
    int root = driver->root;
    if (ib_reader_checkpoint_read(root, &current)) return IB_WORK_ERROR;
    if (!ib_reader_matches(&current, work) || !ib_reader_pending(&current)) return IB_WORK_STALE;
    if (!strcmp(current.phase, "manual")) return IB_WORK_MANUAL;
    char name[56];
    snprintf(name, sizeof(name), "%s.tsv", current.result);
    int receipt = presence(root, "receipts", name, 0);
    if (receipt == 1 && driver->accept(driver->context, &current, work) == 1) {
        if (!strcmp(current.phase, "saving")) return IB_WORK_READY;
        return ib_reader_set_phase(root, work, "committed") ? IB_WORK_ERROR : IB_WORK_READY;
    }
    if (!strcmp(current.phase, "saving")) return IB_WORK_ERROR;
    /* An interrupted Arena append may already have allocated bytes. Do not
     * create a second source identity to get around its permanent claim. */
    if (receipt != 0 || !strcmp(work->phase, "committed") ||
        presence(root, "locks", work->result, 1) != 0) return pause_read(root, work, 0);
    if (authority < 0) return OBSERVE_AUTHORITY;
    int next = driver->next(driver->context, work, authority);
    if (next <= 0) return pause_read(root, work, next == 0);
    if (!authority || (uint32_t)next != work->attempts + 1U ||
        driver->mint(current.attempt) || !strcmp(current.attempt, work->attempt) ||
        !strcmp(current.attempt, work->task) || !strcmp(current.attempt, work->result))
        return IB_WORK_ERROR;
    strcpy(current.phase, "running");
    current.attempts = (uint32_t)next;
    if (ib_reader_checkpoint_write(root, &current)) return IB_WORK_ERROR;
    *work = current;
    return DISPATCH_ATTEMPT;
}

int ib_reader_run(const ib_reader_driver *driver, ib_reader_checkpoint *work) {
    int authorized = -1;
    for (;;) {
        pthread_mutex_lock(driver->lock);
        int step = advance(driver, work, authorized);
        pthread_mutex_unlock(driver->lock);
        if (step == OBSERVE_AUTHORITY) authorized = driver->authorized(driver->context) == 1;
        else if (step == DISPATCH_ATTEMPT) {
            driver->dispatch(driver->context, work);
            /* The callback returns only after permanently revoking its
             * ingress. Reconcile even when the reply was lost. */
            authorized = -1;
        } else return step;
    }
}
