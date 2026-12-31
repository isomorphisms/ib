#ifndef IB_ADMIN_TRANSACTION_H
#define IB_ADMIN_TRANSACTION_H

/* Issue #100: browser-owned, non-secret administrative mutation journal.
 * This is an action journal, not a credential vault or another source store.
 * The existing Arena owner must admit/read back ordinary source results.
 * All operations are fail-closed. The caller owns the authentication and
 * actual browser/renderer boundary; page text may not authorize an action. */

#include <stdint.h>

#define IB_ADMIN_TASK_CAP 48
#define IB_ADMIN_LABEL_CAP 48
#define IB_ADMIN_OPERATION_CAP 64
#define IB_ADMIN_MAX_EVENTS 64

typedef enum {
    IB_ADMIN_NEW = 0,
    IB_ADMIN_DRAFT = 1,
    IB_ADMIN_PREPARED = 2,
    IB_ADMIN_MAY_HAVE_APPLIED = 3,
    IB_ADMIN_OBSERVED_APPLIED = 4,
    IB_ADMIN_UNRESOLVED_WEB_WRITES = 5
} ib_admin_phase;

typedef struct {
    int directory_fd; /* owned openat() capability; never renderer-owned */
    uint32_t revision;
    uint32_t opened_at;
    /* Volatile duplicate suppression for the ORIGINAL live renderer only.
     * No address or digest is written into the journal. */
    char destinations[IB_ADMIN_MAX_EVENTS][65];
    ib_admin_phase phase;
    char ordinary_label[IB_ADMIN_LABEL_CAP + 1];
    char operation_id[IB_ADMIN_OPERATION_CAP + 1];
} ib_admin_transaction;

/* app_files_directory must be the trusted app-private Context.getFilesDir().
 * task_id is an IB-minted opaque identity, not a URL or user input.
 * Create/open 0700 action-journal directory without symlink traversal.
 * A missing, corrupted, out-of-order or partial event refuses recovery. */
int ib_admin_open(ib_admin_transaction *transaction, const char *app_files_directory,
                  const char *task_id);
/* Borrow the private Longview state descriptor. Only the selected original
 * renderer may append observations. A reopened unresolved journal is read-only. */
int ib_admin_open_at(ib_admin_transaction *transaction, int state_directory,
                     const char *task_id);
/* Recovery never creates a missing journal. Inspect existing journals with
 * the same replay rules as the active renderer, without changing its handle. */
int ib_admin_recover_at(ib_admin_transaction *transaction, int state_directory,
                        const char *task_id);
/* A constant-space projection of other unresolved tasks. Empty cursor starts
 * at the first ID. Advance in byte order with wraparound, excluding selected.
 * 0 complete, 1 partial (some journals unavailable), -1 scan unavailable.
 * A partial scan can still return a valid task. Empty output means none read. */
int ib_admin_next_unresolved_at(int state_directory, const char *selected,
    const char *after, char task[IB_ADMIN_TASK_CAP + 1], unsigned *count);
int ib_admin_before_web_write(ib_admin_transaction *transaction, const char *destination_sha256);
int ib_admin_unresolved(const ib_admin_transaction *transaction);
void ib_admin_close(ib_admin_transaction *transaction);

/* Only a strictly allowlisted, ordinary label is checkpointed.
 * Passwords, cookies, API keys, verification codes, URLs and form bodies
 * are not accepted by this API. The checked caller chooses the field. */
int ib_admin_checkpoint_label(ib_admin_transaction *transaction, const char *ordinary_label);

/* Prepared intent is durable BEFORE any mutation. The opaque operation ID
 * must not itself be a secret. There is no implicit authorization: the
 * browser-owned UI must require explicit user approval before dispatch. */
int ib_admin_prepare(ib_admin_transaction *transaction, const char *operation_id);

/* Durable MAY_HAVE_APPLIED precedes the HTTP POST. Crash, timeout, app switch
 * or lost response may NOT cause a second dispatch, even if the first POST
 * never reached the server. No automatic transitions out of this phase. */
int ib_admin_mark_may_have_applied(ib_admin_transaction *transaction);
int ib_admin_can_dispatch(const ib_admin_transaction *transaction);

/* ONLY after an independently authenticated read-after-write observation
 * binds the same operation ID. A page-supplied success string is insufficient.
 * The returned one-time secret is NEVER passed to this API or persisted. */
int ib_admin_observe_applied(ib_admin_transaction *transaction, const char *operation_id);

const char *ib_admin_phase_name(ib_admin_phase phase);

#endif
