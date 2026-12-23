#ifndef IB_GOOGLE_DISCOVERY_H
#define IB_GOOGLE_DISCOVERY_H

/* Speculative result checks run within one search. Large HTML inputs can
 * exhaust low-memory ART during parsing. An explicitly opened or restored
 * document retains its ordinary decoder budget. */
#define IB_GOOGLE_DISCOVERY_MAX_BYTES (256U * 1024U)

/* Probe returns positive only for a fully admitted readable destination,
 * zero to try another eligible Google heading, negative on cancellation or
 * a terminal error. Nothing later may delay an already verified result. */
static inline int ib_google_first_readable(unsigned candidates, void *context,
                                          int (*probe)(void *, unsigned)) {
    for (unsigned i = 0; i < candidates; ++i) {
        int result = probe(context, i);
        if (result != 0) return result > 0;
    }
    return 0;
}

#endif
