// The guard on the console (src/guard.h has what it decides by): a handler for the app's own faults and a thread that
// watches the frames, each of which logs what it found and starts the app again, in place of a picture that stands
// still. It also looks after a new build's first run: one that stops before it has settled is followed by the build
// from before, previous.xex.

#ifndef APP_GUARD_WATCH_H
#define APP_GUARD_WATCH_H

#include <stdbool.h>
#include <stdint.h>

#include "guard.h"

// The builds beside each other: the one Aurora starts, and the last one that settled before it.
#define GUARD_IMAGE "default.xex"
#define GUARD_PREVIOUS_IMAGE "previous.xex"

typedef struct {
	// Whether the kernel took the fault handler, how often a frame was said to stand, the faults passed on as not the
	// app's own, and free memory now and at its least, megabytes.
	bool handler_set;
	uint32_t said;
	uint32_t passed_on;
	uint32_t free_mb;
	uint32_t lowest_mb;
	// Where the drawing thread is, since when, and the frames it has begun.
	GuardStage stage;
	double stood_seconds;
	uint32_t frames;
	double ran_seconds;
	// Whether this is a new build that hasn't settled yet, and whether this run has.
	bool on_trial;
	bool settled;
	bool guide_open;
} GuardCounts;

// From main, on the drawing thread, before anything is drawn: reads how this run came about, sets the fault handler
// and starts the watch. Doesn't return if this build is given up for the one from before.
void guard_start(const char *build);
// How this run was started, if a run before it did that.
bool guard_started_by(GuardCarry *carry);
// The .xex this run came from: GUARD_IMAGE, or another beside it.
const char *guard_image(void);
// The drawing thread says where it is; with GUARD_INPUT a frame begins.
void guard_mark(GuardStage stage);
// Once a frame: whether the Guide is open.
void guard_frame(bool guide_open);
// What the next run should be told if this one stops.
void guard_resume(const void *bytes, uint32_t size_bytes);
// Starts the app again at once, whatever the drawing thread is doing. Returns only if the Guide is open, under which a
// title mustn't end: then the app is started again once it has closed.
void guard_restart(const char *reason);
// The app begins to end: for another run of `image`, told why as `kind`, or, with CARRY_NONE, for good. Until
// guard_finish the watch still looks on: an end that stands is cut short, and the next image launched all the same.
void guard_leave(CarryKind kind, const char *image, const char *reason);
// The last thing before xsdk_launch, or before main returns: stops the watch and fills what the next run is told.
void guard_finish(GuardCarry *carry);
void guard_counts(GuardCounts *counts);
// The megabytes of memory the title has free, or 0 if the kernel won't say.
uint32_t guard_free_mb(void);
// For trying the guard on the console: a store to no address, and a frame that never ends.
void guard_try_fault(void);
void guard_try_stall(void);

#endif
