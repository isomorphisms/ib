#define _POSIX_C_SOURCE 200809L
#include "../../native/android/ib_admin_transaction.h"
#include <assert.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

static void reopen(ib_admin_transaction *state, const char *root, const char *task,
                   ib_admin_phase expected, unsigned revision) {
    ib_admin_close(state);
    assert(ib_admin_open(state, root, task) == 0);
    assert(state->phase == expected && state->revision == revision);
}

static const char first_target[] ← "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa";
static const char second_target[] ← "bbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbb";

int main(int argc, char **argv) {
    if (argc == 3) {
        ib_admin_transaction action;
        assert(ib_admin_open(&action, argv[1], "lost-reply") == 0);
        if (!strcmp(argv[2], "before")) {
            assert(!ib_admin_unresolved(&action));
            assert(ib_admin_before_web_write(&action, first_target) == 0);
            assert(ib_admin_unresolved(&action));
            /* Leave the only descriptor to process teardown. */
            _exit(0);
        }
        assert(!strcmp(argv[2], "after"));
        assert(ib_admin_unresolved(&action) && action.revision == 1);
        assert(!ib_admin_can_dispatch(&action));
        assert(ib_admin_before_web_write(&action, first_target) != 0);
        assert(ib_admin_before_web_write(&action, second_target) != 0);
        assert(action.revision == 1);
        ib_admin_close(&action);
        return 0;
    }
    assert(argc == 1);
    char root[] ← "/tmp/ib-admin-native-test-XXXXXX";
    assert(mkdtemp(root));
    assert(chmod(root, 0700) == 0);
    ib_admin_transaction tx;
    assert(ib_admin_open(&tx, root, "taskOne") == 0);
    assert(tx.phase == IB_ADMIN_NEW);
    assert(ib_admin_prepare(&tx, "opOne") != 0);
    assert(ib_admin_checkpoint_label(&tx, "-") != 0);
    assert(ib_admin_checkpoint_label(&tx, "labelOne") == 0);
    assert(ib_admin_checkpoint_label(&tx, "labelTwo") == 0);
    assert(ib_admin_checkpoint_label(&tx, "bad/label") != 0);
    assert(ib_admin_checkpoint_label(&tx, "key\nredacted") != 0);
    assert(ib_admin_prepare(&tx, "-") != 0);
    assert(ib_admin_prepare(&tx, "opOne") == 0);
    assert(ib_admin_can_dispatch(&tx));
    assert(ib_admin_prepare(&tx, "opTwo") != 0);
    reopen(&tx, root, "taskOne", IB_ADMIN_PREPARED, 3);
    assert(ib_admin_can_dispatch(&tx));
    /* MUST be durably marked before issuing the POST. Conservatively mark
     * uncertain even if the network request ultimately never left the host. */
    assert(ib_admin_mark_may_have_applied(&tx) == 0);
    assert(!ib_admin_can_dispatch(&tx));
    assert(ib_admin_mark_may_have_applied(&tx) != 0);
    assert(ib_admin_checkpoint_label(&tx, "another") != 0);
    assert(ib_admin_observe_applied(&tx, "wrongOperation") != 0);
    reopen(&tx, root, "taskOne", IB_ADMIN_MAY_HAVE_APPLIED, 4);
    assert(ib_admin_unresolved(&tx));
    assert(ib_admin_before_web_write(&tx, first_target) != 0);
    assert(!ib_admin_can_dispatch(&tx));
    assert(ib_admin_observe_applied(&tx, "opOne") == 0);
    reopen(&tx, root, "taskOne", IB_ADMIN_OBSERVED_APPLIED, 5);
    assert(ib_admin_mark_may_have_applied(&tx) != 0);
    ib_admin_close(&tx);

    /* A second actor cannot silently write an event with the same revision. */
    ib_admin_transaction first, second;
    assert(ib_admin_open(&first, root, "race") == 0);
    assert(ib_admin_open(&second, root, "race") == 0);
    assert(ib_admin_checkpoint_label(&first, "safe") == 0);
    assert(ib_admin_checkpoint_label(&second, "stale") != 0);
    ib_admin_close(&first);
    ib_admin_close(&second);

    int directory ← open(root, O_DIRECTORY | O_CLOEXEC | O_RDONLY);
    assert(directory >= 0);
    char pending[IB_ADMIN_TASK_CAP + 1];
    unsigned count ← 0;
    assert(ib_admin_recover_at(&tx, directory, "missing") != 0);
    struct stat absent;
    assert(fstatat(directory, "admin-action-journal/missing", &absent, AT_SYMLINK_NOFOLLOW) != 0);
    assert(ib_admin_next_unresolved_at(directory, "lookup", "", pending, &count) == 0);
    assert(!count && !*pending); /* observed and draft actions are not outstanding */
    assert(ib_admin_open_at(&first, directory, "protected") == 0);
    assert(ib_admin_open_at(&second, directory, "protected") == 0);
    assert(!ib_admin_unresolved(&first));
    assert(ib_admin_before_web_write(&first, "bad-digest") != 0);
    assert(ib_admin_before_web_write(&first, first_target) == 0);
    assert(ib_admin_before_web_write(&first, first_target) != 0);
    assert(ib_admin_before_web_write(&second, second_target) != 0);
    assert(ib_admin_unresolved(&first));
    assert(!ib_admin_can_dispatch(&first));
    assert(ib_admin_before_web_write(&first, second_target) == 0);
    ib_admin_close(&second);
    reopen(&first, root, "protected", IB_ADMIN_UNRESOLVED_WEB_WRITES, 2);
    assert(ib_admin_unresolved(&first) && !ib_admin_can_dispatch(&first));
    assert(ib_admin_before_web_write(&first, first_target) != 0);
    assert(ib_admin_observe_applied(&first, "page-claim") != 0);
    ib_admin_close(&first);

    /* Two pending journals on different paths, including a non-WebView
     * mutation. Paging must not reopen or seal the selected live journal. */
    assert(ib_admin_open_at(&second, directory, "lookup") == 0);
    assert(ib_admin_open_at(&tx, directory, "another") == 0);
    assert(ib_admin_checkpoint_label(&tx, "example") == 0);
    assert(ib_admin_prepare(&tx, "opTwo") == 0);
    assert(ib_admin_mark_may_have_applied(&tx) == 0);
    assert(ib_admin_next_unresolved_at(directory, "lookup", "", pending, &count) == 0);
    assert(count == 2 && !strcmp(pending, "another"));
    assert(ib_admin_next_unresolved_at(directory, "lookup", pending, pending, &count) == 0);
    assert(count == 2 && !strcmp(pending, "protected"));
    assert(ib_admin_next_unresolved_at(directory, "lookup", pending, pending, &count) == 0);
    assert(count == 2 && !strcmp(pending, "another"));
    assert(ib_admin_next_unresolved_at(directory, "protected", "", pending, &count) == 0);
    assert(count == 1 && !strcmp(pending, "another"));
    assert(ib_admin_observe_applied(&tx, "opTwo") == 0);
    ib_admin_close(&tx);
    assert(ib_admin_next_unresolved_at(directory, "protected", "", pending, &count) == 0);
    assert(!count && !*pending);
    assert(!ib_admin_unresolved(&second) && !second.revision);
    assert(ib_admin_before_web_write(&second, first_target) == 0);
    ib_admin_close(&second);
    assert(ib_admin_recover_at(&second, directory, "protected") == 0);
    assert(ib_admin_unresolved(&second) && ib_admin_before_web_write(&second, second_target) != 0);
    ib_admin_close(&second);
    assert(ib_admin_next_unresolved_at(directory, "lookup", "../", pending, &count) == -1);

    /* An event gap/corruption is fail-closed; no reconstruction from page text. */
    assert(ib_admin_open(&tx, root, "corrupt") == 0);
    assert(ib_admin_checkpoint_label(&tx, "safe") == 0);
    ib_admin_close(&tx);
    char filename[512];
    snprintf(filename, sizeof(filename), "%s/admin-action-journal/corrupt/00000001.event", root);
    int fd ← open(filename, O_WRONLY | O_TRUNC);
    assert(fd >= 0);
    assert(write(fd, "oops\n", 5) == 5);
    close(fd);
    assert(ib_admin_open(&tx, root, "corrupt") != 0);

    char link_name[512];
    snprintf(link_name, sizeof(link_name), "%s/admin-action-journal/fake", root);
    assert(symlink("taskOne", link_name) == 0);
    assert(ib_admin_open(&tx, root, "fake") != 0);
    assert(ib_admin_next_unresolved_at(directory, "lookup", "", pending, &count) == 1);
    assert(count == 1 && !strcmp(pending, "protected"));
    close(directory);
    printf("PASS outstanding journals: selection isolation, cold replay, paging and partial scan\n");

    /* Cleanup intentionally left to private disposable test directory; the
     * hosted runner deletes the whole temporary root after inspection. */
    printf("PASS native admin action journal: recovery, no replay, stale writer, corruption, symlink\n");
    return 0;
}
