#ifndef IB_READER_ACTIVITY_H
#define IB_READER_ACTIVITY_H

#include <jni.h>

/* Main Looper only. A surviving view or a queued gesture is not evidence
 * that the originating Activity still owns the reader presentation. */
int ib_reader_activity_current(JNIEnv *e, jobject activity);

#endif
