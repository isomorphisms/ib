/* Narrow Android attachment for IB.LongViewTask. All task transitions and
 * record decoding execute the checked Idriç exports in the real Activity. */
#define _GNU_SOURCE
#include "ib_longview.h"
#include "ib_longview_store.h"
#include "ib_admin_transaction.h"
#include "ib_reader_activity.h"
#include "ib_reader_pfd.h"

#include <android/log.h>
#include <errno.h>
#include <inttypes.h>
#include <jni.h>
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/random.h>
#include <time.h>
#include <unistd.h>

#define LV_PANEL 0x7f030014
#define LV_STATUS 0x7f030015
#define LV_WEBVIEW 0x7f030016
#define LV_PENDING 0x7f030027
#define LV_NEXT 0x7f030028
#define LV_READER_SCROLL 2130903054
#define LV_GOOGLE_PANEL 2130903052
#define LV_SOURCES_PANEL 2130903042
#define LV_READER_STATUS 2130903045
#define LV_REFLOW_BUTTON 2130903047
#define LV_BACK_BUTTON 2130903048
#define LV_FORWARD_BUTTON 2130903049
#define LV_ATTRIBUTION_URL_CAP 8192

/* Framework entrypoints and WebView callbacks are confined to the main
 * Looper. No worker thread may manipulate these attachment references. */
static struct {
    int ready, broken, visible, opened, recovering;
    unsigned replacements;
    jint document_epoch;
    int64_t requested_at, document_at;
    char host[49];
    char pending_task[IB_ADMIN_TASK_CAP + 1];
    ib_longview_store store;
    jweak activity;
    jobject browser, refused;
    jstring record, started_url, pending_record;
    jclass generated, client, timing, recovery;
    jmethodID start, open, attach, observe, field, counter, read_method, review_label;
} protected_view ← { .store ← { -1, -1, -1 } };

/* Interception runs on a WebView worker. Borrow the global WebView reference
 * only under this lock. The Looper revokes it before changing tasks or
 * deleting the reference. Network requests never run under this lock. */
static struct {
    pthread_mutex_t mutex;
    jobject browser;
    ib_admin_transaction action;
    int failed;
} web_actions ← { .mutex ← PTHREAD_MUTEX_INITIALIZER, .action ← { .directory_fd ← -1 } };

/* Swap only after the previous WebView was revoked and the new selector
 * was published. Discovery must never replace the live interception state. */
static void lv_install_actions(ib_admin_transaction *prepared) {
    pthread_mutex_lock(&web_actions.mutex);
    ib_admin_close(&web_actions.action);
    web_actions.failed ← !prepared;
    if (prepared) {
        web_actions.action ← *prepared;
        prepared->directory_fd ← -1;
    }
    pthread_mutex_unlock(&web_actions.mutex);
}

static int lv_unresolved(void) {
    pthread_mutex_lock(&web_actions.mutex);
    int unresolved ← web_actions.failed ||
        (web_actions.action.directory_fd >= 0 && ib_admin_unresolved(&web_actions.action));
    pthread_mutex_unlock(&web_actions.mutex);
    return unresolved;
}

static jmethodID lv_method(JNIEnv *env, const char *owner, const char *name, const char *signature) {
    if ((*env)->ExceptionCheck(env)) return NULL;
    jclass type ← (*env)->FindClass(env, owner);
    return type ? (*env)->GetMethodID(env, type, name, signature) : NULL;
}

static int lv_main_thread(JNIEnv *env) {
    if ((*env)->ExceptionCheck(env)) return 0;
    jclass type ← (*env)->FindClass(env, "android/os/Looper");
    jmethodID current ← type ? (*env)->GetStaticMethodID(env, type, "myLooper", "()Landroid/os/Looper;") : NULL;
    jmethodID main ← current ? (*env)->GetStaticMethodID(env, type, "getMainLooper", "()Landroid/os/Looper;") : NULL;
    jobject observed ← main ? (*env)->CallStaticObjectMethod(env, type, current) : NULL;
    jobject expected ← observed ? (*env)->CallStaticObjectMethod(env, type, main) : NULL;
    return expected && !(*env)->ExceptionCheck(env) && (*env)->IsSameObject(env, observed, expected);
}

int ib_longview_surface_visible(JNIEnv *env, jobject activity) {
    return activity && lv_main_thread(env) && protected_view.visible && protected_view.activity &&
        (*env)->IsSameObject(env, protected_view.activity, activity);
}

static int64_t lv_clock(void) {
    struct timespec value;
    return clock_gettime(CLOCK_MONOTONIC, &value) == 0 ?
        (int64_t)value.tv_sec * 1000 + value.tv_nsec / 1000000 : -1;
}

static int64_t lv_elapsed(int64_t started) {
    int64_t now ← lv_clock();
    return started >= 0 && now >= started ? now - started : -1;
}

static int lv_ascii(JNIEnv *env, jstring text, char *out, size_t capacity) {
    if (!text || (*env)->ExceptionCheck(env)) return 0;
    jsize length ← (*env)->GetStringLength(env, text);
    if (length < 1 || (size_t)length >= capacity) return 0;
    const jchar *units ← (*env)->GetStringChars(env, text, NULL);
    if (!units) return 0;
    int ok ← 1;
    for (jsize i ← 0; i < length; ++i) {
        if (units[i] < 33 || units[i] > 126) { ok ← 0; break; }
        out[i] ← (char)units[i];
    }
    (*env)->ReleaseStringChars(env, text, units);
    if (ok) out[length] ← 0;
    return ok;
}

static int lv_random(char out[49]) {
    unsigned char bytes[24];
    size_t count ← 0;
    while (count < sizeof(bytes)) {
        ssize_t used ← getrandom(bytes + count, sizeof(bytes) - count, 0);
        if (used < 0 && errno == EINTR) continue;
        if (used <= 0) return -1;
        count += (size_t)used;
    }
    static const char hex[] ← "0123456789abcdef";
    for (size_t i ← 0; i < sizeof(bytes); ++i) {
        out[2U*i] ← hex[bytes[i] >> 4];
        out[2U*i+1U] ← hex[bytes[i] & 15U];
    }
    out[48] ← 0;
    return 0;
}

static jobject lv_activity(JNIEnv *env) {
    return protected_view.activity ? (*env)->NewLocalRef(env, protected_view.activity) : NULL;
}

static jobject lv_view(JNIEnv *env, jobject activity, jint id) {
    jmethodID find ← lv_method(env, "android/app/Activity", "findViewById", "(I)Landroid/view/View;");
    return activity && find ? (*env)->CallObjectMethod(env, activity, find, id) : NULL;
}

static void lv_visibility(JNIEnv *env, jobject view, jint value) {
    jmethodID set ← lv_method(env, "android/view/View", "setVisibility", "(I)V");
    if (view && set) (*env)->CallVoidMethod(env, view, set, value);
}

static jstring lv_field(JNIEnv *env, jstring record, jint field);

static void lv_status(JNIEnv *env, const char *message) {
    if ((*env)->ExceptionCheck(env)) (*env)->ExceptionClear(env);
    char warning[256];
    pthread_mutex_lock(&web_actions.mutex);
    int failed ← web_actions.failed;
    unsigned revision ← web_actions.action.directory_fd >= 0 && ib_admin_unresolved(&web_actions.action) ?
        web_actions.action.revision : 0;
    pthread_mutex_unlock(&web_actions.mutex);
    if (failed) message ← "Protected change log unavailable. Automatic recovery stopped. Check the site before trying again.";
    else if (revision) {
        char task[IB_ADMIN_TASK_CAP + 1] ← "";
        (void)lv_ascii(env, lv_field(env, protected_view.record, 0), task, sizeof(task));
        snprintf(warning, sizeof(warning),
            "Protected change #%u unresolved. Task %.8s. Check the site before repeating it. IB will not resubmit.",
            revision, task);
        message ← warning;
    }
    jobject activity ← lv_activity(env);
    jobject view ← lv_view(env, activity, LV_STATUS);
    jmethodID set ← lv_method(env, "android/widget/TextView", "setText", "(Ljava/lang/CharSequence;)V");
    jstring text ← view && set ? (*env)->NewStringUTF(env, message) : NULL;
    if (text) (*env)->CallVoidMethod(env, view, set, text);
    lv_visibility(env, view, 0);
    if ((*env)->ExceptionCheck(env)) (*env)->ExceptionClear(env);
}

static jstring lv_field(JNIEnv *env, jstring record, jint field) {
    return record && protected_view.field && !(*env)->ExceptionCheck(env) ?
        (*env)->CallStaticObjectMethod(env, protected_view.generated, protected_view.field, record, field) : NULL;
}

static jint lv_counter(JNIEnv *env, jstring record, jint field) {
    return record && protected_view.counter && !(*env)->ExceptionCheck(env) ?
        (*env)->CallStaticIntMethod(env, protected_view.generated, protected_view.counter, record, field) : -1;
}

static int lv_nonempty(JNIEnv *env, jstring value) {
    return value && !(*env)->ExceptionCheck(env) && (*env)->GetStringLength(env, value) > 0;
}

static void lv_event_epoch(JNIEnv *env, int event, int code, int64_t elapsed, jint document_epoch) {
    jint host ← lv_counter(env, protected_view.record, 0);
    jint activity ← lv_counter(env, protected_view.record, 1);
    jint renderer ← lv_counter(env, protected_view.record, 2);
    if ((*env)->ExceptionCheck(env)) (*env)->ExceptionClear(env);
    __android_log_print(ANDROID_LOG_INFO, "IBLongView",
        "event=%d host_pid=%ld host_generation=%d activity_generation=%d renderer_generation=%d document_epoch=%d code=%d elapsed_ms=%" PRId64,
        event, (long)getpid(), host, activity, renderer, document_epoch, code, elapsed);
}

static void lv_event(JNIEnv *env, int event, int code, int64_t elapsed) {
    lv_event_epoch(env, event, code, elapsed, protected_view.document_epoch);
}

static int lv_utf8(JNIEnv *env, jstring text, unsigned char out[IB_LONGVIEW_RECORD_CAP + 1U], size_t *length) {
    jmethodID encode ← lv_method(env, "java/lang/String", "getBytes", "(Ljava/lang/String;)[B");
    jstring encoding ← encode ? (*env)->NewStringUTF(env, "UTF-8") : NULL;
    jbyteArray bytes ← text && encoding ? (*env)->CallObjectMethod(env, text, encode, encoding) : NULL;
    if (!bytes || (*env)->ExceptionCheck(env)) return -1;
    jsize size ← (*env)->GetArrayLength(env, bytes);
    if (size < 1 || size > (jint)IB_LONGVIEW_RECORD_CAP) return -1;
    (*env)->GetByteArrayRegion(env, bytes, 0, size, (jbyte *)out);
    if ((*env)->ExceptionCheck(env) || memchr(out, 0, (size_t)size)) return -1;
    out[size] ← 0;
    *length ← (size_t)size;
    return 0;
}

static jstring lv_text(JNIEnv *env, const unsigned char *bytes, size_t length) {
    if (!length || length > IB_LONGVIEW_RECORD_CAP) return NULL;
    jclass type ← (*env)->FindClass(env, "java/lang/String");
    jmethodID constructor ← type ? (*env)->GetMethodID(env, type, "<init>", "([BLjava/lang/String;)V") : NULL;
    jbyteArray input ← constructor ? (*env)->NewByteArray(env, (jsize)length) : NULL;
    if (input) (*env)->SetByteArrayRegion(env, input, 0, (jsize)length, (const jbyte *)bytes);
    jstring encoding ← input ? (*env)->NewStringUTF(env, "UTF-8") : NULL;
    jstring text ← encoding ? (*env)->NewObject(env, type, constructor, input, encoding) : NULL;
    /* Java's decoder replaces malformed input. Refuse that lossy conversion. */
    unsigned char encoded[IB_LONGVIEW_RECORD_CAP + 1U];
    size_t encoded_length ← 0;
    if (!text || lv_utf8(env, text, encoded, &encoded_length) != 0 ||
        encoded_length != length || memcmp(encoded, bytes, length)) return NULL;
    return text;
}

/* In particular, a failed rename and a failed sync after rename have
 * different consequences. Only retain the old binding if it still matches. */
static int lv_still_selected(JNIEnv *env) {
    char task[IB_LONGVIEW_ID_CAP + 1U], tab[IB_LONGVIEW_ID_CAP + 1U], navigation[IB_LONGVIEW_ID_CAP + 1U];
    unsigned char disk[IB_LONGVIEW_RECORD_CAP + 1U], memory[IB_LONGVIEW_RECORD_CAP + 1U];
    size_t used ← 0, length ← 0;
    char actual[IB_LONGVIEW_ID_CAP + 1U];
    jstring record ← protected_view.record;
    return record && ib_longview_store_read(&protected_view.store, task, tab, navigation, disk, &used) == 0 &&
        lv_utf8(env, record, memory, &length) == 0 && length == used && !memcmp(disk, memory, length) &&
        lv_ascii(env, lv_field(env, record, 0), actual, sizeof(actual)) && !strcmp(actual, task) &&
        lv_ascii(env, lv_field(env, record, 1), actual, sizeof(actual)) && !strcmp(actual, tab) &&
        lv_ascii(env, lv_field(env, record, 2), actual, sizeof(actual)) && !strcmp(actual, navigation);
}

static int lv_save(JNIEnv *env, jstring next, int initial) {
    if (!lv_nonempty(env, next) || lv_counter(env, next, 0) < 1) return -1;
    char task[IB_LONGVIEW_ID_CAP + 1U], tab[IB_LONGVIEW_ID_CAP + 1U], navigation[IB_LONGVIEW_ID_CAP + 1U];
    unsigned char bytes[IB_LONGVIEW_RECORD_CAP + 1U];
    size_t count ← 0;
    int ok ← lv_ascii(env, lv_field(env, next, 0), task, sizeof(task)) &&
        lv_ascii(env, lv_field(env, next, 1), tab, sizeof(tab)) &&
        lv_ascii(env, lv_field(env, next, 2), navigation, sizeof(navigation)) &&
        lv_utf8(env, next, bytes, &count) == 0;
    jstring retained ← ok ? (*env)->NewGlobalRef(env, next) : NULL;
    int64_t started ← lv_clock();
    if (retained) ok ← ib_longview_store_commit(&protected_view.store, task, tab,
        navigation, bytes, count, initial) == 0;
    else ok ← 0;
    if (ok) {
        if (protected_view.record) (*env)->DeleteGlobalRef(env, protected_view.record);
        protected_view.record ← retained;
    } else {
        if (retained) (*env)->DeleteGlobalRef(env, retained);
        protected_view.broken ← !initial || !lv_still_selected(env);
    }
    lv_event(env, 4, ok ? 0 : 1, lv_elapsed(started));
    return ok ? 0 : -1;
}

static void lv_clear_started_url(JNIEnv *env) {
    if (protected_view.started_url) (*env)->DeleteGlobalRef(env, protected_view.started_url);
    protected_view.started_url ← NULL;
}

static void lv_destroy_browser(JNIEnv *env) {
    jobject browser ← protected_view.browser;
    pthread_mutex_lock(&web_actions.mutex);
    web_actions.browser ← NULL;
    pthread_mutex_unlock(&web_actions.mutex);
    protected_view.browser ← NULL;
    protected_view.recovering ← 0;
    protected_view.document_epoch ← 0;
    protected_view.document_at ← -1;
    lv_clear_started_url(env);
    if (!browser) return;
    if ((*env)->ExceptionCheck(env)) (*env)->ExceptionClear(env);
    jmethodID parent_method ← lv_method(env, "android/view/View", "getParent", "()Landroid/view/ViewParent;");
    jobject parent ← parent_method ? (*env)->CallObjectMethod(env, browser, parent_method) : NULL;
    jmethodID remove ← lv_method(env, "android/view/ViewGroup", "removeView", "(Landroid/view/View;)V");
    if (parent && remove) (*env)->CallVoidMethod(env, parent, remove, browser);
    jmethodID stop ← lv_method(env, "android/webkit/WebView", "stopLoading", "()V");
    jmethodID destroy ← lv_method(env, "android/webkit/WebView", "destroy", "()V");
    if (stop) (*env)->CallVoidMethod(env, browser, stop);
    if (destroy) (*env)->CallVoidMethod(env, browser, destroy);
    if ((*env)->ExceptionCheck(env)) (*env)->ExceptionClear(env);
    (*env)->DeleteGlobalRef(env, browser);
}

static void lv_failure(JNIEnv *env) {
    protected_view.broken ← 1;
    lv_destroy_browser(env);
    lv_status(env, "Protected task state is unavailable or incomplete. Existing records were retained; no remote action was repeated.");
    lv_event(env, 12, 1, -1);
}

static int lv_setup(JNIEnv *env, jobject activity) {
    if (!activity || !lv_main_thread(env)) return -1;
    if (protected_view.ready) return protected_view.broken ? -1 : 0;
    if (protected_view.broken) return -1;
    jclass generated ← (*env)->FindClass(env, "Idric/Generated");
    protected_view.generated ← generated ? (*env)->NewGlobalRef(env, generated) : NULL;
    protected_view.start ← generated ? (*env)->GetStaticMethodID(env, generated, "longview_start",
        "(Ljava/lang/String;Ljava/lang/String;Ljava/lang/String;Ljava/lang/String;Ljava/lang/String;)Ljava/lang/String;") : NULL;
    protected_view.open ← protected_view.start ? (*env)->GetStaticMethodID(env, generated, "longview_open",
        "(Ljava/lang/String;Ljava/lang/String;)Ljava/lang/String;") : NULL;
    protected_view.attach ← protected_view.open ? (*env)->GetStaticMethodID(env, generated, "longview_attach",
        "(Ljava/lang/String;Ljava/lang/String;)Ljava/lang/String;") : NULL;
    protected_view.observe ← protected_view.attach ? (*env)->GetStaticMethodID(env, generated, "longview_observe",
        "(Ljava/lang/String;ILjava/lang/String;Ljava/lang/String;Ljava/lang/String;Ljava/lang/String;Ljava/lang/String;III)Ljava/lang/String;") : NULL;
    protected_view.field ← protected_view.observe ? (*env)->GetStaticMethodID(env, generated, "longview_field",
        "(Ljava/lang/String;I)Ljava/lang/String;") : NULL;
    protected_view.counter ← protected_view.field ? (*env)->GetStaticMethodID(env, generated, "longview_counter",
        "(Ljava/lang/String;I)I") : NULL;
    protected_view.review_label ← protected_view.counter ? (*env)->GetStaticMethodID(env, generated, "longview_review_label",
        "(Ljava/lang/String;Ljava/lang/String;)Ljava/lang/String;") : NULL;
    protected_view.read_method ← protected_view.review_label ? (*env)->GetStaticMethodID(env, generated, "longview_read_method",
        "(Ljava/lang/String;)I") : NULL;
    jclass client ← protected_view.read_method ? (*env)->FindClass(env, "org/isomorphisms/ib/LongViewClient") : NULL;
    jclass timing ← client ? (*env)->FindClass(env, "org/isomorphisms/ib/LongViewTimingCallback") : NULL;
    jclass recovery ← timing ? (*env)->FindClass(env, "org/isomorphisms/ib/LongViewRecoveryTask") : NULL;
    protected_view.client ← client ? (*env)->NewGlobalRef(env, client) : NULL;
    protected_view.timing ← timing ? (*env)->NewGlobalRef(env, timing) : NULL;
    protected_view.recovery ← recovery ? (*env)->NewGlobalRef(env, recovery) : NULL;
    /* A null return from shouldInterceptRequest authorizes the network.
     * Prepare a real rejection before creating any protected renderer. */
    jclass response ← recovery ? (*env)->FindClass(env, "android/webkit/WebResourceResponse") : NULL;
    jmethodID init ← response ? (*env)->GetMethodID(env, response, "<init>",
        "(Ljava/lang/String;Ljava/lang/String;ILjava/lang/String;Ljava/util/Map;Ljava/io/InputStream;)V") : NULL;
    jstring mime ← init ? (*env)->NewStringUTF(env, "text/plain") : NULL;
    jstring encoding ← mime ? (*env)->NewStringUTF(env, "UTF-8") : NULL;
    jstring reason ← encoding ? (*env)->NewStringUTF(env, "Protected change refused") : NULL;
    jobject refused ← reason ? (*env)->NewObject(env, response, init, mime, encoding, 403, reason, NULL, NULL) : NULL;
    protected_view.refused ← refused ? (*env)->NewGlobalRef(env, refused) : NULL;
    jmethodID files_method ← lv_method(env, "android/content/Context", "getFilesDir", "()Ljava/io/File;");
    jobject files ← files_method ? (*env)->CallObjectMethod(env, activity, files_method) : NULL;
    jmethodID canonical ← lv_method(env, "java/io/File", "getCanonicalPath", "()Ljava/lang/String;");
    jstring path ← files && canonical ? (*env)->CallObjectMethod(env, files, canonical) : NULL;
    char directory[4096];
    int ok ← protected_view.generated && protected_view.client && protected_view.timing && protected_view.recovery && protected_view.refused &&
        lv_ascii(env, path, directory, sizeof(directory)) && lv_random(protected_view.host) == 0 &&
        ib_longview_store_open(&protected_view.store, directory) == 0;
    if (ok) {
        char task[IB_LONGVIEW_ID_CAP + 1U], tab[IB_LONGVIEW_ID_CAP + 1U], navigation[IB_LONGVIEW_ID_CAP + 1U];
        unsigned char record[IB_LONGVIEW_RECORD_CAP + 1U];
        size_t length ← 0;
        int found ← ib_longview_store_read(&protected_view.store, task, tab, navigation, record, &length);
        if (found == 0) {
            jstring decoded ← lv_text(env, record, length);
            char actual[IB_LONGVIEW_ID_CAP + 1U];
            ok ← decoded && lv_counter(env, decoded, 0) > 0 &&
                lv_ascii(env, lv_field(env, decoded, 0), actual, sizeof(actual)) && !strcmp(actual, task) &&
                lv_ascii(env, lv_field(env, decoded, 1), actual, sizeof(actual)) && !strcmp(actual, tab) &&
                lv_ascii(env, lv_field(env, decoded, 2), actual, sizeof(actual)) && !strcmp(actual, navigation);
            if (ok) protected_view.record ← (*env)->NewGlobalRef(env, decoded);
            ok ← ok && protected_view.record;
            if (ok) {
                /* A missing/damaged selected journal blocks its own renderer.
                 * Other intact journals can still be inspected and selected. */
                ib_admin_transaction current;
                lv_install_actions(ib_admin_recover_at(&current, protected_view.store.state, task) == 0 ?
                    &current : NULL);
            }
        } else ok ← found == 1;
    }
    if ((*env)->ExceptionCheck(env)) { (*env)->ExceptionClear(env); ok ← 0; }
    protected_view.ready ← ok;
    protected_view.broken ← !ok;
    return ok ? 0 : -1;
}

static int lv_bind(JNIEnv *env, jobject activity) {
    if (protected_view.activity && (*env)->IsSameObject(env, protected_view.activity, activity)) return 0;
    lv_destroy_browser(env);
    if (protected_view.activity) (*env)->DeleteWeakGlobalRef(env, protected_view.activity);
    protected_view.activity ← (*env)->NewWeakGlobalRef(env, activity);
    return protected_view.activity ? 1 : -1;
}

static int lv_set_document_epoch(JNIEnv *env, jobject observer, jint value) {
    jclass type ← observer ? (*env)->GetObjectClass(env, observer) : NULL;
    jfieldID field ← type ? (*env)->GetFieldID(env, type, "documentEpoch", "Ljava/lang/Integer;") : NULL;
    jclass integer ← field ? (*env)->FindClass(env, "java/lang/Integer") : NULL;
    jmethodID boxed ← integer ? (*env)->GetStaticMethodID(env, integer, "valueOf", "(I)Ljava/lang/Integer;") : NULL;
    jobject number ← boxed ? (*env)->CallStaticObjectMethod(env, integer, boxed, value) : NULL;
    if (number && !(*env)->ExceptionCheck(env)) (*env)->SetObjectField(env, observer, field, number);
    return number && !(*env)->ExceptionCheck(env);
}

static jobject lv_observer(JNIEnv *env, jclass type) {
    jmethodID constructor ← (*env)->GetMethodID(env, type, "<init>", "()V");
    jobject result ← constructor ? (*env)->NewObject(env, type, constructor) : NULL;
    jfieldID snapshot ← result ? (*env)->GetFieldID(env, type, "observationRecord", "Ljava/lang/String;") : NULL;
    if (snapshot) (*env)->SetObjectField(env, result, snapshot, protected_view.record);
    return snapshot && lv_set_document_epoch(env, result, protected_view.document_epoch) ? result : NULL;
}

static jint lv_document_epoch(JNIEnv *env, jobject observer) {
    jclass type ← observer ? (*env)->GetObjectClass(env, observer) : NULL;
    jfieldID field ← type ? (*env)->GetFieldID(env, type, "documentEpoch", "Ljava/lang/Integer;") : NULL;
    jobject number ← field ? (*env)->GetObjectField(env, observer, field) : NULL;
    jmethodID value ← number ? lv_method(env, "java/lang/Integer", "intValue", "()I") : NULL;
    return value ? (*env)->CallIntMethod(env, number, value) : -1;
}

static jstring lv_snapshot(JNIEnv *env, jobject observer) {
    jclass type ← observer ? (*env)->GetObjectClass(env, observer) : NULL;
    jfieldID field ← type ? (*env)->GetFieldID(env, type, "observationRecord", "Ljava/lang/String;") : NULL;
    return field ? (*env)->GetObjectField(env, observer, field) : NULL;
}

static jstring lv_observed(JNIEnv *env, jstring snapshot, jint kind) {
    if (!lv_nonempty(env, snapshot) || !protected_view.record) return NULL;
    jstring task ← lv_field(env, snapshot, 0), tab ← lv_field(env, snapshot, 1);
    jstring navigation ← lv_field(env, snapshot, 2), host ← lv_field(env, snapshot, 4);
    jstring renderer ← lv_field(env, snapshot, 5);
    jint host_generation ← lv_counter(env, snapshot, 0), activity_generation ← lv_counter(env, snapshot, 1);
    jint renderer_generation ← lv_counter(env, snapshot, 2);
    return task && tab && navigation && host && renderer && !(*env)->ExceptionCheck(env) ?
        (*env)->CallStaticObjectMethod(env, protected_view.generated, protected_view.observe,
            protected_view.record, kind, task, tab, navigation, host, renderer,
            host_generation, activity_generation, renderer_generation) : NULL;
}

static int lv_current(JNIEnv *env, jobject self, jobject web) {
    if (protected_view.broken || !lv_main_thread(env) || !protected_view.browser ||
        (web && !(*env)->IsSameObject(env, web, protected_view.browser))) return 0;
    return lv_nonempty(env, lv_observed(env, lv_snapshot(env, self), 1));
}

/* Never keep a protected URI, query, hash or form body on disk. While this
 * renderer is live refuse another possible mutation to the same endpoint,
 * even if the page changes the query. A new renderer has no write permission
 * at all when the selected task has unresolved changes. */
static int lv_destination(JNIEnv *env, jobject request, char digest[65]) {
    jmethodID get ← lv_method(env, "android/webkit/WebResourceRequest", "getUrl", "()Landroid/net/Uri;");
    jobject uri ← get ? (*env)->CallObjectMethod(env, request, get) : NULL;
    jmethodID text ← lv_method(env, "android/net/Uri", "toString", "()Ljava/lang/String;");
    jstring address ← uri && text ? (*env)->CallObjectMethod(env, uri, text) : NULL;
    if (!address || (*env)->ExceptionCheck(env) ||
        (*env)->GetStringLength(env, address) > LV_ATTRIBUTION_URL_CAP) return 0;
    const char *bytes ← (*env)->GetStringUTFChars(env, address, NULL);
    if (!bytes) return 0;
    size_t length ← strcspn(bytes, "?#");
    if (length) ib_reader_sha256_hex((const unsigned char *)bytes, length, digest);
    (*env)->ReleaseStringUTFChars(env, address, bytes);
    return length > 0;
}

JNIEXPORT jobject JNICALL
Java_org_isomorphisms_ib_LongViewClient_shouldInterceptRequest(JNIEnv *env, jobject self,
        jobject web, jobject request) {
    jmethodID get ← lv_method(env, "android/webkit/WebResourceRequest", "getMethod", "()Ljava/lang/String;");
    jstring verb ← request && get ? (*env)->CallObjectMethod(env, request, get) : NULL;
    jint read ← verb && !(*env)->ExceptionCheck(env) ? (*env)->CallStaticIntMethod(env,
        protected_view.generated, protected_view.read_method, verb) : -1;
    char digest[65];
    if (read == 0 && !(*env)->ExceptionCheck(env) && !lv_destination(env, request, digest)) read ← -1;
    if ((*env)->ExceptionCheck(env)) { (*env)->ExceptionClear(env); read ← -1; }
    pthread_mutex_lock(&web_actions.mutex);
    int current ← web && web_actions.browser && (*env)->IsSameObject(env, web_actions.browser, web);
    int allowed ← current && read == 1;
    if (current && !web_actions.failed && read == 0) {
        allowed ← ib_admin_before_web_write(&web_actions.action, digest) == 0;
        if (!allowed && !ib_admin_unresolved(&web_actions.action)) web_actions.failed ← 1;
    }
    pthread_mutex_unlock(&web_actions.mutex);
    if (current && read != 1) {
        /* View.post is thread-safe. The client carries the immutable renderer
         * observation checked again on the Looper before touching the UI. */
        jmethodID post ← lv_method(env, "android/view/View", "post", "(Ljava/lang/Runnable;)Z");
        if (post) (void)(*env)->CallBooleanMethod(env, web, post, self);
        if ((*env)->ExceptionCheck(env)) (*env)->ExceptionClear(env);
    }
    return allowed ? NULL : (*env)->NewLocalRef(env, protected_view.refused);
}

JNIEXPORT void JNICALL
Java_org_isomorphisms_ib_LongViewClient_run(JNIEnv *env, jobject self) {
    if ((*env)->PushLocalFrame(env, 96) != 0) return;
    if (lv_current(env, self, NULL) && lv_unresolved())
        lv_status(env, "Protected change awaiting verification.");
    if ((*env)->ExceptionCheck(env)) (*env)->ExceptionClear(env);
    (*env)->PopLocalFrame(env, NULL);
}

/* Android's commit/finish/error callbacks carry a URL but no immutable
 * document identity. Only the first start of an attachment is attributable.
 * Any additional start or mismatch leaves later observations unknown. The
 * bounded URL is transient and is never logged or stored in a task record. */
static int lv_attributed_document(JNIEnv *env, jobject web, jstring url) {
    int ok ← protected_view.document_epoch == 1 && protected_view.started_url && url &&
        !(*env)->ExceptionCheck(env);
    jsize length ← ok ? (*env)->GetStringLength(env, url) : 0;
    ok ← ok && length > 0 && length <= LV_ATTRIBUTION_URL_CAP;
    jmethodID equals ← ok ? lv_method(env, "java/lang/String", "equals", "(Ljava/lang/Object;)Z") : NULL;
    ok ← equals && (*env)->CallBooleanMethod(env, url, equals, protected_view.started_url) &&
        !(*env)->ExceptionCheck(env);
    jmethodID get ← ok ? lv_method(env, "android/webkit/WebView", "getUrl", "()Ljava/lang/String;") : NULL;
    jstring current ← get ? (*env)->CallObjectMethod(env, web, get) : NULL;
    ok ← current && !(*env)->ExceptionCheck(env) &&
        (*env)->CallBooleanMethod(env, url, equals, current) && !(*env)->ExceptionCheck(env);
    if (!ok) lv_clear_started_url(env);
    return ok;
}

static int lv_record_loss(JNIEnv *env) {
    if (!protected_view.browser || !protected_view.record) return 0;
    jstring next ← lv_observed(env, protected_view.record, 0);
    return lv_nonempty(env, next) ? lv_save(env, next, 0) : -1;
}

static void lv_surfaces(JNIEnv *env, jobject activity, int visible) {
    /* Revoke outstanding visit searches before switching the reader surface.
     * Closing History normally reveals the reader, so do that first. */
    if (visible) ib_reader_workbench_visible(env, activity, 0);
    lv_visibility(env, lv_view(env, activity, LV_PANEL), visible ? 0 : 8);
    lv_visibility(env, lv_view(env, activity, LV_STATUS), visible || lv_unresolved() ? 0 : 8);
    lv_visibility(env, lv_view(env, activity, LV_READER_SCROLL), visible ? 8 : 0);
    lv_visibility(env, lv_view(env, activity, LV_REFLOW_BUTTON), visible ? 8 : 0);
    lv_visibility(env, lv_view(env, activity, LV_BACK_BUTTON), visible ? 8 : 0);
    lv_visibility(env, lv_view(env, activity, LV_FORWARD_BUTTON), visible ? 8 : 0);
    if (visible) {
        lv_visibility(env, lv_view(env, activity, 0x7f030025), 8);
        lv_visibility(env, lv_view(env, activity, LV_GOOGLE_PANEL), 8);
        lv_visibility(env, lv_view(env, activity, LV_SOURCES_PANEL), 8);
    }
}

static int lv_allowed(JNIEnv *env, jstring url) {
    if (!protected_view.record || !url) return 0;
    jstring task ← lv_field(env, protected_view.record, 0), tab ← lv_field(env, protected_view.record, 1);
    jstring navigation ← lv_field(env, protected_view.record, 2), host ← lv_field(env, protected_view.record, 4);
    jstring checked ← task && tab && navigation && host && !(*env)->ExceptionCheck(env) ?
        (*env)->CallStaticObjectMethod(env, protected_view.generated, protected_view.start,
            task, tab, navigation, host, url) : NULL;
    return lv_nonempty(env, checked);
}

#if defined(__x86_64__)
/* The API 29 x86_64 system WebView 74.0.3729.185 can abort the whole IB
 * process in SkGlyph during GPU rasterization. Limit the software layer to
 * that provider build and this protected view. Leave the window and the
 * ordinary native reader hardware accelerated. */
static int lv_legacy_webview_layer(JNIEnv *env, jclass web_type, jobject browser) {
    jclass version ← (*env)->FindClass(env, "android/os/Build$VERSION");
    jfieldID sdk ← version ? (*env)->GetStaticFieldID(env, version, "SDK_INT", "I") : NULL;
    if (!sdk || (*env)->GetStaticIntField(env, version, sdk) != 29) return !(*env)->ExceptionCheck(env);
    jmethodID current ← (*env)->GetStaticMethodID(env, web_type, "getCurrentWebViewPackage",
        "()Landroid/content/pm/PackageInfo;");
    jobject info ← current ? (*env)->CallStaticObjectMethod(env, web_type, current) : NULL;
    if (!info || (*env)->ExceptionCheck(env)) return !(*env)->ExceptionCheck(env);
    jclass type ← (*env)->GetObjectClass(env, info);
    jmethodID code ← type ? (*env)->GetMethodID(env, type, "getLongVersionCode", "()J") : NULL;
    if (!code || (*env)->CallLongMethod(env, info, code) != 373018565) return !(*env)->ExceptionCheck(env);
    jfieldID field ← (*env)->GetFieldID(env, type, "packageName", "Ljava/lang/String;");
    jstring name ← field ? (*env)->GetObjectField(env, info, field) : NULL;
    char provider[64];
    if (!lv_ascii(env, name, provider, sizeof(provider)) || strcmp(provider, "com.android.webview"))
        return !(*env)->ExceptionCheck(env);
    jmethodID layer ← lv_method(env, "android/view/View", "setLayerType", "(ILandroid/graphics/Paint;)V");
    jmethodID readback ← lv_method(env, "android/view/View", "getLayerType", "()I");
    if (!layer || !readback) return 0;
    (*env)->CallVoidMethod(env, browser, layer, 1 /* LAYER_TYPE_SOFTWARE */, NULL);
    if ((*env)->ExceptionCheck(env) || (*env)->CallIntMethod(env, browser, readback) != 1) return 0;
    __android_log_print(ANDROID_LOG_INFO, "IBLongView", "protected WebView 373018565 software layer");
    return 1;
}
#endif

static int lv_start_renderer(JNIEnv *env, jobject activity, jstring url) {
    if (protected_view.broken || protected_view.browser || !lv_allowed(env, url)) return -1;
    char task[IB_ADMIN_TASK_CAP + 1];
    ib_admin_transaction current;
    if (!lv_ascii(env, lv_field(env, protected_view.record, 0), task, sizeof(task)) ||
        ib_admin_recover_at(&current, protected_view.store.state, task) != 0) {
        lv_install_actions(NULL);
        return -1;
    }
    lv_install_actions(&current);
    char renderer[49];
    if (lv_random(renderer) != 0) return -1;
    jstring renderer_id ← (*env)->NewStringUTF(env, renderer);
    jstring next ← renderer_id ? (*env)->CallStaticObjectMethod(env, protected_view.generated,
        protected_view.attach, protected_view.record, renderer_id) : NULL;
    if (!lv_nonempty(env, next)) return -1;
    int64_t before ← lv_clock();
    jclass web_type ← (*env)->FindClass(env, "android/webkit/WebView");
    jmethodID constructor ← web_type ? (*env)->GetMethodID(env, web_type, "<init>", "(Landroid/content/Context;)V") : NULL;
    jobject browser ← constructor ? (*env)->NewObject(env, web_type, constructor, activity) : NULL;
    if (!browser || (*env)->ExceptionCheck(env)) return -1;
    protected_view.document_epoch ← 0;
    protected_view.document_at ← -1;
    lv_clear_started_url(env);
    protected_view.browser ← (*env)->NewGlobalRef(env, browser);
#if defined(__x86_64__)
    if (protected_view.browser && !lv_legacy_webview_layer(env, web_type, browser)) {
        lv_destroy_browser(env);
        return -1;
    }
#endif
    if (!protected_view.browser || lv_save(env, next, 0) != 0) {
        lv_destroy_browser(env);
        return -1;
    }
    jobject client ← protected_view.browser ? lv_observer(env, protected_view.client) : NULL;
    jmethodID set_id ← lv_method(env, "android/view/View", "setId", "(I)V");
    if (set_id) (*env)->CallVoidMethod(env, browser, set_id, LV_WEBVIEW);
    jmethodID save ← lv_method(env, "android/view/View", "setSaveEnabled", "(Z)V");
    if (save) (*env)->CallVoidMethod(env, browser, save, JNI_FALSE);
    jmethodID settings_method ← lv_method(env, "android/webkit/WebView", "getSettings", "()Landroid/webkit/WebSettings;");
    jobject settings ← settings_method ? (*env)->CallObjectMethod(env, browser, settings_method) : NULL;
    static const char *const names[] ← {
        "setJavaScriptEnabled", "setDomStorageEnabled", "setAllowFileAccess", "setAllowContentAccess",
        "setSupportMultipleWindows", "setJavaScriptCanOpenWindowsAutomatically", "setSafeBrowsingEnabled"
    };
    for (unsigned i ← 0; settings && i < 7U && !(*env)->ExceptionCheck(env); ++i) {
        jmethodID method ← lv_method(env, "android/webkit/WebSettings", names[i], "(Z)V");
        if (method) (*env)->CallVoidMethod(env, settings, method, (jboolean)(i == 0U || i == 1U || i == 6U));
    }
    jmethodID mixed ← lv_method(env, "android/webkit/WebSettings", "setMixedContentMode", "(I)V");
    if (settings && mixed) (*env)->CallVoidMethod(env, settings, mixed, 1);
    jmethodID priority ← lv_method(env, "android/webkit/WebView", "setRendererPriorityPolicy", "(IZ)V");
    if (priority) (*env)->CallVoidMethod(env, browser, priority, 2, JNI_FALSE);
    jmethodID set_client ← lv_method(env, "android/webkit/WebView", "setWebViewClient", "(Landroid/webkit/WebViewClient;)V");
    if (client && set_client) (*env)->CallVoidMethod(env, browser, set_client, client);
    jobject panel ← lv_view(env, activity, LV_PANEL);
    jmethodID add ← lv_method(env, "android/view/ViewGroup", "addView", "(Landroid/view/View;II)V");
    if (panel && add) (*env)->CallVoidMethod(env, panel, add, browser, -1, -1);
    int ok ← protected_view.browser && client && settings && mixed && priority && set_client && panel && add &&
        !(*env)->ExceptionCheck(env);
    if (!ok) { (void)lv_record_loss(env); lv_destroy_browser(env); return -1; }
    protected_view.visible ← 1;
    lv_surfaces(env, activity, 1);
    lv_status(env, "Protected page loading. Session usability is unconfirmed; recovery retains only its origin.");
    lv_event(env, 2, 0, lv_elapsed(before));
    protected_view.requested_at ← lv_clock();
    pthread_mutex_lock(&web_actions.mutex);
    web_actions.browser ← protected_view.browser;
    pthread_mutex_unlock(&web_actions.mutex);
    jmethodID load ← lv_method(env, "android/webkit/WebView", "loadUrl", "(Ljava/lang/String;)V");
    if (load) (*env)->CallVoidMethod(env, browser, load, url);
    if (!load || (*env)->ExceptionCheck(env)) { (void)lv_record_loss(env); lv_destroy_browser(env); return -1; }
    lv_event(env, 1, 0, 0);
    return 0;
}

static int lv_open_host(JNIEnv *env) {
    jstring host ← (*env)->NewStringUTF(env, protected_view.host);
    jstring next ← host ? (*env)->CallStaticObjectMethod(env, protected_view.generated,
        protected_view.open, protected_view.record, host) : NULL;
    if (!lv_nonempty(env, next) || lv_save(env, next, 0) != 0) return -1;
    protected_view.opened ← 1;
    return 0;
}

/* The selector describes the foreground task only. Rebuild the other-task
 * control from the existing journals, including pre-upgrade tasks. Retain
 * only the one checked record displayed, never another attached renderer. */
static void lv_pending(JNIEnv *env, jobject activity, int advance) {
    char selected[IB_ADMIN_TASK_CAP + 1], task[IB_ADMIN_TASK_CAP + 1] ← "";
    unsigned count ← 0;
    int scan ← 0;
    if (protected_view.record) {
        scan ← lv_ascii(env, lv_field(env, protected_view.record, 0), selected, sizeof(selected)) ?
            ib_admin_next_unresolved_at(protected_view.store.state, selected,
                advance ? protected_view.pending_task : "", task, &count) : -1;
    }
    if (protected_view.pending_record) (*env)->DeleteGlobalRef(env, protected_view.pending_record);
    protected_view.pending_record ← NULL;
    strcpy(protected_view.pending_task, task);
    jobject button ← lv_view(env, activity, LV_PENDING);
    jobject next ← lv_view(env, activity, LV_NEXT);
    lv_visibility(env, next, count > 1 ? 0 : 8);
    if (!count && !scan) { lv_visibility(env, button, 8); return; }
    jstring label ← NULL;
    unsigned char bytes[IB_LONGVIEW_RECORD_CAP + 1U];
    size_t length ← 0;
    if (count && ib_longview_store_read_task(&protected_view.store, task, bytes, &length) == 0) {
        jstring decoded ← lv_text(env, bytes, length);
        jstring key ← decoded ? (*env)->NewStringUTF(env, task) : NULL;
        label ← key ? (*env)->CallStaticObjectMethod(env, protected_view.generated,
            protected_view.review_label, key, decoded) : NULL;
        if (lv_nonempty(env, label)) protected_view.pending_record ← (*env)->NewGlobalRef(env, decoded);
    }
    if ((*env)->ExceptionCheck(env)) (*env)->ExceptionClear(env);
    if (!protected_view.pending_record) {
        char warning[128];
        if (count) snprintf(warning, sizeof(warning), "Task %.8s needs verification. Record unavailable.", task);
        label ← (*env)->NewStringUTF(env, count ? warning : "Unable to check other protected tasks.");
    } else if (scan) {
        jmethodID concat ← lv_method(env, "java/lang/String", "concat", "(Ljava/lang/String;)Ljava/lang/String;");
        jstring suffix ← (*env)->NewStringUTF(env, " (some journals unavailable)");
        if (concat && suffix) label ← (*env)->CallObjectMethod(env, label, concat, suffix);
    }
    jmethodID set ← lv_method(env, "android/widget/TextView", "setText", "(Ljava/lang/CharSequence;)V");
    if (button && set && label) (*env)->CallVoidMethod(env, button, set, label);
    jmethodID enable ← lv_method(env, "android/view/View", "setEnabled", "(Z)V");
    if (button && enable) (*env)->CallVoidMethod(env, button, enable, (jboolean)(protected_view.pending_record != NULL));
    lv_visibility(env, button, 0);
}

static void lv_leave_renderer(JNIEnv *env, jobject activity) {
    lv_destroy_browser(env);
    if (protected_view.visible) lv_surfaces(env, activity, 0);
    protected_view.visible ← 0;
}

/* Explicit offline selection. Revalidate the displayed bytes, identities,
 * tab, history and outstanding journal before handing over the binding.
 * Resume is a separate user action and the only path here to the network. */
static int lv_select_pending(JNIEnv *env, jobject activity) {
    jstring record ← protected_view.pending_record;
    char tab[IB_LONGVIEW_ID_CAP + 1U], navigation[IB_LONGVIEW_ID_CAP + 1U];
    const char *task ← protected_view.pending_task;
    unsigned char bytes[IB_LONGVIEW_RECORD_CAP + 1U];
    size_t length ← 0;
    ib_admin_transaction candidate;
    if (!record || !lv_ascii(env, lv_field(env, record, 1), tab, sizeof(tab)) ||
        !lv_ascii(env, lv_field(env, record, 2), navigation, sizeof(navigation)) ||
        lv_utf8(env, record, bytes, &length) != 0 ||
        !ib_longview_store_matches(&protected_view.store, task, tab, navigation, bytes, length) ||
        ib_admin_recover_at(&candidate, protected_view.store.state, task) != 0) return -1;
    if (!ib_admin_unresolved(&candidate) || lv_record_loss(env) != 0) {
        ib_admin_close(&candidate);
        return -1;
    }
    lv_leave_renderer(env, activity);
    if (ib_longview_store_select(&protected_view.store, task, tab, navigation, bytes, length) != 0) {
        ib_admin_close(&candidate);
        protected_view.broken ← !lv_still_selected(env);
        return -1;
    }
    (*env)->DeleteGlobalRef(env, protected_view.record);
    protected_view.record ← record;
    protected_view.pending_record ← NULL;
    protected_view.opened ← 0;
    protected_view.replacements ← 0;
    lv_install_actions(&candidate);
    lv_visibility(env, lv_view(env, activity, LV_SOURCES_PANEL), 8);
    return 0;
}

JNIEXPORT void JNICALL
Java_org_isomorphisms_ib_LongViewBridge_review(JNIEnv *env, jclass type, jobject activity, jobject clicked) {
    (void)type;
    if ((*env)->PushLocalFrame(env, 96) != 0) return;
    if (clicked && lv_main_thread(env) && !protected_view.broken && protected_view.activity &&
        (*env)->IsSameObject(env, activity, protected_view.activity)) {
        if ((*env)->IsSameObject(env, clicked, lv_view(env, activity, LV_NEXT))) {
            lv_pending(env, activity, 1);
        } else if (protected_view.pending_record &&
                   (*env)->IsSameObject(env, clicked, lv_view(env, activity, LV_PENDING))) {
            int result ← lv_select_pending(env, activity);
            if (protected_view.broken) lv_failure(env);
            else {
                lv_status(env, result == 0 ? "Protected change awaiting verification." :
                    "Unable to select that protected task. Check the site before trying again.");
                lv_pending(env, activity, 0);
            }
        }
    }
    if ((*env)->ExceptionCheck(env)) (*env)->ExceptionClear(env);
    (*env)->PopLocalFrame(env, NULL);
}

JNIEXPORT jint JNICALL
Java_org_isomorphisms_ib_LongViewBridge_open(JNIEnv *env, jclass type, jobject activity, jstring url) {
    (void)type;
    if ((*env)->PushLocalFrame(env, 96) != 0) return -1;
    int ok ← lv_setup(env, activity) == 0 && lv_bind(env, activity) >= 0;
    char task[49], tab[49], navigation[49];
    jstring next ← NULL;
    if (ok) ok ← lv_random(task) == 0 && lv_random(tab) == 0 && lv_random(navigation) == 0;
    if (ok) {
        jstring task_id ← (*env)->NewStringUTF(env, task), tab_id ← (*env)->NewStringUTF(env, tab);
        jstring navigation_id ← (*env)->NewStringUTF(env, navigation), host_id ← (*env)->NewStringUTF(env, protected_view.host);
        next ← task_id && tab_id && navigation_id && host_id ? (*env)->CallStaticObjectMethod(env,
            protected_view.generated, protected_view.start, task_id, tab_id, navigation_id, host_id, url) : NULL;
        ok ← lv_nonempty(env, next);
    }
    int admitted ← ok;
    if (ok) {
        ib_admin_transaction candidate ← { .directory_fd ← -1 };
        ok ← ib_admin_open_at(&candidate, protected_view.store.state, task) == 0 &&
            !candidate.revision && lv_record_loss(env) == 0;
        if (ok) {
            lv_leave_renderer(env, activity);
            ok ← lv_save(env, next, 1) == 0;
        }
        if (ok) {
            lv_install_actions(&candidate);
            protected_view.opened ← 1;
            protected_view.replacements ← 0;
            lv_pending(env, activity, 0);
            ok ← lv_start_renderer(env, activity, url) == 0;
        }
        ib_admin_close(&candidate);
    }
    if (!ok) {
        if (protected_view.broken) lv_failure(env);
        else if (admitted) lv_status(env, "Could not open the protected page. Check the saved task before trying again.");
        else lv_status(env, "Protected navigation refused. Enter an ordinary HTTP(S) address without user information or control characters.");
    }
    if ((*env)->ExceptionCheck(env)) (*env)->ExceptionClear(env);
    (*env)->PopLocalFrame(env, NULL);
    return ok ? 0 : -1;
}

JNIEXPORT jint JNICALL
Java_org_isomorphisms_ib_LongViewBridge_reopen(JNIEnv *env, jclass type, jobject activity) {
    (void)type;
    if ((*env)->PushLocalFrame(env, 96) != 0) return -1;
    int ok ← lv_setup(env, activity) == 0;
    int changed ← ok ? lv_bind(env, activity) : -1;
    ok ← ok && changed >= 0 && protected_view.record;
    if (ok && (!protected_view.opened || changed > 0)) ok ← lv_open_host(env) == 0;
    if (ok && !protected_view.browser) ok ← lv_start_renderer(env, activity, lv_field(env, protected_view.record, 3)) == 0;
    if (ok) {
        protected_view.visible ← 1;
        lv_surfaces(env, activity, 1);
        lv_event(env, 9, 0, -1);
    } else if (protected_view.broken) lv_failure(env);
    else lv_status(env, "No complete protected task is available. Open a protected page to begin one.");
    if ((*env)->ExceptionCheck(env)) (*env)->ExceptionClear(env);
    (*env)->PopLocalFrame(env, NULL);
    return ok ? 0 : -1;
}

JNIEXPORT jint JNICALL
Java_org_isomorphisms_ib_LongViewBridge_resume(JNIEnv *env, jclass type, jobject activity) {
    (void)type;
    if ((*env)->PushLocalFrame(env, 96) != 0) return -1;
    int ok ← lv_setup(env, activity) == 0;
    int was_visible ← protected_view.visible;
    int changed ← ok ? lv_bind(env, activity) : -1;
    ok ← ok && changed >= 0;
    /* Hidden protected work still observes a genuine Activity replacement;
     * view visibility controls attachment, not browser-owned generations. */
    if (ok && changed > 0 && protected_view.record && protected_view.opened)
        ok ← lv_open_host(env) == 0;
    if (ok && changed > 0) lv_pending(env, activity, 0);
    if (ok && !protected_view.browser && lv_unresolved()) {
        protected_view.visible ← 0;
        lv_status(env, "Protected action awaiting verification.");
    } else if (ok && was_visible && changed > 0 && protected_view.record) {
        if (!protected_view.opened) ok ← lv_open_host(env) == 0;
        if (ok) ok ← lv_start_renderer(env, activity, lv_field(env, protected_view.record, 3)) == 0;
    } else if (ok && was_visible && protected_view.browser) {
        lv_surfaces(env, activity, 1);
        lv_event(env, 9, 0, -1);
    }
    if (!ok) lv_failure(env);
    if ((*env)->ExceptionCheck(env)) (*env)->ExceptionClear(env);
    (*env)->PopLocalFrame(env, NULL);
    return ok ? (protected_view.visible && protected_view.browser ? 1 : 0) : -1;
}

JNIEXPORT void JNICALL
Java_org_isomorphisms_ib_LongViewBridge_hide(JNIEnv *env, jclass type, jobject activity) {
    (void)type;
    if ((*env)->PushLocalFrame(env, 64) != 0) return;
    if (lv_main_thread(env) && protected_view.activity && (*env)->IsSameObject(env, protected_view.activity, activity)) {
        /* A deliberate reader navigation only changes visibility. Keep the
         * same live form so Resume can restore it without another request. */
        if (protected_view.visible) {
            protected_view.visible ← 0;
            lv_surfaces(env, activity, 0);
        }
    }
    if ((*env)->ExceptionCheck(env)) (*env)->ExceptionClear(env);
    (*env)->PopLocalFrame(env, NULL);
}

JNIEXPORT void JNICALL
Java_org_isomorphisms_ib_LongViewBridge_detach(JNIEnv *env, jclass type, jobject activity) {
    (void)type;
    if ((*env)->PushLocalFrame(env, 64) != 0) return;
    if (lv_main_thread(env) && protected_view.activity && (*env)->IsSameObject(env, protected_view.activity, activity)) {
        int ok ← lv_record_loss(env) == 0;
        lv_destroy_browser(env);
        (*env)->DeleteWeakGlobalRef(env, protected_view.activity);
        protected_view.activity ← NULL;
        if (!ok) protected_view.broken ← 1;
    }
    if ((*env)->ExceptionCheck(env)) (*env)->ExceptionClear(env);
    (*env)->PopLocalFrame(env, NULL);
}

static void lv_measure(JNIEnv *env) {
    jobject callback ← lv_observer(env, protected_view.timing);
    jstring script ← callback ? (*env)->NewStringUTF(env,
        "(()=>{const n=performance.getEntriesByType('navigation')[0];if(!n)return[-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1];"
        "const q=v=>Number.isFinite(v)&&v>=0&&v<=1000000000000?Math.floor(v):-1;"
        "const p=name=>{const e=performance.getEntriesByName(name,'paint')[0];return e?e.startTime:-1};"
        "const r=performance.getEntriesByType('resource');const b=r.reduce((sum,e)=>sum+e.transferSize,0);"
        "return[n.domainLookupEnd-n.domainLookupStart,n.connectEnd-n.connectStart,"
        "n.secureConnectionStart?n.connectEnd-n.secureConnectionStart:-1,n.responseStart-n.requestStart,"
        "n.responseEnd-n.responseStart,n.domContentLoadedEventEnd||-1,n.loadEventEnd||-1,n.transferSize,"
        "p('first-paint'),p('first-contentful-paint'),r.length,b].map(q)})()") : NULL;
    jmethodID evaluate ← lv_method(env, "android/webkit/WebView", "evaluateJavascript", "(Ljava/lang/String;Landroid/webkit/ValueCallback;)V");
    if (script && evaluate && protected_view.browser) (*env)->CallVoidMethod(env, protected_view.browser, evaluate, script, callback);
}

JNIEXPORT void JNICALL
Java_org_isomorphisms_ib_LongViewClient_onPageStarted(JNIEnv *env, jobject self, jobject web, jstring url, jobject icon) {
    (void)icon;
    if ((*env)->PushLocalFrame(env, 96) != 0) return;
    if (lv_current(env, self, web)) {
        if (!lv_allowed(env, url)) {
            lv_clear_started_url(env);
            jmethodID stop ← lv_method(env, "android/webkit/WebView", "stopLoading", "()V");
            if (stop) (*env)->CallVoidMethod(env, web, stop);
            lv_status(env, "This navigation requires a supported external authorization step or is not an ordinary web address.");
            lv_event_epoch(env, 7, 1, -1, 0);
        } else if (protected_view.document_epoch < INT32_MAX) {
            ++protected_view.document_epoch;
            protected_view.document_at ← lv_clock();
            lv_clear_started_url(env);
            jsize length ← (*env)->GetStringLength(env, url);
            if (protected_view.document_epoch == 1 && length > 0 && length <= LV_ATTRIBUTION_URL_CAP)
                protected_view.started_url ← (*env)->NewGlobalRef(env, url);
            if (!(*env)->ExceptionCheck(env) && lv_set_document_epoch(env, self, protected_view.document_epoch)) {
                if (protected_view.visible) lv_status(env, "Use the needed controls when they become available.");
                lv_event(env, 3, 0, protected_view.document_epoch == 1 && protected_view.document_at >= 0 &&
                    protected_view.requested_at >= 0 ? protected_view.document_at - protected_view.requested_at : 0);
            } else lv_failure(env);
        } else lv_failure(env);
    }
    if ((*env)->ExceptionCheck(env)) (*env)->ExceptionClear(env);
    (*env)->PopLocalFrame(env, NULL);
}

JNIEXPORT jboolean JNICALL
Java_org_isomorphisms_ib_LongViewClient_shouldOverrideUrlLoading(JNIEnv *env, jobject self, jobject web, jobject request) {
    if ((*env)->PushLocalFrame(env, 96) != 0) return JNI_TRUE;
    int allowed ← 0;
    if (lv_current(env, self, web)) {
        jmethodID get ← lv_method(env, "android/webkit/WebResourceRequest", "getUrl", "()Landroid/net/Uri;");
        jobject uri ← request && get ? (*env)->CallObjectMethod(env, request, get) : NULL;
        jmethodID text ← lv_method(env, "android/net/Uri", "toString", "()Ljava/lang/String;");
        jstring url ← uri && text ? (*env)->CallObjectMethod(env, uri, text) : NULL;
        allowed ← lv_allowed(env, url);
        if (!allowed) lv_status(env, "This navigation requires a supported external authorization step or is not an ordinary web address.");
    }
    if ((*env)->ExceptionCheck(env)) { (*env)->ExceptionClear(env); allowed ← 0; }
    (*env)->PopLocalFrame(env, NULL);
    return allowed ? JNI_FALSE : JNI_TRUE;
}

JNIEXPORT void JNICALL
Java_org_isomorphisms_ib_LongViewClient_onPageCommitVisible(JNIEnv *env, jobject self, jobject web, jstring url) {
    if ((*env)->PushLocalFrame(env, 96) != 0) return;
    if (lv_current(env, self, web)) {
        if (lv_attributed_document(env, web, url)) {
            jstring next ← lv_observed(env, lv_snapshot(env, self), 1);
            if (lv_nonempty(env, next) && lv_save(env, next, 0) == 0) {
                if (protected_view.visible) lv_status(env, "Page visible. Confirm the needed control yourself. Authentication and unsaved form recovery remain unproven.");
                lv_event(env, 5, 0, lv_elapsed(protected_view.document_at));
                lv_measure(env);
            } else lv_failure(env);
        } else lv_event_epoch(env, 5, 2, -1, 0);
    }
    if ((*env)->ExceptionCheck(env)) (*env)->ExceptionClear(env);
    (*env)->PopLocalFrame(env, NULL);
}

JNIEXPORT void JNICALL
Java_org_isomorphisms_ib_LongViewClient_onPageFinished(JNIEnv *env, jobject self, jobject web, jstring url) {
    if ((*env)->PushLocalFrame(env, 96) != 0) return;
    if (lv_current(env, self, web)) {
        if (lv_attributed_document(env, web, url)) {
            lv_event(env, 6, 0, lv_elapsed(protected_view.document_at));
            lv_measure(env);
        } else lv_event_epoch(env, 6, 2, -1, 0);
    }
    if ((*env)->ExceptionCheck(env)) (*env)->ExceptionClear(env);
    (*env)->PopLocalFrame(env, NULL);
}

JNIEXPORT void JNICALL
Java_org_isomorphisms_ib_LongViewClient_onReceivedError(JNIEnv *env, jobject self, jobject web, jobject request, jobject error) {
    if ((*env)->PushLocalFrame(env, 96) != 0) return;
    jmethodID main ← lv_method(env, "android/webkit/WebResourceRequest", "isForMainFrame", "()Z");
    if (lv_current(env, self, web) && request && main && (*env)->CallBooleanMethod(env, request, main)) {
        jmethodID code ← lv_method(env, "android/webkit/WebResourceError", "getErrorCode", "()I");
        jint value ← error && code ? (*env)->CallIntMethod(env, error, code) : 0;
        jmethodID get ← lv_method(env, "android/webkit/WebResourceRequest", "getUrl", "()Landroid/net/Uri;");
        jobject uri ← get ? (*env)->CallObjectMethod(env, request, get) : NULL;
        jmethodID text ← lv_method(env, "android/net/Uri", "toString", "()Ljava/lang/String;");
        jstring url ← uri && text ? (*env)->CallObjectMethod(env, uri, text) : NULL;
        if (lv_attributed_document(env, web, url)) {
            lv_event(env, 7, value, lv_elapsed(protected_view.document_at));
            lv_status(env, "The main page did not load. Protected identity is retained; no remote action was automatically repeated.");
        } else lv_event_epoch(env, 7, value, -1, 0);
    }
    if ((*env)->ExceptionCheck(env)) (*env)->ExceptionClear(env);
    (*env)->PopLocalFrame(env, NULL);
}

JNIEXPORT void JNICALL
Java_org_isomorphisms_ib_LongViewClient_onReceivedHttpError(JNIEnv *env, jobject self, jobject web, jobject request, jobject response) {
    if ((*env)->PushLocalFrame(env, 96) != 0) return;
    jmethodID main ← lv_method(env, "android/webkit/WebResourceRequest", "isForMainFrame", "()Z");
    if (lv_current(env, self, web) && request && response && main &&
        (*env)->CallBooleanMethod(env, request, main) && !(*env)->ExceptionCheck(env)) {
        jmethodID code ← lv_method(env, "android/webkit/WebResourceResponse", "getStatusCode", "()I");
        jint value ← code ? (*env)->CallIntMethod(env, response, code) : 0;
        if (value >= 400 && value <= 599 && !(*env)->ExceptionCheck(env)) {
            jmethodID get ← lv_method(env, "android/webkit/WebResourceRequest", "getUrl", "()Landroid/net/Uri;");
            jobject uri ← get ? (*env)->CallObjectMethod(env, request, get) : NULL;
            jmethodID text ← lv_method(env, "android/net/Uri", "toString", "()Ljava/lang/String;");
            jstring url ← uri && text ? (*env)->CallObjectMethod(env, uri, text) : NULL;
            if (lv_attributed_document(env, web, url)) {
                lv_event(env, 7, value, lv_elapsed(protected_view.document_at));
                lv_status(env, "The main page returned an HTTP error. Protected identity is retained; no remote action was automatically repeated.");
            } else lv_event_epoch(env, 7, value, -1, 0);
        }
    }
    if ((*env)->ExceptionCheck(env)) (*env)->ExceptionClear(env);
    (*env)->PopLocalFrame(env, NULL);
}

JNIEXPORT jboolean JNICALL
Java_org_isomorphisms_ib_LongViewClient_onRenderProcessGone(JNIEnv *env, jobject self, jobject web, jobject detail) {
    (void)detail;
    if ((*env)->PushLocalFrame(env, 96) != 0) return JNI_TRUE;
    if (lv_current(env, self, web)) {
        jstring next ← lv_observed(env, lv_snapshot(env, self), 0);
        int ok ← lv_nonempty(env, next) && lv_save(env, next, 0) == 0;
        lv_destroy_browser(env);
        lv_event(env, 8, ok ? 0 : 1, -1);
        if (ok && (lv_unresolved() || !protected_view.visible)) {
            protected_view.visible ← 0;
            jobject activity ← lv_activity(env);
            lv_surfaces(env, activity, 0);
            lv_status(env, "The protected renderer stopped. Resume the origin to re-enter the form.");
        } else if (ok && protected_view.replacements < 8U) {
            ++protected_view.replacements;
            jobject recovery ← lv_observer(env, protected_view.recovery);
            jobject activity ← lv_activity(env);
            jobject panel ← lv_view(env, activity, LV_PANEL);
            jmethodID post ← lv_method(env, "android/view/View", "post", "(Ljava/lang/Runnable;)Z");
            protected_view.recovering ← 1;
            ok ← recovery && panel && post && (*env)->CallBooleanMethod(env, panel, post, recovery);
            if (!ok) protected_view.recovering ← 0;
        } else if (ok) {
            lv_status(env, "The renderer repeatedly stopped. Use Resume protected page to retry its origin; any remote step may need repetition.");
        }
        if (!ok) lv_failure(env);
    }
    if ((*env)->ExceptionCheck(env)) (*env)->ExceptionClear(env);
    (*env)->PopLocalFrame(env, NULL);
    return JNI_TRUE;
}

JNIEXPORT void JNICALL
Java_org_isomorphisms_ib_LongViewRecoveryTask_run(JNIEnv *env, jobject self) {
    if ((*env)->PushLocalFrame(env, 96) != 0) return;
    jstring snapshot ← lv_snapshot(env, self);
    jmethodID equals ← lv_method(env, "java/lang/String", "equals", "(Ljava/lang/Object;)Z");
    int current ← lv_main_thread(env) && !protected_view.broken && protected_view.visible && !lv_unresolved() &&
        protected_view.recovering && !protected_view.browser && snapshot && equals &&
        (*env)->CallBooleanMethod(env, snapshot, equals, protected_view.record);
    if (current) {
        protected_view.recovering ← 0;
        jobject activity ← lv_activity(env);
        if (!activity || lv_start_renderer(env, activity, lv_field(env, protected_view.record, 3)) != 0) lv_failure(env);
        else lv_status(env, "Renderer replaced at the retained origin. Re-enter the remote step if needed; authentication and form recovery are unproven.");
    }
    if ((*env)->ExceptionCheck(env)) (*env)->ExceptionClear(env);
    (*env)->PopLocalFrame(env, NULL);
}

static int lv_numbers(const char *text, int64_t values[12]) {
    const char *cursor ← text;
    if (*cursor++ != '[') return 0;
    for (unsigned i ← 0; i < 12U; ++i) {
        while (*cursor == ' ') ++cursor;
        int negative ← *cursor == '-';
        if (negative) ++cursor;
        if (*cursor < '0' || *cursor > '9') return 0;
        int64_t value ← 0;
        while (*cursor >= '0' && *cursor <= '9') {
            value ← value * 10 + (*cursor++ - '0');
            if (value > INT64_C(1000000000000)) return 0;
        }
        if (negative && value != 1) return 0;
        values[i] ← negative ? -value : value;
        while (*cursor == ' ') ++cursor;
        if (*cursor++ != (i == 11U ? ']' : ',')) return 0;
    }
    return *cursor == 0;
}

JNIEXPORT void JNICALL
Java_org_isomorphisms_ib_LongViewTimingCallback_onReceiveValue(JNIEnv *env, jobject self, jobject value) {
    if ((*env)->PushLocalFrame(env, 96) != 0) return;
    if (lv_current(env, self, NULL) && lv_document_epoch(env, self) == protected_view.document_epoch) {
        char payload[256];
        int64_t metrics[12];
        int attributed ← protected_view.document_epoch == 1 && protected_view.started_url;
        if (lv_ascii(env, value, payload, sizeof(payload)) && lv_numbers(payload, metrics)) {
            if (attributed) {
                jint host ← lv_counter(env, protected_view.record, 0), activity ← lv_counter(env, protected_view.record, 1);
                jint renderer ← lv_counter(env, protected_view.record, 2);
                __android_log_print(ANDROID_LOG_INFO, "IBLongView",
                    "event=10 host_pid=%ld host_generation=%d activity_generation=%d renderer_generation=%d document_epoch=%d dns_ms=%" PRId64
                    " connect_ms=%" PRId64 " tls_ms=%" PRId64 " first_byte_ms=%" PRId64 " transfer_ms=%" PRId64
                    " dom_ms=%" PRId64 " load_ms=%" PRId64 " transfer_bytes=%" PRId64,
                    (long)getpid(), host, activity, renderer, protected_view.document_epoch,
                    metrics[0], metrics[1], metrics[2], metrics[3], metrics[4], metrics[5], metrics[6], metrics[7]);
                __android_log_print(ANDROID_LOG_INFO, "IBLongView",
                    "event=11 host_pid=%ld host_generation=%d activity_generation=%d renderer_generation=%d document_epoch=%d first_paint_ms=%" PRId64
                    " first_contentful_paint_ms=%" PRId64 " observed_resource_count=%" PRId64 " observed_resource_transfer_bytes=%" PRId64,
                    (long)getpid(), host, activity, renderer, protected_view.document_epoch,
                    metrics[8], metrics[9], metrics[10], metrics[11]);
            } else lv_event_epoch(env, 10, 2, -1, 0);
        } else lv_event_epoch(env, 10, 1, -1, attributed ? protected_view.document_epoch : 0);
    }
    if ((*env)->ExceptionCheck(env)) (*env)->ExceptionClear(env);
    (*env)->PopLocalFrame(env, NULL);
}
