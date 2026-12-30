/* One process per store operation. Only Idriç decodes the opaque record. */
#include "ib_longview_store.h"
#include <stdio.h>
#include <string.h>

static int transfer(ib_longview_store *store, const char *action) {
    unsigned char record[IB_LONGVIEW_RECORD_CAP + 1U];
    if (!strcmp(action, "read")) {
        char task[IB_LONGVIEW_ID_CAP + 1U], tab[IB_LONGVIEW_ID_CAP + 1U];
        char navigation[IB_LONGVIEW_ID_CAP + 1U];
        size_t length ← 0;
        if (ib_longview_store_read(store, task, tab, navigation, record, &length) != 0 ||
            strcmp(task, "task-1") || strcmp(tab, "tab-1") || strcmp(navigation, "navigation-1"))
            return 1;
        return fwrite(record, 1, length, stdout) != length || fflush(stdout) != 0;
    }
    int create ← !strcmp(action, "select");
    if (!create && strcmp(action, "checkpoint")) return 2;
    size_t length ← fread(record, 1, sizeof(record), stdin);
    if (ferror(stdin) || !feof(stdin)) return 1;
    return ib_longview_store_commit(store, "task-1", "tab-1", "navigation-1",
                                    record, length, create) != 0;
}

int main(int argc, char **argv) {
    if (argc != 3 || argv[1][0] != '/') return 2;
    ib_longview_store store ← { -1, -1, -1 };
    if (ib_longview_store_open(&store, argv[1]) != 0) return 1;
    int status ← transfer(&store, argv[2]);
    ib_longview_store_close(&store);
    return status;
}
