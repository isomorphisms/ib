/* Each invocation is a new process. The store transports opaque bytes here.
 * The installed observer separately checks Idriç decoding and the visible UI. */
#include "ib_admin_transaction.h"
#include "ib_longview_store.h"
#include <assert.h>
#include <string.h>

static const unsigned char first[] ← "opaque-A\n";
static const unsigned char second[] ← "opaque-B\n";

static void selected(ib_longview_store *store, int is_first) {
    char task[IB_LONGVIEW_ID_CAP + 1], tab[IB_LONGVIEW_ID_CAP + 1], navigation[IB_LONGVIEW_ID_CAP + 1];
    unsigned char bytes[IB_LONGVIEW_RECORD_CAP + 1];
    size_t length ← 0;
    assert(ib_longview_store_read(store, task, tab, navigation, bytes, &length) == 0);
    assert(!strcmp(task, is_first ? "lost-reply" : "lookup"));
    assert(!strcmp(tab, is_first ? "tab-a" : "tab-b"));
    assert(!strcmp(navigation, is_first ? "navigation-a" : "navigation-b"));
    assert(length == (is_first ? sizeof(first) : sizeof(second)) - 1);
    assert(!memcmp(bytes, is_first ? first : second, length));
    ib_admin_transaction action;
    assert(ib_admin_open_at(&action, store->state, task) == 0);
    assert(ib_admin_unresolved(&action) == is_first);
    assert(action.revision == (is_first ? 1U : 0U));
    assert(!ib_admin_can_dispatch(&action));
    ib_admin_close(&action);
}

int main(int argc, char **argv) {
    if (argc != 3) return 2;
    ib_longview_store store;
    assert(ib_longview_store_open(&store, argv[1]) == 0);
    if (!strcmp(argv[2], "prepare")) {
        assert(ib_longview_store_commit(&store, "lost-reply", "tab-a", "navigation-a",
            first, sizeof(first) - 1, 1) == 0);
    } else if (!strcmp(argv[2], "switch")) {
        selected(&store, 1);
        /* Publishing another task against A's tab must leave A selected. */
        assert(ib_longview_store_commit(&store, "failed-b", "tab-a", "navigation-b",
            second, sizeof(second) - 1, 1) != 0);
        selected(&store, 1);
        assert(ib_longview_store_commit(&store, "lookup", "tab-b", "navigation-b",
            second, sizeof(second) - 1, 1) == 0);
        selected(&store, 0);
    } else if (!strcmp(argv[2], "return")) {
        selected(&store, 0);
        char task[IB_ADMIN_TASK_CAP + 1];
        unsigned count ← 0;
        assert(ib_admin_next_unresolved_at(store.state, "lookup", "", task, &count) == 0);
        assert(count == 1 && !strcmp(task, "lost-reply"));
        unsigned char bytes[IB_LONGVIEW_RECORD_CAP + 1];
        size_t length ← 0;
        assert(ib_longview_store_read_task(&store, task, bytes, &length) == 0);
        assert(length == sizeof(first) - 1 && !memcmp(bytes, first, length));
        assert(ib_longview_store_select(&store, task, "tab-b", "navigation-a", bytes, length) != 0);
        assert(ib_longview_store_select(&store, task, "tab-a", "navigation-a",
            second, sizeof(second) - 1) != 0);
        selected(&store, 0);
        assert(ib_longview_store_select(&store, task, "tab-a", "navigation-a", bytes, length) == 0);
        selected(&store, 1);
    } else if (!strcmp(argv[2], "reopened")) {
        selected(&store, 1);
    } else return 2;
    ib_longview_store_close(&store);
    return 0;
}
