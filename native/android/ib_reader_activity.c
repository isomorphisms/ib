/* Android process/file/JNI adapter. Checked Idriç owns URL policy, extraction,
 * layout and the decision to acknowledge a presented document. */
#define _GNU_SOURCE
#define _FILE_OFFSET_BITS 64
#include "ib_shizuku_client.h"
#include "ib_shizuku_worker.h"
#include "ib_shizuku_ingress_binder.h"
#include "ib_shizuku_arena_publish.h"
#include "ib_arena_source_owner.h"
#include "ib_browser_dom_source.h"
#include "ib_google_discovery.h"
#include "ib_arena_capacity.h"
#include "ib_search_stage.h"
#include "appendfat_arena.h"
#include "ib_reader_index.h"
#include "ib_reader_writeback.h"
#include "ib_reader_investigation.h"
#include "ib_reader_activity.h"
#include "ib_longview.h"

#include <android/binder_ibinder_jni.h>
#include <android/binder_status.h>
#include <android/log.h>
#include <errno.h>
#include <fcntl.h>
#include <inttypes.h>
#include <jni.h>
#include <math.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/random.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <sys/syscall.h>
#include <time.h>
#include <unistd.h>

#define BODY_VIEW 2130903040
#define INITIAL_ARENA_BYTES (4U * 1024U * 1024U)
#define GOOGLE_PANEL_VIEW 2130903052
#define READER_SCROLL_VIEW 2130903054

typedef struct {
    ib_reader_source source;
    ib_reader_source_ticket ticket;
    ib_arena_source_observations observations;
} reader_target;

typedef struct {
    atomic_uint references;
    int64_t requested_us, event_us;
    int layout_mode;
    unsigned layout_passes;
    uint32_t navigation, source_generation;
    uint64_t epoch;
    int retained, result;
    int verified_visit;
    int verified_http, retry_download, saving_download, download_status;
    ib_arena_source_owner acquisition_sources;
    char verified_sha256[65];
    ib_reader_checkpoint work;
    int outcome, recovering, replaced_restore;
    int acknowledged;
    const char *notice_after_restore; /* Static text owned by this restore only. */
    char id[IB_READER_REQUEST_ID_CAP + 1U], url[2049];
    ib_reader_index index;
    ib_reader_source source;
    ib_reader_source_ticket ticket;
    ib_arena_source_observations observations;
    int cancelled, is_dom, needs_browser, browser_started, browser_pending, browser_checking, browser_committing, google_verification_seen;
    unsigned browser_polls;
    int64_t browser_deadline;
    unsigned char *pending_dom;
    size_t pending_dom_bytes;
    char pending_dom_url[2049];
    ib_browser_dom_metadata dom;
    ib_search_stage *stage;
    int storage_full;
    reader_target targets[IB_DOM_MAX_TARGETS];
    ib_reader_passage departure;
} reader_job;

static struct {
    pthread_mutex_t mutex;
    int ready;
    uint32_t navigation;
    char root[4096];
    jobject context;
    jweak activity;
    jclass generated, acquire_task, completion_task;
    JavaVM *vm;
    jclass authority_task;
    uint32_t failed_write;
    uint64_t failed_epoch;
    jmethodID ready_callback, error_callback, history_validator;
    jmethodID layout_mode, prepare_layout, revisit_layout, present_layout;
    int memory_listener;
    jmethodID next_attempt, accept_receipt, work_status, permission_changed;
    jclass google_client, google_dom, google_poll;
    jmethodID dom_ready_callback, browser_needed, browser_allowed, snapshot_ready, candidate_wire, target_admitted, target_readable, progress_callback;
    jobject browser;
    reader_job *browser_job;
    reader_job *active;
    reader_job *background;
    ib_ingress_capability *capability;
    uint64_t capability_epoch, activity_epoch;
    int restore_after_retirement;
    int refresh_after_retirement;
    unsigned transfers;
    uint64_t presented_epoch;
    int64_t event_us;
    ib_reader_passage presented;
    ib_ingress_arena arena;
    ib_arena_source_owner sources;
} application = { .mutex = PTHREAD_MUTEX_INITIALIZER };

static void browser_cleanup(JNIEnv *e, reader_job *job);
static void browser_cancel_owner(JNIEnv *e, reader_job *job);
static int browser_begin(JNIEnv *e, reader_job *job, jobject activity);
static void browser_snapshot_worker(JNIEnv *e, reader_job *job);
static jstring source_text(JNIEnv *e, const unsigned char *bytes, size_t count, int utf8);
static unsigned char *browser_utf8(JNIEnv *e, jstring text, size_t *byte_count);
static int recover_read(JNIEnv *e, int restore);
static void attachment_changed(JNIEnv *e);
static void log_reader_exception(JNIEnv *e);
static jmethodID method(JNIEnv *e, const char *type, const char *name, const char *signature);
static void cursor_written(uint32_t navigation, uint64_t epoch, int durable, int64_t elapsed);

static int64_t reader_micros(void) {
    struct timespec now;
    return !clock_gettime(CLOCK_MONOTONIC, &now) ?
        (int64_t)now.tv_sec * 1000000 + now.tv_nsec / 1000 : -1;
}

static int root_fd(void) {
    return open(application.root, O_RDONLY | O_CLOEXEC | O_DIRECTORY | O_NOFOLLOW);
}

/* A frame observation holds neither Activity nor source. Only a verified
 * pre-draw on the same projection can enlist the next hardware frame.
 * The Runnable carries no acquisition anchor and cannot retire a job. */
static struct {
    jweak callback;
    uint32_t navigation;
    int64_t requested_us, event_us;
} frame_trace;

void ib_reader_watch_commit(JNIEnv *e, jobject observer) {
    if (!observer || (*e)->ExceptionCheck(e)) return;
    jclass type = application.completion_task;
    if (!type) return;
    jmethodID init = (*e)->GetMethodID(e, type, "<init>", "()V");
    jobject task = init ? (*e)->NewObject(e, type, init) : NULL;
    jmethodID watch = task ? method(e, "android/view/ViewTreeObserver", "registerFrameCommitCallback",
        "(Ljava/lang/Runnable;)V") : NULL;
    pthread_mutex_lock(&application.mutex);
    int pending = watch && frame_trace.navigation && !frame_trace.callback;
    if (pending) frame_trace.callback = (*e)->NewWeakGlobalRef(e, task);
    int ready = pending && frame_trace.callback;
    pthread_mutex_unlock(&application.mutex);
    if (ready) (*e)->CallVoidMethod(e, observer, watch, task);
    if ((*e)->ExceptionCheck(e)) (*e)->ExceptionClear(e);
}

static void observe_commit(JNIEnv *e, jobject self) {
    int64_t now = reader_micros();
    pthread_mutex_lock(&application.mutex);
    if (!frame_trace.navigation || !frame_trace.callback || !(*e)->IsSameObject(e, self, frame_trace.callback)) {
        pthread_mutex_unlock(&application.mutex);
        return;
    }
    uint32_t navigation = frame_trace.navigation;
    int64_t requested = frame_trace.requested_us, event = frame_trace.event_us;
    (*e)->DeleteWeakGlobalRef(e, frame_trace.callback);
    frame_trace.callback = NULL;
    frame_trace.navigation = 0;
    pthread_mutex_unlock(&application.mutex);
    __android_log_print(ANDROID_LOG_INFO, "IBReader",
        "frame committed navigation=%u request_to_commit_us=%" PRId64 " tap_up_to_commit_us=%" PRId64,
        navigation, requested > 0 && now >= requested ? now - requested : -1,
        event > 0 && now >= event ? now - event : -1);
}

void ib_reader_clear_passage_owner(void) {
    pthread_mutex_lock(&application.mutex);
    frame_trace.navigation = 0;
    memset(&application.presented, 0, sizeof(application.presented));
    pthread_mutex_unlock(&application.mutex);
}

void ib_reader_mark_departure(jint codepoint, jint block, int64_t event_us) {
    pthread_mutex_lock(&application.mutex);
    application.event_us = event_us;
    application.presented.block = 0;
    if (codepoint >= 0 && block > 0 && application.presented.generation &&
        application.presented_epoch == application.activity_epoch) {
        application.presented.codepoint = (uint32_t)codepoint;
        application.presented.block = (uint32_t)block;
    }
    pthread_mutex_unlock(&application.mutex);
}

/* One stable derivative key for an investigation's browser snapshot. The
 * immutable HTTP parent keeps its own result identity. */
static void dom_identity(const ib_reader_checkpoint *work, char out[65]) {
    ib_reader_sha256_hex((const unsigned char *)work->task, 48, out);
    out[48] = 0;
}

static jmethodID method(JNIEnv *e, const char *type, const char *name, const char *signature) {
    if ((*e)->ExceptionCheck(e)) return NULL;
    jclass klass = (*e)->FindClass(e, type);
    return klass ? (*e)->GetMethodID(e, klass, name, signature) : NULL;
}

static int ascii(JNIEnv *e, jstring text, char *out, size_t capacity) {
    if (!text || (*e)->ExceptionCheck(e)) return 0;
    jsize size = (*e)->GetStringLength(e, text);
    if (size < 1 || (size_t)size >= capacity) return 0;
    const jchar *units = (*e)->GetStringChars(e, text, NULL);
    if (!units) return 0;
    int ok = 1;
    for (jsize i = 0; i < size; ++i) {
        if (units[i] < 33 || units[i] > 126) { ok = 0; break; }
        out[i] = (char)units[i];
    }
    (*e)->ReleaseStringChars(e, text, units);
    if (ok) out[size] = 0;
    return ok;
}

static int random_identity(char *out) {
    unsigned char bytes[24];
    size_t used = 0;
    while (used < sizeof(bytes)) {
        ssize_t count = getrandom(bytes + used, sizeof(bytes) - used, 0);
        if (count < 0 && errno == EINTR) continue;
        if (count <= 0) return -1;
        used += (size_t)count;
    }
    static const char hex[] = "0123456789abcdef";
    for (unsigned i = 0; i < sizeof(bytes); ++i) {
        out[2*i] = hex[bytes[i] >> 4];
        out[2*i+1] = hex[bytes[i] & 15];
    }
    out[48] = 0;
    return 0;
}

static int private_directory(int fd) {
    struct stat info;
    return fd >= 0 && fstat(fd, &info) == 0 && S_ISDIR(info.st_mode) &&
        info.st_uid == geteuid() && (info.st_mode & 077U) == 0;
}

static int application_directory(int fd) {
    struct stat info;
    /* Android can give files/ group access for the application's own GID.
     * The newly selected Arena itself must still be strictly private. */
    return fd >= 0 && fstat(fd, &info) == 0 && S_ISDIR(info.st_mode) &&
        info.st_uid == geteuid() && (info.st_mode & 0002U) == 0 &&
        ((info.st_mode & 0020U) == 0 || info.st_gid == getegid());
}

static int initialize_arena(const char *files, char root[4096]) {
    int files_fd = open(files, O_RDONLY | O_CLOEXEC | O_DIRECTORY | O_NOFOLLOW);
    if (!application_directory(files_fd)) { if (files_fd >= 0) close(files_fd); return -1; }
    int count = snprintf(root, 4096, "%s/arena", files);
    if (count < 1 || count >= 4096) { close(files_fd); return -1; }
    int existing = openat(files_fd, "arena", O_RDONLY | O_CLOEXEC | O_DIRECTORY | O_NOFOLLOW);
    if (existing >= 0) {
        int ok = private_directory(existing);
        close(existing); close(files_fd);
        return ok ? 0 : -1;
    }
    if (errno != ENOENT) { close(files_fd); return -1; }
    if (ib_arena_room(files_fd, INITIAL_ARENA_BYTES)) {
        close(files_fd); return -1;
    }
    char identity[IB_READER_REQUEST_ID_CAP + 1U], leaf[80], temporary[4096], arena[4096];
    if (random_identity(identity) != 0) { close(files_fd); return -1; }
    int a = snprintf(leaf, sizeof(leaf), "arena-initializing-%s", identity);
    int b = snprintf(temporary, sizeof(temporary), "%s/%s", files, leaf);
    int c = snprintf(arena, sizeof(arena), "%s/responses.arena", temporary);
    int ok = a > 0 && (size_t)a < sizeof(leaf) && b > 0 && (size_t)b < sizeof(temporary) &&
        c > 0 && (size_t)c < sizeof(arena) && mkdirat(files_fd, leaf, 0700) == 0;
    int directory = ok ? openat(files_fd, leaf, O_RDONLY | O_CLOEXEC | O_DIRECTORY | O_NOFOLLOW) : -1;
    ok = ok && private_directory(directory) && mkdirat(directory, "receipts", 0700) == 0 &&
        mkdirat(directory, "locks", 0700) == 0 && appendfat_arena_create(arena, INITIAL_ARENA_BYTES) == 0 &&
        fsync(directory) == 0;
    /* Never replace an existing source directory, even if another initializer
     * won the race. An interrupted unselected directory is retained for audit. */
    if (ok) ok = syscall(SYS_renameat2, files_fd, leaf, files_fd, "arena", 1U) == 0 && fsync(files_fd) == 0;
    if (directory >= 0) close(directory);
    close(files_fd);
    return ok ? 0 : -1;
}

static void job_retain(reader_job *job) { atomic_fetch_add(&job->references, 1); }
static void job_release(reader_job *job) {
    if (job && atomic_fetch_sub(&job->references, 1) == 1) {
        ib_reader_source_clear(&job->source);
        for (unsigned i = 0; i < IB_DOM_MAX_TARGETS; ++i) ib_reader_source_clear(&job->targets[i].source);
        free(job->pending_dom);
        free(job);
    }
}
static void *job_created(void *opaque) { return opaque; }
static void job_destroyed(void *opaque) { job_release(opaque); }
static binder_status_t job_refuses(AIBinder *self, transaction_code_t code, const AParcel *in, AParcel *out) {
    (void)self; (void)code; (void)in; (void)out; return STATUS_UNKNOWN_TRANSACTION;
}
static pthread_once_t job_once = PTHREAD_ONCE_INIT;
static AIBinder_Class *job_class;
static void initialize_job_class(void) {
    job_class = AIBinder_Class_define("org.isomorphisms.ib.ReaderJobStorage.v1", job_created, job_destroyed, job_refuses);
}

static jobject task(JNIEnv *e, reader_job *job, jclass type) {
    (void)pthread_once(&job_once, initialize_job_class);
    if (!job_class || (*e)->ExceptionCheck(e)) return NULL;
    jmethodID constructor = (*e)->GetMethodID(e, type, "<init>", "()V");
    jfieldID field = constructor ? (*e)->GetFieldID(e, type, "storageAnchor", "Landroid/os/IBinder;") : NULL;
    jobject runnable = field ? (*e)->NewObject(e, type, constructor) : NULL;
    if (!runnable) return NULL;
    job_retain(job);
    AIBinder *anchor = AIBinder_new(job_class, job);
    if (!anchor) { job_release(job); return NULL; }
    jobject java_anchor = AIBinder_toJavaBinder(e, anchor);
    if (java_anchor && !(*e)->ExceptionCheck(e)) (*e)->SetObjectField(e, runnable, field, java_anchor);
    AIBinder_decStrong(anchor);
    return java_anchor && !(*e)->ExceptionCheck(e) ? runnable : NULL;
}

static AIBinder *task_anchor(JNIEnv *e, jobject self) {
    jclass type = (*e)->GetObjectClass(e, self);
    jfieldID field = type ? (*e)->GetFieldID(e, type, "storageAnchor", "Landroid/os/IBinder;") : NULL;
    jobject value = field ? (*e)->GetObjectField(e, self, field) : NULL;
    AIBinder *anchor = value && !(*e)->ExceptionCheck(e) ? AIBinder_fromJavaBinder(e, value) : NULL;
    if (anchor && AIBinder_getClass(anchor) != job_class) { AIBinder_decStrong(anchor); return NULL; }
    return anchor;
}

static void authority_revoked(void *owner, uint64_t through) {
    (void)owner;
    pthread_mutex_lock(&application.mutex);
    if (application.capability && application.capability_epoch <= through)
        ib_ingress_revoke(ib_ingress_capability_session(application.capability));
    pthread_mutex_unlock(&application.mutex);
}

/* Called with application.mutex held. Provider authorization and Activity
 * ownership are separate generations; neither substitutes for the other. */
static int current_work_locked(const reader_job *job) {
    return job && !job->cancelled && (application.background == job ||
        (application.active == job && application.navigation == job->navigation));
}

static int current_job_locked(const reader_job *job) {
    return current_work_locked(job) && application.active == job && application.activity &&
        ib_reader_may_present(job->epoch, application.activity_epoch, job->navigation, application.navigation);
}

int ib_reader_activity_current(JNIEnv *e, jobject activity) {
    pthread_mutex_lock(&application.mutex);
    int current = activity && application.activity && (*e)->IsSameObject(e, activity, application.activity);
    pthread_mutex_unlock(&application.mutex);
    return current;
}

static void work_status(JNIEnv *e, int status) {
    pthread_mutex_lock(&application.mutex);
    jobject activity = application.activity ? (*e)->NewLocalRef(e, application.activity) : NULL;
    pthread_mutex_unlock(&application.mutex);
    if (activity && !(*e)->ExceptionCheck(e))
        (*e)->CallStaticVoidMethod(e, application.generated, application.work_status, activity, (jint)status);
    if (activity) (*e)->DeleteLocalRef(e, activity);
}

static int bind_activity(JNIEnv *e, jobject activity) {
    jweak weak = (*e)->NewWeakGlobalRef(e, activity);
    if (!weak || (*e)->ExceptionCheck(e)) return -1;
    if (application.browser_job &&
        (!application.activity || !(*e)->IsSameObject(e, activity, application.activity)))
        browser_cancel_owner(e, application.browser_job);
    pthread_mutex_lock(&application.mutex);
    if (application.activity && (*e)->IsSameObject(e, activity, application.activity)) {
        pthread_mutex_unlock(&application.mutex);
        (*e)->DeleteWeakGlobalRef(e, weak);
        return 0;
    }
    if (application.activity_epoch == UINT64_MAX) {
        pthread_mutex_unlock(&application.mutex);
        (*e)->DeleteWeakGlobalRef(e, weak);
        return -1;
    }
    jweak previous = application.activity;
    application.activity = weak;
    ++application.activity_epoch;
    application.restore_after_retirement = application.active != NULL;
    /* Retire the presentation only. The worker can still commit its
     * immutable receipt without any attached Activity. */
    pthread_mutex_unlock(&application.mutex);
    if (previous) (*e)->DeleteWeakGlobalRef(e, previous);
    return 1;
}

JNIEXPORT jobject JNICALL
Java_org_isomorphisms_ib_ReaderBridge_metrics(JNIEnv *e, jclass type, jobject activity);
JNIEXPORT jint JNICALL Java_org_isomorphisms_ib_ReaderMetrics_width(JNIEnv *e, jobject self);

/* Only a private Paint copy crosses to the acquisition thread. A task owns
 * these references, so a cancelled or detached job cannot retain a view. */
static jfieldID layout_metrics(JNIEnv *e, jclass type) {
    return (*e)->GetFieldID(e, type, "layoutMetrics", "Lorg/isomorphisms/ib/ReaderMetrics;");
}

static jfieldID prepared_layout(JNIEnv *e, jclass type) {
    return (*e)->GetFieldID(e, type, "preparedLayout", "Landroid/os/Bundle;");
}

static int snapshot_layout(JNIEnv *e, reader_job *job, jobject runnable) {
    jobject activity = application.activity ? (*e)->NewLocalRef(e, application.activity) : NULL;
    if (!activity || (*e)->ExceptionCheck(e)) return 0;
    jobject metrics = Java_org_isomorphisms_ib_ReaderBridge_metrics(e, NULL, activity);
    jfieldID field = metrics ? layout_metrics(e, application.acquire_task) : NULL;
    if (!field || (*e)->ExceptionCheck(e)) return 0;
    job->layout_mode = (*e)->CallStaticIntMethod(e, application.generated, application.layout_mode, activity);
    if ((*e)->ExceptionCheck(e)) return 0;
    (*e)->SetObjectField(e, runnable, field, metrics);
    return !(*e)->ExceptionCheck(e);
}

static int metrics_match(JNIEnv *e, jobject original, jobject current) {
    if (!original || !current || (*e)->ExceptionCheck(e) ||
        Java_org_isomorphisms_ib_ReaderMetrics_width(e, original) !=
        Java_org_isomorphisms_ib_ReaderMetrics_width(e, current)) return 0;
    jclass type = (*e)->GetObjectClass(e, current);
    jfieldID paint = type ? (*e)->GetFieldID(e, type, "paint", "Landroid/graphics/Paint;") : NULL;
    jobject before = paint ? (*e)->GetObjectField(e, original, paint) : NULL;
    jobject after = before ? (*e)->GetObjectField(e, current, paint) : NULL;
    jmethodID equal = after ? method(e, "android/graphics/Paint", "equalsForTextMeasurement",
        "(Landroid/graphics/Paint;)Z") : NULL;
    return equal && (*e)->CallBooleanMethod(e, before, equal, after) && !(*e)->ExceptionCheck(e);
}

static int layout_matches(JNIEnv *e, reader_job *job, jobject activity, jobject original) {
    if (!original || (*e)->ExceptionCheck(e)) return 0;
    jobject current = Java_org_isomorphisms_ib_ReaderBridge_metrics(e, NULL, activity);
    if (!current || (*e)->ExceptionCheck(e)) return 0;
    jint choice = (*e)->CallStaticIntMethod(e, application.generated, application.layout_mode, activity);
    return !(*e)->ExceptionCheck(e) && choice == job->layout_mode && metrics_match(e, original, current);
}

#include "ib_reader_layout_cache.h"
#include "ib_reader_layout_worker.h"

JNIEXPORT void JNICALL
Java_org_isomorphisms_ib_ReaderMemoryListener_onLowMemory(JNIEnv *e, jobject listener) {
    (void)listener;
    layout_cache_clear(e);
    ib_shizuku_worker_trim();
}

JNIEXPORT void JNICALL
Java_org_isomorphisms_ib_ReaderMemoryListener_onTrimMemory(JNIEnv *e, jobject listener, jint level) {
    (void)level;
    Java_org_isomorphisms_ib_ReaderMemoryListener_onLowMemory(e, listener);
}

JNIEXPORT void JNICALL
Java_org_isomorphisms_ib_ReaderMemoryListener_onConfigurationChanged(JNIEnv *e, jobject listener, jobject configuration) {
    (void)listener;
    (void)configuration;
    layout_cache_clear(e);
}

static int register_memory_listener(JNIEnv *e, jobject context) {
    jclass type = (*e)->FindClass(e, "org/isomorphisms/ib/ReaderMemoryListener");
    jmethodID constructor = type ? (*e)->GetMethodID(e, type, "<init>", "()V") : NULL;
    jobject listener = constructor ? (*e)->NewObject(e, type, constructor) : NULL;
    jmethodID add = listener ? method(e, "android/content/Context", "registerComponentCallbacks",
        "(Landroid/content/ComponentCallbacks;)V") : NULL;
    if (add) (*e)->CallVoidMethod(e, context, add, listener);
    if ((*e)->ExceptionCheck(e)) { (*e)->ExceptionClear(e); return 0; }
    return add != NULL;
}

static int start_job(JNIEnv *e, reader_job *job) {
    jobject runnable = task(e, job, application.acquire_task);
    if (!runnable || (!job->browser_checking && !job->saving_download &&
        !job->retry_download && !snapshot_layout(e, job, runnable))) return -1;
    jclass type = (*e)->FindClass(e, "java/lang/Thread");
    jmethodID constructor = type ? (*e)->GetMethodID(e, type, "<init>", "(Ljava/lang/Runnable;)V") : NULL;
    jobject thread = runnable && constructor ? (*e)->NewObject(e, type, constructor, runnable) : NULL;
    jmethodID start = method(e, "java/lang/Thread", "start", "()V");
    if (thread && start) (*e)->CallVoidMethod(e, thread, start);
    return thread && start && !(*e)->ExceptionCheck(e) ? 0 : -1;
}


JNIEXPORT jint JNICALL
Java_org_isomorphisms_ib_ReaderBridge_savedPassage(JNIEnv *e, jclass type, jstring identity,
                                                  jint generation, jint label) {
    (void)type;
    char id[65];
    if (generation <= 0 || !ascii(e, identity, id, sizeof(id))) return -1;
    ib_reader_passage value;
    int root = root_fd();
    if (root < 0) return -1;
    int result = ib_reader_passage_read(root, id, (uint32_t)generation, &value);
    close(root);
    if (result != 0) return -1;
    return label ? (jint)value.block : (jint)value.codepoint;
}

/* Byte-verified index contents are still untrusted navigation semantics.
 * Invoke the maintained checked owner; never parse an IBH journal in C. */
static int checked_retained_history(JNIEnv *e, const char *id, uint32_t generation,
                                    const char *journal) {
    if (!application.ready || !application.generated || !application.history_validator ||
        !id || !journal || !generation || generation > INT32_MAX ||
        (*e)->ExceptionCheck(e) || (*e)->PushLocalFrame(e, 8) != 0) return 0;
    char generation_text[16];
    int count = snprintf(generation_text, sizeof(generation_text), "%u", generation);
    jstring source = count > 0 && (size_t)count < sizeof(generation_text) ?
        (*e)->NewStringUTF(e, id) : NULL;
    jstring number = source ? (*e)->NewStringUTF(e, generation_text) : NULL;
    jstring history = number ? (*e)->NewStringUTF(e, journal) : NULL;
    jint accepted = history && !(*e)->ExceptionCheck(e) ?
        (*e)->CallStaticIntMethod(e, application.generated, application.history_validator,
            source, number, history) : 0;
    if ((*e)->ExceptionCheck(e)) { (*e)->ExceptionClear(e); accepted = 0; }
    (*e)->PopLocalFrame(e, NULL);
    return accepted == 1;
}

/* The index stores opaque Idriç history references only; Arena owns source
 * identity, admission and all original bytes. */
static int last_source(reader_job *job, unsigned first) {
    int result = 0;
    if (first || !ib_reader_queued_cursor(&job->index)) {
        int root = root_fd();
        result = root >= 0 ? ib_reader_index_read(root, first, &job->index) : -1;
        if (root >= 0) close(root);
    }
    if (result == 0) {
        strcpy(job->id, job->index.source_id);
        job->source_generation = job->index.source_generation;
    }
    return result;
}

static int journal_text(JNIEnv *e, jstring text, char out[IB_READER_JOURNAL_CAP + 1U]) {
    if (!text || (*e)->ExceptionCheck(e)) return 0;
    jsize size = (*e)->GetStringLength(e, text);
    if (size < 1 || (size_t)size > IB_READER_JOURNAL_CAP) return 0;
    const jchar *units = (*e)->GetStringChars(e, text, NULL);
    if (!units) return 0;
    int valid = 1;
    for (jsize i = 0; i < size; ++i) {
        if (units[i] != '\t' && units[i] != '\n' && (units[i] < 32 || units[i] > 126)) { valid = 0; break; }
        out[i] = (char)units[i];
    }
    (*e)->ReleaseStringChars(e, text, units);
    if (valid) out[size] = 0;
    return valid;
}

JNIEXPORT jstring JNICALL
Java_org_isomorphisms_ib_ReaderBridge_history(JNIEnv *e, jclass type) {
    (void)type;
    ib_reader_index index;
    /* A checked view can navigate again before its cursor reaches storage.
     * Never fall back to a stale disk cursor during that window. */
    if (ib_reader_queued_cursor(&index)) return (*e)->NewStringUTF(e, index.journal);
    int root = open(application.root, O_RDONLY | O_CLOEXEC | O_DIRECTORY | O_NOFOLLOW);
    int result = root >= 0 ? ib_reader_index_read(root, 0, &index) : -1;
    if (result == 0 && !checked_retained_history(e, index.source_id, index.source_generation, index.journal)) {
        result = !index.previous ? ib_reader_index_read(root, 1, &index) : -1;
        if (result == 0 && !checked_retained_history(e, index.source_id, index.source_generation, index.journal))
            result = -1;
    }
    if (root >= 0) close(root);
    return (*e)->NewStringUTF(e, result == 0 ? index.journal : result == 1 ? "" : "INVALID\n");
}

JNIEXPORT jint JNICALL
Java_org_isomorphisms_ib_ReaderBridge_acknowledge(JNIEnv *e, jclass type, jstring id_text,
                                                 jint navigation, jstring journal, jstring fields) {
    (void)type;
    char id[65] = {0};
    ib_reader_index index = {0};
    if (!ascii(e, id_text, id, sizeof(id)) || !journal_text(e, journal, index.journal)) return -1;
    pthread_mutex_lock(&application.mutex);
    reader_job *job = application.active;
    int ok = job && job->result == 0 && job->navigation == (uint32_t)navigation && !strcmp(job->id, id) &&
        current_job_locked(job);
    if (ok) {
        strcpy(index.source_id, job->id);
        index.source_generation = job->source_generation;
        index.previous = job->index.previous;
        int root = root_fd();
        char bytes[IB_VISIT_FIELDS + 1U] = {0};
        ok = root >= 0;
        if (ok && (!job->retained || job->verified_visit) && fields && (*e)->GetStringLength(e, fields)) {
            size_t size ← 0;
            unsigned char *utf8 ← browser_utf8(e, fields, &size);
            ok ← utf8 && size <= IB_VISIT_FIELDS && !memchr(utf8, 0, size);
            if (ok) memcpy(bytes, utf8, size);
            free(utf8);
        }
        /* A verified destination is both a retained read and a new visit.
         * The same ordered writer owns its cursor and its optional visit.
         * Back, Forward and reflow carry no new archive entry. */
        if (ok && job->retained)
            ok = ib_reader_submit_cursor(root, &index, job->navigation, job->epoch, cursor_written, bytes) == 0;
        else if (ok)
            ok = ib_reader_index_publish(root, &index) == 0 &&
                 ib_reader_set_phase(root, &job->work, "presented") == 0 &&
                 (!bytes[0] || ib_visit_append(root, &index, bytes) == 0);
        if (root >= 0) close(root);
        application.presented_epoch = job->epoch;
        strcpy(application.presented.source_id, job->id);
        application.presented.generation = ok ? job->source_generation : 0;
        job->acknowledged ← ok;
        if (ok)
            __android_log_print(ANDROID_LOG_INFO, "IBReader",
                "reader presented navigation=%u source_generation=%u surface=%" PRIu64,
                job->navigation, job->source_generation, job->epoch);
        application.presented.block = 0;
        if (frame_trace.callback) (*e)->DeleteWeakGlobalRef(e, frame_trace.callback);
        frame_trace.callback = NULL;
        frame_trace.navigation = job->navigation;
        frame_trace.requested_us = job->requested_us;
        frame_trace.event_us = job->event_us;
    }
    pthread_mutex_unlock(&application.mutex);
    return ok ? 0 : -1;
}

static void finish_refused(reader_job *job) {
    if (!job || job->retained) return;
    pthread_mutex_lock(&application.mutex);
    if (current_job_locked(job)) {
        int root = root_fd();
        if (root >= 0) {
            (void)ib_reader_set_phase(root, &job->work, "refused");
            close(root);
        }
    }
    pthread_mutex_unlock(&application.mutex);
}

JNIEXPORT void JNICALL
Java_org_isomorphisms_ib_ReaderBridge_refused(JNIEnv *e, jclass type, jstring id, jint navigation) {
    (void)type;
    char raw[65];
    if (!ascii(e, id, raw, sizeof(raw))) return;
    pthread_mutex_lock(&application.mutex);
    reader_job *job = application.active;
    if (current_job_locked(job) && job->navigation == (uint32_t)navigation && !strcmp(job->id, raw))
        job_retain(job);
    else job = NULL;
    pthread_mutex_unlock(&application.mutex);
    if (job) { finish_refused(job); job_release(job); }
}

static int enqueue_read(JNIEnv *e, jstring url_text, int retained, jstring id, jint generation,
                        jstring journal, const ib_reader_checkpoint *saved, jstring verified_digest,
                        const char *notice_after_restore, int explicit_reflow) {
    reader_job *job = calloc(1, sizeof(*job));
    if (!job) return -1;
    atomic_init(&job->references, 1);
    job->requested_us = reader_micros();
    ib_reader_source_init(&job->source);
    for (unsigned i = 0; i < IB_DOM_MAX_TARGETS; ++i) ib_reader_source_init(&job->targets[i].source);
    job->retained = retained;
    job->notice_after_restore ← notice_after_restore;
    int ok = saved ? 1 : retained == 1 ? last_source(job, 0) == 0 : retained == 2 ?
        generation > 0 && ascii(e, id, job->id, sizeof(job->id)) &&
        journal_text(e, journal, job->index.journal) :
        ascii(e, url_text, job->url, sizeof(job->url)) && random_identity(job->id) == 0 &&
        random_identity(job->work.task) == 0;
    if (saved) {
        job->work = *saved;
        job->retry_download = !strcmp(saved->phase, "saving");
        job->recovering = 1;
        strcpy(job->url, saved->url);
        strcpy(job->id, saved->result);
        job->source_generation = saved->generation;
    }
    if (retained == 2) job->source_generation = (uint32_t)generation;
    if (verified_digest) {
        job->verified_visit = 1;
        ok = ok && retained == 2 && !saved &&
            ascii(e, verified_digest, job->verified_sha256, sizeof(job->verified_sha256)) &&
            strlen(job->verified_sha256) == 64U && ascii(e, url_text, job->url, sizeof(job->url));
    }
    pthread_mutex_lock(&application.mutex);
    reader_job *previous = application.active;
    int fresh_read = !retained && !saved;
    int move_to_background = previous && !previous->retained && retained == IB_READER_DESTINATION;
    if (move_to_background && (application.background || application.browser_job || previous->cancelled))
        ok = 0;
    if (!retained && (application.background ||
        ib_arena_source_owner_init(&job->acquisition_sources, application.root))) ok = 0;
    /* The saved task has no new user selection. It cannot displace an
     * automatic open or a selected destination. Offline history moves do
     * have an explicit selection and leave a waiting checkpoint untouched. */
    job->navigation = ib_reader_next_navigation(application.navigation,
        previous ? previous->retained : IB_READER_IDLE, saved ? IB_READER_RECOVER : retained);
    ok = ok && application.ready && application.activity && job->navigation &&
        application.activity_epoch < UINT64_MAX;
    if (ok) {
        job->epoch = application.activity_epoch;
        if (fresh_read) {
            job->work.generation = job->source_generation = job->navigation;
            strcpy(job->work.result, job->id);
            strcpy(job->work.url, job->url);
            strcpy(job->work.phase, "planned");
            strcpy(job->work.attempt, "-");
            int root = root_fd();
            ok = root >= 0 && ib_reader_plan(root, &job->work) == 0;
            if (root >= 0) close(root);
        }
    }
    int queued = !retained && application.transfers != 0;
    if (ok) {
        /* Keep the old selection alive on any refusal above. A successful
         * claim fences both the old PFD and an already posted UI callback.
         * Its worker and Binder anchors retain their own references. */
        if (move_to_background) {
            /* Transfer the application reference, leaving ingress live.
             * The old navigation immediately loses presentation authority. */
            application.background = previous;
            application.restore_after_retirement = 0;
        } else if (previous) {
            previous->cancelled = 1;
            ib_reader_source_want(&previous->source, 0);
            job->replaced_restore = 1;
            application.restore_after_retirement = 0;
        }
        /* Snapshot the displayed chart before dispatch. The worker only
         * learns its retained source later, when last_source reads the cursor. */
        if (explicit_reflow)
            __android_log_print(ANDROID_LOG_INFO, "IBReader",
                "reflow requested navigation=%u source_generation=%u surface=%" PRIu64,
                job->navigation, application.presented.generation, application.presented_epoch);
        application.navigation = job->navigation;
        application.active = job;
        if (!saved && application.presented.block &&
            application.presented_epoch == application.activity_epoch) {
            job->departure = application.presented;
            job->event_us = application.event_us;
            application.presented.block = 0;
        }
        ib_arena_source_owner_want(&application.sources, job->navigation);
        if (!retained) ib_arena_source_owner_want(&job->acquisition_sources, job->navigation);
        ib_reader_source_want(&job->source, job->navigation);
    }
    pthread_mutex_unlock(&application.mutex);
    if (ok && previous && !move_to_background) job_release(previous);
    if (ok && start_job(e, job) == 0) {
        if (!retained) work_status(e, queued ? 6 : saved ? 4 : 0);
        return 0;
    }
    pthread_mutex_lock(&application.mutex);
    if (application.active == job) application.active = NULL;
    pthread_mutex_unlock(&application.mutex);
    job_release(job);
    if ((*e)->ExceptionCheck(e)) (*e)->ExceptionClear(e);
    return -1;
}

static int enqueue(JNIEnv *e, jstring url_text, int retained, jstring id, jint generation, jstring journal) {
    return enqueue_read(e, url_text, retained, id, generation, journal, NULL, NULL, NULL, 0);
}

/* Only the UI thread selects work. The reader may browse its verified local
 * history even when the unfinished GET cannot acquire a fresh capability. */
static int recover_read(JNIEnv *e, int restore) {
    ib_reader_checkpoint work;
    pthread_mutex_lock(&application.mutex);
    if (restore && application.activity && application.background && !application.active) {
        /* A new Activity may restore the selection while the hidden GET
         * is still live. Do not reinterpret its checkpoint as a new GET. */
        pthread_mutex_unlock(&application.mutex);
        return !enqueue(e, NULL, IB_READER_RESTORE, NULL, 0, NULL) ? 1 : 2;
    }
    if (application.active || application.background || !application.activity) {
        int busy = application.background || (application.active && !application.active->retained);
        pthread_mutex_unlock(&application.mutex);
        return busy ? 4 : 0;
    }
    int root = root_fd();
    int loaded = ib_reader_checkpoint_read(root, &work);
    if (!loaded && !strcmp(work.phase, "saving")) {
        /* Crash between durable download publication and slot release. */
        int saved = ib_download_saved(root, &work);
        if (saved < 0) loaded = -1;
        else if (saved) loaded = ib_reader_set_phase(root, &work, "available");
    }
    if (!loaded && ib_reader_pending(&work)) {
        /* Crash between publishing IBH and updating IBWORK1. The selected
         * occurrence must not be appended again. */
        ib_reader_index index;
        char derivative[65];
        dom_identity(&work, derivative);
        if (!ib_reader_index_read(root, 0, &index) && !index.previous &&
            (!strcmp(index.source_id, work.result) || !strcmp(index.source_id, derivative)) &&
            index.source_generation == work.generation &&
            checked_retained_history(e, index.source_id, index.source_generation, index.journal))
            loaded = ib_reader_set_phase(root, &work, "presented");
    }
    if (root >= 0) close(root);
    pthread_mutex_unlock(&application.mutex);
    int status = loaded < 0 ? 7 : 0;
    if (!loaded && ib_reader_pending(&work)) {
        if (!strcmp(work.phase, "manual")) status = 5;
        else {
            uid_t uid;
            /* This hint only schedules work. The worker and ingress guard
             * still perform fresh checks before each use. */
            if (!strcmp(work.phase, "waiting") &&
                (ib_shizuku_client_display(&uid) != IB_SHIZUKU_AUTHORIZED || uid != 2000))
                status = 3;
            else return !enqueue_read(e, NULL, 0, NULL, 0, NULL, &work, NULL, NULL, 0) ? 4 : 7;
        }
    }
    if (restore) {
        int restored = enqueue(e, NULL, 1, NULL, 0, NULL) == 0;
        if (!status) return restored ? 1 : 2;
    }
    if (status) work_status(e, status);
    return status;
}

/* One application-owned reference is retired exactly once, including stale
 * completions. Task Binder anchors retain their own references independently. */
static void retire_job(JNIEnv *e, reader_job *job, int ui_thread) {
    if (ui_thread) browser_cleanup(e, job);
    pthread_mutex_lock(&application.mutex);
    int owned = job && application.active == job;
    int background = job && application.background == job;
    if (background) application.background = NULL;
    int restore = owned && application.restore_after_retirement && application.activity;
    int refresh = owned && application.refresh_after_retirement && application.activity;
    if (owned) {
        application.active = NULL;
        application.restore_after_retirement = 0;
        application.refresh_after_retirement = 0;
    }
    pthread_mutex_unlock(&application.mutex);
    if (owned || background) job_release(job);
    if ((restore || refresh) && ui_thread && !(*e)->ExceptionCheck(e) && recover_read(e, restore) == 2) {
        __android_log_print(ANDROID_LOG_INFO, "IBReader", "Activity return has no committed source to restore");
        if (ui_thread) {
            pthread_mutex_lock(&application.mutex);
            jobject activity = application.activity ? (*e)->NewLocalRef(e, application.activity) : NULL;
            pthread_mutex_unlock(&application.mutex);
            jstring reason = activity && !(*e)->ExceptionCheck(e) ? (*e)->NewStringUTF(e,
                "The earlier navigation ended before a readable source was committed. Enter an HTTP(S) URL.") : NULL;
            if (reason) (*e)->CallStaticVoidMethod(e, application.generated, application.error_callback, activity, reason);
            if ((*e)->ExceptionCheck(e)) (*e)->ExceptionClear(e);
        }
    }
}

JNIEXPORT jint JNICALL
Java_org_isomorphisms_ib_ReaderBridge_navigate(JNIEnv *e, jclass type, jstring url) {
    (void)type; return enqueue(e, url, 0, NULL, 0, NULL);
}
JNIEXPORT jint JNICALL
Java_org_isomorphisms_ib_ReaderBridge_restore(JNIEnv *e, jclass type) {
    /* Only the checked Reflow button calls this entry. Automatic restores use enqueue. */
    (void)type; return enqueue_read(e, NULL, IB_READER_RESTORE, NULL, 0, NULL, NULL, NULL, NULL, 1);
}

JNIEXPORT jint JNICALL
Java_org_isomorphisms_ib_ReaderBridge_openRetained(JNIEnv *e, jclass type, jstring id,
                                                  jint generation, jstring journal) {
    (void)type; return enqueue(e, NULL, 2, id, generation, journal);
}

JNIEXPORT jint JNICALL
Java_org_isomorphisms_ib_ReaderBridge_openVerified(JNIEnv *e, jclass type, jstring id,
                                                 jint generation, jstring journal,
                                                 jstring digest, jstring resolved) {
    (void)type;
    return digest && resolved ? enqueue_read(e, resolved, 2, id, generation, journal, NULL, digest, NULL, 0) : -1;
}

JNIEXPORT jint JNICALL
Java_org_isomorphisms_ib_ReaderBridge_attach(JNIEnv *e, jclass type, jobject activity) {
    (void)type;
    if (!activity || getuid() < 10000 || (*e)->PushLocalFrame(e, 64) != 0) return -1;
    pthread_mutex_lock(&application.mutex);
    int ready = application.ready;
    pthread_mutex_unlock(&application.mutex);
    int ok = 1;
    if (!ready) {
        jmethodID get_context = method(e, "android/content/Context", "getApplicationContext", "()Landroid/content/Context;");
        jobject context = get_context ? (*e)->CallObjectMethod(e, activity, get_context) : NULL;
        jmethodID get_files = method(e, "android/content/Context", "getFilesDir", "()Ljava/io/File;");
        jobject files = context && get_files ? (*e)->CallObjectMethod(e, context, get_files) : NULL;
        jmethodID path = method(e, "java/io/File", "getCanonicalPath", "()Ljava/lang/String;");
        jstring text = files && path ? (*e)->CallObjectMethod(e, files, path) : NULL;
        char directory[4096];
        ok = ascii(e, text, directory, sizeof(directory)) && initialize_arena(directory, application.root) == 0 &&
            ib_ingress_arena_init(&application.arena, application.root) == 0 &&
            ib_arena_source_owner_init(&application.sources, application.root) == 0;
        jclass generated = ok ? (*e)->FindClass(e, "Idric/Generated") : NULL;
        jclass acquire = generated ? (*e)->FindClass(e, "org/isomorphisms/ib/ReaderAcquireTask") : NULL;
        jclass completion = acquire ? (*e)->FindClass(e, "org/isomorphisms/ib/ReaderCompletionTask") : NULL;
        application.ready_callback = completion ? (*e)->GetStaticMethodID(e, generated, "reader_acquisition_ready",
            "(Landroid/app/Activity;Ljava/lang/String;Ljava/lang/String;Ljava/lang/String;ILjava/lang/String;I)V") : NULL;
        application.layout_mode = application.ready_callback ? (*e)->GetStaticMethodID(e, generated,
            "reader_layout_mode", "(Landroid/app/Activity;)I") : NULL;
        application.prepare_layout = application.layout_mode ? (*e)->GetStaticMethodID(e, generated,
            "reader_prepare_layout", "(Lorg/isomorphisms/ib/ReaderMetrics;ILjava/lang/String;Ljava/lang/String;Ljava/lang/String;Ljava/lang/String;I)Landroid/os/Bundle;") : NULL;
        application.revisit_layout = application.prepare_layout ? (*e)->GetStaticMethodID(e, generated,
            "reader_revisit_layout", "(Landroid/os/Bundle;Ljava/lang/String;ILjava/lang/String;I)I") : NULL;
        application.present_layout = application.revisit_layout ? (*e)->GetStaticMethodID(e, generated,
            "reader_present_layout", "(Landroid/app/Activity;Landroid/os/Bundle;Ljava/lang/String;I)V") : NULL;
        application.error_callback = application.present_layout ? (*e)->GetStaticMethodID(e, generated, "reader_acquisition_failed",
            "(Landroid/app/Activity;Ljava/lang/String;)V") : NULL;
        application.history_validator = application.error_callback ?
            (*e)->GetStaticMethodID(e, generated, "reader_retained_history_valid",
                "(Ljava/lang/String;Ljava/lang/String;Ljava/lang/String;)I") : NULL;
        application.next_attempt = application.history_validator ? (*e)->GetStaticMethodID(e, generated,
            "reader_next_attempt", "(Ljava/lang/String;Ljava/lang/String;Ljava/lang/String;II)I") : NULL;
        application.accept_receipt = application.next_attempt ? (*e)->GetStaticMethodID(e, generated,
            "reader_accept_receipt", "(Ljava/lang/String;Ljava/lang/String;Ljava/lang/String;Ljava/lang/String;Ljava/lang/String;Ljava/lang/String;I)I") : NULL;
        application.work_status = application.accept_receipt ? (*e)->GetStaticMethodID(e, generated,
            "reader_investigation_status", "(Landroid/app/Activity;I)V") : NULL;
        application.permission_changed = application.work_status ? (*e)->GetStaticMethodID(e, generated,
            "reader_permission_changed", "(Landroid/app/Activity;I)V") : NULL;
        application.dom_ready_callback = application.permission_changed ? (*e)->GetStaticMethodID(e, generated,
            "reader_dom_acquisition_ready", "(Landroid/app/Activity;Ljava/lang/String;Ljava/lang/String;Ljava/lang/String;ILjava/lang/String;I)V") : NULL;
        application.browser_needed = application.dom_ready_callback ? (*e)->GetStaticMethodID(e, generated,
            "reader_google_browser_needed", "(Ljava/lang/String;Ljava/lang/String;)I") : NULL;
        application.browser_allowed = application.browser_needed ? (*e)->GetStaticMethodID(e, generated,
            "reader_browser_url_allowed", "(Ljava/lang/String;Ljava/lang/String;)I") : NULL;
        application.snapshot_ready = application.browser_allowed ? (*e)->GetStaticMethodID(e, generated,
            "reader_google_snapshot_ready", "(Ljava/lang/String;Ljava/lang/String;Ljava/lang/String;)I") : NULL;
        application.candidate_wire = application.snapshot_ready ? (*e)->GetStaticMethodID(e, generated,
            "reader_google_candidate_wire", "(Ljava/lang/String;Ljava/lang/String;)Ljava/lang/String;") : NULL;
        application.target_admitted = application.candidate_wire ? (*e)->GetStaticMethodID(e, generated,
            "reader_google_target_admitted", "(Ljava/lang/String;Ljava/lang/String;)I") : NULL;
        application.target_readable = application.target_admitted ? (*e)->GetStaticMethodID(e, generated,
            "reader_google_target_readable", "(Ljava/lang/String;Ljava/lang/String;)I") : NULL;
        application.progress_callback = application.target_readable ? (*e)->GetStaticMethodID(e, generated,
            "reader_acquisition_progress", "(Landroid/app/Activity;Ljava/lang/String;)V") : NULL;
        jclass google_client = application.progress_callback ? (*e)->FindClass(e, "org/isomorphisms/ib/GoogleAcquisitionClient") : NULL;
        jclass google_dom = google_client ? (*e)->FindClass(e, "org/isomorphisms/ib/GoogleDomCallback") : NULL;
        jclass google_poll = google_dom ? (*e)->FindClass(e, "org/isomorphisms/ib/GooglePollTask") : NULL;
        jclass authority = google_poll ? (*e)->FindClass(e, "org/isomorphisms/ib/ReaderAuthorityTask") : NULL;
        ok = ok && authority && !(*e)->ExceptionCheck(e) && !(*e)->GetJavaVM(e, &application.vm);
        if (ok) {
            application.authority_task = (*e)->NewGlobalRef(e, authority);
            application.context = (*e)->NewGlobalRef(e, context);
            application.generated = (*e)->NewGlobalRef(e, generated);
            application.acquire_task = (*e)->NewGlobalRef(e, acquire);
            application.completion_task = (*e)->NewGlobalRef(e, completion);
            application.google_client = (*e)->NewGlobalRef(e, google_client);
            application.google_dom = (*e)->NewGlobalRef(e, google_dom);
            application.google_poll = (*e)->NewGlobalRef(e, google_poll);
            ok = application.authority_task && application.context && application.generated && application.acquire_task && application.completion_task &&
                application.google_client && application.google_dom && application.google_poll && !(*e)->ExceptionCheck(e);
        }
        if (ok) {
            application.memory_listener = register_memory_listener(e, application.context);
            ib_shizuku_client_set_revocation_handler(authority_revoked, NULL);
            ib_shizuku_client_set_observer(attachment_changed);
        }
    }
    if (ok) {
        jclass listener_type = (*e)->FindClass(e, "org/isomorphisms/ib/ReaderLayoutListener");
        jmethodID constructor = listener_type ? (*e)->GetMethodID(e, listener_type, "<init>", "()V") : NULL;
        jobject listener = constructor ? (*e)->NewObject(e, listener_type, constructor) : NULL;
        jmethodID find = method(e, "android/app/Activity", "findViewById", "(I)Landroid/view/View;");
        jobject body = find ? (*e)->CallObjectMethod(e, activity, find, BODY_VIEW) : NULL;
        jmethodID add = method(e, "android/view/View", "addOnLayoutChangeListener", "(Landroid/view/View$OnLayoutChangeListener;)V");
        if (body && listener && add) (*e)->CallVoidMethod(e, body, add, listener);
        ok = body && listener && add && !(*e)->ExceptionCheck(e);
    }
    if (ok) {
        pthread_mutex_lock(&application.mutex);
        application.ready = 1;
        pthread_mutex_unlock(&application.mutex);
        ok = bind_activity(e, activity) >= 0;
    }
    if ((*e)->ExceptionCheck(e)) (*e)->ExceptionClear(e);
    (*e)->PopLocalFrame(e, NULL);
    return ok ? 0 : -1;
}

/* Recheck authority even for the same Activity after a permission dialog.
 * A new, unmeasured view gets its first projection from the layout callback. */
JNIEXPORT jint JNICALL
Java_org_isomorphisms_ib_ReaderBridge_resume(JNIEnv *e, jclass type, jobject activity) {
    (void)type;
    if (!activity || !application.ready || (*e)->ExceptionCheck(e)) return -1;
    int changed = bind_activity(e, activity);
    jmethodID find = method(e, "android/app/Activity", "findViewById", "(I)Landroid/view/View;");
    jobject body = find ? (*e)->CallObjectMethod(e, activity, find, BODY_VIEW) : NULL;
    jmethodID width = method(e, "android/view/View", "getWidth", "()I");
    int measured = body && width && (*e)->CallIntMethod(e, body, width) > 0;
    int result = changed < 0 ? -1 : measured ? recover_read(e, changed > 0) : 0;
    if ((*e)->ExceptionCheck(e)) { (*e)->ExceptionClear(e); return -1; }
    return result;
}

/* A late destroy callback from an older Activity cannot detach a newer owner. */
JNIEXPORT void JNICALL
Java_org_isomorphisms_ib_ReaderBridge_detach(JNIEnv *e, jclass type, jobject activity) {
    (void)type;
    if (!activity || (*e)->ExceptionCheck(e)) return;
    ib_chart_detach(e, activity);
    if (application.browser_job && application.activity && (*e)->IsSameObject(e, activity, application.activity))
        browser_cancel_owner(e, application.browser_job);
    pthread_mutex_lock(&application.mutex);
    int current = application.activity && (*e)->IsSameObject(e, activity, application.activity);
    jweak previous = NULL;
    if (current) {
        previous = application.activity;
        frame_trace.navigation = 0;
        application.activity = NULL;
        if (application.activity_epoch < UINT64_MAX) ++application.activity_epoch;
        application.restore_after_retirement = 0;
    }
    pthread_mutex_unlock(&application.mutex);
    if (previous) (*e)->DeleteWeakGlobalRef(e, previous);
}

JNIEXPORT void JNICALL
Java_org_isomorphisms_ib_ReaderLayoutListener_onLayoutChange(JNIEnv *e, jobject self, jobject view,
    jint left, jint top, jint right, jint bottom, jint old_left, jint old_top, jint old_right, jint old_bottom) {
    (void)self; (void)top; (void)bottom; (void)old_top; (void)old_bottom;
    if (right <= left || right - left == old_right - old_left) return;
    jmethodID context = method(e, "android/view/View", "getContext", "()Landroid/content/Context;");
    jobject activity = context ? (*e)->CallObjectMethod(e, view, context) : NULL;
    pthread_mutex_lock(&application.mutex);
    int current = activity && application.activity && (*e)->IsSameObject(e, activity, application.activity) && !application.active;
    pthread_mutex_unlock(&application.mutex);
    if (current && !ib_longview_surface_visible(e, activity))
        (void)recover_read(e, 1);
}

static int authorization_current(JNIEnv *e, uint64_t expected) {
    uid_t uid;
    uint64_t epoch;
    return ib_shizuku_client_authorization(e, &uid, &epoch) == IB_SHIZUKU_AUTHORIZED &&
        uid == 2000 && epoch == expected;
}

/* ib_ingress_finish holds the publication fence here. Binder retains only
 * the process-owned publisher, never a job or a temporary workspace. */
static int publish_read(void *owner, const char *id, uint64_t generation,
                        const char *url, const unsigned char *frame, size_t length,
                        const char digest[65]) {
    reader_job *job = application.background ? application.background : application.active;
    if (!current_work_locked(job) || generation != job->source_generation) return -1;
    int result;
    if (job->stage) {
        const ib_dom_target_reference *target = &job->dom.targets[0];
        if (!job->browser_pending || strcmp(target->request_id, id) ||
            strcmp(target->requested_url, url)) return -1;
        result = ib_search_stage_capture(job->stage, id, generation, url, frame, length, digest);
    } else {
        if (strcmp(job->work.result, id) || strcmp(job->work.url, url)) return -1;
        result = ib_ingress_arena_publish_frame(owner, id, generation, url, frame, length, digest);
    }
    if (result == IB_ARENA_NO_SPACE) job->storage_full = 1;
    return result;
}

static int acquire_network_source(JNIEnv *e, reader_job *job, const char *id, const char *url) {
    if (job->storage_full) return 0;
    uid_t uid;
    uint64_t epoch;
    if (ib_shizuku_client_authorization(e, &uid, &epoch) != IB_SHIZUKU_AUTHORIZED || uid != 2000) return 0;
    ib_ingress_capability *capability = ib_ingress_capability_new(publish_read, &application.arena);
    ib_shizuku_arena_ingress *session = ib_ingress_capability_session(capability);
    if (session) {
        session->publication_lock = &application.mutex;
        ib_ingress_capability_guard(capability, epoch, authorization_current);
    }
    int armed = session && ib_ingress_arm(session, id, job->source_generation, url, uid) == 0;
    jobject ingress = armed ? ib_shizuku_ingress_binder_new(e, capability) : NULL;
    int acquired = 0;
    if (ingress) {
        pthread_mutex_lock(&application.mutex);
        int owned = current_work_locked(job);
        if (owned) {
            application.capability = capability;
            application.capability_epoch = epoch;
            ++application.transfers;
        }
        pthread_mutex_unlock(&application.mutex);
        acquired = owned && ib_shizuku_worker_acquire(e, application.context, ingress, id,
            job->source_generation, epoch, &session->cancelled) == 0;
        pthread_mutex_lock(&application.mutex);
        ib_ingress_revoke(session);
        if (owned) --application.transfers;
        if (application.capability == capability) application.capability = NULL;
        pthread_mutex_unlock(&application.mutex);
    }
    if (session) ib_ingress_revoke(session);
    if (capability) ib_ingress_capability_release(capability);
    return acquired;
}

typedef struct { JNIEnv *env; reader_job *job; } reader_execution;

static int observe_authority(void *opaque) {
    reader_execution *execution = opaque;
    uid_t uid;
    uint64_t epoch;
    return ib_shizuku_client_authorization(execution->env, &uid, &epoch) == IB_SHIZUKU_AUTHORIZED && uid == 2000;
}

static int checked_attempt(void *opaque, const ib_reader_checkpoint *work, int authority) {
    JNIEnv *e = ((reader_execution *)opaque)->env;
    if ((*e)->PushLocalFrame(e, 8) != 0) return -1;
    jstring task_id = (*e)->NewStringUTF(e, work->task);
    jstring result = task_id ? (*e)->NewStringUTF(e, work->result) : NULL;
    jstring url = result ? (*e)->NewStringUTF(e, work->url) : NULL;
    int next = url ? (*e)->CallStaticIntMethod(e, application.generated, application.next_attempt,
        task_id, result, url, (jint)work->attempts, (jint)authority) : -1;
    if ((*e)->ExceptionCheck(e)) { (*e)->ExceptionClear(e); next = -1; }
    (*e)->PopLocalFrame(e, NULL);
    return next;
}

static int checked_receipt(void *opaque, const ib_reader_checkpoint *expected, const ib_reader_checkpoint *observed) {
    JNIEnv *e = ((reader_execution *)opaque)->env;
    if ((*e)->PushLocalFrame(e, 10) != 0) return 0;
    const char *values[] = { expected->task, expected->result, expected->attempt,
                             observed->task, observed->result, observed->attempt };
    jstring fields[6] = {0};
    for (unsigned i = 0; i < 6; ++i)
        if (!(fields[i] = (*e)->NewStringUTF(e, values[i]))) break;
    int accepted = fields[5] ? (*e)->CallStaticIntMethod(e, application.generated, application.accept_receipt,
        fields[0], fields[1], fields[2], fields[3], fields[4], fields[5], (jint)observed->attempts) : 0;
    if ((*e)->ExceptionCheck(e)) { (*e)->ExceptionClear(e); accepted = 0; }
    (*e)->PopLocalFrame(e, NULL);
    return accepted;
}

static void dispatch_read(void *opaque, const ib_reader_checkpoint *work) {
    reader_execution *execution = opaque;
    (void)acquire_network_source(execution->env, execution->job, work->result, work->url);
    if (execution->job->storage_full) {
        pthread_mutex_lock(&application.mutex);
        int root = root_fd();
        if (root >= 0) {
            if (current_work_locked(execution->job))
                (void)ib_reader_set_phase(root, &execution->job->work, "manual");
            close(root);
        }
        pthread_mutex_unlock(&application.mutex);
    }
}

static int run_investigation(JNIEnv *e, reader_job *job) {
    int root = root_fd();
    if (root < 0) return IB_WORK_ERROR;
    reader_execution execution = { e, job };
    ib_reader_driver driver = { root, &application.mutex, &execution, observe_authority,
        checked_attempt, checked_receipt, random_identity, dispatch_read };
    int outcome = ib_reader_run(&driver, &job->work);
    close(root);
    return outcome;
}

static jstring http_source_fields(JNIEnv *e, const ib_reader_source_ticket *ticket,
                                  const ib_arena_source_observations *observations,
                                  const ib_reader_source *source) {
    char fields[5000], observed[65];
    ib_reader_sha256_hex(source->bytes, source->byte_count, observed);
    int count = snprintf(fields, sizeof(fields), "%s\t%" PRIu64 "\t%s\t%s\t%u\t%zu\t%s\t%s\t%s\t%s\t%s\t%s\tcomplete",
        observations->source_key, observations->source_generation, ticket->sha256_hex, observed,
        ticket->byte_count, source->byte_count, observations->requested_url, observations->resolved_url,
        observations->mime_type, observations->charset, observations->http_status,
        observations->utf8_valid ? "verified-utf8" : "invalid-utf8");
    return count > 0 && (size_t)count < sizeof(fields) ? (*e)->NewStringUTF(e, fields) : NULL;
}

static jstring http_source_body(JNIEnv *e, const ib_arena_source_observations *observations,
                                const ib_reader_source *source) {
    int utf8 = observations->utf8_valid &&
        (!strcmp(observations->charset, "utf-8") || !strcmp(observations->charset, "UTF-8"));
    return source_text(e, source->bytes, source->byte_count, utf8);
}

static jstring dom_source_fields(JNIEnv *e, const reader_job *job) {
    char fields[6000], observed[65];
    const ib_browser_dom_metadata *m = &job->dom;
    ib_reader_sha256_hex(job->source.bytes, job->source.byte_count, observed);
    int count = snprintf(fields, sizeof(fields),
        "IBDOM1\tarena-dom:%s\t%u\t%s\t%s\t%u\t%zu\t%s\t%s\tarena:%s\t%u\t%s\t%s\t%s\twebview-content-outerHTML-utf8-v1\tverified-utf8\tcomplete",
        m->request_id, m->source_generation, m->sha256, observed, m->byte_count, job->source.byte_count,
        m->requested_url, m->resolved_url, m->parent_id, m->parent_generation, m->parent_sha256,
        m->provider_package, m->provider_version);
    return count > 0 && (size_t)count < sizeof(fields) ? (*e)->NewStringUTF(e, fields) : NULL;
}

static const char google_verification_message[] =
    "Google asked for verification before opening these links. Open a known page address in Sources.";

static int load_target_source(JNIEnv *e, reader_job *job, unsigned index, int discovering) {
    reader_target *target = &job->targets[index];
    const ib_dom_target_reference *reference = &job->dom.targets[index];
    ib_reader_source_want(&target->source, job->navigation);
    int fd = -1;
    size_t max_bytes = discovering ? IB_GOOGLE_DISCOVERY_MAX_BYTES : IB_READER_SOURCE_MAX_BYTES;
    ib_arena_source_owner *owner = discovering ? &job->stage->reads : &application.sources;
    int ok = ib_arena_source_owner_open_bounded_decode_input(owner, reference->request_id,
        job->dom.source_generation, job->navigation, max_bytes, &target->ticket, &target->observations, &fd) == 0;
    if (ok) ok = ib_reader_source_accept_fd(&target->source, &target->ticket, fd) == IB_READER_PFD_ACCEPTED &&
        !strcmp(reference->requested_url, target->observations.requested_url);
    if (fd >= 0) close(fd);
    if (!ok || (*e)->PushLocalFrame(e, 8) != 0) return 0;
    jstring fields = http_source_fields(e, &target->ticket, &target->observations, &target->source);
    jstring body = fields ? http_source_body(e, &target->observations, &target->source) : NULL;
    jint admitted = body && !(*e)->ExceptionCheck(e) ? (*e)->CallStaticIntMethod(e,
        application.generated, discovering ? application.target_readable : application.target_admitted, fields, body) : 0;
    if ((*e)->ExceptionCheck(e)) { (*e)->ExceptionClear(e); admitted = 0; }
    if (discovering && admitted == 2) {
        pthread_mutex_lock(&application.mutex);
        job->google_verification_seen = 1;
        pthread_mutex_unlock(&application.mutex);
    }
    (*e)->PopLocalFrame(e, NULL);
    return admitted == 1;
}

static int open_job_source(JNIEnv *e, reader_job *job) {
    job->is_dom = 0;
    int fd = -1;
    int opened = job->verified_visit ?
        ib_arena_source_owner_open_verified(&application.sources, job->id,
            job->source_generation, job->navigation, job->verified_sha256, job->url,
            &job->ticket, &job->observations, &fd) :
        ib_arena_source_owner_open_decode_input(job->retained ? &application.sources : &job->acquisition_sources, job->id,
            job->source_generation, job->navigation, &job->ticket, &job->observations, &fd);
    if (opened != 0 && !job->verified_visit) {
        opened = ib_browser_dom_open(&application.sources, job->id, job->source_generation,
            job->navigation, &job->dom, &job->ticket, &fd);
        if (opened == 0) job->is_dom = 1;
    }
    int ok = opened == 0 && ib_reader_source_accept_fd(&job->source, &job->ticket, fd) == IB_READER_PFD_ACCEPTED;
    if (fd >= 0) close(fd);
    if (ok && job->is_dom)
        for (unsigned i = 0; i < job->dom.target_count; ++i)
            if (!load_target_source(e, job, i, 0)) { ok = 0; break; }
    return ok;
}

static int use_sealed_dom(reader_job *job) {
    char derivative[65], name[80];
    dom_identity(&job->work, derivative);
    snprintf(name, sizeof(name), "%s.dom.tsv", derivative);
    int root = root_fd();
    int receipts = root >= 0 ? openat(root, "receipts", O_RDONLY | O_CLOEXEC | O_DIRECTORY | O_NOFOLLOW) : -1;
    if (root >= 0) close(root);
    if (receipts < 0) return -1;
    struct stat info;
    int status = fstatat(receipts, name, &info, AT_SYMLINK_NOFOLLOW);
    int selected = status == 0 ? 1 : errno == ENOENT ? 0 : -1;
    close(receipts);
    if (selected == 1) strcpy(job->id, derivative);
    return selected;
}

/* The main Looper outlives Activity replacement. A gap between owners must
 * never drop the completion or clear a newer owner's recovery request. */
static int post_main(JNIEnv *e, jobject runnable) {
    if (!runnable || (*e)->ExceptionCheck(e)) return 0;
    jclass looper = (*e)->FindClass(e, "android/os/Looper");
    jmethodID get = looper ? (*e)->GetStaticMethodID(e, looper, "getMainLooper", "()Landroid/os/Looper;") : NULL;
    jobject main = get ? (*e)->CallStaticObjectMethod(e, looper, get) : NULL;
    jclass type = main ? (*e)->FindClass(e, "android/os/Handler") : NULL;
    jmethodID init = type ? (*e)->GetMethodID(e, type, "<init>", "(Landroid/os/Looper;)V") : NULL;
    jobject handler = init ? (*e)->NewObject(e, type, init, main) : NULL;
    jmethodID post = handler ? (*e)->GetMethodID(e, type, "post", "(Ljava/lang/Runnable;)Z") : NULL;
    return post && (*e)->CallBooleanMethod(e, handler, post, runnable);
}

static void attachment_changed(JNIEnv *e) {
    jclass type = application.authority_task;
    jmethodID init = type ? (*e)->GetMethodID(e, type, "<init>", "()V") : NULL;
    if (init) (void)post_main(e, (*e)->NewObject(e, type, init));
    if ((*e)->ExceptionCheck(e)) (*e)->ExceptionClear(e);
}

/* No JNI or activity handles are retained by the writer. Post an error via
 * the existing main-Looper task only for the presentation that failed. */
static void cursor_written(uint32_t navigation, uint64_t epoch, int durable, int64_t elapsed) {
    __android_log_print(ANDROID_LOG_INFO, "IBReader",
        "retained storage navigation=%u durable=%d storage_us=%" PRId64, navigation, durable, elapsed);
    if (durable) return;
    pthread_mutex_lock(&application.mutex);
    int current = application.navigation == navigation && application.activity_epoch == epoch;
    if (current) {
        application.failed_write = navigation;
        application.failed_epoch = epoch;
    }
    pthread_mutex_unlock(&application.mutex);
    if (!current) return;
    JNIEnv *e = NULL;
    JavaVM *vm = application.vm;
    if (vm && (*vm)->AttachCurrentThread(vm, &e, NULL) == JNI_OK) {
        attachment_changed(e);
        (*vm)->DetachCurrentThread(vm);
    }
}

JNIEXPORT void JNICALL
Java_org_isomorphisms_ib_ReaderAuthorityTask_run(JNIEnv *e, jobject self) {
    (void)self;
    /* Read the current hint and current owner on the main Looper. A queued
     * event carries neither a stale Activity nor a past authority decision. */
    uid_t uid;
    ib_shizuku_capability_state state = ib_shizuku_client_display(&uid);
    int retry = state == IB_SHIZUKU_AUTHORIZED && uid == 2000;
    pthread_mutex_lock(&application.mutex);
    int busy = application.active != NULL || application.background != NULL;
    if (retry && application.active && application.active->retained) application.refresh_after_retirement = 1;
    jobject activity = application.activity ? (*e)->NewLocalRef(e, application.activity) : NULL;
    int failed = application.failed_write && application.failed_write == application.navigation &&
        application.failed_epoch == application.activity_epoch;
    application.failed_write = 0;
    pthread_mutex_unlock(&application.mutex);
    if (activity && !ib_longview_surface_visible(e, activity)) {
        (*e)->CallStaticVoidMethod(e, application.generated, application.permission_changed, activity, (jint)state);
        if ((*e)->ExceptionCheck(e) || busy) return;
        if (failed) {
            jstring reason = (*e)->NewStringUTF(e, "The displayed history position could not be saved.");
            if (reason) (*e)->CallStaticVoidMethod(e, application.generated, application.error_callback, activity, reason);
        }
        if (retry) (void)recover_read(e, 0);
    }
}

static void post_layout_completion(JNIEnv *e, reader_job *job, jobject metrics, jobject layout) {
    jobject completion = task(e, job, application.completion_task);
    if (completion && layout) {
        jfieldID metric_field = layout_metrics(e, application.completion_task);
        jfieldID layout_field = metric_field ? prepared_layout(e, application.completion_task) : NULL;
        if (layout_field && !(*e)->ExceptionCheck(e)) {
            (*e)->SetObjectField(e, completion, metric_field, metrics);
            (*e)->SetObjectField(e, completion, layout_field, layout);
        } else {
            __android_log_print(ANDROID_LOG_ERROR, "IBReader",
                "layout handoff failed navigation=%u", job->navigation);
            if ((*e)->ExceptionCheck(e)) log_reader_exception(e);
            job->result ← -1;
        }
    }
    int posted = post_main(e, completion);
    __android_log_print(ANDROID_LOG_INFO, "IBReader", "source completion posted=%d exception=%d", posted, (*e)->ExceptionCheck(e));
    if (!posted || (*e)->ExceptionCheck(e)) {
        if ((*e)->ExceptionCheck(e)) (*e)->ExceptionClear(e);
        retire_job(e, job, 0);
    }
}

static void post_job_completion(JNIEnv *e, reader_job *job) {
    post_layout_completion(e, job, NULL, NULL);
}

/* Keep the cached plan immutable. It contains only String and int values,
 * so Bundle's shallow copy is sufficient for this visit's replacements. */
static jobject revisit_layout(JNIEnv *e, reader_job *job, jobject metrics, jstring evidence,
                              jstring id, jstring journal) {
    jobject saved = layout_cache_find(e, job->id, job->source_generation, job->layout_mode, evidence, metrics);
    jclass type = saved ? (*e)->GetObjectClass(e, saved) : NULL;
    jmethodID copy = type ? (*e)->GetMethodID(e, type, "<init>", "(Landroid/os/Bundle;)V") : NULL;
    jobject plan = copy ? (*e)->NewObject(e, type, copy, saved) : NULL;
    jint ok = plan ? (*e)->CallStaticIntMethod(e, application.generated, application.revisit_layout,
        plan, id, (jint)job->source_generation, journal, (jint)job->retained) : 0;
    if ((*e)->ExceptionCheck(e)) { (*e)->ExceptionClear(e); return NULL; }
    return ok == 1 ? plan : NULL;
}

/* Limit expanded strings too. A small response can still produce many
 * lines or a long link target repeated in the selection coordinates. */
static int bounded_layout(JNIEnv *e, jobject plan) {
    jmethodID integer = method(e, "android/os/Bundle", "getInt", "(Ljava/lang/String;)I");
    jstring allowed = integer ? (*e)->NewStringUTF(e, "reusable") : NULL;
    if (!allowed || (*e)->CallIntMethod(e, plan, integer, allowed) != 1 || (*e)->ExceptionCheck(e)) return 0;
    jmethodID get = method(e, "android/os/Bundle", "getString", "(Ljava/lang/String;)Ljava/lang/String;");
    const char *keys[] = { "source", "text", "coordinates", "history", "visit", "title", "input" };
    jsize remaining = 98304;
    for (size_t i = 0; i < sizeof(keys) / sizeof(keys[0]); ++i) {
        jstring key = get ? (*e)->NewStringUTF(e, keys[i]) : NULL;
        jstring value = key ? (*e)->CallObjectMethod(e, plan, get, key) : NULL;
        if (!value || (*e)->ExceptionCheck(e)) return 0;
        remaining -= (*e)->GetStringLength(e, value);
        (*e)->DeleteLocalRef(e, value);
        (*e)->DeleteLocalRef(e, key);
        if (remaining < 0) return 0;
    }
    return 1;
}

/* The measured Paint is immutable for one checked layout. Keep only
 * single-character advances here. Whole shaped lines still reach Paint. */
typedef struct {
    jobject metrics;
    jint advance[128];
    unsigned measured, reused;
    int64_t paint_us;
} paint_pass;

static pthread_key_t paint_key;
static int paint_key_ready;
static pthread_once_t paint_once = PTHREAD_ONCE_INIT;
static void create_paint_key(void) { paint_key_ready = !pthread_key_create(&paint_key, NULL); }

/* The SDK task holds the immutable projected strings until the checked main
 * Looper handoff. Neither the doc nor its layout is re-parsed there. */
static void prepare_http_layout(JNIEnv *e, reader_job *job, jobject self, jstring evidence, jstring body) {
    int64_t started = reader_micros();
    ++job->layout_passes;
    jfieldID field = layout_metrics(e, application.acquire_task);
    jobject metrics = field ? (*e)->GetObjectField(e, self, field) : NULL;
    if (metrics && !evidence) evidence = http_source_fields(e, &job->ticket, &job->observations, &job->source);
    jstring id = metrics && evidence && !(*e)->ExceptionCheck(e) ? (*e)->NewStringUTF(e, job->id) : NULL;
    jstring journal = id ? (*e)->NewStringUTF(e, job->index.journal) : NULL;
    int eligible = application.memory_listener && !job->is_dom && job->source.byte_count <= 32768 &&
        journal && !(*e)->ExceptionCheck(e);
    uint64_t epoch = layout_cache_epoch();
    jobject layout = eligible && job->retained ?
        revisit_layout(e, job, metrics, evidence, id, journal) : NULL;
    int reused = layout != NULL;
    paint_pass pass = { .metrics = metrics };
    if (!layout && journal && !(*e)->ExceptionCheck(e)) {
        if (!body) body = http_source_body(e, &job->observations, &job->source);
        if (body && !(*e)->ExceptionCheck(e)) {
            if (!begin_reader_layout(job)) {
                /* Superseded while waiting. Retire through the usual
                 * completion path without touching the committed source. */
                __android_log_print(ANDROID_LOG_INFO, "IBReader",
                    "skipped obsolete layout navigation=%u", job->navigation);
                post_job_completion(e, job);
                return;
            }
            pthread_once(&paint_once, create_paint_key);
            if (paint_key_ready) pthread_setspecific(paint_key, &pass);
            layout = (*e)->CallStaticObjectMethod(e, application.generated, application.prepare_layout,
                metrics, (jint)job->layout_mode, evidence, body, id, journal, (jint)job->retained);
            if (paint_key_ready) pthread_setspecific(paint_key, NULL);
            end_reader_layout();
        }
    }
    if (!layout || (*e)->ExceptionCheck(e)) {
        __android_log_print(ANDROID_LOG_ERROR, "IBReader",
            "layout preparation failed navigation=%u pass=%u retained=%d exception=%d",
            job->navigation, job->layout_passes, job->retained, (*e)->ExceptionCheck(e));
        if ((*e)->ExceptionCheck(e)) log_reader_exception(e);
        job->result = -1;
        layout = NULL;
    } else if (eligible) {
        if (bounded_layout(e, layout))
            layout_cache_store(e, epoch, job->id, job->source_generation, job->layout_mode, evidence, metrics, layout);
        /* Optional retention failure cannot invalidate an already prepared page. */
        if ((*e)->ExceptionCheck(e)) (*e)->ExceptionClear(e);
    }
    __android_log_print(ANDROID_LOG_INFO, "IBReader",
        "%s layout navigation=%u pass=%u worker_us=%" PRId64
        " layout_reused=%d paint_calls=%u advance_hits=%u paint_us=%" PRId64,
        job->retained ? "retained" : "fresh", job->navigation, job->layout_passes, reader_micros() - started,
        reused, pass.measured, pass.reused, pass.paint_us);
    post_layout_completion(e, job, metrics, layout);
}

static int save_hidden_read(JNIEnv *e, reader_job *job);

JNIEXPORT void JNICALL
Java_org_isomorphisms_ib_ReaderAcquireTask_run(JNIEnv *e, jobject self) {
    if ((*e)->PushLocalFrame(e, 128) != 0) return;
    AIBinder *anchor = task_anchor(e, self);
    reader_job *job = anchor ? AIBinder_getUserData(anchor) : NULL;
    if (!job) { if (anchor) AIBinder_decStrong(anchor); (*e)->PopLocalFrame(e, NULL); return; }
    pthread_mutex_lock(&application.mutex);
    int checking_browser = job->browser_checking;
    int saving_download = job->saving_download;
    pthread_mutex_unlock(&application.mutex);
    if (saving_download) {
        job->download_status = save_hidden_read(e, job);
        post_job_completion(e, job);
        AIBinder_decStrong(anchor);
        (*e)->PopLocalFrame(e, NULL);
        return;
    }
    if (checking_browser) {
        browser_snapshot_worker(e, job);
        AIBinder_decStrong(anchor);
        (*e)->PopLocalFrame(e, NULL);
        return;
    }
    if (job->layout_passes) {
        /* Viewport changed during preparation. Reuse the admitted bytes. */
        prepare_http_layout(e, job, self, NULL, NULL);
        AIBinder_decStrong(anchor);
        (*e)->PopLocalFrame(e, NULL);
        return;
    }
    job->result = -1;
    pthread_mutex_lock(&application.mutex);
    int current = current_work_locked(job);
    pthread_mutex_unlock(&application.mutex);
    if (current && job->departure.block) {
        int root = root_fd();
        if (root < 0 || ib_reader_passage_write(root, &job->departure) != 0)
            __android_log_print(ANDROID_LOG_WARN, "IBReader", "Link origin could not be saved");
        if (root >= 0) close(root);
    }
    int acquired = current && job->retained ?
        checked_retained_history(e, job->id, job->source_generation, job->index.journal) : 0;
    if (current && !job->retained) {
        /* No later admission can publish a fresh index until older retained
         * acknowledgements are complete. This is the worker, not the UI. */
        ib_reader_wait_for_cursors();
        job->outcome = run_investigation(e, job);
        acquired = job->outcome == IB_WORK_READY;
    }
    int derivative = acquired && job->recovering ? use_sealed_dom(job) : 0;
    job->result = acquired && derivative >= 0 && open_job_source(e, job) ? 0 : -1;
    if (!job->retained && job->result == 0) {
        if (derivative != job->is_dom || (job->is_dom ?
                strcmp(job->dom.requested_url, job->work.url) ||
                strcmp(job->dom.parent_id, job->work.result) ||
                job->dom.parent_generation != job->work.generation :
                strcmp(job->observations.requested_url, job->work.url))) job->result = -1;
    }
    if (job->retained == 1 && job->result != 0 && !job->index.previous && last_source(job, 1) == 0 &&
        checked_retained_history(e, job->id, job->source_generation, job->index.journal) && open_job_source(e, job))
        job->result = 0;
    /* Source admission and Google classification can traverse a real response.
     * Run this pure checked decision on the acquisition thread. The UI only
     * creates framework views after the current job is checked again. */
    jstring fields = NULL, body = NULL;
    if (job->result == 0 && !job->retained && !job->is_dom && !job->browser_started) {
        fields = http_source_fields(e, &job->ticket, &job->observations, &job->source);
        body = fields ? http_source_body(e, &job->observations, &job->source) : NULL;
        job->needs_browser = body && !(*e)->ExceptionCheck(e) ?
            (*e)->CallStaticIntMethod(e, application.generated, application.browser_needed, fields, body) : 0;
        if (job->needs_browser == 1 && !(*e)->ExceptionCheck(e)) {
            reader_execution execution = {e, job};
            if (!observe_authority(&execution)) {
                /* An HTTP receipt is not authority to start live browser
                 * discovery after an offline restart. Keep its parent. */
                pthread_mutex_lock(&application.mutex);
                int root = root_fd();
                job->outcome = current_work_locked(job) && root >= 0 &&
                    !ib_reader_set_phase(root, &job->work, "waiting") ? IB_WORK_WAIT : IB_WORK_ERROR;
                if (root >= 0) close(root);
                pthread_mutex_unlock(&application.mutex);
                job->result = -1;
            }
        }
    }
    if ((*e)->ExceptionCheck(e)) { (*e)->ExceptionClear(e); job->result = -1; }
    __android_log_print(ANDROID_LOG_INFO, "IBReader", "committed source acquired=%d result=%d bytes=%zu navigation=%u source_generation=%u rendered_dom=%d",
        acquired, job->result, job->source.byte_count, job->navigation, job->source_generation, job->is_dom);
    /* Reuse the admitted response and the classification carrier. A stale
     * Activity cannot present, but its completed receipt is still recoverable. */
    pthread_mutex_lock(&application.mutex);
    int attached = current_job_locked(job);
    pthread_mutex_unlock(&application.mutex);
    /* A later Paint or layout failure cannot undo a successful readback. */
    job->verified_http = !job->retained && !job->result && !job->is_dom &&
        !strcmp(job->observations.http_status, "200") &&
        (strcmp(job->observations.charset, "utf-8") || job->observations.navigation_admitted);
    if (attached && !job->retry_download &&
        ib_reader_worker_layout(job->result, job->is_dom, job->needs_browser, job->browser_started))
        prepare_http_layout(e, job, self, fields, body);
    else post_job_completion(e, job);
    AIBinder_decStrong(anchor);
    (*e)->PopLocalFrame(e, NULL);
}

static jstring source_text(JNIEnv *e, const unsigned char *bytes, size_t count, int utf8) {
    if (count > IB_READER_SOURCE_MAX_BYTES || count > INT32_MAX) return NULL;
    jbyteArray array = (*e)->NewByteArray(e, (jsize)count);
    if (!array) return NULL;
    (*e)->SetByteArrayRegion(e, array, 0, (jsize)count, (const jbyte *)bytes);
    if (!utf8) {
        jclass type = (*e)->FindClass(e, "java/lang/String");
        jmethodID constructor = type ? (*e)->GetMethodID(e, type, "<init>", "([BLjava/lang/String;)V") : NULL;
        jstring charset = constructor ? (*e)->NewStringUTF(e, "ISO-8859-1") : NULL;
        /* A one-octet/one-scalar carrier, never HTML charset inference. The
         * checked Idriç decoder interprets these original octets and admits
         * the derivative against the unchanged response observations. */
        return charset && !(*e)->ExceptionCheck(e) ? (*e)->NewObject(e, type, constructor, array, charset) : NULL;
    }
    jclass charset_type = (*e)->FindClass(e, "java/nio/charset/Charset");
    jmethodID for_name = charset_type ? (*e)->GetStaticMethodID(e, charset_type, "forName", "(Ljava/lang/String;)Ljava/nio/charset/Charset;") : NULL;
    jstring encoding = for_name ? (*e)->NewStringUTF(e, "UTF-8") : NULL;
    jobject charset = encoding ? (*e)->CallStaticObjectMethod(e, charset_type, for_name, encoding) : NULL;
    jmethodID new_decoder = method(e, "java/nio/charset/Charset", "newDecoder", "()Ljava/nio/charset/CharsetDecoder;");
    jobject decoder = charset && new_decoder ? (*e)->CallObjectMethod(e, charset, new_decoder) : NULL;
    jclass buffer_type = (*e)->FindClass(e, "java/nio/ByteBuffer");
    jmethodID wrap = buffer_type ? (*e)->GetStaticMethodID(e, buffer_type, "wrap", "([B)Ljava/nio/ByteBuffer;") : NULL;
    jobject buffer = wrap ? (*e)->CallStaticObjectMethod(e, buffer_type, wrap, array) : NULL;
    /* CharsetDecoder defaults to REPORT for malformed/unmappable input. Do
     * not use String's replacement decoder even when a receipt says valid. */
    jmethodID decode = method(e, "java/nio/charset/CharsetDecoder", "decode", "(Ljava/nio/ByteBuffer;)Ljava/nio/CharBuffer;");
    jobject decoded = decoder && buffer && decode ? (*e)->CallObjectMethod(e, decoder, decode, buffer) : NULL;
    jmethodID text = method(e, "java/nio/CharBuffer", "toString", "()Ljava/lang/String;");
    return decoded && text && !(*e)->ExceptionCheck(e) ? (*e)->CallObjectMethod(e, decoded, text) : NULL;
}

/* Record only exception types and generated method names. Never log Throwable
 * messages, source text, URLs or request/capability values. This diagnostic
 * consumes the pending exception before the existing recoverable error path. */
static void log_reader_exception(JNIEnv *e) {
    jthrowable failure = (*e)->ExceptionOccurred(e);
    if (!failure) return;
    (*e)->ExceptionClear(e);
    if ((*e)->PushLocalFrame(e, 24) != 0) {
        (*e)->ExceptionClear(e);
        (*e)->DeleteLocalRef(e, failure);
        return;
    }
    jclass failure_type = (*e)->GetObjectClass(e, failure);
    jclass class_type = (*e)->FindClass(e, "java/lang/Class");
    jmethodID class_name = class_type ? (*e)->GetMethodID(e, class_type, "getName", "()Ljava/lang/String;") : NULL;
    jstring name = class_name ? (*e)->CallObjectMethod(e, failure_type, class_name) : NULL;
    const char *type = name && !(*e)->ExceptionCheck(e) ? (*e)->GetStringUTFChars(e, name, NULL) : NULL;
    if (type) {
        __android_log_print(ANDROID_LOG_ERROR, "IBReader", "checked renderer exception type=%.192s", type);
        (*e)->ReleaseStringUTFChars(e, name, type);
    }
    if (!(*e)->ExceptionCheck(e)) {
        jmethodID stack = method(e, "java/lang/Throwable", "getStackTrace", "()[Ljava/lang/StackTraceElement;");
        jobjectArray frames = stack ? (*e)->CallObjectMethod(e, failure, stack) : NULL;
        jmethodID owner = method(e, "java/lang/StackTraceElement", "getClassName", "()Ljava/lang/String;");
        jmethodID member = method(e, "java/lang/StackTraceElement", "getMethodName", "()Ljava/lang/String;");
        if (frames && owner && member && !(*e)->ExceptionCheck(e)) {
            jsize count = (*e)->GetArrayLength(e, frames);
            if (count > 12) count = 12;
            for (jsize i = 0; i < count && !(*e)->ExceptionCheck(e); ++i) {
                if ((*e)->PushLocalFrame(e, 8) != 0) break;
                jobject frame = (*e)->GetObjectArrayElement(e, frames, i);
                jstring owner_name = frame ? (*e)->CallObjectMethod(e, frame, owner) : NULL;
                jstring member_name = frame && !(*e)->ExceptionCheck(e) ? (*e)->CallObjectMethod(e, frame, member) : NULL;
                const char *owner_text = owner_name && !(*e)->ExceptionCheck(e) ? (*e)->GetStringUTFChars(e, owner_name, NULL) : NULL;
                const char *member_text = member_name && !(*e)->ExceptionCheck(e) ? (*e)->GetStringUTFChars(e, member_name, NULL) : NULL;
                if (owner_text && member_text)
                    __android_log_print(ANDROID_LOG_ERROR, "IBReader", "checked renderer frame=%d %.192s.%.192s", i, owner_text, member_text);
                if (member_text) (*e)->ReleaseStringUTFChars(e, member_name, member_text);
                if (owner_text) (*e)->ReleaseStringUTFChars(e, owner_name, owner_text);
                (*e)->PopLocalFrame(e, NULL);
            }
        }
    }
    if ((*e)->ExceptionCheck(e)) (*e)->ExceptionClear(e);
    (*e)->PopLocalFrame(e, NULL);
    (*e)->DeleteLocalRef(e, failure);
}

/* A protected form and an explicit selection both retain the screen.
 * The private download record is independent of the displayed cursor. */
static int save_hidden_read(JNIEnv *e, reader_job *job) {
    if (job->outcome == IB_WORK_WAIT) return 3;
    if (job->storage_full) return 9;
    if (job->outcome == IB_WORK_MANUAL) return 5;
    if (job->outcome != IB_WORK_READY) return 7;
    jmethodID decide = (*e)->GetStaticMethodID(e, application.generated, "reader_download_phase",
        "(Ljava/lang/String;II)Ljava/lang/String;");
    jstring prior = decide ? (*e)->NewStringUTF(e, job->work.phase) : NULL;
    jstring phase = prior ? (*e)->CallStaticObjectMethod(e, application.generated, decide, prior,
        (jint)job->verified_http, (jint)(job->needs_browser || job->browser_started)) : NULL;
    char result[16];
    int known = phase && ascii(e, phase, result, sizeof(result));
    if ((*e)->ExceptionCheck(e)) { (*e)->ExceptionClear(e); return 7; }
    if (!known || strcmp(result, "available")) return 7;
    pthread_mutex_lock(&application.mutex);
    int root = current_work_locked(job) ? root_fd() : -1;
    int saved = root >= 0 && !ib_reader_save_download(root, &job->work, job->ticket.sha256_hex,
        job->observations.resolved_url, result);
    if (root >= 0) close(root);
    pthread_mutex_unlock(&application.mutex);
    return saved ? 8 : 9;
}

static int history_visible(JNIEnv *e, jobject activity) {
    if (!activity) return 0;
    jmethodID find = method(e, "android/app/Activity", "findViewById", "(I)Landroid/view/View;");
    jobject panel = find ? (*e)->CallObjectMethod(e, activity, find, 0x7f030010) : NULL;
    jmethodID shown = panel ? method(e, "android/view/View", "isShown", "()Z") : NULL;
    return shown && (*e)->CallBooleanMethod(e, panel, shown);
}

JNIEXPORT void JNICALL
Java_org_isomorphisms_ib_ReaderCompletionTask_run(JNIEnv *e, jobject self) {
    if ((*e)->PushLocalFrame(e, 64) != 0) return;
    AIBinder *anchor = task_anchor(e, self);
    if (!anchor) {
        if (!(*e)->ExceptionCheck(e)) observe_commit(e, self);
        (*e)->PopLocalFrame(e, NULL);
        return;
    }
    reader_job *job = anchor ? AIBinder_getUserData(anchor) : NULL;
    pthread_mutex_lock(&application.mutex);
    int current = current_job_locked(job);
    int background = job && application.background == job && !job->cancelled;
    jobject activity = current && application.activity ? (*e)->NewLocalRef(e, application.activity) : NULL;
    pthread_mutex_unlock(&application.mutex);
    int covered = current && (ib_longview_surface_visible(e, activity) ||
        (!job->retained && history_visible(e, activity)));
    int reopen_after_save = 0;
    if (covered || background || (current && (job->retry_download || job->saving_download))) {
        reopen_after_save = current && job->retry_download && !covered;
        current = 0;
        if (!job->retained) {
            if (!job->saving_download) {
                pthread_mutex_lock(&application.mutex);
                job->saving_download = 1;
                pthread_mutex_unlock(&application.mutex);
                if (!start_job(e, job)) {
                    AIBinder_decStrong(anchor);
                    (*e)->PopLocalFrame(e, NULL);
                    return;
                }
                if ((*e)->ExceptionCheck(e)) (*e)->ExceptionClear(e);
                job->download_status = 9;
            }
            if (!background || job->download_status != 8) work_status(e, job->download_status);
        }
    }
    const char *deferred_notice ← NULL;
    __android_log_print(ANDROID_LOG_INFO, "IBReader", "source completion current=%d activity=%d result=%d bytes=%zu",
        current, activity != NULL, job ? job->result : -1, job ? job->source.byte_count : 0U);
    if (current && activity && !job->retained)
        work_status(e, job->storage_full ? 0 : job->outcome == IB_WORK_WAIT ? 3 : job->outcome == IB_WORK_MANUAL ? 5 :
            job->outcome == IB_WORK_ERROR ? 7 : 0);
    if (current && activity && job->result == 0 && job->layout_passes) {
        jfieldID metric_field = layout_metrics(e, application.completion_task);
        jfieldID layout_field = metric_field ? prepared_layout(e, application.completion_task) : NULL;
        jobject metrics = layout_field ? (*e)->GetObjectField(e, self, metric_field) : NULL;
        jobject layout = metrics ? (*e)->GetObjectField(e, self, layout_field) : NULL;
        int matches = layout && layout_matches(e, job, activity, metrics);
        if (!matches && layout && !(*e)->ExceptionCheck(e) && job->layout_passes < 3 &&
            !start_job(e, job)) {
            AIBinder_decStrong(anchor);
            (*e)->PopLocalFrame(e, NULL);
            return;
        }
        jstring id = matches && !(*e)->ExceptionCheck(e) ? (*e)->NewStringUTF(e, job->id) : NULL;
        if (id) {
            int64_t callback_us = reader_micros();
            __android_log_print(ANDROID_LOG_INFO, "IBReader", "checked renderer callback begin navigation=%u source_generation=%u", job->navigation, job->source_generation);
            (*e)->CallStaticVoidMethod(e, application.generated, application.present_layout,
                activity, layout, id, (jint)job->navigation);
            __android_log_print(ANDROID_LOG_INFO, "IBReader", "checked renderer callback returned exception=%d", (*e)->ExceptionCheck(e));
            int64_t finished_us = reader_micros();
            __android_log_print(ANDROID_LOG_INFO, "IBReader",
                "reader timing navigation=%u retained=%d callback_us=%" PRId64 " request_to_return_us=%" PRId64,
                job->navigation, job->retained, finished_us - callback_us, finished_us - job->requested_us);
        }
        if (!id || (*e)->ExceptionCheck(e)) {
            log_reader_exception(e);
            jstring reason = (*e)->NewStringUTF(e, "The document layout changed or failed. Reopen the document to retry.");
            if (reason) (*e)->CallStaticVoidMethod(e, application.generated, application.error_callback, activity, reason);
            if ((*e)->ExceptionCheck(e)) (*e)->ExceptionClear(e);
        }
    } else if (current && activity && job->result == 0) {
        jstring evidence = job->is_dom ? dom_source_fields(e, job) :
            http_source_fields(e, &job->ticket, &job->observations, &job->source);
        jstring body = evidence ? (job->is_dom ? source_text(e, job->source.bytes, job->source.byte_count, 1) :
            http_source_body(e, &job->observations, &job->source)) : NULL;
        if (job->needs_browser == 1 && !job->browser_started && !(*e)->ExceptionCheck(e) && browser_begin(e, job, activity) == 0) {
            if (anchor) AIBinder_decStrong(anchor);
            (*e)->PopLocalFrame(e, NULL);
            return;
        }
        browser_cleanup(e, job);
        jstring id = body ? (*e)->NewStringUTF(e, job->id) : NULL;
        jstring journal = id ? (*e)->NewStringUTF(e, job->index.journal) : NULL;
        if (journal) {
            int64_t callback_us = reader_micros();
            __android_log_print(ANDROID_LOG_INFO, "IBReader", "checked renderer callback begin navigation=%u source_generation=%u", job->navigation, job->source_generation);
            (*e)->CallStaticVoidMethod(e, application.generated,
                job->is_dom ? application.dom_ready_callback : application.ready_callback,
                activity, evidence, body, id, (jint)job->navigation, journal, (jint)job->retained);
            __android_log_print(ANDROID_LOG_INFO, "IBReader", "checked renderer callback returned exception=%d", (*e)->ExceptionCheck(e));
            int64_t finished_us = reader_micros();
            __android_log_print(ANDROID_LOG_INFO, "IBReader",
                "reader timing navigation=%u retained=%d callback_us=%" PRId64 " request_to_return_us=%" PRId64,
                job->navigation, job->retained, finished_us - callback_us, finished_us - job->requested_us);
        }
        if (!journal || (*e)->ExceptionCheck(e)) {
            log_reader_exception(e);
            jstring reason = (*e)->NewStringUTF(e, "The checked renderer failed; the last committed readable state is retained.");
            if (reason) (*e)->CallStaticVoidMethod(e, application.generated, application.error_callback, activity, reason);
            if ((*e)->ExceptionCheck(e)) (*e)->ExceptionClear(e);
        }
    } else if (current && activity && !job->retained && !job->storage_full &&
               (job->outcome == IB_WORK_WAIT || (job->recovering && job->outcome == IB_WORK_MANUAL))) {
        /* Restore the previous source without losing the pending task. */
        pthread_mutex_lock(&application.mutex);
        application.restore_after_retirement = 1;
        pthread_mutex_unlock(&application.mutex);
    } else if (current && activity) {
        /* A worker failure is not a checked content refusal. Preserve the
         * committed receipt for an offline retry through recover_read. */
        if (!job->retained && !job->layout_passes && (job->outcome == IB_WORK_READY || job->storage_full)) finish_refused(job);
        const char *message = job->browser_started ?
            "Google acquisition did not produce verified public results. The previous document is retained." :
            "Acquisition or verified source readback failed. The previous document is retained.";
        if (job->google_verification_seen && !job->dom.target_count) message = google_verification_message;
        if (job->layout_passes)
            message = "The document layout failed. The committed source is retained for retry.";
        if (job->storage_full)
            message = "Insufficient free storage. Saved pages are intact. Free space and retry.";
        if (ib_reader_restore_before_notice(job->retained, job->replaced_restore, job->outcome, job->storage_full))
            deferred_notice ← message;
        else {
            jstring reason = (*e)->NewStringUTF(e, message);
            if (reason) (*e)->CallStaticVoidMethod(e, application.generated, application.error_callback, activity, reason);
        }
    }
    /* Only the restore that actually presented its title and body can
     * report the original failure. A newer selection wins without a notice. */
    if (current && activity && job->notice_after_restore && job->acknowledged && !(*e)->ExceptionCheck(e)) {
        pthread_mutex_lock(&application.mutex);
        int owned ← current_job_locked(job);
        pthread_mutex_unlock(&application.mutex);
        jstring reason ← owned ? (*e)->NewStringUTF(e, job->notice_after_restore) : NULL;
        if (reason) (*e)->CallStaticVoidMethod(e, application.generated, application.error_callback, activity, reason);
    }
    /* Refused network documents are terminal. On a cold recovery the
     * replacement still needs the earlier readable page beneath the notice. */
    int fallback = current && job && (job->recovering || job->replaced_restore) &&
        !strcmp(job->work.phase, "refused");
    retire_job(e, job, 1);
    if (reopen_after_save && !(*e)->ExceptionCheck(e))
        (void)enqueue(e, NULL, IB_READER_RESTORE, NULL, 0, NULL);
    if (deferred_notice) {
        if (enqueue_read(e, NULL, IB_READER_RESTORE, NULL, 0, NULL, NULL, NULL, deferred_notice, 0) &&
                ib_reader_activity_current(e, activity)) {
            jstring reason ← (*e)->NewStringUTF(e, deferred_notice);
            if (reason) (*e)->CallStaticVoidMethod(e, application.generated, application.error_callback, activity, reason);
        }
    } else if (fallback) (void)enqueue(e, NULL, 1, NULL, 0, NULL);
    if (anchor) AIBinder_decStrong(anchor);
    (*e)->PopLocalFrame(e, NULL);
}

JNIEXPORT jobject JNICALL
Java_org_isomorphisms_ib_ReaderBridge_metrics(JNIEnv *e, jclass type, jobject activity) {
    (void)type;
    jmethodID find = method(e, "android/app/Activity", "findViewById", "(I)Landroid/view/View;");
    jobject body = find ? (*e)->CallObjectMethod(e, activity, find, BODY_VIEW) : NULL;
    jmethodID get_paint = method(e, "android/widget/TextView", "getPaint", "()Landroid/text/TextPaint;");
    jobject current = body && get_paint ? (*e)->CallObjectMethod(e, body, get_paint) : NULL;
    jclass paint_type = (*e)->FindClass(e, "android/graphics/Paint");
    jmethodID paint_copy = paint_type ? (*e)->GetMethodID(e, paint_type, "<init>", "(Landroid/graphics/Paint;)V") : NULL;
    jobject paint = current && paint_copy ? (*e)->NewObject(e, paint_type, paint_copy, current) : NULL;
    jmethodID get_width = method(e, "android/view/View", "getWidth", "()I");
    jint width = body && get_width ? (*e)->CallIntMethod(e, body, get_width) : 0;
    jmethodID left = method(e, "android/view/View", "getPaddingLeft", "()I");
    jmethodID right = method(e, "android/view/View", "getPaddingRight", "()I");
    if (body && left && right) width -= (*e)->CallIntMethod(e, body, left) + (*e)->CallIntMethod(e, body, right);
    jclass integer_type = (*e)->FindClass(e, "java/lang/Integer");
    jmethodID integer_constructor = integer_type ? (*e)->GetMethodID(e, integer_type, "<init>", "(I)V") : NULL;
    jobject boxed = integer_constructor ? (*e)->NewObject(e, integer_type, integer_constructor,
        width > 0 && width <= INT32_MAX / 64 ? width * 64 : 0) : NULL;
    jclass metrics_type = (*e)->FindClass(e, "org/isomorphisms/ib/ReaderMetrics");
    jmethodID constructor = metrics_type ? (*e)->GetMethodID(e, metrics_type, "<init>", "()V") : NULL;
    jobject metrics = constructor && paint && boxed ? (*e)->NewObject(e, metrics_type, constructor) : NULL;
    jfieldID paint_field = metrics ? (*e)->GetFieldID(e, metrics_type, "paint", "Landroid/graphics/Paint;") : NULL;
    jfieldID width_field = paint_field ? (*e)->GetFieldID(e, metrics_type, "widthValue", "Ljava/lang/Integer;") : NULL;
    if (width_field) { (*e)->SetObjectField(e, metrics, paint_field, paint); (*e)->SetObjectField(e, metrics, width_field, boxed); }
    return width_field && !(*e)->ExceptionCheck(e) ? metrics : NULL;
}

JNIEXPORT jint JNICALL
Java_org_isomorphisms_ib_ReaderMetrics_width(JNIEnv *e, jobject self) {
    if (!self || (*e)->ExceptionCheck(e)) return 0;
    jclass type = (*e)->GetObjectClass(e, self);
    jfieldID field = type ? (*e)->GetFieldID(e, type, "widthValue", "Ljava/lang/Integer;") : NULL;
    jobject boxed = field ? (*e)->GetObjectField(e, self, field) : NULL;
    jmethodID value = method(e, "java/lang/Integer", "intValue", "()I");
    return boxed && value ? (*e)->CallIntMethod(e, boxed, value) : 0;
}
JNIEXPORT jint JNICALL
Java_org_isomorphisms_ib_ReaderMetrics_measure(JNIEnv *e, jobject self, jstring text) {
    if (!self || (*e)->ExceptionCheck(e)) return INT32_MAX;
    pthread_once(&paint_once, create_paint_key);
    paint_pass *pass = paint_key_ready ? pthread_getspecific(paint_key) : NULL;
    if (pass && !(*e)->IsSameObject(e, pass->metrics, self)) pass = NULL;
    jchar character = 128;
    if (pass && text && (*e)->GetStringLength(e, text) == 1) {
        (*e)->GetStringRegion(e, text, 0, 1, &character);
        if ((*e)->ExceptionCheck(e)) return INT32_MAX;
        if (character < 128 && pass->advance[character]) {
            ++pass->reused;
            return pass->advance[character] - 1;
        }
    }
    int64_t started = pass ? reader_micros() : 0;
    jclass type = (*e)->GetObjectClass(e, self);
    jfieldID field = type ? (*e)->GetFieldID(e, type, "paint", "Landroid/graphics/Paint;") : NULL;
    jobject paint = field ? (*e)->GetObjectField(e, self, field) : NULL;
    jmethodID measure = method(e, "android/graphics/Paint", "measureText", "(Ljava/lang/String;)F");
    float width = paint && measure && text ? (*e)->CallFloatMethod(e, paint, measure, text) : NAN;
    jint result = !(*e)->ExceptionCheck(e) && isfinite(width) && width >= 0 && width < (float)INT32_MAX / 64.0f ?
        (jint)ceilf(width * 64.0f) : INT32_MAX;
    if (pass) {
        ++pass->measured;
        pass->paint_us += reader_micros() - started;
        if (character < 128 && result != INT32_MAX) pass->advance[character] = result + 1;
    }
    return result;
}

/* The WebView is an explicitly identified first-party Google acquisition
 * adapter. It never supplies ordinary document bytes, HTTP observations or
 * native-reader history. Checked Idric owns its URL and result policies. */
static int64_t browser_clock(void) {
    struct timespec value;
    return clock_gettime(CLOCK_MONOTONIC, &value) == 0 ?
        (int64_t)value.tv_sec * 1000 + value.tv_nsec / 1000000 : -1;
}

static jobject browser_activity(JNIEnv *e, reader_job *job) {
    pthread_mutex_lock(&application.mutex);
    jobject result = current_job_locked(job) && application.activity ?
        (*e)->NewLocalRef(e, application.activity) : NULL;
    pthread_mutex_unlock(&application.mutex);
    return result;
}

static int browser_current(reader_job *job) {
    pthread_mutex_lock(&application.mutex);
    int result = current_job_locked(job) && job->browser_pending;
    pthread_mutex_unlock(&application.mutex);
    return result;
}

static void browser_progress(JNIEnv *e, reader_job *job, const char *message) {
    jobject activity = browser_activity(e, job);
    jstring text = activity ? (*e)->NewStringUTF(e, message) : NULL;
    if (text) (*e)->CallStaticVoidMethod(e, application.generated, application.progress_callback, activity, text);
}

static jobject browser_view(JNIEnv *e, jobject activity, jint id) {
    jmethodID find = method(e, "android/app/Activity", "findViewById", "(I)Landroid/view/View;");
    return activity && find ? (*e)->CallObjectMethod(e, activity, find, id) : NULL;
}

static void browser_visibility(JNIEnv *e, jobject view, jint visibility) {
    jmethodID set = method(e, "android/view/View", "setVisibility", "(I)V");
    if (view && set) (*e)->CallVoidMethod(e, view, set, visibility);
}

static void browser_cleanup(JNIEnv *e, reader_job *job) {
    if (!job || application.browser_job != job) return;
    jobject browser = application.browser;
    application.browser = NULL;
    application.browser_job = NULL;
    if ((*e)->ExceptionCheck(e)) (*e)->ExceptionClear(e);
    pthread_mutex_lock(&application.mutex);
    jobject activity = application.activity && job->epoch == application.activity_epoch ?
        (*e)->NewLocalRef(e, application.activity) : NULL;
    pthread_mutex_unlock(&application.mutex);
    jobject panel = browser_view(e, activity, GOOGLE_PANEL_VIEW);
    jmethodID remove = method(e, "android/view/ViewGroup", "removeAllViews", "()V");
    if (panel && remove) (*e)->CallVoidMethod(e, panel, remove);
    browser_visibility(e, panel, 8);
    if (!ib_longview_surface_visible(e, activity))
        browser_visibility(e, browser_view(e, activity, READER_SCROLL_VIEW), 0);
    jmethodID stop = method(e, "android/webkit/WebView", "stopLoading", "()V");
    if (browser && stop) (*e)->CallVoidMethod(e, browser, stop);
    jmethodID destroy = method(e, "android/webkit/WebView", "destroy", "()V");
    if (browser && destroy) (*e)->CallVoidMethod(e, browser, destroy);
    if ((*e)->ExceptionCheck(e)) (*e)->ExceptionClear(e);
    if (browser) (*e)->DeleteGlobalRef(e, browser);
    job_release(job); /* the UI-owned WebView reference */
}

static void browser_cancel_owner(JNIEnv *e, reader_job *job) {
    if (!job) return;
    job_retain(job);
    pthread_mutex_lock(&application.mutex);
    int owned = application.active == job || application.background == job;
    if (owned) {
        job->cancelled = 1;
        job->browser_pending = 0;
        if (application.active == job) {
            application.restore_after_retirement = 0;
            ib_arena_source_owner_want(&application.sources, 0);
        }
        if (!job->retained) ib_arena_source_owner_want(&job->acquisition_sources, 0);
        ib_reader_source_want(&job->source, 0);
        if (application.capability) ib_ingress_revoke(ib_ingress_capability_session(application.capability));
    }
    pthread_mutex_unlock(&application.mutex);
    if (owned) retire_job(e, job, 1);
    job_release(job);
}

static void browser_abort(JNIEnv *e, reader_job *job, const char *message) {
    finish_refused(job);
    jobject activity = browser_activity(e, job);
    jstring reason = activity ? (*e)->NewStringUTF(e, message) : NULL;
    if (reason) (*e)->CallStaticVoidMethod(e, application.generated, application.error_callback, activity, reason);
    if ((*e)->ExceptionCheck(e)) log_reader_exception(e);
    browser_cancel_owner(e, job);
}

static int browser_url_allowed(JNIEnv *e, reader_job *job, jstring actual) {
    jstring requested = (*e)->NewStringUTF(e, job->url);
    jint allowed = requested && actual && !(*e)->ExceptionCheck(e) ?
        (*e)->CallStaticIntMethod(e, application.generated, application.browser_allowed, requested, actual) : 0;
    if ((*e)->ExceptionCheck(e)) { (*e)->ExceptionClear(e); return 0; }
    return allowed == 1;
}

static int browser_post_poll(JNIEnv *e, reader_job *job) {
    jobject poll = task(e, job, application.google_poll);
    jmethodID post = method(e, "android/view/View", "postDelayed", "(Ljava/lang/Runnable;J)Z");
    return application.browser && poll && post &&
        (*e)->CallBooleanMethod(e, application.browser, post, poll, (jlong)1000) && !(*e)->ExceptionCheck(e);
}

static int browser_begin(JNIEnv *e, reader_job *job, jobject activity) {
    if (application.browser || !browser_activity(e, job)) return -1;
    job->browser_started = 1;
    memset(&job->dom, 0, sizeof(job->dom));
    memcpy(job->dom.parent_id, job->id, sizeof(job->id));
    memcpy(job->dom.requested_url, job->url, sizeof(job->url));
    memcpy(job->dom.parent_sha256, job->ticket.sha256_hex, sizeof(job->dom.parent_sha256));
    job->dom.source_generation = job->dom.parent_generation = job->source_generation;
    int64_t now = browser_clock();
    if (now < 0) return -1;
    job->browser_deadline = now + 120000;
    job->browser_polls = 0;
    jclass web_type = (*e)->FindClass(e, "android/webkit/WebView");
    jmethodID constructor = web_type ? (*e)->GetMethodID(e, web_type, "<init>", "(Landroid/content/Context;)V") : NULL;
    jobject web = constructor ? (*e)->NewObject(e, web_type, constructor, activity) : NULL;
    jobject client = web ? task(e, job, application.google_client) : NULL;
    jmethodID get_settings = method(e, "android/webkit/WebView", "getSettings", "()Landroid/webkit/WebSettings;");
    jobject settings = web && get_settings ? (*e)->CallObjectMethod(e, web, get_settings) : NULL;
    static const char *const settings_names[] = {
        "setJavaScriptEnabled", "setDomStorageEnabled", "setAllowFileAccess", "setAllowContentAccess",
        "setSupportMultipleWindows", "setJavaScriptCanOpenWindowsAutomatically", "setSafeBrowsingEnabled"
    };
    for (unsigned i = 0; settings && i < 7U && !(*e)->ExceptionCheck(e); ++i) {
        jmethodID set = method(e, "android/webkit/WebSettings", settings_names[i], "(Z)V");
        if (set) (*e)->CallVoidMethod(e, settings, set, (jboolean)(i == 0U || i == 1U || i == 6U));
    }
    jmethodID mixed = method(e, "android/webkit/WebSettings", "setMixedContentMode", "(I)V");
    if (settings && mixed) (*e)->CallVoidMethod(e, settings, mixed, 1); /* MIXED_CONTENT_NEVER_ALLOW */
    jmethodID provider_method = web_type ? (*e)->GetStaticMethodID(e, web_type, "getCurrentWebViewPackage", "()Landroid/content/pm/PackageInfo;") : NULL;
    jobject provider = provider_method ? (*e)->CallStaticObjectMethod(e, web_type, provider_method) : NULL;
    jclass package_type = provider ? (*e)->GetObjectClass(e, provider) : NULL;
    jfieldID package_field = package_type ? (*e)->GetFieldID(e, package_type, "packageName", "Ljava/lang/String;") : NULL;
    jfieldID version_field = package_field ? (*e)->GetFieldID(e, package_type, "versionName", "Ljava/lang/String;") : NULL;
    jstring package_text = version_field ? (*e)->GetObjectField(e, provider, package_field) : NULL;
    jstring version_text = version_field ? (*e)->GetObjectField(e, provider, version_field) : NULL;
    int identified = ascii(e, package_text, job->dom.provider_package, sizeof(job->dom.provider_package)) &&
        ascii(e, version_text, job->dom.provider_version, sizeof(job->dom.provider_version));
    jmethodID set_client = method(e, "android/webkit/WebView", "setWebViewClient", "(Landroid/webkit/WebViewClient;)V");
    if (web && client && set_client) (*e)->CallVoidMethod(e, web, set_client, client);
    jobject panel = browser_view(e, activity, GOOGLE_PANEL_VIEW);
    jmethodID add = method(e, "android/view/ViewGroup", "addView", "(Landroid/view/View;II)V");
    if (web && panel && add) (*e)->CallVoidMethod(e, panel, add, web, -1, -1);
    int ok = identified && web && client && settings && panel && add && set_client && !(*e)->ExceptionCheck(e);
    if (!ok) {
        if ((*e)->ExceptionCheck(e)) log_reader_exception(e);
        return -1;
    }
    application.browser = (*e)->NewGlobalRef(e, web);
    if (!application.browser || (*e)->ExceptionCheck(e)) return -1;
    job_retain(job);
    application.browser_job = job;
    pthread_mutex_lock(&application.mutex);
    job->browser_pending = 1;
    pthread_mutex_unlock(&application.mutex);
    browser_visibility(e, browser_view(e, activity, READER_SCROLL_VIEW), 8);
    browser_visibility(e, panel, 0);
    browser_progress(e, job, "Google needs browser rendering. Loading results…");
    jstring url = (*e)->NewStringUTF(e, job->url);
    jmethodID load = method(e, "android/webkit/WebView", "loadUrl", "(Ljava/lang/String;)V");
    if (url && load) (*e)->CallVoidMethod(e, web, load, url);
    ok = url && load && !(*e)->ExceptionCheck(e) && browser_post_poll(e, job);
    if (!ok) { if ((*e)->ExceptionCheck(e)) log_reader_exception(e); browser_cleanup(e, job); }
    return ok ? 0 : -1;
}

JNIEXPORT void JNICALL
Java_org_isomorphisms_ib_GoogleAcquisitionClient_onPageStarted(JNIEnv *e, jobject self,
    jobject web, jstring url, jobject icon) {
    (void)icon;
    if ((*e)->PushLocalFrame(e, 16) != 0) return;
    AIBinder *anchor = task_anchor(e, self);
    reader_job *job = anchor ? AIBinder_getUserData(anchor) : NULL;
    if (job && application.browser_job == job && application.browser &&
        (*e)->IsSameObject(e, application.browser, web) && browser_current(job) &&
        !browser_url_allowed(e, job, url))
        browser_abort(e, job, "Google requested a consent, challenge or unsupported navigation. The previous document is retained.");
    if (anchor) AIBinder_decStrong(anchor);
    (*e)->PopLocalFrame(e, NULL);
}

JNIEXPORT jboolean JNICALL
Java_org_isomorphisms_ib_GoogleAcquisitionClient_shouldOverrideUrlLoading(JNIEnv *e, jobject self,
    jobject web, jobject request) {
    if ((*e)->PushLocalFrame(e, 16) != 0) return JNI_TRUE;
    AIBinder *anchor = task_anchor(e, self);
    reader_job *job = anchor ? AIBinder_getUserData(anchor) : NULL;
    jmethodID main_frame = method(e, "android/webkit/WebResourceRequest", "isForMainFrame", "()Z");
    int main = request && main_frame && (*e)->CallBooleanMethod(e, request, main_frame);
    int allowed = 0;
    if (job && application.browser_job == job && application.browser &&
        (*e)->IsSameObject(e, application.browser, web) && browser_current(job)) {
        if (!main) allowed = 1;
        else {
            jmethodID get_url = method(e, "android/webkit/WebResourceRequest", "getUrl", "()Landroid/net/Uri;");
            jobject uri = get_url ? (*e)->CallObjectMethod(e, request, get_url) : NULL;
            jmethodID to_string = method(e, "android/net/Uri", "toString", "()Ljava/lang/String;");
            jstring url = uri && to_string ? (*e)->CallObjectMethod(e, uri, to_string) : NULL;
            allowed = url && browser_url_allowed(e, job, url);
            if (!allowed) browser_abort(e, job, "Google requested a consent, challenge or unsupported navigation. The previous document is retained.");
        }
    }
    if ((*e)->ExceptionCheck(e)) { (*e)->ExceptionClear(e); allowed = 0; }
    if (anchor) AIBinder_decStrong(anchor);
    (*e)->PopLocalFrame(e, NULL);
    return allowed ? JNI_FALSE : JNI_TRUE;
}

JNIEXPORT void JNICALL
Java_org_isomorphisms_ib_GoogleAcquisitionClient_onReceivedError(JNIEnv *e, jobject self,
    jobject web, jobject request, jobject error) {
    (void)web;
    if ((*e)->PushLocalFrame(e, 16) != 0) return;
    AIBinder *anchor = task_anchor(e, self);
    reader_job *job = anchor ? AIBinder_getUserData(anchor) : NULL;
    jmethodID main_frame = method(e, "android/webkit/WebResourceRequest", "isForMainFrame", "()Z");
    if (job && browser_current(job) && request && main_frame && (*e)->CallBooleanMethod(e, request, main_frame)) {
        jmethodID get_code = method(e, "android/webkit/WebResourceError", "getErrorCode", "()I");
        jint code = error && get_code ? (*e)->CallIntMethod(e, error, get_code) : 0;
        if (!(*e)->ExceptionCheck(e))
            __android_log_print(ANDROID_LOG_WARN, "IBReader", "Google main-frame network error code=%d", code);
        browser_abort(e, job, "Google browser acquisition failed. The previous document is retained.");
    }
    if ((*e)->ExceptionCheck(e)) (*e)->ExceptionClear(e);
    if (anchor) AIBinder_decStrong(anchor);
    (*e)->PopLocalFrame(e, NULL);
}

JNIEXPORT jboolean JNICALL
Java_org_isomorphisms_ib_GoogleAcquisitionClient_onRenderProcessGone(JNIEnv *e, jobject self,
    jobject web, jobject detail) {
    (void)web; (void)detail;
    if ((*e)->PushLocalFrame(e, 16) != 0) return JNI_TRUE;
    AIBinder *anchor = task_anchor(e, self);
    reader_job *job = anchor ? AIBinder_getUserData(anchor) : NULL;
    if (job && browser_current(job)) browser_abort(e, job, "Google browser process ended. The previous document is retained.");
    if (anchor) AIBinder_decStrong(anchor);
    (*e)->PopLocalFrame(e, NULL);
    return JNI_TRUE;
}

JNIEXPORT void JNICALL
Java_org_isomorphisms_ib_GooglePollTask_run(JNIEnv *e, jobject self) {
    if ((*e)->PushLocalFrame(e, 24) != 0) return;
    AIBinder *anchor = task_anchor(e, self);
    reader_job *job = anchor ? AIBinder_getUserData(anchor) : NULL;
    if (job && browser_current(job) && application.browser_job == job && application.browser) {
        int64_t now = browser_clock();
        pthread_mutex_lock(&application.mutex);
        int checking = job->browser_checking, committing = job->browser_committing;
        pthread_mutex_unlock(&application.mutex);
        if (now < 0 || now >= job->browser_deadline || (!checking && job->browser_polls >= 30U)) {
            /* A worker may have acquired its readable target between this
             * scheduled poll and the timeout check. Only one may finish acquisition. */
            pthread_mutex_lock(&application.mutex);
            int expired = current_job_locked(job) && job->browser_pending;
            int verification_seen = job->google_verification_seen;
            if (expired) job->browser_pending = 0;
            pthread_mutex_unlock(&application.mutex);
            if (expired) browser_abort(e, job, verification_seen ? google_verification_message :
                "Google did not produce verified results within the acquisition deadline. The previous document is retained.");
        } else if (!committing) {
            if (!checking) {
                jobject callback = task(e, job, application.google_dom);
                jstring script = callback ? (*e)->NewStringUTF(e,
                    "(()=>{const root=document.documentElement;if(!root)return [location.href,''];const copy=root.cloneNode(true);copy.querySelectorAll('script,style,template,svg,canvas').forEach(node=>node.remove());return [location.href,copy.outerHTML]})()") : NULL;
                jmethodID evaluate = method(e, "android/webkit/WebView", "evaluateJavascript", "(Ljava/lang/String;Landroid/webkit/ValueCallback;)V");
                if (script && evaluate) {
                    ++job->browser_polls;
                    (*e)->CallVoidMethod(e, application.browser, evaluate, script, callback);
                }
                if (!script || !evaluate || (*e)->ExceptionCheck(e)) {
                    if ((*e)->ExceptionCheck(e)) log_reader_exception(e);
                    browser_abort(e, job, "Google DOM acquisition failed. The previous document is retained.");
                }
            }
            if (browser_current(job) && !browser_post_poll(e, job))
                browser_abort(e, job, "Google acquisition scheduling failed. The previous document is retained.");
        } else {
            browser_progress(e, job, "Verifying Google result links through ICU…");
            /* Keep the deadline and cancellation active while network work is off-thread. */
            if (!browser_post_poll(e, job)) browser_abort(e, job, "Google acquisition scheduling failed. The previous document is retained.");
        }
    }
    if ((*e)->ExceptionCheck(e)) (*e)->ExceptionClear(e);
    if (anchor) AIBinder_decStrong(anchor);
    (*e)->PopLocalFrame(e, NULL);
}

static unsigned char *browser_utf8(JNIEnv *e, jstring text, size_t *byte_count) {
    if (!text || (*e)->ExceptionCheck(e)) return NULL;
    jsize length = (*e)->GetStringLength(e, text);
    if (length < 1 || (uint64_t)length > IB_DOM_MAX_BYTES) return NULL;
    const jchar *units = (*e)->GetStringChars(e, text, NULL);
    if (!units) return NULL;
    int valid = 1;
    for (jsize i = 0; i < length; ++i) {
        if (!units[i]) { valid = 0; break; }
        if (units[i] >= 0xd800U && units[i] <= 0xdbffU) {
            if (i + 1 >= length || units[i + 1] < 0xdc00U || units[i + 1] > 0xdfffU) { valid = 0; break; }
            ++i;
        } else if (units[i] >= 0xdc00U && units[i] <= 0xdfffU) { valid = 0; break; }
    }
    (*e)->ReleaseStringChars(e, text, units);
    if (!valid) return NULL;
    jmethodID encode = method(e, "java/lang/String", "getBytes", "(Ljava/lang/String;)[B");
    jstring charset = encode ? (*e)->NewStringUTF(e, "UTF-8") : NULL;
    jbyteArray bytes = charset ? (*e)->CallObjectMethod(e, text, encode, charset) : NULL;
    if (!bytes || (*e)->ExceptionCheck(e)) return NULL;
    jsize count = (*e)->GetArrayLength(e, bytes);
    if (count < 1 || (uint64_t)count > IB_DOM_MAX_BYTES) return NULL;
    unsigned char *copy = malloc((size_t)count);
    if (!copy) return NULL;
    (*e)->GetByteArrayRegion(e, bytes, 0, count, (jbyte *)copy);
    if ((*e)->ExceptionCheck(e)) { free(copy); return NULL; }
    *byte_count = (size_t)count;
    return copy;
}

JNIEXPORT void JNICALL
Java_org_isomorphisms_ib_GoogleDomCallback_onReceiveValue(JNIEnv *e, jobject self, jobject value) {
    if ((*e)->PushLocalFrame(e, 32) != 0) return;
    AIBinder *anchor = task_anchor(e, self);
    reader_job *job = anchor ? AIBinder_getUserData(anchor) : NULL;
    int accept = job && browser_current(job) && application.browser_job == job;
    pthread_mutex_lock(&application.mutex);
    if (accept) accept = !job->browser_checking && !job->browser_committing;
    pthread_mutex_unlock(&application.mutex);
    if (accept) {
        jclass string_type = (*e)->FindClass(e, "java/lang/String");
        jclass array_type = string_type && value && (*e)->IsInstanceOf(e, value, string_type) ?
            (*e)->FindClass(e, "org/json/JSONArray") : NULL;
        jmethodID constructor = array_type ? (*e)->GetMethodID(e, array_type, "<init>", "(Ljava/lang/String;)V") : NULL;
        jobject array = constructor ? (*e)->NewObject(e, array_type, constructor, value) : NULL;
        jmethodID count = method(e, "org/json/JSONArray", "length", "()I");
        jmethodID get = method(e, "org/json/JSONArray", "get", "(I)Ljava/lang/Object;");
        jobject url = array && count && get && (*e)->CallIntMethod(e, array, count) == 2 ?
            (*e)->CallObjectMethod(e, array, get, 0) : NULL;
        jobject dom = url && !(*e)->ExceptionCheck(e) ? (*e)->CallObjectMethod(e, array, get, 1) : NULL;
        char actual[2049];
        int valid = url && dom && (*e)->IsInstanceOf(e, url, string_type) &&
            (*e)->IsInstanceOf(e, dom, string_type) && ascii(e, url, actual, sizeof(actual)) &&
            browser_url_allowed(e, job, url);
        size_t bytes = 0;
        unsigned char *copy = valid ? browser_utf8(e, dom, &bytes) : NULL;
        if (copy && !(*e)->ExceptionCheck(e)) {
            pthread_mutex_lock(&application.mutex);
            int owned = current_job_locked(job) && job->browser_pending && !job->browser_checking && !job->browser_committing;
            if (owned) {
                job->pending_dom = copy;
                job->pending_dom_bytes = bytes;
                memcpy(job->pending_dom_url, actual, strlen(actual) + 1U);
                job->browser_checking = 1;
            }
            pthread_mutex_unlock(&application.mutex);
            if (!owned) free(copy);
            else if (start_job(e, job) != 0) browser_abort(e, job, "Google result verification could not start. The previous document is retained.");
        }
        /* A transient empty/oversized serialization is not a completed source.
         * Polling remains bounded; no result or source identity is fabricated. */
    }
    if ((*e)->ExceptionCheck(e)) (*e)->ExceptionClear(e);
    if (anchor) AIBinder_decStrong(anchor);
    (*e)->PopLocalFrame(e, NULL);
}

/* Checked Google extraction supplies at most eight ordered network attempts. */
#define GOOGLE_CANDIDATE_LIMIT 8U

static unsigned candidate_rows(JNIEnv *e, jstring wire, ib_dom_target_reference *references) {
    if (!wire || (*e)->ExceptionCheck(e)) return 0;
    jsize length = (*e)->GetStringLength(e, wire);
    if (length < 11 || (size_t)length > 10U + GOOGLE_CANDIDATE_LIMIT * (4096U + 13U)) return 0;
    const jchar *units = (*e)->GetStringChars(e, wire, NULL);
    if (!units) return 0;
    char *text = malloc((size_t)length + 1U);
    int valid = text != NULL;
    for (jsize i = 0; valid && i < length; ++i) {
        if ((units[i] < 32U || units[i] > 126U) && units[i] != '\t' && units[i] != '\n') valid = 0;
        else text[i] = (char)units[i];
    }
    (*e)->ReleaseStringChars(e, wire, units);
    if (!valid) { free(text); return 0; }
    text[length] = 0;
    char *row = text + 10;
    valid = !strncmp(text, "IBGOOGLE1\n", 10U);
    unsigned count = 0;
    while (valid && *row) {
        char *first = strchr(row, '\t'), *end = strchr(row, '\n');
        char *second = first ? strchr(first + 1, '\t') : NULL;
        if (count >= GOOGLE_CANDIDATE_LIMIT || !first || !second || !end || first >= second || second >= end ||
            memchr(second + 1, '\t', (size_t)(end - second - 1))) { valid = 0; break; }
        *first = 0; *second = 0; *end = 0;
        uint64_t occurrence = 0;
        if (!*row || (row[0] == '0' && row[1])) { valid = 0; break; }
        for (char *p = row; *p; ++p) {
            if (*p < '0' || *p > '9' || occurrence > (UINT32_MAX - (unsigned)(*p - '0')) / 10U) { valid = 0; break; }
            occurrence = occurrence * 10U + (unsigned)(*p - '0');
        }
        ib_dom_target_reference *target = &references[count];
        size_t href = strlen(first + 1), requested = strlen(second + 1);
        if (!valid || !href || href >= sizeof(target->original_href) || !requested || requested >= sizeof(target->requested_url)) { valid = 0; break; }
        for (unsigned i = 0; i < count; ++i) if (references[i].occurrence == occurrence) valid = 0;
        if (!valid) break;
        target->occurrence = (uint32_t)occurrence;
        memcpy(target->original_href, first + 1, href + 1U);
        memcpy(target->requested_url, second + 1, requested + 1U);
        ++count;
        row = end + 1;
    }
    free(text);
    return valid ? count : 0;
}

typedef struct {
    JNIEnv *env;
    reader_job *job;
    const ib_dom_target_reference *candidates;
} google_discovery;

static int probe_google_target(void *context, unsigned index) {
    google_discovery *discovery = context;
    JNIEnv *e = discovery->env;
    reader_job *job = discovery->job;
    int64_t now = browser_clock();
    if (now < 0 || now >= job->browser_deadline || !browser_current(job)) return -1;
    ib_dom_target_reference *target = &job->dom.targets[0];
    *target = discovery->candidates[index];
    if (random_identity(target->request_id) != 0) return -1;
    int room = ib_arena_room(job->stage->directory, IB_GOOGLE_DISCOVERY_MAX_BYTES);
    if (room == IB_ARENA_NO_SPACE) job->storage_full = 1;
    if (room != 0) return -1;
    int acquired = acquire_network_source(e, job, target->request_id, target->requested_url);
    if (job->storage_full) return -1;
    int readable = acquired && load_target_source(e, job, 0, 1);
    if (!readable) ib_reader_source_clear(&job->targets[0].source);
    if ((*e)->ExceptionCheck(e)) { (*e)->ExceptionClear(e); return -1; }
    return readable;
}

static void browser_snapshot_worker(JNIEnv *e, reader_job *job) {
    pthread_mutex_lock(&application.mutex);
    unsigned char *bytes = job->pending_dom;
    size_t count = job->pending_dom_bytes;
    char actual[2049];
    memcpy(actual, job->pending_dom_url, sizeof(actual));
    job->pending_dom = NULL; job->pending_dom_bytes = 0;
    int current = current_job_locked(job) && job->browser_pending;
    pthread_mutex_unlock(&application.mutex);
    jstring requested = current && bytes ? (*e)->NewStringUTF(e, job->url) : NULL;
    jstring resolved = requested ? (*e)->NewStringUTF(e, actual) : NULL;
    jstring dom = resolved ? source_text(e, bytes, count, 1) : NULL;
    jint ready = dom && !(*e)->ExceptionCheck(e) ? (*e)->CallStaticIntMethod(e,
        application.generated, application.snapshot_ready, requested, resolved, dom) : -1;
    int64_t now = browser_clock();
    if (ready == 0 && !(*e)->ExceptionCheck(e) && now >= 0 && now < job->browser_deadline && browser_current(job)) {
        free(bytes);
        pthread_mutex_lock(&application.mutex);
        job->browser_checking = 0;
        pthread_mutex_unlock(&application.mutex);
        return;
    }
    int ok = ready > 0 && !(*e)->ExceptionCheck(e) && now >= 0 && now < job->browser_deadline && browser_current(job);
    if (ok) {
        pthread_mutex_lock(&application.mutex);
        job->browser_committing = 1;
        pthread_mutex_unlock(&application.mutex);
        memcpy(job->dom.resolved_url, actual, sizeof(actual));
        dom_identity(&job->work, job->dom.request_id);
        job->stage = calloc(1, sizeof(*job->stage));
        int status = job->stage ?
            ib_search_stage_begin(job->stage, application.root, job->navigation, count) : -1;
        if (!status) status = ib_browser_dom_stage(&application.sources, &job->stage->reads,
            job->navigation, &job->dom, bytes, count);
        if (status == IB_ARENA_NO_SPACE) job->storage_full = 1;
        ok = status == 0;
    }
    free(bytes);
    ib_dom_target_reference *references = NULL;
    unsigned candidates = 0;
    if (ok) {
        ib_reader_source_clear(&job->source);
        ib_reader_source_want(&job->source, job->navigation);
        memcpy(job->id, job->dom.request_id, sizeof(job->id));
        job->is_dom = 1;
        int fd = -1;
        ok = ib_arena_source_owner_open_representation_range(&job->stage->reads, job->id,
            job->navigation, job->dom.arena_offset, job->dom.byte_count, job->dom.sha256, &job->ticket, &fd) == 0;
        if (ok) ok = ib_reader_source_accept_fd(&job->source, &job->ticket, fd) == IB_READER_PFD_ACCEPTED;
        if (fd >= 0) close(fd);
        jstring fields = ok ? dom_source_fields(e, job) : NULL;
        jstring reopened = fields ? source_text(e, job->source.bytes, job->source.byte_count, 1) : NULL;
        jstring wire = reopened && !(*e)->ExceptionCheck(e) ? (*e)->CallStaticObjectMethod(e,
            application.generated, application.candidate_wire, fields, reopened) : NULL;
        if (wire && !(*e)->ExceptionCheck(e)) references = calloc(GOOGLE_CANDIDATE_LIMIT, sizeof(*references));
        if (references) candidates = candidate_rows(e, wire, references);
        ok = candidates > 0;
    }
    if (ok) {
        google_discovery discovery = { e, job, references };
        job->dom.target_count = (unsigned)ib_google_first_readable(candidates, &discovery, probe_google_target);
        pthread_mutex_lock(&application.mutex);
        now = browser_clock();
        ok = job->dom.target_count > 0 && current_job_locked(job) && job->browser_pending &&
            now >= 0 && now < job->browser_deadline;
        if (ok) job->browser_pending = 0;
        /* Only the selected, independently checked destination and its
         * rendered source cross into the retained Arena. */
        if (ok) {
            int status = ib_search_promote(job->stage, &application.arena, &application.sources,
                job->navigation, &job->dom, &job->source);
            if (status == IB_ARENA_NO_SPACE) job->storage_full = 1;
            ok = status == 0;
        }
        pthread_mutex_unlock(&application.mutex);
    }
    if (job->stage) {
        if (job->stage->directory >= 0 && ib_search_stage_end(job->stage))
            __android_log_print(ANDROID_LOG_WARN, "IBReader", "Discovery cleanup deferred");
        free(job->stage);
        job->stage = NULL;
    }
    free(references);
    if ((*e)->ExceptionCheck(e)) { log_reader_exception(e); ok = 0; }
    pthread_mutex_lock(&application.mutex);
    job->browser_pending = 0;
    job->browser_checking = 0;
    job->result = ok && current_job_locked(job) ? 0 : -1;
    pthread_mutex_unlock(&application.mutex);
    __android_log_print(ANDROID_LOG_INFO, "IBReader", "browser-derived source complete=%d verified_targets=%u navigation=%u source_generation=%u",
        job->result == 0, job->dom.target_count, job->navigation, job->source_generation);
    post_job_completion(e, job);
}

JNIEXPORT jint JNICALL
Java_org_isomorphisms_ib_ReaderBridge_cancel(JNIEnv *e, jclass type, jobject activity) {
    (void)type;
    pthread_mutex_lock(&application.mutex);
    reader_job *job = application.background ? application.background : application.active;
    int attached = application.activity && (*e)->IsSameObject(e, activity, application.activity);
    int owned = attached && job && !job->retained;
    int cancelled = 0;
    if (attached) {
        ib_reader_checkpoint saved;
        int root = root_fd();
        int read = ib_reader_checkpoint_read(root, &saved);
        if (read < 0) cancelled = -1;
        else if (!read && ib_reader_pending(&saved))
            cancelled = ib_reader_set_phase(root, &saved, "cancelled") ? -1 : 1;
        if (root >= 0) close(root);
    }
    if (owned) {
        job->cancelled = 1;
        if (application.capability) ib_ingress_revoke(ib_ingress_capability_session(application.capability));
    }
    if (owned) job_retain(job);
    pthread_mutex_unlock(&application.mutex);
    if (!owned) return cancelled;
    browser_cancel_owner(e, job);
    job_release(job);
    return cancelled;
}

static reader_job *target_job(JNIEnv *e, jstring id, jint navigation, jint index) {
    char raw[IB_READER_REQUEST_ID_CAP + 1U];
    if (navigation < 1 || !ascii(e, id, raw, sizeof(raw))) return NULL;
    pthread_mutex_lock(&application.mutex);
    reader_job *job = application.active;
    int valid = current_job_locked(job) && job->is_dom && job->result == 0 && !job->browser_pending &&
        !job->browser_checking && job->navigation == (uint32_t)navigation && !strcmp(job->id, raw) &&
        index >= -1 && (index < 0 || (unsigned)index < job->dom.target_count);
    if (valid) job_retain(job);
    pthread_mutex_unlock(&application.mutex);
    return valid ? job : NULL;
}

JNIEXPORT jint JNICALL
Java_org_isomorphisms_ib_ReaderBridge_googleTargetCount(JNIEnv *e, jclass type, jstring id, jint navigation) {
    (void)type;
    reader_job *job = target_job(e, id, navigation, -1);
    jint result = job ? (jint)job->dom.target_count : -1;
    if (job) job_release(job);
    return result;
}

JNIEXPORT jstring JNICALL
Java_org_isomorphisms_ib_ReaderBridge_googleTargetReference(JNIEnv *e, jclass type,
    jstring id, jint navigation, jint index) {
    (void)type;
    reader_job *job = target_job(e, id, navigation, index);
    char reference[2080];
    int count = job ? snprintf(reference, sizeof(reference), "%u\t%s", job->dom.targets[index].occurrence,
        job->dom.targets[index].original_href) : -1;
    jstring result = count > 0 && (size_t)count < sizeof(reference) ? (*e)->NewStringUTF(e, reference) : (*e)->NewStringUTF(e, "");
    if (job) job_release(job);
    return result;
}

JNIEXPORT jstring JNICALL
Java_org_isomorphisms_ib_ReaderBridge_googleTargetEvidence(JNIEnv *e, jclass type,
    jstring id, jint navigation, jint index) {
    (void)type;
    reader_job *job = target_job(e, id, navigation, index);
    jstring result = job ? http_source_fields(e, &job->targets[index].ticket,
        &job->targets[index].observations, &job->targets[index].source) : (*e)->NewStringUTF(e, "");
    if (job) job_release(job);
    return result;
}

JNIEXPORT jstring JNICALL
Java_org_isomorphisms_ib_ReaderBridge_googleTargetBody(JNIEnv *e, jclass type,
    jstring id, jint navigation, jint index) {
    (void)type;
    reader_job *job = target_job(e, id, navigation, index);
    jstring result = job ? http_source_body(e, &job->targets[index].observations, &job->targets[index].source) :
        (*e)->NewStringUTF(e, "");
    if (job) job_release(job);
    return result;
}

/* Offline History has its own short-lived worker for visits and downloads.
 * The task stored on the Older button binds a page to
 * its Activity, query and immutable cursor, independently of reader jobs. */
#define VISIT_FIND_VIEW 0x7f03001a
#define VISIT_OLDER_VIEW 0x7f03001b
typedef struct {
    jfieldID owner, query, revision, cursor, rows;
    jmethodID enabled, tag, bind, view;
} visit_access;

static int visit_methods(JNIEnv *e, jclass type, visit_access *access) {
    if (!type || (*e)->ExceptionCheck(e)) return 0;
    return (access->owner ← (*e)->GetFieldID(e, type, "owner", "Landroid/app/Activity;")) &&
        (access->query ← (*e)->GetFieldID(e, type, "query", "Ljava/lang/String;")) &&
        (access->revision ← (*e)->GetFieldID(e, type, "revision", "Ljava/lang/String;")) &&
        (access->cursor ← (*e)->GetFieldID(e, type, "cursor", "Ljava/lang/String;")) &&
        (access->rows ← (*e)->GetFieldID(e, type, "rows", "Ljava/lang/String;")) &&
        (access->enabled ← method(e, "android/view/View", "setEnabled", "(Z)V")) &&
        (access->tag ← method(e, "android/view/View", "getTag", "()Ljava/lang/Object;")) &&
        (access->bind ← method(e, "android/view/View", "setTag", "(Ljava/lang/Object;)V")) &&
        (access->view ← method(e, "android/app/Activity", "findViewById", "(I)Landroid/view/View;"));
}

JNIEXPORT jint JNICALL
Java_org_isomorphisms_ib_ReaderBridge_findVisits(JNIEnv *e, jclass ignored, jobject activity,
                                                 jstring query, jstring revision, jint older) {
    (void)ignored;
    if (!ib_reader_activity_current(e, activity) || !query || !revision ||
        (*e)->GetStringLength(e, query) > 128) return -1;
    jclass type ← (*e)->FindClass(e, "org/isomorphisms/ib/ReaderVisitTask");
    visit_access access;
    if (!visit_methods(e, type, &access)) return -1;
    jobject more ← (*e)->CallObjectMethod(e, activity, access.view, VISIT_OLDER_VIEW);
    jobject find ← (*e)->CallObjectMethod(e, activity, access.view, VISIT_FIND_VIEW);
    if (!more || !find || (*e)->ExceptionCheck(e)) return -1;
    jstring cursor ← (*e)->NewStringUTF(e, older == 2 ? "D0" : "0");
    if (older == 1) {
        jobject previous ← (*e)->CallObjectMethod(e, more, access.tag);
        if (!previous || !(*e)->IsInstanceOf(e, previous, type)) return -1;
        jmethodID equal ← method(e, "java/lang/String", "equals", "(Ljava/lang/Object;)Z");
        if (!equal || !(*e)->CallBooleanMethod(e, query, equal, (*e)->GetObjectField(e, previous, access.query)) ||
            !(*e)->CallBooleanMethod(e, revision, equal, (*e)->GetObjectField(e, previous, access.revision))) return -1;
        cursor ← (*e)->GetObjectField(e, previous, access.cursor);
    }
    jmethodID init ← (*e)->GetMethodID(e, type, "<init>", "()V");
    jobject job ← init ? (*e)->NewObject(e, type, init) : NULL;
    if (!job || !cursor || (*e)->ExceptionCheck(e)) return -1;
    (*e)->SetObjectField(e, job, access.owner, activity);
    (*e)->SetObjectField(e, job, access.query, query);
    (*e)->SetObjectField(e, job, access.revision, revision);
    (*e)->SetObjectField(e, job, access.cursor, cursor);
    jclass thread ← (*e)->FindClass(e, "java/lang/Thread");
    jmethodID constructor ← thread ? (*e)->GetMethodID(e, thread, "<init>", "(Ljava/lang/Runnable;)V") : NULL;
    jobject worker ← constructor ? (*e)->NewObject(e, thread, constructor, job) : NULL;
    jmethodID start ← worker ? (*e)->GetMethodID(e, thread, "start", "()V") : NULL;
    if (!start || (*e)->ExceptionCheck(e)) return -1;
    (*e)->CallVoidMethod(e, worker, start);
    if ((*e)->ExceptionCheck(e)) { (*e)->ExceptionClear(e); return -1; }
    /* The main looper cannot consume the completion before this returns. */
    (*e)->CallVoidMethod(e, more, access.bind, job);
    (*e)->CallVoidMethod(e, more, access.enabled, JNI_FALSE);
    (*e)->CallVoidMethod(e, find, access.enabled, JNI_FALSE);
    return 0;
}

static void scan_visits(JNIEnv *e, jobject job, const visit_access *access) {
    /* The scan runs on its own worker. Include the just-opened destination
     * even if the user tapped History before its queued write completed. */
    ib_reader_wait_for_cursors();
    jstring text ← (*e)->GetObjectField(e, job, access->query);
    jstring cursor ← (*e)->GetObjectField(e, job, access->cursor);
    char number[16], query[513] ← {0};
    int ok ← text && ascii(e, cursor, number, sizeof(number));
    if (ok && (*e)->GetStringLength(e, text)) {
        size_t size ← 0;
        unsigned char *bytes ← browser_utf8(e, text, &size);
        ok ← bytes && size < sizeof(query);
        if (ok) memcpy(query, bytes, size);
        free(bytes);
    }
    int root ← ok ? root_fd() : -1;
    ib_visit_page page;
    int downloads ← ok && number[0] == 'D';
    uint32_t offset ← ok ? (uint32_t)strtoul(number + downloads, NULL, 10) : 0;
    ok ← root >= 0 && !(downloads ? ib_download_find(root, query, offset, &page) :
                                    ib_visit_find(root, query, offset, &page));
    if (root >= 0) close(root);
    jstring rows ← ok ? source_text(e, (const unsigned char *)page.rows, strlen(page.rows), 1) : NULL;
    if (!rows || (*e)->ExceptionCheck(e)) {
        if ((*e)->ExceptionCheck(e)) (*e)->ExceptionClear(e);
        rows ← (*e)->NewStringUTF(e, "!");
        page.next ← 0;
    }
    snprintf(number, sizeof(number), "%s%u", downloads ? "D" : "", page.next);
    (*e)->SetObjectField(e, job, access->cursor, (*e)->NewStringUTF(e, number));
    (*e)->SetObjectField(e, job, access->rows, rows);
    if (rows) (void)post_main(e, job);
}

JNIEXPORT void JNICALL
Java_org_isomorphisms_ib_ReaderVisitTask_run(JNIEnv *e, jobject job) {
    visit_access access;
    if (!visit_methods(e, (*e)->GetObjectClass(e, job), &access)) return;
    jstring rows ← (*e)->GetObjectField(e, job, access.rows);
    if (!rows) { scan_visits(e, job, &access); return; }
    jobject activity ← (*e)->GetObjectField(e, job, access.owner);
    if (!ib_reader_activity_current(e, activity)) return;
    jobject more ← (*e)->CallObjectMethod(e, activity, access.view, VISIT_OLDER_VIEW);
    jobject find ← (*e)->CallObjectMethod(e, activity, access.view, VISIT_FIND_VIEW);
    if (!more || !find || !(*e)->IsSameObject(e, job, (*e)->CallObjectMethod(e, more, access.tag))) return;
    jstring revision ← (*e)->GetObjectField(e, job, access.revision);
    char cursor[16];
    int valid ← ascii(e, (*e)->GetObjectField(e, job, access.cursor), cursor, sizeof(cursor));
    int downloads ← valid && cursor[0] == 'D';
    int next ← valid && strcmp(cursor + downloads, "0");
    (*e)->CallVoidMethod(e, more, access.enabled, next ? JNI_TRUE : JNI_FALSE);
    (*e)->CallVoidMethod(e, find, access.enabled, JNI_TRUE);
    jmethodID show ← (*e)->GetStaticMethodID(e, application.generated,
        downloads ? "reader_download_results" : "reader_visit_results",
        "(Landroid/app/Activity;Ljava/lang/String;Ljava/lang/String;)V");
    if (show) (*e)->CallStaticVoidMethod(e, application.generated, show, activity, revision, rows);
}
