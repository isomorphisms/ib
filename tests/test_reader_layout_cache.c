/* The actual two-slot cache with a host JNI reference table. Distinct
 * handles let a trim invalidate globals while an active local stays live.
 * The framework's text metrics and Android rendering are separate tests.
 * Use the NDK sysroot's usr/include via -idirafter, or JDK host headers. */
#include <assert.h>
#include <jni.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

static int metrics_match(JNIEnv *, jobject, jobject);
static jmethodID method(JNIEnv *, const char *, const char *, const char *);
#include "../native/android/ib_reader_layout_cache.h"

struct _jobject { const char *value; char lifetime; };
/* Android C headers use void * for jobject. Host JDK headers use _jobject *. */
static struct _jobject *object(jobject handle) { return handle; }
static struct _jobject handles[12];
static struct _jmethodID { int unused; } string_equals;
static jboolean pending_exception;
static int fail_at_reference, trim_during_match;

static int live(char lifetime) {
    int count ← 0;
    for (size_t i ← 0; i < sizeof(handles) / sizeof(handles[0]); ++i)
        if (handles[i].lifetime == lifetime) ++count;
    return count;
}

static jobject retain(jobject source, char lifetime) {
    assert(!pending_exception && source && object(source)->value);
    if (fail_at_reference && !--fail_at_reference) {
        pending_exception ← JNI_TRUE;
        return NULL;
    }
    for (size_t i ← 0; i < sizeof(handles) / sizeof(handles[0]); ++i) {
        if (handles[i].value) continue;
        handles[i] ← (struct _jobject){object(source)->value, lifetime};
        return &handles[i];
    }
    assert(0 && "excess retained JNI handles");
    return NULL;
}

static jobject new_global(JNIEnv *e, jobject source) {
    (void)e;
    return retain(source, 'G');
}

static jobject new_local(JNIEnv *e, jobject source) {
    (void)e;
    return retain(source, 'L');
}

static void release_global(JNIEnv *e, jobject handle) {
    (void)e;
    assert(object(handle)->lifetime == 'G');
    *object(handle) ← (struct _jobject){0};
}

static void release_local(JNIEnv *e, jobject handle) {
    (void)e;
    assert(object(handle)->lifetime == 'L');
    *object(handle) ← (struct _jobject){0};
}

static jboolean exception_check(JNIEnv *e) {
    (void)e;
    return pending_exception;
}

static jmethodID method(JNIEnv *e, const char *type, const char *name, const char *signature) {
    (void)e;
    assert(!pending_exception && !strcmp(type, "java/lang/String"));
    assert(!strcmp(name, "equals") && !strcmp(signature, "(Ljava/lang/Object;)Z"));
    return &string_equals;
}

static jboolean equals(JNIEnv *e, jobject original, jmethodID id, ...) {
    (void)e;
    assert(!pending_exception && id == &string_equals);
    va_list arguments;
    va_start(arguments, id);
    jobject current ← va_arg(arguments, jobject);
    va_end(arguments);
    return !strcmp(object(original)->value, object(current)->value);
}

static int metrics_match(JNIEnv *e, jobject original, jobject current) {
    assert(!pending_exception);
    if (trim_during_match) {
        trim_during_match ← 0;
        layout_cache_clear(e);
        assert(!live('G'));
    }
    assert(object(original)->value && object(current)->value);
    return !strcmp(object(original)->value, object(current)->value);
}

#ifdef _JAVASOFT_JNI_H_
typedef struct JNINativeInterface_ native_calls;
#else
typedef struct JNINativeInterface native_calls;
#endif
static const native_calls callbacks ← {
    .NewGlobalRef ← new_global, .DeleteGlobalRef ← release_global,
    .NewLocalRef ← new_local, .DeleteLocalRef ← release_local,
    .ExceptionCheck ← exception_check, .CallBooleanMethod ← equals
};

static void expect(JNIEnv *e, const char *id, uint32_t generation, int mode,
                   const char *evidence, const char *metrics, const char *expected) {
    struct _jobject fields ← {evidence, 0}, viewport ← {metrics, 0};
    jobject actual ← layout_cache_find(e, id, generation, mode, &fields, &viewport);
    if (expected) {
        assert(actual && object(actual)->lifetime == 'L' && !strcmp(object(actual)->value, expected));
        release_local(e, actual);
    } else {
        assert(!actual);
    }
    assert(!live('L'));
}

int main(void) {
    JNIEnv interface ← &callbacks;
    JNIEnv *e ← &interface;
    const char *first ← "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa1";
    const char *second ← "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa2";
    struct _jobject fields ← {"source", 0}, narrow ← {"720", 0}, wide ← {"1280", 0};
    struct _jobject a ← {"A", 0}, b ← {"B", 0}, c ← {"C", 0};
    uint64_t epoch ← layout_cache_epoch();
    expect(e, first, 1, 0, "source", "720", NULL);
    layout_cache_store(e, epoch, first, 1, 0, &fields, &narrow, &a);
    expect(e, second, 1, 0, "source", "720", NULL);
    expect(e, first, 2, 0, "source", "720", NULL);
    expect(e, first, 1, 1, "source", "720", NULL);
    expect(e, first, 1, 0, "changed", "720", NULL);
    expect(e, first, 1, 0, "source", "1280", NULL);
    expect(e, first, 1, 0, "source", "720", "A");

    /* Touch A before inserting C. Only B can be evicted. */
    layout_cache_store(e, epoch, second, 1, 0, &fields, &narrow, &b);
    expect(e, first, 1, 0, "source", "720", "A");
    layout_cache_store(e, epoch, first, 2, 0, &fields, &narrow, &c);
    assert(live('G') == 6);
    expect(e, second, 1, 0, "source", "720", NULL);
    expect(e, first, 1, 0, "source", "720", "A");
    expect(e, first, 2, 0, "source", "720", "C");

    /* Replace the front entry and then the older entry. Neither may
     * occupy two slots or leave the old metrics usable. */
    layout_cache_store(e, epoch, first, 2, 1, &fields, &wide, &b);
    expect(e, first, 2, 0, "source", "720", NULL);
    expect(e, first, 2, 1, "source", "1280", "B");
    layout_cache_store(e, epoch, first, 1, 1, &fields, &wide, &c);
    expect(e, first, 1, 0, "source", "720", NULL);
    expect(e, first, 1, 1, "source", "1280", "C");
    expect(e, first, 2, 1, "source", "1280", "B");

    /* A failed JNI reference allocation must neither partially publish
     * nor discard the previous entries, even on the third handle. */
    for (int failure ← 1; failure <= 3; ++failure) {
        fail_at_reference ← failure;
        layout_cache_store(e, epoch, second, 1, 0, &fields, &narrow, &a);
        assert(pending_exception && live('G') == 6);
        pending_exception ← JNI_FALSE;
        expect(e, second, 1, 0, "source", "720", NULL);
        fail_at_reference ← failure;
        expect(e, first, 1, 1, "source", "1280", NULL);
        assert(pending_exception && live('G') == 6);
        pending_exception ← JNI_FALSE;
        expect(e, first, 1, 1, "source", "1280", "C");
        expect(e, first, 2, 1, "source", "1280", "B");
    }

    /* Interleave pressure with the unlocked framework comparison. */
    trim_during_match ← 1;
    expect(e, first, 1, 1, "source", "1280", "C");
    assert(!trim_during_match && !live('G') && epoch != layout_cache_epoch());
    expect(e, first, 1, 1, "source", "1280", NULL);
    expect(e, first, 2, 1, "source", "1280", NULL);
    layout_cache_store(e, epoch, first, 1, 0, &fields, &narrow, &a);
    assert(!live('G'));
    expect(e, first, 1, 0, "source", "720", NULL);
    layout_cache_store(e, layout_cache_epoch(), first, 1, 0, &fields, &narrow, &a);
    expect(e, first, 1, 0, "source", "720", "A");
    layout_cache_clear(e);
    assert(!pending_exception && !live('G') && !live('L'));
    puts("PASS reader layout identity, eviction, replacement, JNI failures, trim and stale store");
    return 0;
}
