// The guard against the app stopping without a word, with no xsdk call in it: what a frame that stands still calls
// for, which faults are the app's own, what a run takes with it to the next one, and which build that next one is.
// A new run overwrites the log (xsdk opens it afresh), so what a stopped run knew travels in these or not at all.
// src/guard_watch.c is the part that runs on the console. From the same author's WeatherGuru 360.

#ifndef APP_GUARD_H
#define APP_GUARD_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

// Where the drawing thread is, which it says as it goes: the watch names it when a frame stands.
typedef enum {
	GUARD_STARTING,
	GUARD_INPUT,
	GUARD_THINK,
	GUARD_PRESENT,
	GUARD_DRAW,
	GUARD_CHECK,
	GUARD_PRESENT_END,
	GUARD_LEAVING,
	GUARD_ENDED,
	GUARD_STAGES
} GuardStage;

// What the watch does about a frame that stands: nothing yet, a line in the log, the app started again, or the app
// ended, back to Aurora.
typedef enum { GUARD_WAIT, GUARD_SAY, GUARD_RESTART, GUARD_END } GuardVerdict;

// Why a run was started by the one before it: it had stopped; it was asked to over the link; it brought a new build;
// or the new build stopped before it had settled, so the one from before is back.
typedef enum { CARRY_NONE, CARRY_STOPPED, CARRY_ASKED, CARRY_UPDATE, CARRY_ROLLED_BACK, CARRY_KINDS } CarryKind;

enum {
	GUARD_REASON_MAX = 200,
	GUARD_CALLERS_MAX = 12,
	GUARD_BUILD_MAX = 48,
	// What the app wants to go on with: which screen, how far into a workout.
	GUARD_RESUME_MAX = 256,
	// A run started again this many times in a row, each soon after it started, isn't started again.
	GUARD_RESTARTS_MAX = 3,
	// What XAM carries from a title to the one it launches (xsdk:docs/GUIDE.md, "Launching").
	GUARD_CARRY_MAX = 1020,
	GUARD_LINE_MAX = 480,
};

// A frame is said to stand after this long, and the app is started again after this long. Starting up is only ever
// said, as nothing there is drawn yet; leaving is ended, not started again.
#define GUARD_SAY_SECONDS 3.0
#define GUARD_RESTART_SECONDS 10.0
#define GUARD_START_SAY_SECONDS 30.0
#define GUARD_LEAVE_SAY_SECONDS 8.0
#define GUARD_LEAVE_END_SECONDS 20.0
// A run this long had got over whatever stopped the one before it.
#define GUARD_LASTING_SECONDS 120.0
// A new build that has drawn this many frames over this long has settled: it is kept.
#define GUARD_SETTLED_SECONDS 20.0
#define GUARD_SETTLED_FRAMES 300

// What a run takes with it to the next, as launch data.
typedef struct {
	uint32_t magic;
	uint32_t bytes;
	uint32_t kind;
	// How many runs in a row the guard has started, the next one with them.
	uint32_t restarts;
	// Of the run before: how long it had run, its free memory then and at its least, megabytes, where its drawing
	// thread was, and the return addresses on the stack of the thread that faulted, if one did.
	uint32_t ran_seconds;
	uint32_t free_mb;
	uint32_t lowest_mb;
	uint32_t stage;
	uint32_t caller_count;
	uint32_t callers[GUARD_CALLERS_MAX];
	uint32_t resume_bytes;
	uint8_t resume[GUARD_RESUME_MAX];
	char build[GUARD_BUILD_MAX];
	char reason[GUARD_REASON_MAX];
	uint32_t sum;
} GuardCarry;
_Static_assert(sizeof(GuardCarry) <= GUARD_CARRY_MAX, "a carry is launch data");

// How often a build that hasn't settled has been started, kept on disk from its first start until it settles, so a
// build that takes the whole console down is given up too.
typedef struct {
	uint32_t magic;
	uint32_t bytes;
	uint32_t starts;
	char build[GUARD_BUILD_MAX];
	uint32_t sum;
} GuardTrial;

const char *guard_stage_name(GuardStage stage);
// What a frame that has stood for so long at a stage calls for. With the Guide open nothing is ended or started
// again: a title that ends under the Guide hangs the console. `said` is whether it has been logged.
GuardVerdict guard_judge(GuardStage stage, double stood_seconds, bool guide_open, bool said);

// Whether a fault is the app's own and so the end of the run: an error's code, at an instruction in the title's
// image. One in the kernel's or XAM's code may be one they catch themselves, and is passed on.
bool guard_fault_fatal(uint32_t code, uint32_t at);
const char *guard_fault_name(uint32_t code);

// How many restarts in a row the next run would be, after `before` and a run of so many seconds.
uint32_t guard_restarts_next(uint32_t before, double ran_seconds);
// Whether a run has lasted long enough to keep its build.
bool guard_settled(double ran_seconds, uint32_t frames);
// Whether the build started for the n-th time without settling is given up for the one from before.
bool guard_give_up(uint32_t starts, bool have_previous);

void guard_carry_seal(GuardCarry *carry);
// False unless the bytes are a carry as guard_carry_seal left it.
bool guard_carry_read(GuardCarry *carry, const void *bytes, size_t size_bytes);
void guard_trial_seal(GuardTrial *trial);
bool guard_trial_read(GuardTrial *trial, const void *bytes, size_t size_bytes);
// A line for the log about how this run came to be started; returns its length. And, on a line of its own, as a log's
// line is 512 bytes, the return addresses of the thread that faulted, or nothing where none did.
size_t guard_carry_describe(char *line, size_t line_bytes, const GuardCarry *carry);
size_t guard_carry_callers(char *line, size_t line_bytes, const GuardCarry *carry);

#endif
