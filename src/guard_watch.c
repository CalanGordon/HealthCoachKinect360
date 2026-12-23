#include "guard_watch.h"

#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "app_log.h"
#include "clock.h"
#include "files.h"
#include "put.h"
#include "threads.h"
#include "xsdk/kernel.h"
#include "xsdk/thread.h"
#include "xsdk/xam.h"

// How the kernel hands a title its faults is xsdk's finding (xsdk:docs/HARDWARE.md, "How the kernel hands a title its
// faults, milestone 40's probe", and xsdk:tests/probe_fault.c): a handler set with xboxkrnl.exe's ordinal 0x36D is
// called on the faulting thread with a pointer to two words, the exception's record and the registers, all on that
// thread's stack; the record is laid out as Xenia's X_EXCEPTION_RECORD; and a title can be ended from inside the
// handler. A stack that runs out never reaches it: that still hangs the console.
enum {
	ORDINAL_SET_HANDLER = 0x36D,
	CONTINUE_SEARCH = 0,
	// Where the KPCR, which r13 holds, keeps the stack's highest address and its lowest.
	PCR_STACK_BASE = 0x70,
	PCR_STACK_END = 0x74,
	RECORD_BYTES = 0x50,
	RECORD_PARAMETERS = 0x10,
	CONTEXT_BYTES = 0x28,
	CONTEXT_IAR = 0x08,
	CONTEXT_LR = 0x0C,
	// r1's low word: the registers are 64 bits each from 0x18.
	CONTEXT_R1 = 0x24,
	TICK_MS = 200,
	// Faults that aren't the app's own are logged this many times, then only counted.
	PASSED_ON_LOGGED = 6,
	IMAGE_NAME_MAX = 43,
	PATH_MAX_BYTES = 64,
};

static const char TRIAL_PATH[] = "trial.dat";

typedef uint32_t (*SetHandler)(uint32_t first, uint32_t handler);

static struct {
	// Written by the drawing thread.
	volatile uint32_t marks;
	volatile uint32_t frames;
	volatile uint32_t stage;
	volatile uint32_t guide;
	volatile uint32_t resume_turn;
	uint32_t resume_bytes;
	uint8_t resume[GUARD_RESUME_MAX];
	// Written by the watch.
	volatile uint32_t lowest_mb;
	volatile uint32_t said;
	volatile uint32_t stood_ms;
	volatile uint32_t settled;
	// Written by whoever gets there.
	volatile uint32_t passed_on;
	volatile uint32_t stop;
	volatile uint32_t restarting;
	// The stack's base of the thread that is in the fault handler, or 0.
	volatile uint32_t fault_owner;
	// Written by the drawing thread as the app begins to end: that it does, and for what, no image being for good.
	volatile uint32_t leaving;
	uint32_t next_kind;
	char next_image[IMAGE_NAME_MAX];
	char next_reason[GUARD_REASON_MAX];
	// A restart that waits for the Guide to close.
	volatile uint32_t waiting;
	char waiting_reason[GUARD_REASON_MAX];
	uint32_t waiting_callers[GUARD_CALLERS_MAX];
	uint32_t waiting_caller_count;
} state;

static double started;
static bool handler_set;
static bool watching;
static pthread_t watch_thread;
static uint32_t drawing_stack_base;
static char this_build[GUARD_BUILD_MAX];
static char image_name[IMAGE_NAME_MAX];
static GuardCarry came_with;
static bool came_from_run;
static bool on_trial;
static bool have_previous;

uint32_t guard_free_mb(void)
{
	MM_QUERY_STATISTICS_RESULT statistics = { .size = sizeof(statistics) };
	if (!NT_SUCCESS(MmQueryStatistics(&statistics)))
		return 0;
	return statistics.title.available_pages / (1024 * 1024 / 4096);
}

static void note_memory(void)
{
	const uint32_t free_mb = guard_free_mb();
	if (free_mb != 0 && (state.lowest_mb == 0 || free_mb < state.lowest_mb))
		state.lowest_mb = free_mb;
}

static void park(void) __attribute__((noreturn));

static void park(void)
{
	for (;;)
		(void)xsdk_thread_sleep(1000);
}

static uint32_t read_word(uint32_t address)
{
	return *(volatile const uint32_t *)address;
}

static uint32_t stack_word(uint32_t offset)
{
	uint32_t pcr;
	__asm__("mr %0, 13" : "=r"(pcr));
	return read_word(pcr + offset);
}

static bool on_stack(uint32_t address, uint32_t bytes)
{
	const uint32_t high = stack_word(PCR_STACK_BASE);
	const uint32_t low = stack_word(PCR_STACK_END);
	return address >= low && address < high && bytes <= high - address;
}

// What the next run is told. Nothing here asks for memory or a lock, as the thread that stopped may hold one.
static void fill_carry(GuardCarry *carry, CarryKind kind, const char *reason, const uint32_t *callers, uint32_t count)
{
	memset(carry, 0, sizeof *carry);
	const double ran = clock_seconds() - started;
	carry->kind = kind;
	if (kind == CARRY_STOPPED)
		carry->restarts = guard_restarts_next(came_from_run ? came_with.restarts : 0, ran);
	carry->ran_seconds = (uint32_t)ran;
	carry->free_mb = guard_free_mb();
	carry->lowest_mb = state.lowest_mb;
	carry->stage = state.stage;
	carry->caller_count = count < GUARD_CALLERS_MAX ? count : GUARD_CALLERS_MAX;
	for (uint32_t i = 0; i < carry->caller_count; i++)
		carry->callers[i] = callers[i];
	// What the app last said it was doing, read again if it was being written.
	for (uint32_t tries = 0; tries < 8; tries++) {
		const uint32_t turn = state.resume_turn;
		carry->resume_bytes = state.resume_bytes;
		memcpy(carry->resume, state.resume, sizeof carry->resume);
		if (turn % 2 == 0 && turn == state.resume_turn)
			break;
		carry->resume_bytes = 0;
	}
	(void)put(carry->build, sizeof carry->build, "%s", this_build);
	(void)put(carry->reason, sizeof carry->reason, "%s", reason);
	guard_carry_seal(carry);
}

// Launches a .xex beside this one, telling it `carry`; never returns. The GPU and the display stay as they are, which
// XAM launches with as well as without (xsdk:docs/HARDWARE.md, "XAM's sockets and loader, milestone 56").
static void launch(const char *image, const GuardCarry *carry) __attribute__((noreturn));

static void launch(const char *image, const GuardCarry *carry)
{
	static char path[PATH_MAX_BYTES];
	// XAM launches a title by game: and its name (the same section).
	(void)put(path, sizeof path, "game:\\%s", image);
	const uint32_t taken = XamLoaderSetLaunchData(carry, sizeof *carry);
	xsdk_log_write("guard: starting %s after %u s: %s%s", path, (unsigned)carry->ran_seconds, carry->reason,
		taken == ERROR_SUCCESS ? "" : " (XAM wouldn't take what the next run was to be told)");
	xsdk_log_close();
	XamLoaderLaunchTitle(path, 0);
	park();
}

static void end_title(void) __attribute__((noreturn));

static void end_title(void)
{
	xsdk_log_close();
	XamLoaderTerminateTitle();
	park();
}

static void start_again(const char *reason, const uint32_t *callers, uint32_t count) __attribute__((noreturn));

// Starts the app again, or the build from before if this one hasn't settled, or ends it once it has stopped too often
// in a row; an app that was ending goes where it was bound for. Never returns.
static void start_again(const char *reason, const uint32_t *callers, uint32_t count)
{
	if (__atomic_exchange_n(&state.restarting, 1, __ATOMIC_ACQUIRE))
		park();
	static GuardCarry carry;
	if (state.leaving) {
		if (!state.next_image[0]) {
			xsdk_log_write("guard: the app was ending for good, so it isn't started again: %s", reason);
			end_title();
		}
		fill_carry(&carry, (CarryKind)state.next_kind, state.next_reason, callers, count);
		launch(state.next_image, &carry);
	}
	const bool roll_back = on_trial && !state.settled && have_previous && strcmp(image_name, GUARD_PREVIOUS_IMAGE) != 0;
	fill_carry(&carry, roll_back ? CARRY_ROLLED_BACK : CARRY_STOPPED, reason, callers, count);
	if (!roll_back && carry.restarts > GUARD_RESTARTS_MAX) {
		xsdk_log_write("guard: the app has stopped %u times in a row, each soon after it started, so it ends here and "
			"isn't started again; this time, after %u s: %s", (unsigned)carry.restarts, (unsigned)carry.ran_seconds,
			reason);
		end_title();
	}
	launch(roll_back ? GUARD_PREVIOUS_IMAGE : image_name, &carry);
}

// Starts the app again unless the Guide is open, under which a title that ends hangs the console: then the watch does
// it once the Guide has closed, and this returns.
static void start_again_or_wait(const char *reason, const uint32_t *callers, uint32_t count, bool guide_open)
{
	if (!guide_open || !watching)
		start_again(reason, callers, count);
	if (__atomic_exchange_n(&state.waiting, 1, __ATOMIC_ACQUIRE))
		return;
	(void)put(state.waiting_reason, sizeof state.waiting_reason, "%s", reason);
	state.waiting_caller_count = count < GUARD_CALLERS_MAX ? count : GUARD_CALLERS_MAX;
	for (uint32_t i = 0; i < state.waiting_caller_count; i++)
		state.waiting_callers[i] = callers[i];
	__atomic_store_n(&state.waiting, 2, __ATOMIC_RELEASE);
	xsdk_log_write("guard: the Guide is open, so the app is started again once it has closed");
}

// The record and the registers of a fault, from what the kernel passes its handler.
static bool find_fault(uint32_t first, uint32_t second, uint32_t *record, uint32_t *context)
{
	if (on_stack(first, 8)) {
		const uint32_t pointed_record = read_word(first);
		const uint32_t pointed_context = read_word(first + 4);
		if (on_stack(pointed_record, RECORD_BYTES) && on_stack(pointed_context, CONTEXT_BYTES)) {
			*record = pointed_record;
			*context = pointed_context;
			return true;
		}
	}
	if (on_stack(first, RECORD_BYTES) && on_stack(second, CONTEXT_BYTES)) {
		*record = first;
		*context = second;
		return true;
	}
	return false;
}

// The return addresses up the stack from a frame: a frame's first word is the frame above, which keeps its caller's
// address in its second word.
static uint32_t walk(uint32_t frame, uint32_t *callers, uint32_t count, uint32_t most)
{
	while (count < most && on_stack(frame, 8)) {
		const uint32_t above = read_word(frame);
		if (above <= frame || !on_stack(above, 8))
			break;
		callers[count++] = read_word(above + 4);
		frame = above;
	}
	return count;
}

static int32_t on_fault(uint32_t first, uint32_t second, uint32_t third, uint32_t fourth)
{
	(void)third;
	(void)fourth;
	const uint32_t mine = stack_word(PCR_STACK_BASE);
	// A fault inside the handler passes on rather than loops.
	if (state.fault_owner == mine)
		return CONTINUE_SEARCH;
	uint32_t record;
	uint32_t context;
	if (!find_fault(first, second, &record, &context)) {
		if (__atomic_fetch_add(&state.passed_on, 1, __ATOMIC_RELAXED) < PASSED_ON_LOGGED)
			xsdk_log_write("guard: a fault whose record isn't where the kernel was found to put it (%08X, %08X), "
				"passed on", (unsigned)first, (unsigned)second);
		return CONTINUE_SEARCH;
	}
	const uint32_t code = read_word(record);
	const uint32_t at = read_word(context + CONTEXT_IAR);
	const uint32_t lr = read_word(context + CONTEXT_LR);
	if (!guard_fault_fatal(code, at)) {
		// The kernel's and XAM's code may catch its own; if nothing does, the log has where it was.
		if (__atomic_fetch_add(&state.passed_on, 1, __ATOMIC_RELAXED) < PASSED_ON_LOGGED)
			xsdk_log_write("guard: a fault outside the app's own code, %08X at %08X called from %08X, passed on",
				(unsigned)code, (unsigned)at, (unsigned)lr);
		return CONTINUE_SEARCH;
	}
	// One thread at a time: a second one that faults meanwhile waits for the first's restart.
	uint32_t nobody = 0;
	if (!__atomic_compare_exchange_n(&state.fault_owner, &nobody, mine, false, __ATOMIC_ACQUIRE, __ATOMIC_RELAXED))
		park();
	const uint32_t parameters = read_word(record + RECORD_PARAMETERS);
	const uint32_t wrote = parameters >= 2 ? read_word(record + RECORD_PARAMETERS + 4) : 0;
	const uint32_t touched = parameters >= 2 ? read_word(record + RECORD_PARAMETERS + 8)
		: parameters == 1 ? read_word(record + RECORD_PARAMETERS + 4) : 0;
	const bool drawing = mine == drawing_stack_base;
	static char reason[GUARD_REASON_MAX];
	(void)put(reason, sizeof reason, "a fault on %s (hardware thread %u), %08X, %s: %s %08X at %08X",
		drawing ? "the drawing thread" : "a thread of the app's", (unsigned)xsdk_thread_hardware_thread(),
		(unsigned)code, guard_fault_name(code),
		parameters == 0 ? "no address given," : parameters == 1 ? "at address" : wrote ? "a store to" : "a load from",
		(unsigned)touched, (unsigned)at);
	static uint32_t callers[GUARD_CALLERS_MAX];
	callers[0] = lr;
	const uint32_t count = walk(read_word(context + CONTEXT_R1), callers, 1, GUARD_CALLERS_MAX);
	xsdk_log_write("guard: %s; the drawing thread was %s, %u MB free", reason,
		guard_stage_name((GuardStage)state.stage), (unsigned)guard_free_mb());
	// On the drawing thread itself the Guide can be asked about here; another thread goes by its last word.
	const bool guide_open = drawing ? xsdk_system_ui_open() : state.guide != 0;
	start_again_or_wait(reason, callers, count, guide_open);
	// Only with the Guide open: this thread goes no further, as what it was doing can't go on.
	park();
}

static bool set_handler(void)
{
	HANDLE kernel = 0;
	const uint32_t error = XexGetModuleHandle("xboxkrnl.exe", &kernel);
	if (error != 0) {
		app_log("guard: XexGetModuleHandle(xboxkrnl.exe) failed: 0x%08X", (unsigned)error);
		return false;
	}
	void *slot = NULL;
	const NTSTATUS status = XexGetProcedureAddress(kernel, ORDINAL_SET_HANDLER, &slot);
	if (!NT_SUCCESS(status) || !slot) {
		app_log("guard: xboxkrnl.exe has no ordinal 0x%03X: 0x%08X", (unsigned)ORDINAL_SET_HANDLER, (unsigned)status);
		return false;
	}
	// Passed as both arguments, as xsdk's probe passed it and was called.
	const SetHandler set = (SetHandler)slot;
	const uint32_t address = (uint32_t)(uintptr_t)on_fault;
	const uint32_t result = set(address, address);
	if (result != 0)
		app_log("guard: the kernel answered 0x%08X to the fault handler", (unsigned)result);
	return result == 0;
}

// How this run came about, from the one before it.
static void read_before(void)
{
	static uint8_t data[GUARD_CARRY_MAX];
	static char line[GUARD_LINE_MAX];
	const size_t size = xsdk_launch_data(data, sizeof data);
	came_from_run = guard_carry_read(&came_with, data, size);
	if (came_from_run) {
		(void)guard_carry_describe(line, sizeof line, &came_with);
		app_log("guard: %s", line);
		if (guard_carry_callers(line, sizeof line, &came_with) > 0)
			app_log("guard: %s", line);
	} else if (size != 0) {
		app_log("guard: launched with %u bytes that aren't this app's", (unsigned)size);
	}
}

static void write_trial(uint32_t starts)
{
	GuardTrial trial = { .starts = starts };
	(void)put(trial.build, sizeof trial.build, "%s", this_build);
	guard_trial_seal(&trial);
	if (!files_keep(TRIAL_PATH, &trial, sizeof trial))
		app_log("guard: couldn't write %s", TRIAL_PATH);
}

// Whether this is a new build that hasn't settled, and the end of it if it has been started too often without.
static void read_trial(void)
{
	size_t bytes = 0;
	uint8_t *const file = files_read(TRIAL_PATH, 4096, &bytes);
	GuardTrial trial = { 0 };
	const bool same = file && guard_trial_read(&trial, file, bytes) && strcmp(trial.build, this_build) == 0;
	free(file);
	const bool update = came_from_run && came_with.kind == CARRY_UPDATE;
	if (!same && !update)
		return;
	on_trial = true;
	const uint32_t starts = update ? 1 : trial.starts + 1;
	app_log("guard: a new build that hasn't settled yet, start %u", (unsigned)starts);
	if (guard_give_up(starts, have_previous) && strcmp(image_name, GUARD_PREVIOUS_IMAGE) != 0)
		start_again("the new build was started three times and never settled", NULL, 0);
	write_trial(starts);
}

static void trial_over(void)
{
	if (files_there(TRIAL_PATH) && remove(TRIAL_PATH) != 0)
		app_log("guard: couldn't remove %s", TRIAL_PATH);
	on_trial = false;
}

// The build this run is of has proved itself: Aurora is to start it from now on.
static void settle(void)
{
	state.settled = 1;
	const bool was_on_trial = on_trial;
	trial_over();
	if (strcmp(image_name, GUARD_IMAGE) != 0) {
		const bool copied = files_copy(image_name, GUARD_IMAGE);
		app_log("guard: %s put back as %s: %s", image_name, GUARD_IMAGE, copied ? "done" : "FAILED");
	}
	app_check(was_on_trial ? "guard: the new build has settled" : "guard: the app runs steadily", true);
}

static void *watch(void *context)
{
	(void)context;
	threads_move(THREAD_WATCH, "the guard's watch");
	uint32_t marks_seen = state.marks;
	double moved_at = clock_seconds();
	bool said = false;
	while (!state.stop) {
		(void)xsdk_thread_sleep(TICK_MS);
		const double now = clock_seconds();
		note_memory();
		const uint32_t marks = state.marks;
		if (marks != marks_seen) {
			marks_seen = marks;
			moved_at = now;
			said = false;
		}
		const double stood = now - moved_at;
		state.stood_ms = (uint32_t)(stood * 1000.0);
		const GuardStage stage = (GuardStage)state.stage;
		// A drawing thread that stands can't say whether the Guide is open, so the watch asks XAM in its place, unless
		// asking is where it stands.
		const bool stands = stood >= GUARD_SAY_SECONDS && stage != GUARD_STARTING && stage != GUARD_ENDED;
		const bool guide_open = stands && stage != GUARD_INPUT ? xsdk_system_ui_open() : state.guide != 0;
		if (state.waiting == 2 && !guide_open)
			start_again(state.waiting_reason, state.waiting_callers, state.waiting_caller_count);
		const GuardVerdict verdict = guard_judge(stage, stood, guide_open, said);
		if (verdict == GUARD_SAY) {
			said = true;
			state.said = state.said + 1;
			xsdk_log_write("guard: the drawing thread has been %s for %u.%u s, in frame %u; %u MB free%s",
				guard_stage_name(stage), (unsigned)(stood * 10.0) / 10, (unsigned)(stood * 10.0) % 10,
				(unsigned)state.frames, (unsigned)guard_free_mb(), guide_open ? "; the Guide is open" : "");
		} else if (verdict == GUARD_RESTART) {
			static char reason[GUARD_REASON_MAX];
			(void)put(reason, sizeof reason, "the picture stood still for %u s, the drawing thread %s in frame %u",
				(unsigned)stood, guard_stage_name(stage), (unsigned)state.frames);
			start_again(reason, NULL, 0);
		} else if (verdict == GUARD_END) {
			xsdk_log_write("guard: the app has been ending for %u s, so the guard ends it", (unsigned)stood);
			start_again("it did not end by itself", NULL, 0);
		}
		// While all is well: this asks for memory, which a stopped thread may hold.
		if (!said && !state.settled && stage != GUARD_LEAVING && guard_settled(now - started, state.frames))
			settle();
	}
	return NULL;
}

void guard_start(const char *build)
{
	started = clock_seconds();
	drawing_stack_base = stack_word(PCR_STACK_BASE);
	(void)put(this_build, sizeof this_build, "%s", build);
	const char *const image = ExLoadedImageName ? ExLoadedImageName : "";
	const char *name = image;
	for (const char *c = image; *c; c++) {
		if (*c == '\\' || *c == '/' || *c == ':')
			name = c + 1;
	}
	(void)put(image_name, sizeof image_name, "%s", name[0] ? name : GUARD_IMAGE);
	have_previous = files_there(GUARD_PREVIOUS_IMAGE);
	// The first call starts XAM's notifications, which say whether the Guide is open.
	(void)xsdk_system_ui_open();
	note_memory();
	read_before();
	read_trial();
	handler_set = set_handler();
	app_check("guard: the kernel took the handler for the app's faults", handler_set);
	watching = pthread_create(&watch_thread, NULL, watch, NULL) == 0;
	if (!watching)
		app_log("guard: pthread_create failed, so no frame is watched");
	app_log("guard: %s, build %s; a fault of the app's own, or a frame that stands for %u s, starts it again; %u MB are "
		"free", image_name, this_build, (unsigned)GUARD_RESTART_SECONDS, (unsigned)guard_free_mb());
}

bool guard_started_by(GuardCarry *carry)
{
	if (came_from_run)
		*carry = came_with;
	return came_from_run;
}

const char *guard_image(void)
{
	return image_name;
}

void guard_mark(GuardStage stage)
{
	state.stage = stage;
	state.marks = state.marks + 1;
	if (stage == GUARD_INPUT)
		state.frames = state.frames + 1;
}

void guard_frame(bool guide_open)
{
	state.guide = guide_open;
}

void guard_resume(const void *bytes, uint32_t size_bytes)
{
	state.resume_turn = state.resume_turn + 1;
	state.resume_bytes = size_bytes <= GUARD_RESUME_MAX ? size_bytes : 0;
	memcpy(state.resume, bytes, state.resume_bytes);
	state.resume_turn = state.resume_turn + 1;
}

void guard_restart(const char *reason)
{
	// This may be asked for just because the drawing thread stands. Its last look at the Guide is as old as that then, so
	// XAM is asked in its place, unless asking is where it stands.
	const bool stands = state.stood_ms >= 1000 && state.stage != GUARD_INPUT;
	const bool guide_open = stands ? xsdk_system_ui_open() : state.guide != 0;
	start_again_or_wait(reason, NULL, 0, guide_open);
}

void guard_leave(CarryKind kind, const char *image, const char *reason)
{
	state.next_kind = kind;
	(void)put(state.next_image, sizeof state.next_image, "%s", kind == CARRY_NONE ? "" : image);
	(void)put(state.next_reason, sizeof state.next_reason, "%s", reason);
	__atomic_store_n(&state.leaving, 1, __ATOMIC_RELEASE);
	guard_mark(GUARD_LEAVING);
}

void guard_finish(GuardCarry *carry)
{
	guard_mark(GUARD_ENDED);
	state.stop = 1;
	if (watching)
		(void)pthread_join(watch_thread, NULL);
	watching = false;
	fill_carry(carry, (CarryKind)state.next_kind, state.next_reason, NULL, 0);
	// A run that ended cleanly before it had settled is neither kept nor held against its build.
	if (on_trial && state.next_kind != CARRY_UPDATE)
		write_trial(0);
	else
		trial_over();
}

void guard_counts(GuardCounts *counts)
{
	*counts = (GuardCounts){
		.handler_set = handler_set,
		.said = state.said,
		.passed_on = state.passed_on,
		.free_mb = guard_free_mb(),
		.lowest_mb = state.lowest_mb,
		.stage = (GuardStage)state.stage,
		.stood_seconds = state.stood_ms / 1000.0,
		.frames = state.frames,
		.ran_seconds = clock_seconds() - started,
		.on_trial = on_trial,
		.settled = state.settled != 0,
		.guide_open = state.guide != 0,
	};
}

void guard_try_fault(void)
{
	// Read where the compiler can't see that it is no address.
	static volatile uintptr_t nowhere;
	app_log("guard: trying a store to no address, which the guard should answer by starting the app again");
	*(volatile uint32_t *)nowhere = 1;
}

void guard_try_stall(void)
{
	app_log("guard: trying a frame that never ends, which the guard should answer by starting the app again");
	park();
}
