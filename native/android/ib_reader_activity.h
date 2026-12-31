#ifndef IB_READER_ACTIVITY_H
#define IB_READER_ACTIVITY_H

#include <jni.h>
#include <stdint.h>

/* Main Looper only. A surviving view or a queued gesture is not evidence
 * that the originating Activity still owns the reader presentation. */
int ib_reader_activity_current(JNIEnv *e, jobject activity);
void ib_chart_detach(JNIEnv *e, jobject activity);
void ib_reader_workbench_visible(JNIEnv *e, jobject activity, jint visible);

/* Sources can temporarily consume the space allocated to the ScrollView.
 * A later pre-draw may use the same projection after the panel closes. */
enum { IB_ANCHOR_DEFER = -1, IB_ANCHOR_REFUSE = 0, IB_ANCHOR_FITS = 1 };
static inline int ib_reader_anchor_room(int viewport, int before, int after,
                                        int line_height, int sources_visible) {
    if (viewport < 0 || before < 0 || after < 0 || line_height <= 0) return IB_ANCHOR_REFUSE;
    if ((int64_t)before + line_height + after <= viewport) return IB_ANCHOR_FITS;
    return sources_visible ? IB_ANCHOR_DEFER : IB_ANCHOR_REFUSE;
}

/* Bracket only the synchronous dispatch of a checked link on the UI thread. */
void ib_reader_mark_departure(jint codepoint, jint block, int64_t event_us);
void ib_reader_clear_passage_owner(void);
void ib_reader_watch_commit(JNIEnv *e, jobject observer);

#endif
