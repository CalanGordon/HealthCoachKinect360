// Where the app's threads run. xsdk starts every thread on its creator's hardware thread (xsdk:docs/GUIDE.md, "Threads
// and where they run"), so each of the app's moves itself: the console has three cores of two hardware threads each.

#ifndef APP_THREADS_H
#define APP_THREADS_H

#include <stdint.h>

// Drawing stays where the kernel starts main, on hardware thread 0, and the kernel's own audio callback runs on 4. The
// player's, which is busy most of the time, has the sound's beside it, which goes first and needs little.
typedef enum {
	THREAD_DRAWING = 0,
	THREAD_WATCH = 1,
	THREAD_SENSOR = 1,
	THREAD_LINK = 2,
	THREAD_CAMERA = 3,
	THREAD_SOUND = 5,
	THREAD_PLAYER = 5,
} AppThread;

// Moves the calling thread there. A failure is logged under `name`.
void threads_move(AppThread to, const char *name);

#endif
