/* Exercise cache identity and weak-result eviction, independently of ART. */
#include <assert.h>
#include <stdio.h>
#include "ib_reader_lookup.h"

static unsigned references;
static jobject collected;
static jboolean healthy(JNIEnv *e) { (void)e; return JNI_FALSE; }
static void clear_exception(JNIEnv *e) { (void)e; }
static jweak remember(JNIEnv *e, jobject value) { (void)e; ++references; return value; }
static void release(JNIEnv *e, jweak value) { (void)e; (void)value; --references; }
static jboolean same(JNIEnv *e, jobject a, jobject b) { (void)e; return a == b; }
static jobject local(JNIEnv *e, jobject value) { (void)e; return value == collected ? NULL : value; }

int main(void) {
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
