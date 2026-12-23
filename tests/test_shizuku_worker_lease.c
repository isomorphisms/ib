/* Host protocol controls. Use NDK r27c's jni.h and android/log.h via
 * -idirafter, link ib_shizuku_arena_ingress.c with -ffunction-sections
 * -Wl,--gc-sections -pthread. Real client, mutexes, timer, cancellation,
 * and callback handlers. The JNI and Binder peers here are test doubles. */
#define _POSIX_C_SOURCE 200809L
#include <assert.h>
#include <stdarg.h>
#include <stdbool.h>
#include <stdio.h>
#include "../native/android/ib_shizuku_client.c"

static long handles[128];
#define HANDLE(n) ((jobject)&handles[n])
#define METHOD(name) (!strcmp((const char *)id, name))
static JNIEnv env;
static JavaVM vm;
static atomic_int globals, attached, removed;
static int registrations, sent, permissions, allowed = 1, alive = 1;
static int trim_during_send, cancel_on_check, fail_attach, fail_send;
static atomic_bool cancelled;
static jobject expected_ingress;
static _Thread_local int operation;
static _Thread_local jobject written_binder;
static _Thread_local jlong written_generation;
static _Thread_local const char *written_id;

int __android_log_print(int level, const char *tag, const char *format, ...) {
    (void)level; (void)tag; (void)format; return 0;
}
static jint attach_thread(JavaVM *machine, JNIEnv **out, void *args) {
    (void)machine; (void)args;
    if (fail_attach) return JNI_ERR;
    *out = &env; ++attached; return JNI_OK;
}
static jint detach(JavaVM *machine) { (void)machine; --attached; return JNI_OK; }
static jint get_vm(JNIEnv *e, JavaVM **out) { (void)e; *out = &vm; return JNI_OK; }
static jint push(JNIEnv *e, jint n) { (void)e; (void)n; return JNI_OK; }
static jobject local(JNIEnv *e, jobject a) { (void)e; return a; }
static jobject global(JNIEnv *e, jobject a) { (void)e; ++globals; return a; }
static void drop(JNIEnv *e, jobject a) { (void)e; assert(a); --globals; }
static jboolean same(JNIEnv *e, jobject a, jobject b) { (void)e; return a == b; }
static jboolean checked(JNIEnv *e) { (void)e; return JNI_FALSE; }
static jthrowable exception(JNIEnv *e) { (void)e; return NULL; }
static jclass klass(JNIEnv *e, const char *s) { (void)e; return (jclass)s; }
static jmethodID lookup(JNIEnv *e, jclass type, const char *s, const char *sig) {
    (void)e; (void)type; (void)sig; return (jmethodID)s;
}
static jfieldID field(JNIEnv *e, jclass type, const char *s, const char *sig) {
    return (jfieldID)lookup(e, type, s, sig);
}
static jint version(JNIEnv *e, jobject a, jfieldID id) { (void)e; (void)a; (void)id; return 3; }
static jstring utf(JNIEnv *e, const char *s) { (void)e; return (jstring)s; }
static jsize length(JNIEnv *e, jstring s) { (void)e; return (jsize)strlen((const char *)s); }
static const char *chars(JNIEnv *e, jstring s, jboolean *copy) {
    (void)e; (void)copy; return (const char *)s;
}
static void release(JNIEnv *e, jstring s, const char *c) { (void)e; (void)s; (void)c; }
static jobject create(JNIEnv *e, jclass type, jmethodID id, ...) {
    (void)e; (void)id;
    return !strcmp((const char *)type, "org/isomorphisms/ib/ShizukuWorkerConnection")
        ? HANDLE(10 + registrations) : HANDLE(4);
}
static jint identity(JNIEnv *e, jclass type, jmethodID id, ...) {
    (void)e; (void)type; assert(METHOD("getCallingUid")); return 2000;
}
static jobject obtain(JNIEnv *e, jclass type, jmethodID id, ...) {
    (void)e; (void)type; assert(METHOD("obtain")); return HANDLE(5);
}
static jobject object(JNIEnv *e, jobject o, jmethodID id, ...) {
    (void)o;
    if (METHOD("getPackageName")) return utf(e, IB_PACKAGE);
    if (METHOD("getInterfaceDescriptor")) return utf(e, WORKER_DESCRIPTOR);
    if (METHOD("readStrongBinder")) return HANDLE(3);
    assert(METHOD("getPackageManager") || METHOD("getPackageInfo"));
    return HANDLE(6);
}
static jint integer(JNIEnv *e, jobject o, jmethodID id, ...) {
    (void)e; (void)o;
    if (METHOD("dataSize")) return 18;
    if (METHOD("dataAvail")) return 0;
    assert(METHOD("readInt"));
    return operation == 16 ? allowed : operation == 3 ? 13 : operation == 4 ? 2000 : 0;
}
static void write_value(JNIEnv *e, jobject o, jmethodID id, ...) {
    (void)e; (void)o;
    va_list a;
    va_start(a, id);
    if (METHOD("writeStrongBinder")) written_binder = va_arg(a, jobject);
    if (METHOD("writeLong")) written_generation = va_arg(a, jlong);
    if (METHOD("writeString")) written_id = (const char *)va_arg(a, jstring);
    va_end(a);
}
static int callback(jobject connection, int code) {
    return Java_org_isomorphisms_ib_ShizukuWorkerConnection_onTransact(
        &env, connection, code, HANDLE(5), NULL, 1);
}
static jboolean boolean(JNIEnv *e, jobject o, jmethodID id, ...) {
    (void)e;
    if (METHOD("isBinderAlive")) return alive;
    if (METHOD("hasFileDescriptors")) return JNI_FALSE;
    assert(METHOD("transact"));
    va_list a;
    va_start(a, id);
    operation = va_arg(a, int);
    va_end(a);
    if (operation == 2) {
        assert(o == HANDLE(3) && written_binder == expected_ingress);
        assert(HANDLE(50 + written_generation) == expected_ingress && !strcmp(written_id, "host"));
        ++sent;
        if (trim_during_send) ib_shizuku_worker_trim();
        return !fail_send;
    }
    assert(o == HANDLE(1));
    if (operation == 16 && ++permissions == cancel_on_check) atomic_store(&cancelled, true);
    if (operation == 12) {
        assert(written_binder == HANDLE(10 + registrations));
        ++registrations;
        assert(callback(written_binder, 1));
    }
    if (operation == 13) {
        assert(written_binder == HANDLE(9 + registrations));
        ++removed;
    }
    return JNI_TRUE;
}

static const struct JNIInvokeInterface calls = {
    .AttachCurrentThreadAsDaemon = attach_thread, .DetachCurrentThread = detach
};
static const struct JNINativeInterface natives = {
    .PushLocalFrame = push, .PopLocalFrame = local, .GetJavaVM = get_vm,
    .NewGlobalRef = global, .DeleteGlobalRef = drop, .NewLocalRef = local,
    .IsSameObject = same, .ExceptionCheck = checked, .ExceptionOccurred = exception,
    .FindClass = klass, .GetMethodID = lookup, .GetStaticMethodID = lookup,
    .GetFieldID = field, .GetIntField = version, .NewStringUTF = utf,
    .GetStringUTFLength = length, .GetStringUTFChars = chars, .ReleaseStringUTFChars = release,
    .NewObject = create, .CallStaticIntMethod = identity, .CallStaticObjectMethod = obtain,
    .CallObjectMethod = object, .CallIntMethod = integer, .CallBooleanMethod = boolean,
    .CallVoidMethod = write_value
};

static int fetch(int generation, uint64_t epoch) {
    expected_ingress = HANDLE(50 + generation);
    return ib_shizuku_worker_acquire(&env, HANDLE(2), expected_ingress,
        "host", generation, epoch, &cancelled);
}
static void retired(void) {
    struct timespec pause = {0, 1000000};
    for (int i = 0; i < 2000 && (attached || globals); ++i) nanosleep(&pause, NULL);
    assert(!attached && !globals && removed == registrations);
}

int main(void) {
    env = &natives; vm = &calls;
    client.server = HANDLE(1);
    client.epoch = 7;
    client.sender_uid = 2000;
    client.attached = 1;
    ib_shizuku_worker_trim();
    assert(fetch(1, 7) == 0 && fetch(2, 7) == 0);
    assert(registrations == 1 && sent == 2 && permissions == 4 && !removed && attached == 1);
    assert(!callback(HANDLE(10), 1)); /* duplicate */
    ib_shizuku_worker_trim();
    retired();
    assert(fetch(3, 7) == 0 && registrations == 2);
    assert(!callback(HANDLE(10), 1) && !callback(HANDLE(10), 2)); /* prior connection */
    assert(callback(HANDLE(11), 2)); /* live worker lost */
    retired();
    assert(fetch(4, 7) == 0);
    alive = 0;
    assert(fetch(5, 7) == 0 && registrations == 4);
    alive = 1;
    allowed = 0;
    assert(fetch(6, 7) != 0 && client.epoch == 8 && sent == 5);
    retired();
    allowed = 1;
    assert(fetch(7, 7) != 0 && registrations == 4); /* stale caller after regrant */
    assert(fetch(8, 8) == 0 && registrations == 5);
    assert(fetch(7, 7) != 0 && removed == 4 && sent == 6); /* newer worker survives */
    cancel_on_check = permissions + 2;
    assert(fetch(9, 8) != 0 && sent == 6);
    retired();
    atomic_store(&cancelled, false);
    fail_send = 1;
    assert(fetch(10, 8) != 0 && sent == 7); /* no automatic replay */
    retired();
    fail_send = 0;
    fail_attach = 1;
    assert(fetch(11, 8) == 0);
    retired();
    fail_attach = 0;
    trim_during_send = 1;
    assert(fetch(12, 8) == 0);
    retired();
    trim_during_send = 0;
    assert(fetch(13, 8) == 0);
    assert(invalidate_at(&env, IB_SHIZUKU_PERMISSION_REQUIRED, 0, 8));
    retired();
    assert(fetch(14, 9) == 0);
    pthread_mutex_lock(&worker_connection.mutex);
    /* Shorten only this deadline. Let the actual waiter time out. */
    assert(clock_gettime(CLOCK_MONOTONIC, &worker_connection.expires) == 0);
    worker_connection.expires.tv_nsec += 10000000;
    if (worker_connection.expires.tv_nsec >= 1000000000) {
        ++worker_connection.expires.tv_sec;
        worker_connection.expires.tv_nsec -= 1000000000;
    }
    pthread_cond_broadcast(&worker_connection.changed);
    pthread_mutex_unlock(&worker_connection.mutex);
    retired();
    puts("PASS IB Shizuku worker reuse, live rechecks, revocation, cancellation, death, trim and expiry");
}
