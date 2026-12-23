#ifndef IB_READER_LOOKUP_H
#define IB_READER_LOOKUP_H

#include <stddef.h>
#include <jni.h>

/* Main Looper only. A fresh projection is created on every presentation,
 * including a reflow of an unchanged source. Keep one exact checked answer
 * per operation. No view, source, coordinates or answer is kept alive. */
typedef struct {
    jweak object[5];
    jint first, after;
} ib_reader_lookup;

static inline void ib_lookup_clear(JNIEnv *e, ib_reader_lookup *slot) {
    for (unsigned i = 0; i < 5; ++i) {
        if (slot->object[i]) (*e)->DeleteWeakGlobalRef(e, slot->object[i]);
        slot->object[i] = NULL;
    }
}

static inline jstring ib_lookup_checked(JNIEnv *e, ib_reader_lookup *slot, jobject projection,
                                        jstring source, jstring display, jstring coordinates,
                                        jint first, jint after, jstring answer) {
    jobject objects[] = {projection, source, display, coordinates, answer};
    if (!projection || !source || !display || !coordinates || (*e)->ExceptionCheck(e)) return NULL;
    if (!answer) {
        if (!slot->object[4] || first != slot->first || after != slot->after) return NULL;
        for (unsigned i = 0; i < 4; ++i)
            if (!(*e)->IsSameObject(e, slot->object[i], objects[i])) return NULL;
        return (*e)->NewLocalRef(e, slot->object[4]);
    }
    ib_lookup_clear(e, slot);
    slot->first = first;
    slot->after = after;
    for (unsigned i = 0; i < 5; ++i) {
        slot->object[i] = (*e)->NewWeakGlobalRef(e, objects[i]);
        if (!slot->object[i] || (*e)->ExceptionCheck(e)) {
            if ((*e)->ExceptionCheck(e)) (*e)->ExceptionClear(e);
            ib_lookup_clear(e, slot);
            break;
        }
    }
    return answer;
}
#endif
