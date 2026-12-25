#include "camera.h"

#include <pthread.h>
#include <stdlib.h>
#include <string.h>

#include "app_log.h"
#include "clock.h"
#include "flush.h"
#include "pscam.h"
#include "put.h"
#include "threads.h"
#include "xsdk/kernel.h"
#include "xsdk/thread.h"

enum {
	// As many requests as games keep waiting for each kind of picture.
	SLOTS = 4,
	// A request for colour is finished once as many bytes have come as it gives room for: exactly a picture's, then.
	COLOUR_ROOM = PSCAM_BAYER_BYTES,

	IDLE_MS = 100,
	// How long a request may take that is finished later. A start sets some twenty of the sensor's registers, and the
	// kernel has a second's patience with each; both a start and a stop may have to wait for others in the kernel's queue
	// for the sensor. One that is given up too soon is still the driver's, which calls on_finished once it is done, whether
	// the app is still there or not.
	START_MS = 20000,
	ANSWER_MS = 5000,
	STOP_MS = 10000,
	// A call that has kept the thread for longer than any of these isn't coming back.
	HANGS_SECONDS = 25,
	// How often the sensor's state is asked for until it is the one that is waited for, and how long that is waited for:
	// to be ready, and to send once it is started.
	STATE_MS = 250,
	READY_MS = 10000,
	SENDING_MS = 3000,
	// How long the requests for pictures get to come back before the pictures are ended, and after that. Four of them take
	// an eighth of a second, but a sensor sends no depth in the first 5 s after it got ready.
	BACK_MS = 1000,
	BACK_FIRST_MS = 6000,
	BACK_AFTER_MS = 2000,
	// How long camera_close waits for the thread, which takes a start's end or the requests' coming back; and how long if it
	// was told to rest before.
	CLOSE_MS = 14000,
	CLOSE_AGAIN_MS = 1000,

	// After a step that failed: twice as long each time in a row.
	AGAIN_SECONDS = 2,
	AGAIN_SECONDS_MOST = 64,
	// While pictures come: how often the state is asked for, how many times in a row it may be another before they are
	// over, how long a stream may say nothing, and how many of its requests in a row may come to nothing.
	LOOK_SECONDS = 1,
	OTHER_MOST = 3,
	SILENT_SECONDS = 10,
	FAILED_MOST = 2 * SLOTS,
	// The picture whose number and time are logged beside the first one's.
	LATER_PICTURE = 100,
	// Once so many depth pictures have come since a start, that has gone well.
	PROVEN_PICTURES = 300,

	// The colour pictures that are kept: one is lent, one is written, and the two streams aren't in step.
	COPIES = 4,
	// How long they are kept after somebody last asked for one, and how far one may be from the time it is asked for.
	WANTED_US = 1000000,
	APART_US = 50000,

	CACHE_LINE = 128,
	// The fewest of a small place's sixteen that must say something.
	LEAST = 6,

	// XMsgInProcessCall, by its number among xam.xex's exports, and what games tell xam with it: that a title uses the
	// Kinect, and that it no longer does.
	XAM_MESSAGE = 0x1F4,
	XAM_APP = 0xFE,
	XAM_KINECT_BEGIN = 0x2B003,
	XAM_KINECT_END = 0x2B004,
};

typedef NTSTATUS (*Request)(void *block);
typedef uint32_t (*Message)(uint32_t app, uint32_t message, void *with, uint32_t bytes);

// What xam is told of a title that uses the Kinect: as doublewords the version of xam's side and of the title's library,
// then flags, of which 0x40000000 keeps xam from opening its Kinect troubleshooter. An unsigned program had just these
// values taken by a console of system version 17559, and taken back by XAM_KINECT_END: has207's record of 2026-10-24,
// github.com/orbz22/xenia-edge-kinect, src/xenia/kernel/xam/testing/xam__gen_nui.json.
static const uint32_t KINECT_TITLE[6] = { 0, 5, 0, 0x511C, 0x40000830, 0 };

// One of the driver's blocks, with more room behind it than any is said to need, should the driver write further.
typedef union {
	PscamHeader header;
	PscamState state;
	PscamStart start;
	PscamDepthTable table;
	PscamPacked packed;
	PscamVersion version;
	PscamRegistration registration;
	PscamTiming timing;
	PscamCounts counts;
	PscamEvent event;
	uint32_t words[0x500];
	uint8_t bytes[0x1400];
} Block;

// What a request that is finished later came to, and when, as the kernel's call of on_finished leaves it.
typedef struct {
	volatile uint32_t status;
	volatile uint32_t bytes;
	volatile uint32_t came_us;
	volatile uint32_t finished;
} Outcome;

typedef struct {
	_Alignas(CACHE_LINE) PscamRead read;
	uint32_t spare[4];
	PscamPicture picture;
	Outcome outcome;
	uint8_t *memory;
	// The driver has it, or has finished it and nobody has looked yet.
	bool queued;
} Slot;

typedef struct {
	const char *name;
	uint32_t stream;
	uint32_t room;
	// The look that wants a picture of it.
	uint32_t look;
	Slot slots[SLOTS];
	uint32_t number;
	uint32_t came_us;
	// When the first picture came.
	uint32_t first_us;
	uint32_t failed_in_row;
	bool silent;
	CameraStream seen;
} Ring;

// A colour picture that is kept.
typedef struct {
	uint8_t *bytes;
	uint32_t came_us;
	bool whole;
} Copy;

static const char *const step_names[CAMERA_STEPS] = { "off", "state", "title", "start", "table", "packed", "depth",
	"colour" };
static const char *const ask_names[CAMERA_ASKS] = { "", "title", "version", "registration", "timing", "counts", "event" };

enum { LOOK_IDLE, LOOK_WANTS_DEPTH, LOOK_WANTS_COLOUR, LOOK_COPYING, LOOK_READY };

static Request request;
static Message message;
static HANDLE event;
static uint32_t event_object;

static pthread_t thread;
static bool running;
static uint32_t stop;
static uint32_t ended;
static uint32_t goal = CAMERA_OFF;
static uint32_t aside = CAMERA_ASK_NOTHING;
static uint32_t keep;
static uint32_t turned;

// Where on_finished was last called, all ones until it is.
static volatile uint32_t called_on = UINT32_MAX;
static volatile uint32_t called_at = UINT32_MAX;
static volatile uint32_t called_inside = UINT32_MAX;

// The request that is being made, for as long as the kernel has the thread, NULL otherwise; and since when, in whole seconds.
static const char *asking;
static uint32_t asking_since;

// Whom to tell of what might stop the console, before it and after it (camera_marks).
static bool (*tell_before)(void);
static void (*tell_after)(void);

// The camera's thread's own.
static CameraStep step;
static bool told;
static bool started;
// Something is under way that might stop the console: a start until its pictures have come for a while, or a stop. The other
// threads read it. And whether the kernel has come back from the first question of all.
static uint32_t trying;
static bool came_back;
static bool stuck;
// What a start or a stop that was given up may still come to, or NULL; which it was, and when.
static const Outcome *given_up;
static const char *given_up_name;
static uint32_t given_up_us;
// How the sensor is, all ones until it has been asked.
static uint32_t device = UINT32_MAX;
static uint32_t result;
static uint32_t major;
static uint32_t minor;
static bool own_table;
// What the last look at the sensor was answered.
static NTSTATUS looked;
// The sensor isn't there, which has been said.
static bool quiet;
static double again_at;
static uint32_t again_seconds = AGAIN_SECONDS;
static double look_at;
static uint32_t others;
static Ring depth = { .name = "depth", .stream = PSCAM_DEPTH, .room = PSCAM_DEPTH_ROOM, .look = LOOK_WANTS_DEPTH };
static Ring colour = { .name = "colour", .stream = PSCAM_COLOUR, .room = COLOUR_ROOM, .look = LOOK_WANTS_COLOUR };
// For the requests answered at once, one after another.
static _Alignas(CACHE_LINE) Block block;

// Guards what the other threads read and ask for.
static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
static CameraState shared;
static bool asked_anew;
static DepthTable table;
static uint16_t small[DEPTH_ROWS * DEPTH_COLUMNS];
static uint32_t small_number;
static uint32_t small_us;
// `lent` is one of them, or COPIES for none. Whether somebody wants them, and when they last said so.
static Copy copies[COPIES];
static uint32_t lent = COPIES;
static bool copies_wanted;
static uint32_t copies_wanted_us;

static uint32_t look_state = LOOK_IDLE;
static uint8_t *look_memory;
static uint32_t look_bytes;

static uint32_t address_of(const volatile void *memory)
{
	return (uint32_t)(uintptr_t)memory;
}

// Keeps where the kernel calls from, which nobody has published: the hardware thread; at which interrupt level, 0 for an
// ordinary thread's and 2 or more for one that mustn't wait; and whether a deferred call is running. They stand in the
// processor's control region, whose address r13 has (xsdk:tests/probe_audio.c, Xenia's X_KPCR).
static void keep_where(void)
{
#ifdef __XSDK__
	uint32_t region;
	__asm__ volatile("mr %0, 13" : "=r"(region));
	called_on = *(volatile const uint8_t *)(uintptr_t)(region + 0x10C);
	called_at = *(volatile const uint8_t *)(uintptr_t)(region + 0x18);
	called_inside = *(volatile const uint32_t *)(uintptr_t)(region + 0x150);
#endif
}

// The kernel calls this wherever it finishes a request, perhaps in an interrupt: whole numbers only, and nothing that
// waits (xsdk:docs/GUIDE.md, "Input and audio through the kernel").
static void on_finished(const PscamHeader *of, uint32_t status, uint32_t bytes)
{
	Outcome *const outcome = (Outcome *)(uintptr_t)of->context;
	outcome->status = status;
	outcome->bytes = bytes;
	outcome->came_us = clock_us();
	keep_where();
	__atomic_store_n(&outcome->finished, 1, __ATOMIC_RELEASE);
	(void)KeSetEvent((void *)(uintptr_t)event_object, 0, 0);
}

static bool finished(const Outcome *outcome)
{
	return __atomic_load_n(&outcome->finished, __ATOMIC_ACQUIRE) != 0;
}

static void wait_ms(uint32_t milliseconds)
{
	const int64_t wait = -(int64_t)milliseconds * 10000;
	(void)NtWaitForSingleObjectEx(event, USER_MODE, 0, &wait);
}

// Whether whatever is under way is no longer wanted.
static bool called_off(void)
{
	return __atomic_load_n(&stop, __ATOMIC_ACQUIRE) || __atomic_load_n(&goal, __ATOMIC_ACQUIRE) == CAMERA_OFF;
}

static void says_what(const char *what)
{
	__atomic_store_n(&asking_since, (uint32_t)clock_seconds(), __ATOMIC_RELAXED);
	__atomic_store_n(&asking, what, __ATOMIC_RELEASE);
}

// Every request goes through here, so that the link can tell which one the kernel hasn't come back from.
static NTSTATUS send(void *with, const char *what)
{
	says_what(what);
	const NTSTATUS status = request(with);
	__atomic_store_n(&asking, NULL, __ATOMIC_RELEASE);
	return status;
}

// Whether the driver refuses because there is no sensor, or none yet: games take both for a camera that is gone.
static bool says_gone(NTSTATUS status)
{
	return status == (NTSTATUS)0xC000009D || status == (NTSTATUS)0xC00000A3;
}

static PscamHeader header(uint32_t code, Outcome *outcome)
{
	*outcome = (Outcome){ .finished = 0 };
	return (PscamHeader){ .code = code,
		.context = address_of(outcome),
		.routine = (uint32_t)(uintptr_t)on_finished };
}

// Has the mark made for what might stop the console, if it isn't there yet; false if it can't be.
static bool begin_trying(void)
{
	if (trying)
		return true;
	if (tell_before && !tell_before()) {
		app_log("camera: that something is tried couldn't be marked");
		return false;
	}
	__atomic_store_n(&trying, 1, __ATOMIC_RELEASE);
	return true;
}

static void end_trying(void)
{
	if (trying && tell_after)
		tell_after();
	__atomic_store_n(&trying, 0, __ATOMIC_RELEASE);
}

// How far a block holds anything, bytes: where the driver stopped writing, or a little before.
static uint32_t written(const Block *in)
{
	uint32_t end = sizeof in->bytes;
	while (end > 0 && in->bytes[end - 1] == 0)
		end--;
	return end;
}

// Asks once how the sensor is, which only reads: games ask it again and again, whatever else is under way. Whether it
// was answered, which it always is at once: put off, it would be the driver's for good. Without `say` only a change is
// logged.
static bool look_at_sensor(bool say)
{
	static _Alignas(CACHE_LINE) Block with;
	if (looked == STATUS_PENDING)
		return false;
	// The first of a run is the app's first use of the kernel's call. A console that stops at it would do so at every launch, so
	// it is marked as a start is; after it the call is known to come back.
	const bool first = !came_back && !trying;
	if (first && !begin_trying())
		return false;
	memset(&with, 0, sizeof with);
	with.state.code = PSCAM_STATE;
	// None of its answers: a driver that writes nothing isn't to be taken for one that says 0.
	with.state.state = UINT32_MAX;
	if (say)
		app_log("camera: asking: the state");
	looked = send(&with, "the state");
	came_back = true;
	if (first && looked != STATUS_PENDING)
		end_trying();
	const bool answered = looked == STATUS_SUCCESS || says_gone(looked);
	const uint32_t before = device;
	device = looked == STATUS_SUCCESS && with.state.state != UINT32_MAX ? with.state.state : PSCAM_ABSENT;
	if (say || !answered || device != before)
		app_log("camera: the state: 0x%08X, %d; the block holds 0x%X", (unsigned)looked, (int)with.state.state,
			(unsigned)written(&with));
	if (say || !answered)
		result = (uint32_t)looked;
	if (looked == STATUS_PENDING) {
		app_log("camera: the state was put off; nothing new is asked until the app starts again");
		stuck = true;
	}
	return answered;
}

// Looks at the sensor until it is in one of two states; false if it isn't there, or doesn't come to that in time, or
// nobody wants it any more, unless it is waited for `all_the_same`.
static bool wait_for_sensor(uint32_t one, uint32_t other, uint32_t most_ms, bool all_the_same)
{
	const double until = clock_seconds() + most_ms / 1000.0;
	for (bool say = !quiet;; say = false) {
		if (!look_at_sensor(say) || device == PSCAM_ABSENT)
			return false;
		if (device == one || device == other)
			return true;
		if ((called_off() && !all_the_same) || clock_seconds() >= until)
			return false;
		wait_ms(STATE_MS);
	}
}

// Makes a request and waits for its end where that comes later, which it may only if `later` is given; what it came to.
static NTSTATUS ask(Block *with, const char *what, const Outcome *later, uint32_t most_ms)
{
	app_log("camera: asking: %s", what);
	const uint32_t before = clock_us();
	const NTSTATUS first = send(with, what);
	const uint32_t took = clock_us() - before;
	NTSTATUS status = first;
	if (first == STATUS_PENDING) {
		// Said before the kernel calls on_finished, should the console not outlive that.
		if (later)
			app_log("camera: %s: 0x%08X after %u us; its end is waited for", what, (unsigned)first, (unsigned)took);
		const double until = clock_seconds() + most_ms / 1000.0;
		while (later && !finished(later) && clock_seconds() < until)
			wait_ms(IDLE_MS);
		if (!later || !finished(later)) {
			app_log("camera: %s: 0x%08X, and not finished; nothing new is asked until the app starts again, and pictures are "
				"only ended", what, (unsigned)first);
			stuck = true;
			given_up = later;
			given_up_name = what;
			given_up_us = before;
			(void)look_at_sensor(true);
			result = STATUS_PENDING;
			return STATUS_IO_TIMEOUT;
		}
		status = (NTSTATUS)later->status;
		app_log("camera: the kernel called back on hardware thread %d, at interrupt level %d, deferred-call flag 0x%08X",
			(int)called_on, (int)called_at, (unsigned)called_inside);
	}
	result = (uint32_t)status;
	app_log("camera: %s: 0x%08X, 0x%08X in the end, %u us, then %u ms; the block holds 0x%X", what, (unsigned)first,
		(unsigned)status, (unsigned)took, (unsigned)((clock_us() - before - took) / 1000), (unsigned)written(with));
	return status;
}

// The steps ----------------------------------------------------------------------------------------------------------

// Says so while it has the thread, as send() does.
static uint32_t say(uint32_t what, void *with)
{
	const bool alone = !trying;
	(void)begin_trying();
	says_what("xam");
	const uint32_t answer = message(XAM_APP, what, with, 0);
	__atomic_store_n(&asking, NULL, __ATOMIC_RELEASE);
	if (alone)
		end_trying();
	return answer;
}

// Whether xam takes it isn't known to matter to the camera, so nothing hangs on it.
static void tell_xam(void)
{
	if (!message || told)
		return;
	static _Alignas(CACHE_LINE) uint32_t with[8];
	memcpy(with, KINECT_TITLE, sizeof KINECT_TITLE);
	app_log("camera: telling xam that the app uses the Kinect");
	const uint32_t answer = say(XAM_KINECT_BEGIN, with);
	told = NT_SUCCESS((NTSTATUS)answer);
	app_log("camera: xam answered 0x%08X", (unsigned)answer);
}

static void tell_xam_the_end(void)
{
	if (!told)
		return;
	told = false;
	app_log("camera: telling xam the end of it");
	app_log("camera: xam answered 0x%08X to the end of it", (unsigned)say(XAM_KINECT_END, NULL));
}

static bool ask_start(void)
{
	static _Alignas(CACHE_LINE) Block with;
	static Outcome outcome;
	look_at = 0.0;
	others = 0;
	// The driver starts only a sensor that is ready, and the last look may have been a while ago.
	if (!wait_for_sensor(PSCAM_READY, PSCAM_STREAMING, READY_MS, false)) {
		app_log("camera: the start isn't asked for: the sensor's state is %d", (int)device);
		return false;
	}
	if (device == PSCAM_STREAMING) {
		// Games take that as it is, too.
		app_log("camera: it is sending already");
		started = true;
		return true;
	}
	memset(&with, 0, sizeof with);
	with.header = header(PSCAM_START, &outcome);
	with.start.colour = PSCAM_COLOUR_BAYER;
	started = NT_SUCCESS(ask(&with, "start", &outcome, START_MS));
	// Even if it is called off meanwhile: only a sensor that sends can be stopped.
	return started && wait_for_sensor(PSCAM_STREAMING, PSCAM_STREAMING, SENDING_MS, true);
}

static bool ask_table(void)
{
	static _Alignas(CACHE_LINE) uint16_t entries[PSCAM_TABLE_ENTRIES];
	memset(entries, 0, sizeof entries);
	memset(&block, 0, sizeof block);
	block.table = (PscamDepthTable){ .code = PSCAM_DEPTH_TABLE,
		.mode = PSCAM_TABLE_RAW,
		.table = address_of(entries),
		.entries = PSCAM_TABLE_ENTRIES };
	const NTSTATUS status = ask(&block, "the table of distances", NULL, 0);
	static DepthTable said;
	memcpy(said.mm, entries, sizeof said.mm);
	own_table = NT_SUCCESS(status) && depth_table_sound(&said);
	app_log("camera: raw 500 to 1000 is %u, %u, %u, %u, %u, %u mm: %s", said.mm[500], said.mm[600], said.mm[700],
		said.mm[800], said.mm[900], said.mm[1000], own_table ? "a table" : "not a table, so the usual one");
	if (own_table)
		depth_table_lengthen(&said);
	else
		depth_table_usual(&said);
	pthread_mutex_lock(&lock);
	table = said;
	pthread_mutex_unlock(&lock);
	return !stuck;
}

static bool ask_packed(void)
{
	static _Alignas(CACHE_LINE) Block with;
	static Outcome outcome;
	memset(&with, 0, sizeof with);
	// Answered at once, as far as is known; the routine is there in case it isn't.
	with.header = header(PSCAM_PACKED, &outcome);
	with.packed.packed = 1;
	// Refused, the driver spreads the pictures itself, and those are read as well.
	(void)ask(&with, "packed pictures", &outcome, ANSWER_MS);
	return !stuck;
}

// Beside the way to the pictures -------------------------------------------------------------------------------------

static void ask_version(void)
{
	memset(&block, 0, sizeof block);
	block.version.code = PSCAM_VERSION;
	const NTSTATUS status = ask(&block, "the version", NULL, 0);
	if (NT_SUCCESS(status)) {
		major = block.version.major;
		minor = block.version.minor;
	}
	app_log("camera: version %u.%u: %08X %08X %08X %08X %08X", block.version.major, block.version.minor,
		(unsigned)block.words[1], (unsigned)block.words[2], (unsigned)block.words[3], (unsigned)block.words[4],
		(unsigned)block.words[5]);
}

static void ask_registration(void)
{
	// Games ask this of no older sensor.
	if (major < 5 || (major == 5 && minor < 1)) {
		app_log("camera: how the cameras lie is for version 5.1 and later; this sensor's is %u.%u (camera-ask version)",
			(unsigned)major, (unsigned)minor);
		return;
	}
	memset(&block, 0, sizeof block);
	block.registration.code = PSCAM_REGISTRATION;
	(void)ask(&block, "how the cameras lie", NULL, 0);
	const PscamRegistration *const said = &block.registration;
	app_log("camera: %.4f mm of reference, %.6f mm a place, %u wide, shift %u, offset %.4f, %.4f apart", said->distance,
		said->pixel_size, said->width, said->shift, said->offset, said->apart);
	for (uint32_t i = 0; i < 28; i += 7)
		app_log("camera: registration %2u: %08X %08X %08X %08X %08X %08X %08X", (unsigned)i, (unsigned)said->words[i],
			(unsigned)said->words[i + 1], (unsigned)said->words[i + 2], (unsigned)said->words[i + 3],
			(unsigned)said->words[i + 4], (unsigned)said->words[i + 5], (unsigned)said->words[i + 6]);
	app_log("camera: registration 28: %08X", (unsigned)said->words[28]);
}

static void ask_timing(void)
{
	memset(&block, 0, sizeof block);
	block.timing.code = PSCAM_TIMING;
	(void)ask(&block, "the timing", NULL, 0);
	for (uint32_t i = 1; i < 15; i += 7)
		app_log("camera: timing %2u: %u %u %u %u %u %u %u", (unsigned)i, (unsigned)block.words[i],
			(unsigned)block.words[i + 1], (unsigned)block.words[i + 2], (unsigned)block.words[i + 3],
			(unsigned)block.words[i + 4], (unsigned)block.words[i + 5], (unsigned)block.words[i + 6]);
}

static void ask_counts(void)
{
	memset(&block, 0, sizeof block);
	block.counts.code = PSCAM_COUNTS;
	(void)ask(&block, "what became of the pictures", NULL, 0);
	const PscamCounts *const said = &block.counts;
	for (uint32_t i = 0; i < 2; i++)
		app_log("camera: %s: %u begun, %u ended, %u given, %u failed, %u had no request waiting", i == 0 ? "colour" : "depth",
			(unsigned)said->begun[i], (unsigned)said->ended[i], (unsigned)said->given[i], (unsigned)said->failed[i],
			(unsigned)said->no_room[i]);
	app_log("camera: %u packets out of step", (unsigned)said->out_of_step);
	// All of them, as some more are known to tell whether packets come at all.
	for (uint32_t i = 1; i < 40; i += 8)
		app_log("camera: counts at 0x%02X: %u %u %u %u %u %u %u %u", (unsigned)(i * 4), (unsigned)block.words[i],
			(unsigned)block.words[i + 1], (unsigned)block.words[i + 2], (unsigned)block.words[i + 3],
			(unsigned)block.words[i + 4], (unsigned)block.words[i + 5], (unsigned)block.words[i + 6],
			(unsigned)block.words[i + 7]);
}

static void ask_event(void)
{
	memset(&block, 0, sizeof block);
	block.event.code = PSCAM_EVENT;
	// As for the state.
	block.event.event = UINT32_MAX;
	(void)ask(&block, "the last event", NULL, 0);
	app_log("camera: the last event is 0x%08X%s", (unsigned)block.event.event,
		block.event.event == UINT32_MAX ? ", so nothing was written" : "");
}

static void answer_aside(void)
{
	const uint32_t what = __atomic_exchange_n(&aside, CAMERA_ASK_NOTHING, __ATOMIC_ACQ_REL);
	if (stuck) {
		if (what != CAMERA_ASK_NOTHING)
			app_log("camera: %s isn't asked, as a request wasn't finished: start the app again", ask_names[what]);
		return;
	}
	// The first question of a run is how the sensor is, as only that one is marked.
	if (what > CAMERA_ASK_TITLE && !came_back) {
		(void)look_at_sensor(true);
		if (!came_back || stuck) {
			app_log("camera: %s isn't asked, as the state couldn't be", ask_names[what]);
			return;
		}
	}
	switch (what) {
	case CAMERA_ASK_TITLE:
		tell_xam();
		break;
	case CAMERA_ASK_VERSION:
		ask_version();
		break;
	case CAMERA_ASK_REGISTRATION:
		ask_registration();
		break;
	case CAMERA_ASK_TIMING:
		ask_timing();
		break;
	case CAMERA_ASK_COUNTS:
		ask_counts();
		break;
	case CAMERA_ASK_EVENT:
		ask_event();
		break;
	default:
		break;
	}
}

// The pictures -------------------------------------------------------------------------------------------------------

static bool queue(Ring *ring, Slot *slot)
{
	flush(slot->memory, ring->room);
	memset(&slot->read, 0, sizeof slot->read);
	memset(&slot->picture, 0, sizeof slot->picture);
	slot->read.header = header(PSCAM_READ, &slot->outcome);
	slot->read.stream = ring->stream;
	slot->read.buffer = address_of(slot->memory);
	slot->read.bytes = ring->room;
	slot->read.picture = address_of(&slot->picture);
	slot->queued = true;
	const NTSTATUS status = send(&slot->read, ring->name);
	if (status == STATUS_PENDING)
		return true;
	// Refused; or finished at once, which nobody has seen a read do. The routine isn't called for either.
	slot->queued = false;
	result = (uint32_t)status;
	if (ring->seen.failed++ == 0)
		app_log("camera: a request for %s answered 0x%08X at once", ring->name, (unsigned)status);
	return false;
}

static uint32_t waiting(const Ring *ring)
{
	uint32_t count = 0;
	for (uint32_t i = 0; i < SLOTS; i++)
		count += ring->slots[i].queued && !finished(&ring->slots[i].outcome);
	return count;
}

static bool open_ring(Ring *ring)
{
	app_log("camera: asking: %s", ring->name);
	ring->number = 0;
	ring->came_us = clock_us();
	ring->failed_in_row = 0;
	ring->silent = false;
	ring->seen = (CameraStream){ .pictures = 0 };
	for (uint32_t i = 0; i < SLOTS; i++) {
		Slot *const slot = &ring->slots[i];
		// One that the driver kept when the pictures ended still waits for its picture.
		if (slot->queued && !finished(&slot->outcome))
			continue;
		if (!slot->memory)
			slot->memory = MmAllocatePhysicalMemoryEx(0, ring->room, PAGE_READWRITE, 0, UINT32_MAX, 0);
		if (!slot->memory) {
			app_log("camera: no memory for %s", ring->name);
			return false;
		}
		if (!queue(ring, slot))
			return false;
	}
	app_log("camera: %u requests for %s are out", (unsigned)waiting(ring), ring->name);
	return true;
}

static bool move_look(uint32_t from, uint32_t to)
{
	return __atomic_compare_exchange_n(&look_state, &from, to, false, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE);
}

static void give_look(const Ring *ring, const Slot *slot, uint32_t bytes)
{
	if (!move_look(ring->look, LOOK_COPYING))
		return;
	memcpy(look_memory, slot->memory, bytes);
	look_bytes = bytes;
	(void)move_look(LOOK_COPYING, LOOK_READY);
}

// Logs once which way round the pictures come, as far as they tell. The sensor finds each place by the eight to its left in its
// own picture, so the last eight of a row say nothing; as a looking-glass shows it, those are the first.
static void look_at_edges(const uint16_t made[DEPTH_ROWS * DEPTH_COLUMNS])
{
	static uint32_t pictures;
	static uint32_t left;
	static uint32_t right;
	if (pictures >= LATER_PICTURE)
		return;
	for (uint32_t row = 0; row < DEPTH_ROWS; row++) {
		const uint16_t *const at = &made[row * DEPTH_COLUMNS];
		left += (at[0] != 0) + (at[1] != 0);
		right += (at[DEPTH_COLUMNS - 1] != 0) + (at[DEPTH_COLUMNS - 2] != 0);
	}
	if (++pictures < LATER_PICTURE)
		return;
	const uint32_t few = LATER_PICTURE * DEPTH_ROWS * 2 / 50;
	const uint32_t many = LATER_PICTURE * DEPTH_ROWS * 2 / 5;
	app_log("camera: of %u places each, the left edge said something at %u and the right edge at %u: %s",
		(unsigned)(LATER_PICTURE * DEPTH_ROWS * 2), (unsigned)left, (unsigned)right,
		right < few && left > many ? "as the sensor sees the room" :
		left < few && right > many ? "as a looking-glass shows it (camera-turn on turns it round)" : "which way round, they don't tell");
}

static void take_depth(const Slot *slot, uint32_t bytes)
{
	if (bytes != DEPTH_BYTES && bytes != DEPTH_SPREAD_BYTES)
		return;
	static uint16_t made[DEPTH_ROWS * DEPTH_COLUMNS];
	const uint32_t before = clock_us();
	const uint32_t said = depth_shrink(slot->memory, bytes, &table, LEAST, made);
	look_at_edges(made);
	if (__atomic_load_n(&turned, __ATOMIC_ACQUIRE))
		depth_turn(made);
	const uint32_t took = clock_us() - before;
	pthread_mutex_lock(&lock);
	memcpy(small, made, sizeof small);
	small_us = slot->outcome.came_us;
	small_number++;
	shared.said = said;
	shared.work_us = took;
	pthread_mutex_unlock(&lock);
}

// The copy to write next: an empty one, or the oldest, but never the one that is lent. COPIES if nobody wants any.
static uint32_t next_copy(void)
{
	uint32_t next = COPIES;
	pthread_mutex_lock(&lock);
	copies_wanted = copies_wanted && clock_us() - copies_wanted_us < WANTED_US;
	for (uint32_t i = 0; i < COPIES && copies_wanted; i++) {
		if (i == lent)
			continue;
		if (next == COPIES || (copies[next].whole && (!copies[i].whole || (int32_t)(copies[i].came_us - copies[next].came_us) < 0)))
			next = i;
	}
	if (next < COPIES)
		copies[next].whole = false;
	pthread_mutex_unlock(&lock);
	return next;
}

// Keeps a colour picture for whoever wants the player in their own colours.
static void take_colour(const Slot *slot, uint32_t bytes)
{
	const uint32_t next = bytes == PSCAM_BAYER_BYTES ? next_copy() : COPIES;
	if (next == COPIES)
		return;
	Copy *const copy = &copies[next];
	if (!copy->bytes)
		copy->bytes = malloc(PSCAM_BAYER_BYTES);
	if (!copy->bytes)
		return;
	// Nobody else touches one that isn't whole.
	memcpy(copy->bytes, slot->memory, PSCAM_BAYER_BYTES);
	pthread_mutex_lock(&lock);
	copy->came_us = slot->outcome.came_us;
	copy->whole = true;
	pthread_mutex_unlock(&lock);
}

// Whether a picture came after another: by its number, or by its time should the driver number them all alike.
static bool later(const PscamPicture *one, const PscamPicture *other)
{
	if (one->number != other->number)
		return (int32_t)(one->number - other->number) > 0;
	const uint64_t time = (uint64_t)one->time_high << 32 | one->time_low;
	return time > ((uint64_t)other->time_high << 32 | other->time_low);
}

// The newest of `came` pictures.
static void take_picture(Ring *ring, const Slot *slot, uint32_t came)
{
	const PscamPicture *const picture = &slot->picture;
	const uint32_t now = clock_us();
	const uint32_t bytes = slot->outcome.bytes;
	CameraStream *const seen = &ring->seen;
	if (seen->pictures == 0) {
		app_log("camera: the first %s picture: %u bytes after %u ms, number %u, time %u:%u, spare %08X; told on hardware "
			"thread %d, at interrupt level %d, deferred-call flag 0x%08X", ring->name,
			(unsigned)bytes, (unsigned)((now - ring->came_us) / 1000), (unsigned)picture->number,
			(unsigned)picture->time_high, (unsigned)picture->time_low, (unsigned)picture->unused, (int)called_on,
			(int)called_at, (unsigned)called_inside);
		app_check(ring == &depth ? "camera: a depth picture has its size" : "camera: a colour picture has its size",
			bytes == ring->room || (ring == &depth && bytes == DEPTH_BYTES));
		ring->first_us = now;
	} else {
		const uint32_t gap = (now - ring->came_us) / came;
		seen->gap_us = seen->gap_us ? (seen->gap_us * 15 + gap) / 16 : gap;
		const int32_t on = (int32_t)(picture->number - ring->number);
		seen->lost += on > (int32_t)came ? (uint32_t)on - came : 0;
		// Once more, as only two of them tell how its number and its time count.
		if (seen->pictures < LATER_PICTURE && seen->pictures + came >= LATER_PICTURE)
			app_log("camera: %s picture %u came %u ms after the first: number %u, time %u:%u", ring->name,
				(unsigned)(seen->pictures + came), (unsigned)((now - ring->first_us) / 1000), (unsigned)picture->number,
				(unsigned)picture->time_high, (unsigned)picture->time_low);
	}
	ring->came_us = now;
	ring->number = picture->number;
	ring->silent = false;
	ring->failed_in_row = 0;
	again_seconds = AGAIN_SECONDS;
	seen->pictures += came;
	seen->skipped += came - 1;
	seen->bytes = bytes;
	if (bytes <= ring->room)
		give_look(ring, slot, bytes);
	if (ring == &depth)
		take_depth(slot, bytes);
	else
		take_colour(slot, bytes);
}

// Takes up what has come, and asks for as many more. False once a request is refused, or too many come to nothing.
static bool gather(Ring *ring)
{
	bool back[SLOTS] = { false };
	uint32_t came = 0;
	Slot *newest = NULL;
	for (uint32_t i = 0; i < SLOTS; i++) {
		Slot *const slot = &ring->slots[i];
		if (!slot->queued || !finished(&slot->outcome))
			continue;
		slot->queued = false;
		back[i] = true;
		if (!NT_SUCCESS((NTSTATUS)slot->outcome.status)) {
			result = slot->outcome.status;
			ring->failed_in_row++;
			if (ring->seen.failed++ == 0)
				app_log("camera: a request for %s came to 0x%08X", ring->name, (unsigned)slot->outcome.status);
			continue;
		}
		came++;
		if (!newest || later(&slot->picture, &newest->picture))
			newest = slot;
	}
	if (newest)
		take_picture(ring, newest, came);
	if (ring->failed_in_row >= FAILED_MOST) {
		app_log("camera: %u requests for %s in a row came to nothing", (unsigned)ring->failed_in_row, ring->name);
		return false;
	}
	for (uint32_t i = 0; i < SLOTS; i++) {
		if (back[i] && !queue(ring, &ring->slots[i]))
			return false;
	}
	return true;
}

// Whether a stream has said nothing for long, which is logged once.
static bool is_silent(Ring *ring)
{
	if (clock_us() - ring->came_us < SILENT_SECONDS * 1000000u)
		return false;
	if (!ring->silent)
		app_log("camera: no %s picture for %u s, with %u requests out and the sensor's state %u", ring->name,
			(unsigned)SILENT_SECONDS, (unsigned)waiting(ring), (unsigned)device);
	ring->silent = true;
	return true;
}

// Takes up what has come and looks how the sensor is; false once the pictures are over.
static bool look_after(void)
{
	if ((step >= CAMERA_DEPTH && !gather(&depth)) || (step >= CAMERA_COLOUR && !gather(&colour)))
		return false;
	if (step >= CAMERA_DEPTH && depth.seen.pictures >= PROVEN_PICTURES)
		end_trying();
	const double now = clock_seconds();
	if (now >= look_at) {
		if (look_at == 0.0)
			app_log("camera: from here on the state is asked every second, and logged when it changes");
		look_at = now + LOOK_SECONDS;
		(void)look_at_sensor(false);
		others = device == PSCAM_STREAMING ? 0 : others + 1;
		if (others >= OTHER_MOST) {
			app_log("camera: the sensor no longer sends");
			return false;
		}
	}
	// Left as it is, to be looked into, unless the app is to keep at it.
	const bool depth_silent = step >= CAMERA_DEPTH && is_silent(&depth);
	const bool colour_silent = step >= CAMERA_COLOUR && is_silent(&colour);
	return !(depth_silent || colour_silent) || !__atomic_load_n(&keep, __ATOMIC_ACQUIRE);
}

// Waits for the requests that are out; how many still are.
static uint32_t wait_for_requests(uint32_t most_ms)
{
	const double until = clock_seconds() + most_ms / 1000.0;
	uint32_t out;
	while ((out = waiting(&depth) + waiting(&colour)) > 0 && clock_seconds() < until)
		wait_ms(IDLE_MS);
	return out;
}

// Logs what the requests came to that nobody has taken up since the pictures ended.
static void log_returned(const Ring *ring)
{
	for (uint32_t i = 0; i < SLOTS; i++) {
		const Slot *const slot = &ring->slots[i];
		if (slot->queued && finished(&slot->outcome))
			app_log("camera: request %u for %s came back with 0x%08X and %u bytes", (unsigned)i, ring->name,
				(unsigned)slot->outcome.status, (unsigned)slot->outcome.bytes);
	}
}

// Ends the pictures. Games let every request come back before they do that, and what the driver makes of one that still
// waits isn't known: it might keep it, and bring it back into memory that is no longer the app's. So none is made any
// more, and those that are out are waited for first. If one stays out all the same, the sensor goes on sending until the
// app ends, as it does for a game that is left; only an app that is to begin again by itself tries the stop. What is out
// then is the driver's, memory and all, until it brings it back, be it with a picture of the next start.
static void end_pictures(void)
{
	if (started) {
		const bool young = (waiting(&depth) > 0 && depth.seen.pictures == 0) ||
			(waiting(&colour) > 0 && colour.seen.pictures == 0);
		const uint32_t out = wait_for_requests(young ? BACK_FIRST_MS : BACK_MS);
		const bool leave = out > 0 && (called_off() || !__atomic_load_n(&keep, __ATOMIC_ACQUIRE));
		if (out > 0)
			app_log("camera: %u requests haven't come back%s", (unsigned)out,
				leave ? ", so the sensor isn't stopped: the kernel does that once the app ends" : " before the stop");
		// The driver stops only a sensor that is sending.
		if (look_at_sensor(true) && device == PSCAM_STREAMING && !leave) {
			static _Alignas(CACHE_LINE) Block with;
			static Outcome outcome;
			const bool proven = !trying;
			memset(&with, 0, sizeof with);
			with.header = header(PSCAM_STOP, &outcome);
			(void)begin_trying();
			(void)ask(&with, "stop", &outcome, STOP_MS);
			if (!stuck)
				(void)look_at_sensor(true);
			if (!stuck && proven)
				end_trying();
			if (out > 0)
				app_log("camera: %u of them haven't after it", (unsigned)wait_for_requests(BACK_AFTER_MS));
		}
		log_returned(&depth);
		log_returned(&colour);
		app_log("camera: ended after %u depth pictures and %u colour ones; %u and %u lost, %u and %u came to nothing",
			(unsigned)depth.seen.pictures, (unsigned)colour.seen.pictures, (unsigned)depth.seen.lost,
			(unsigned)colour.seen.lost, (unsigned)depth.seen.failed, (unsigned)colour.seen.failed);
	}
	started = false;
	if (!stuck && device != PSCAM_STREAMING && waiting(&depth) + waiting(&colour) == 0)
		end_trying();
}

// The thread ---------------------------------------------------------------------------------------------------------

static bool take_step(CameraStep next)
{
	switch (next) {
	case CAMERA_STATE:
		return wait_for_sensor(PSCAM_READY, PSCAM_STREAMING, READY_MS, false);
	case CAMERA_TITLE:
		// From here on it is more than asking.
		if (!begin_trying())
			return false;
		tell_xam();
		return true;
	case CAMERA_START:
		return ask_start();
	case CAMERA_TABLE:
		return ask_table();
	case CAMERA_PACKED:
		return ask_packed();
	case CAMERA_DEPTH:
		return open_ring(&depth);
	case CAMERA_COLOUR:
		return open_ring(&colour);
	default:
		return false;
	}
}

// A step didn't work, or the pictures are over: the sensor was pulled out, or went to sleep. All is put back, and then
// begun again after a while, or, unless the app is to keep at it, only once it is told to. A sensor that isn't there is
// looked for again and again all the same, as that only reads, and that is said once.
static void begin_again(CameraStep failed, CameraStep wanted)
{
	end_pictures();
	step = CAMERA_OFF;
	if (stuck || called_off())
		return;
	if (failed == CAMERA_STATE && came_back && (looked == STATUS_SUCCESS || says_gone(looked))) {
		if (!quiet)
			app_log("camera: looking for the sensor every %u s", (unsigned)AGAIN_SECONDS);
		quiet = true;
		again_at = clock_seconds() + AGAIN_SECONDS;
		return;
	}
	if (!__atomic_load_n(&keep, __ATOMIC_ACQUIRE)) {
		// Unless it was told to go on meanwhile, be it to the same step.
		pthread_mutex_lock(&lock);
		const bool off = !asked_anew && __atomic_load_n(&goal, __ATOMIC_ACQUIRE) == wanted;
		if (off)
			__atomic_store_n(&goal, CAMERA_OFF, __ATOMIC_RELEASE);
		pthread_mutex_unlock(&lock);
		if (off)
			app_log("camera: off until it is told to go on");
		return;
	}
	app_log("camera: again in %u s", (unsigned)again_seconds);
	again_at = clock_seconds() + again_seconds;
	again_seconds = again_seconds * 2 < AGAIN_SECONDS_MOST ? again_seconds * 2 : AGAIN_SECONDS_MOST;
}

// A ring's counts, without a rate that is over.
static CameraStream counts_of(const Ring *ring)
{
	CameraStream seen = ring->seen;
	if (step < CAMERA_DEPTH || clock_us() - ring->came_us > 1000000)
		seen.gap_us = 0;
	return seen;
}

// Whether the driver may still be at a start or a stop that was given up. If it has come to its end after all, the log
// says when, and what it came to.
static bool is_late(void)
{
	if (given_up && finished(given_up)) {
		app_log("camera: %s has ended after all, %u ms after it was asked for: 0x%08X; called back on hardware thread %d, at "
			"interrupt level %d, deferred-call flag 0x%08X", given_up_name, (unsigned)((clock_us() - given_up_us) / 1000),
			(unsigned)given_up->status, (int)called_on, (int)called_at, (unsigned)called_inside);
		given_up = NULL;
	}
	return given_up != NULL;
}

static void publish(CameraStep wanted)
{
	const bool late = is_late();
	pthread_mutex_lock(&lock);
	shared.known = request != NULL;
	shared.step = step;
	shared.taking = step;
	shared.goal = wanted;
	shared.keep = __atomic_load_n(&keep, __ATOMIC_ACQUIRE);
	shared.told = told;
	shared.stuck = stuck;
	shared.late = late;
	shared.state = device;
	shared.result = result;
	shared.out = waiting(&depth) + waiting(&colour);
	shared.depth = counts_of(&depth);
	shared.colour = counts_of(&colour);
	shared.own_table = own_table;
	shared.turned = __atomic_load_n(&turned, __ATOMIC_ACQUIRE);
	pthread_mutex_unlock(&lock);
}

// What is wanted now, and whether that was asked for since the last time, be it the same again.
static CameraStep read_goal(bool *anew)
{
	pthread_mutex_lock(&lock);
	const CameraStep wanted = (CameraStep)__atomic_load_n(&goal, __ATOMIC_ACQUIRE);
	*anew = asked_anew || wanted != shared.goal;
	asked_anew = false;
	shared.goal = wanted;
	pthread_mutex_unlock(&lock);
	return wanted;
}

static void *work(void *context)
{
	(void)context;
	threads_move(THREAD_CAMERA, "the camera's");
	while (!__atomic_load_n(&stop, __ATOMIC_ACQUIRE)) {
		bool anew;
		const CameraStep wanted = read_goal(&anew);
		answer_aside();
		if (wanted < step || (stuck && step != CAMERA_OFF)) {
			end_pictures();
			step = CAMERA_OFF;
		}
		if (anew) {
			if (wanted == CAMERA_OFF)
				tell_xam_the_end();
			else if (stuck)
				app_log("camera: it stays off, as a request wasn't finished: start the app again");
			again_at = 0.0;
			again_seconds = AGAIN_SECONDS;
			quiet = false;
		}
		if (wanted > step && !stuck && clock_seconds() >= again_at) {
			const CameraStep next = (CameraStep)(step + 1);
			pthread_mutex_lock(&lock);
			shared.taking = next;
			pthread_mutex_unlock(&lock);
			if (take_step(next)) {
				step = next;
				quiet = false;
			} else {
				if (!quiet && !called_off())
					app_log("camera: %s didn't work", step_names[next]);
				begin_again(next, wanted);
			}
			publish(wanted);
			continue;
		}
		publish(wanted);
		wait_ms(IDLE_MS);
		if (step >= CAMERA_START && !look_after())
			begin_again(step, wanted);
	}
	end_pictures();
	tell_xam_the_end();
	step = CAMERA_OFF;
	publish(CAMERA_OFF);
	__atomic_store_n(&ended, 1, __ATOMIC_RELEASE);
	return NULL;
}

// One of a system module's calls by its number, or NULL.
static void *find(const char *module, uint32_t ordinal)
{
	HANDLE from = 0;
	const uint32_t error = XexGetModuleHandle(module, &from);
	if (error != 0) {
		app_log("camera: XexGetModuleHandle(%s) failed: 0x%08X", module, (unsigned)error);
		return NULL;
	}
	void *address = NULL;
	const NTSTATUS status = XexGetProcedureAddress(from, ordinal, &address);
	if (!NT_SUCCESS(status) || !address) {
		app_log("camera: %s has no call 0x%X: 0x%08X", module, (unsigned)ordinal, (unsigned)status);
		return NULL;
	}
	return address;
}

static bool make_event(void)
{
	NTSTATUS status = NtCreateEvent(&event, NULL, SYNCHRONIZATION_EVENT, 0);
	if (!NT_SUCCESS(status)) {
		app_log("camera: NtCreateEvent failed: 0x%08X", (unsigned)status);
		return false;
	}
	status = ObReferenceObjectByHandle(event, 0, &event_object);
	if (!NT_SUCCESS(status)) {
		app_log("camera: ObReferenceObjectByHandle failed: 0x%08X", (unsigned)status);
		return false;
	}
	return true;
}

void camera_marks(bool (*before)(void), void (*after)(void))
{
	tell_before = before;
	tell_after = after;
}

void camera_open(void)
{
	depth_table_usual(&table);
	request = (Request)find("xboxkrnl.exe", PSCAM_ORDINAL);
	message = (Message)find("xam.xex", XAM_MESSAGE);
	app_check("camera: the kernel has the camera's call", request != NULL);
	// 0x8014CA08 in system version 17559, by those who have read it: elsewhere, it isn't the call they describe.
	app_log("camera: the kernel's call is at 0x%08X", (unsigned)address_of((const void *)(uintptr_t)request));
	if (!request || !make_event())
		return;
	running = pthread_create(&thread, NULL, work, NULL) == 0;
	if (!running)
		app_log("camera: pthread_create failed");
}

static void wake(void)
{
	if (running)
		(void)NtSetEvent(event, NULL);
}

void camera_close(void)
{
	if (!running)
		return;
	// A request that never returns mustn't keep the app from ending. And one that was told to rest and still hasn't has
	// had its time already, while the app's own picture moved.
	const bool told_before = __atomic_load_n(&goal, __ATOMIC_ACQUIRE) == CAMERA_OFF && !camera_off();
	const uint32_t most = told_before ? CLOSE_AGAIN_MS : CLOSE_MS;
	__atomic_store_n(&stop, 1, __ATOMIC_RELEASE);
	wake();
	for (uint32_t waited = 0; !__atomic_load_n(&ended, __ATOMIC_ACQUIRE) && waited < most; waited += 10)
		(void)xsdk_thread_sleep(10);
	if (__atomic_load_n(&ended, __ATOMIC_ACQUIRE))
		(void)pthread_join(thread, NULL);
	else
		app_log("camera: a request hasn't returned; its thread is left behind");
	running = false;
}

void camera_go(CameraStep to)
{
	pthread_mutex_lock(&lock);
	__atomic_store_n(&goal, to, __ATOMIC_RELEASE);
	asked_anew = true;
	pthread_mutex_unlock(&lock);
	wake();
}

bool camera_off(void)
{
	if (!running || __atomic_load_n(&ended, __ATOMIC_ACQUIRE))
		return true;
	// A question asked beside it that hasn't come back is as much in the way.
	if (__atomic_load_n(&asking, __ATOMIC_ACQUIRE))
		return false;
	pthread_mutex_lock(&lock);
	const bool off = __atomic_load_n(&goal, __ATOMIC_ACQUIRE) == CAMERA_OFF && shared.goal == CAMERA_OFF &&
		shared.step == CAMERA_OFF && !shared.late;
	pthread_mutex_unlock(&lock);
	return off;
}

bool camera_ask(CameraAsk what)
{
	uint32_t before = CAMERA_ASK_NOTHING;
	const bool taken = __atomic_compare_exchange_n(&aside, &before, what, false, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE);
	wake();
	return taken;
}

void camera_keep(bool on)
{
	__atomic_store_n(&keep, on, __ATOMIC_RELEASE);
}

void camera_turn(bool on)
{
	__atomic_store_n(&turned, on, __ATOMIC_RELEASE);
}

// Where a name is in a list, or `count`.
static uint32_t find_name(const char *const *names, uint32_t count, const char *name)
{
	uint32_t i = 0;
	while (i < count && strcmp(names[i], name) != 0)
		i++;
	return i;
}

bool camera_command(const char *name, const char *value)
{
	const bool on = strcmp(value, "on") == 0;
	if (strcmp(name, "camera-keep") == 0 && (on || strcmp(value, "off") == 0)) {
		camera_keep(on);
		return true;
	}
	if (strcmp(name, "camera-turn") == 0 && (on || strcmp(value, "off") == 0)) {
		camera_turn(on);
		return true;
	}
	const uint32_t to = find_name(step_names, CAMERA_STEPS, value);
	if (strcmp(name, "camera") == 0 && to < CAMERA_STEPS) {
		camera_go((CameraStep)to);
		return true;
	}
	const uint32_t what = find_name(ask_names, CAMERA_ASKS, value);
	if (strcmp(name, "camera-ask") == 0 && what != CAMERA_ASK_NOTHING && what < CAMERA_ASKS)
		return camera_ask((CameraAsk)what);
	return false;
}

void camera_read(CameraState *state)
{
	pthread_mutex_lock(&lock);
	*state = shared;
	pthread_mutex_unlock(&lock);
	// Not what its thread has taken up yet, and not what it was at when it last came round.
	state->goal = (CameraStep)__atomic_load_n(&goal, __ATOMIC_ACQUIRE);
	state->trying = __atomic_load_n(&trying, __ATOMIC_ACQUIRE);
	const bool asks = __atomic_load_n(&asking, __ATOMIC_ACQUIRE) != NULL;
	const uint32_t since = __atomic_load_n(&asking_since, __ATOMIC_ACQUIRE);
	// A request made since the first of these was read may be younger than the clock.
	state->hangs = asks && (int32_t)((uint32_t)clock_seconds() - since) > HANGS_SECONDS;
}

static size_t describe_stream(char *text, size_t bytes, size_t used, const char *name, const CameraStream *stream)
{
	return put_more(text, bytes, used,
		",\"%s\":{\"pictures\":%u,\"lost\":%u,\"skipped\":%u,\"failed\":%u,\"bytes\":%u,\"fps\":%.1f}", name,
		(unsigned)stream->pictures, (unsigned)stream->lost, (unsigned)stream->skipped, (unsigned)stream->failed,
		(unsigned)stream->bytes, stream->gap_us ? 1e6 / stream->gap_us : 0.0);
}

size_t camera_describe(char *text, size_t bytes)
{
	CameraState now;
	camera_read(&now);
	const char *const what = __atomic_load_n(&asking, __ATOMIC_ACQUIRE);
	size_t used = put(text, bytes,
		"\"known\":%s,\"step\":\"%s\",\"taking\":\"%s\",\"goal\":\"%s\",\"asking\":\"%s\",\"hangs\":%s,\"trying\":%s,\"keep\":%s,"
		"\"told\":%s,\"stuck\":%s,\"late\":%s,"
		"\"state\":%d,\"result\":\"%08X\",\"out\":%u,\"own_table\":%s,\"turned\":%s,\"said\":%u,\"work_us\":%u",
		now.known ? "true" : "false", step_names[now.step], step_names[now.taking], step_names[now.goal], what ? what : "",
		now.hangs ? "true" : "false", now.trying ? "true" : "false", now.keep ? "true" : "false", now.told ? "true" : "false",
		now.stuck ? "true" : "false", now.late ? "true" : "false",
		(int)now.state, (unsigned)now.result, (unsigned)now.out, now.own_table ? "true" : "false", now.turned ? "true" : "false",
		(unsigned)now.said, (unsigned)now.work_us);
	used = describe_stream(text, bytes, used, "depth", &now.depth);
	return describe_stream(text, bytes, used, "colour", &now.colour);
}

uint32_t camera_depth(uint16_t to[DEPTH_ROWS * DEPTH_COLUMNS], uint32_t after, uint32_t *came_us)
{
	pthread_mutex_lock(&lock);
	const uint32_t number = small_number;
	if (number != after)
		memcpy(to, small, sizeof small);
	*came_us = small_us;
	pthread_mutex_unlock(&lock);
	return number;
}

const uint8_t *camera_colour(uint32_t came_us)
{
	pthread_mutex_lock(&lock);
	copies_wanted = true;
	copies_wanted_us = clock_us();
	lent = COPIES;
	uint32_t least = APART_US + 1;
	for (uint32_t i = 0; i < COPIES; i++) {
		const uint32_t after = copies[i].came_us - came_us;
		const uint32_t apart = after < UINT32_MAX / 2 ? after : 0 - after;
		// One from before a long pause would seem new again when the clock has gone round.
		copies[i].whole = copies[i].whole && apart < WANTED_US;
		if (copies[i].whole && apart < least) {
			least = apart;
			lent = i;
		}
	}
	const uint8_t *const bytes = lent < COPIES ? copies[lent].bytes : NULL;
	pthread_mutex_unlock(&lock);
	return bytes;
}

void camera_colour_done(void)
{
	pthread_mutex_lock(&lock);
	lent = COPIES;
	pthread_mutex_unlock(&lock);
}

bool camera_look(CameraLook what, uint32_t timeout_ms, const uint8_t **picture, uint32_t *bytes, DepthTable *with)
{
	const uint32_t wanted = what == CAMERA_LOOK_DEPTH ? LOOK_WANTS_DEPTH : LOOK_WANTS_COLOUR;
	if (!look_memory)
		look_memory = malloc(PSCAM_DEPTH_ROOM);
	if (!look_memory || !move_look(LOOK_IDLE, wanted))
		return false;
	for (uint32_t waited = 0; __atomic_load_n(&look_state, __ATOMIC_ACQUIRE) != LOOK_READY; waited += 5) {
		// Out of time, unless the camera's thread has just begun: then it is soon done.
		if (waited >= timeout_ms && move_look(wanted, LOOK_IDLE))
			return false;
		(void)xsdk_thread_sleep(5);
	}
	*picture = look_memory;
	*bytes = look_bytes;
	pthread_mutex_lock(&lock);
	*with = table;
	pthread_mutex_unlock(&lock);
	return true;
}

void camera_look_done(void)
{
	(void)move_look(LOOK_READY, LOOK_IDLE);
}
