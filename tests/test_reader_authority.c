/* Host regression using the real JNI entry points and a stalled Binder
 * peer. Build with the same ICK host and NDK headers as the worker test. */
#define _POSIX_C_SOURCE 200809L
#include <assert.h>
#include <stdarg.h>
#include <stdio.h>
#include "../native/android/ib_shizuku_client.c"

static JNIEnv env;
static JavaVM vm;
static pthread_t ui;
static pthread_mutex_t peer = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t changed = PTHREAD_COND_INITIALIZER;
static int calls[16], started, released, detached, allowed, notifications;
static int callback_data, callback_step;
static _Thread_local int answer;

static jint attach_thread(JavaVM *machine, JNIEnv **out, void *args) {
    (void)machine; (void)args;
    *out = &env;
    return JNI_OK;
}
static jint detach(JavaVM *machine) {
    (void)machine;
    pthread_mutex_lock(&peer);
    ++detached;
    pthread_cond_broadcast(&changed);
    pthread_mutex_unlock(&peer);
    return JNI_OK;
}
static jint get_vm(JNIEnv *e, JavaVM **out) { (void)e; *out = &vm; return JNI_OK; }
static jint push(JNIEnv *e, jint n) { (void)e; (void)n; return JNI_OK; }
static jobject local(JNIEnv *e, jobject a) { (void)e; return a; }
static jboolean same(JNIEnv *e, jobject a, jobject b) { (void)e; return a == b; }
static jboolean checked(JNIEnv *e) { (void)e; return JNI_FALSE; }
static jthrowable exception(JNIEnv *e) { (void)e; return NULL; }
static jclass klass(JNIEnv *e, const char *s) { (void)e; return (jclass)s; }
static jmethodID lookup(JNIEnv *e, jclass type, const char *s, const char *sig) {
    (void)e; (void)type; (void)sig; return (jmethodID)s;
}
static jstring utf(JNIEnv *e, const char *s) { (void)e; return (jstring)s; }
static jobject obtain(JNIEnv *e, jclass type, jmethodID id, ...) {
    (void)e; (void)id; return (jobject)type;
}
static jint calling_uid(JNIEnv *e, jclass type, jmethodID id, ...) {
    (void)e; (void)type; assert(!strcmp((const char *)id, "getCallingUid")); return 2000;
}
static jfieldID field(JNIEnv *e, jclass type, const char *name, const char *sig) {
    return (jfieldID)lookup(e, type, name, sig);
}
static jobject creator(JNIEnv *e, jclass type, jfieldID id) {
    (void)e; (void)type; return (jobject)id;
}
static jobject bundle(JNIEnv *e, jobject o, jmethodID id, ...) {
    (void)e; assert(!strcmp((const char *)id, "createFromParcel")); return o;
}
static jboolean instance(JNIEnv *e, jobject object, jclass type) {
    (void)e; (void)object; return !strcmp((const char *)type, "android/os/Bundle");
}
static void write_value(JNIEnv *e, jobject o, jmethodID id, ...) {
    (void)e; (void)o; (void)id;
}
static jint integer(JNIEnv *e, jobject o, jmethodID id, ...) {
    (void)e;
    if (!strcmp((const char *)id, "dataSize")) return 32;
    if (strcmp((const char *)id, "readInt")) return 0;
    if (o == (jobject)&callback_data) return callback_step++ ? 1 : REQUEST_PERMISSION_CODE;
    return answer;
}
static jboolean transaction(JNIEnv *e, jobject server, jmethodID id, ...) {
    (void)e; (void)server;
    if (!strcmp((const char *)id, "hasFileDescriptors")) return JNI_FALSE;
    assert(!pthread_equal(ui, pthread_self()));
    assert(!strcmp((const char *)id, "transact"));
    va_list args;
    va_start(args, id);
    int code = va_arg(args, int);
    va_end(args);
    if (code == 3 || code == 4) answer = code == 3 ? 13 : 2000;
    else {
        assert(code == 15 || code == 16);
        pthread_mutex_lock(&peer);
        int index = ++started;
        assert(index < 16);
        calls[index] = code;
        answer = allowed;
        pthread_cond_broadcast(&changed);
        while (released < index) pthread_cond_wait(&changed, &peer);
        pthread_mutex_unlock(&peer);
    }
    return JNI_TRUE;
}
static const struct JNIInvokeInterface machine = {
    .AttachCurrentThreadAsDaemon = attach_thread, .DetachCurrentThread = detach
};
static const struct JNINativeInterface natives = {
    .PushLocalFrame = push, .PopLocalFrame = local, .GetJavaVM = get_vm,
    .NewLocalRef = local, .IsSameObject = same, .ExceptionCheck = checked,
    .ExceptionOccurred = exception, .FindClass = klass, .GetMethodID = lookup,
    .CallStaticIntMethod = calling_uid, .GetStaticFieldID = field, .GetStaticObjectField = creator,
    .CallObjectMethod = bundle, .IsInstanceOf = instance,
    .GetStaticMethodID = lookup, .NewStringUTF = utf, .CallStaticObjectMethod = obtain,
    .CallIntMethod = integer, .CallBooleanMethod = transaction, .CallVoidMethod = write_value
};

static void observe(JNIEnv *e) { (void)e; ++notifications; }
static int status(void) { return Java_org_isomorphisms_ib_ShizukuClient_state(&env, NULL); }
static int prompt(void) { return Java_org_isomorphisms_ib_ShizukuClient_requestPermission(&env, NULL); }
static void wait_for_call(int index, int code) {
    pthread_mutex_lock(&peer);
    while (started < index) pthread_cond_wait(&changed, &peer);
    assert(started == index && calls[index] == code);
    pthread_mutex_unlock(&peer);
}
static void finish_call(int next_permission) {
    pthread_mutex_lock(&peer);
    allowed = next_permission;
    ++released;
    pthread_cond_broadcast(&changed);
    pthread_mutex_unlock(&peer);
}
static void wait_for_exit(int count) {
    pthread_mutex_lock(&peer);
    while (detached < count) pthread_cond_wait(&changed, &peer);
    assert(detached == count && started == released);
    pthread_mutex_unlock(&peer);
}

int main(void) {
    alarm(10);
    env = &natives;
    vm = &machine;
    ui = pthread_self();
    assert(status() == IB_SHIZUKU_UNAVAILABLE && prompt() == -1);
    client.server = (jobject)&env;
    client.application = (jobject)&vm;
    client.epoch = 7;
    client.attached = 1;
    client.sender_uid = 2000;
    client.state = IB_SHIZUKU_PERMISSION_REQUIRED;
    ib_shizuku_client_set_observer(observe);

    /* A blocked check must hold neither the UI thread nor the state lock. */
    assert(status() == IB_SHIZUKU_PERMISSION_REQUIRED);
    wait_for_call(1, 16);
    for (int i = 0; i < 100; ++i) assert(status() == IB_SHIZUKU_PERMISSION_REQUIRED);
    finish_call(0);
    wait_for_exit(1);
    assert(!notifications);

    /* One explicit request survives a slow poll. Tapping repeatedly cannot
     * multiply it. A result arriving inside a stale poll needs a fresh RPC. */
    assert(status() == IB_SHIZUKU_PERMISSION_REQUIRED);
    wait_for_call(2, 16);
    for (int i = 0; i < 100; ++i) assert(prompt() == 0);
    finish_call(0);
    wait_for_call(3, 15);
    for (int i = 0; i < 100; ++i) assert(prompt() == 0);
    finish_call(0);
    wait_for_call(4, 16);
    for (int i = 0; i < 100; ++i) {
        callback_step = 0;
        assert(Java_org_isomorphisms_ib_ShizukuApplicationCallback_onTransact(
            &env, client.application, 3, (jobject)&callback_data, NULL, 1));
    }
    finish_call(1);
    wait_for_call(5, 16);
    assert(ib_shizuku_client_display(NULL) == IB_SHIZUKU_PERMISSION_REQUIRED);
    finish_call(0);
    wait_for_exit(2);
    uid_t uid;
    assert(ib_shizuku_client_display(&uid) == IB_SHIZUKU_AUTHORIZED && uid == 2000);
    assert(notifications);

    /* Loss of permission changes the epoch before a queued tap is drained.
     * The new epoch receives a check and no permission request. */
    assert(status() == IB_SHIZUKU_AUTHORIZED);
    wait_for_call(6, 16);
    assert(!prompt());
    finish_call(0);
    wait_for_call(7, 16);
    finish_call(0);
    wait_for_exit(3);
    assert(client.epoch == 8);
    assert(ib_shizuku_client_display(&uid) == IB_SHIZUKU_PERMISSION_REQUIRED && uid == (uid_t)-1);
    puts("PASS offline and stalled Shizuku, coalesced checks and prompts, permission result, stale tap");
    return 0;
}
