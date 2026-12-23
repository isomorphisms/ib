#ifndef IB_SEARCH_STAGE_H
#define IB_SEARCH_STAGE_H

#include "ib_browser_dom_source.h"
#include "ib_shizuku_arena_publish.h"

/* One process-private search workspace, locked until its last candidate
 * has been checked. Neither this path nor its receipts feed history. */
typedef struct {
    int directory;
    ib_ingress_arena writes;
    ib_arena_source_owner reads;
    unsigned char *frame;
    size_t length;
    uint64_t generation;
    char digest[65], request[IB_READER_REQUEST_ID_CAP + 1U], url[2049];
} ib_search_stage;

int ib_search_stage_begin(ib_search_stage *stage, const char *root,
                          uint64_t navigation, size_t dom_bytes);
int ib_search_stage_end(ib_search_stage *stage);
int ib_search_stage_capture(ib_search_stage *stage, const char *id, uint64_t generation,
                            const char *url, const unsigned char *frame, size_t length,
                            const char digest[65]);
/* The caller holds the publication fence and has checked current navigation
 * and the Idriç readability decision for this precise staged destination. */
int ib_search_promote(ib_search_stage *stage, ib_ingress_arena *writes,
                      ib_arena_source_owner *reads, uint64_t navigation,
                      ib_browser_dom_metadata *dom, const ib_reader_source *source);

#endif
