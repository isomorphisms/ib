/* Process-local references to two immutable, checked HTTP projections.
 * The caller has reopened the source and recomputed its evidence. Never
 * keep a view, an Activity, a job or an acquisition handle here. */
#ifndef IB_READER_LAYOUT_CACHE_H
#define IB_READER_LAYOUT_CACHE_H

#include <jni.h>
#include <pthread.h>
#include <stdint.h>
#include <string.h>

typedef struct {
    char id[65];
    uint32_t generation;
    int mode;
    jstring evidence;
    jobject metrics, plan;
} cached_layout;

static struct {
    pthread_mutex_t mutex;
    uint64_t epoch;
    cached_layout entries[2];
} recent_layouts = { .mutex = PTHREAD_MUTEX_INITIALIZER };

static uint64_t layout_cache_epoch(void) {
    pthread_mutex_lock(&recent_layouts.mutex);
    uint64_t epoch = recent_layouts.epoch;
    pthread_mutex_unlock(&recent_layouts.mutex);
    return epoch;
}

static void release_layout(JNIEnv *e, cached_layout entry) {
    if (entry.plan) (*e)->DeleteGlobalRef(e, entry.plan);
    if (entry.metrics) (*e)->DeleteGlobalRef(e, entry.metrics);
    if (entry.evidence) (*e)->DeleteGlobalRef(e, entry.evidence);
}

static void layout_cache_clear(JNIEnv *e) {
    cached_layout retired[2];
    pthread_mutex_lock(&recent_layouts.mutex);
    ++recent_layouts.epoch;
    memcpy(retired, recent_layouts.entries, sizeof(retired));
    memset(recent_layouts.entries, 0, sizeof(retired));
    pthread_mutex_unlock(&recent_layouts.mutex);
    release_layout(e, retired[0]);
    release_layout(e, retired[1]);
}

static int layout_identity(const cached_layout *entry, const char *id, uint32_t generation) {
    return entry->plan && entry->generation == generation && !strcmp(id, entry->id);
}

static void layout_cache_store(JNIEnv *e, uint64_t epoch, const char *id, uint32_t generation,
                               int mode, jstring evidence, jobject metrics, jobject plan) {
    cached_layout incoming = { .generation = generation, .mode = mode };
    if (!id || !*id || strlen(id) >= sizeof(incoming.id) || !generation ||
        !metrics || !evidence || !plan || (*e)->ExceptionCheck(e)) return;
    strcpy(incoming.id, id);
    incoming.evidence = (*e)->NewGlobalRef(e, evidence);
    if (incoming.evidence) incoming.metrics = (*e)->NewGlobalRef(e, metrics);
    if (incoming.metrics) incoming.plan = (*e)->NewGlobalRef(e, plan);
    if (incoming.plan) {
        pthread_mutex_lock(&recent_layouts.mutex);
        /* A slow preparation must not undo a trim. */
        if (epoch == recent_layouts.epoch) {
            cached_layout *entries = recent_layouts.entries;
            int replace = layout_identity(&entries[0], id, generation) ? 0 : 1;
            cached_layout retired = entries[replace];
            entries[replace] = entries[0];
            entries[0] = incoming;
            incoming = retired;
        }
        pthread_mutex_unlock(&recent_layouts.mutex);
    }
    release_layout(e, incoming);
}

static jobject layout_cache_find(JNIEnv *e, const char *id, uint32_t generation, int mode,
                                 jstring evidence, jobject metrics) {
    if (!id || !evidence || !metrics || (*e)->ExceptionCheck(e)) return NULL;
    jobject plan = NULL, original = NULL, fields = NULL;
    pthread_mutex_lock(&recent_layouts.mutex);
    cached_layout *entries = recent_layouts.entries;
    for (int i = 0; i < 2; ++i) {
        if (mode != entries[i].mode || !layout_identity(&entries[i], id, generation)) continue;
        fields = (*e)->NewLocalRef(e, entries[i].evidence);
        if (fields) original = (*e)->NewLocalRef(e, entries[i].metrics);
        if (original) plan = (*e)->NewLocalRef(e, entries[i].plan);
        break;
    }
    pthread_mutex_unlock(&recent_layouts.mutex);
    /* Framework calls never hold up the memory callback. Local references
     * survive simultaneous eviction for this one worker invocation. */
    jmethodID equals = plan ? method(e, "java/lang/String", "equals", "(Ljava/lang/Object;)Z") : NULL;
    int match = equals && (*e)->CallBooleanMethod(e, fields, equals, evidence) &&
        !(*e)->ExceptionCheck(e) && metrics_match(e, original, metrics);
    if (original) (*e)->DeleteLocalRef(e, original);
    if (fields) (*e)->DeleteLocalRef(e, fields);
    if (!match) {
        if (plan) (*e)->DeleteLocalRef(e, plan);
        return NULL;
    }
    pthread_mutex_lock(&recent_layouts.mutex);
    if (layout_identity(&entries[1], id, generation)) {
        cached_layout older = entries[1];
        entries[1] = entries[0];
        entries[0] = older;
    }
    pthread_mutex_unlock(&recent_layouts.mutex);
    return plan;
}
#endif
