#include "../native/android/ib_google_discovery.h"

#include <assert.h>
#include <stddef.h>
#include <stdio.h>

typedef struct {
    const int *outcomes;
    unsigned attempts;
} trial;

static int probe(void *context, unsigned index) {
    trial *run = context;
    assert(index == run->attempts);
    ++run->attempts;
    return run->outcomes[index];
}

static void check(const int *outcomes, unsigned count, int result, unsigned attempts) {
    trial run = { outcomes, 0 };
    assert(ib_google_first_readable(count, &run, probe) == result);
    assert(run.attempts == attempts);
}

int main(void) {
    check((int[]){1, 0}, 2, 1, 1);
    check((int[]){0, 1, 0}, 3, 1, 2);
    check((int[]){0, 0}, 2, 0, 2);
    check((int[]){0, -1, 1}, 3, 0, 2);
    check(NULL, 0, 0, 0);
    puts("PASS first readable Google result ends discovery with no later probes");
    return 0;
}
