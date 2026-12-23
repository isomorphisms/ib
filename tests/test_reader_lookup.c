/* Exercise cache identity and weak-result eviction, independently of ART. */
#include <assert.h>
#include <stdio.h>
#include "ib_reader_lookup.h"
#include "ib_reader_activity.h"

static unsigned references;
static jobject collected;
static jboolean healthy(JNIEnv *e) { (void)e; return JNI_FALSE; }
static void clear_exception(JNIEnv *e) { (void)e; }
static jweak remember(JNIEnv *e, jobject value) { (void)e; ++references; return value; }
static void release(JNIEnv *e, jweak value) { (void)e; (void)value; --references; }
static jboolean same(JNIEnv *e, jobject a, jobject b) { (void)e; return a == b; }
static jobject local(JNIEnv *e, jobject value) { (void)e; return value == collected ? NULL : value; }

int main(void) {
    /* An open panel may cover the target until the next real layout.
     * No panel means an undersized viewport is a genuine refusal. */
    assert(ib_reader_anchor_room(0, 30, 30, 54, 1) == IB_ANCHOR_DEFER);
    assert(ib_reader_anchor_room(113, 30, 30, 54, 1) == IB_ANCHOR_DEFER);
    assert(ib_reader_anchor_room(113, 30, 30, 54, 0) == IB_ANCHOR_REFUSE);
    assert(ib_reader_anchor_room(114, 30, 30, 54, 0) == IB_ANCHOR_FITS);
    assert(ib_reader_anchor_room(114, 30, 30, 54, 1) == IB_ANCHOR_FITS);
    assert(ib_reader_anchor_room(114, -1, 30, 54, 1) == IB_ANCHOR_REFUSE);
    assert(ib_reader_anchor_room(INT32_MAX, INT32_MAX, 1, 54, 0) == IB_ANCHOR_REFUSE);
    puts("PASS covered fragment waits for space, visible viewport still requires the whole line");
    static const struct JNINativeInterface mock = {
        .ExceptionCheck = healthy, .ExceptionClear = clear_exception,
        .NewWeakGlobalRef = remember, .DeleteWeakGlobalRef = release,
        .IsSameObject = same, .NewLocalRef = local
    };
    JNIEnv env = &mock;
    ib_reader_lookup slot = {0};
    unsigned char identities[6];
    jobject key[4];
    for (int i = 0; i < 4; ++i) key[i] = (jobject)&identities[i];
    jobject result = (jobject)&identities[4];
    assert(ib_lookup_checked(&env, &slot, key[0], key[1], key[2], key[3], 3, 6, result) == result);
    assert(references == 5);
    assert(ib_lookup_checked(&env, &slot, key[0], key[1], key[2], key[3], 3, 6, NULL) == result);
    assert(!ib_lookup_checked(&env, &slot, key[0], key[1], key[2], key[3], 4, 6, NULL));
    assert(!ib_lookup_checked(&env, &slot, key[0], key[1], key[2], key[3], 3, 7, NULL));
    for (int i = 0; i < 4; ++i) {
        key[i] = (jobject)&identities[5];
        assert(!ib_lookup_checked(&env, &slot, key[0], key[1], key[2], key[3], 3, 6, NULL));
        key[i] = (jobject)&identities[i];
    }
    collected = result;
    assert(!ib_lookup_checked(&env, &slot, key[0], key[1], key[2], key[3], 3, 6, NULL));
    ib_lookup_clear(&env, &slot);
    assert(!references);
    puts("PASS exact projection, source, display, coordinate and range identity, weak answer eviction");
    return 0;
}
