#include "ears.h"

#include <math.h>
#include <pthread.h>
#include <string.h>

#include "app_log.h"
#include "claps.h"
#include "clock.h"
#include "flush.h"
#include "put.h"
#include "threads.h"
#include "tune.h"
#include "xsdk/kernel.h"
#include "xsdk/thread.h"

enum {
	// By their numbers among xam.xex's exports: XamVoiceGetMicArrayStatus, which takes nothing, and
	// XamVoiceGetMicArrayAudioEx, which takes a request's block and an event's object, answers at once, and has the event
	// set when the block's buffers are full. By davicarlos/kixenia's reading of system version 17559 (kinect_audio.cc and
	// docs/kixenia/xam/funcoes) and by what games send. Neither was tried on this console before 2026-12-24.
	ARRAY_STATUS = 0x318,
	ARRAY_AUDIO = 0x490,
	NO_MICROPHONES = 2,

	// A piece is 16 ms at 16 kHz: 16-bit samples of the sensor's own mix, 32-bit ones of each microphone.
	SAMPLES = 256,
	MIX_BYTES = SAMPLES * 2,
	MICROPHONE_BYTES = SAMPLES * 4,
	SLOT_BYTES = MIX_BYTES + (EARS_SOUNDS - 1) * MICROPHONE_BYTES,
	SLOTS = 4,
	// What the buffers hold until the system writes them, so that silence isn't taken for it.
	NOBODYS = 0xA5,
	// How far the time that a piece bears goes on from one to the next; and after how many that were lost, a second's worth, the
	// one who waits for claps begins anew.
	TICS = 3,
	LOST_MOST = 60,
	// How many claps are told of in the log, and how many other sharp sounds.
	TOLD_CLAPS = 200,
	TOLD_OTHERS = 60,

	IDLE_MS = 100,
	// How long a piece may take to come. It is 16 ms once sound flows; nobody has said how long until it does.
	LATE_MS = 3000,
	CLOSE_MS = 1000,
};

// The block of a request, in the CPU's own byte order. Zeros but for what is said here.
typedef struct {
	uint32_t bytes;
	uint32_t at[EARS_SOUNDS];
	uint32_t room[EARS_SOUNDS];
	// Written by xam at once: 0 for 16-bit samples, 5 for 32-bit ones.
	uint32_t format[EARS_SOUNDS];
	// Written with the sound: when it was taken, in steps of 256 samples at 48 kHz, and by another clock.
	uint16_t tic;
	uint16_t unused;
	uint32_t time_high, time_low;
	uint32_t unknown[7];
} Request;

_Static_assert(sizeof(Request) == 0x68 && offsetof(Request, format) == 0x2C && offsetof(Request, tic) == 0x40,
	"a request for sound has its shape");
_Static_assert((int)SAMPLES == (int)CLAPS_SAMPLES, "claps are listened for in what comes at a time");

// Without a piece for so long, nothing is heard.
static const double HEARD_SECONDS = 0.5;

typedef struct {
	Request request;
	uint8_t *memory;
	HANDLE event;
	uint32_t object;
	uint32_t asked_us;
	// The system has it, or has finished it and nobody has looked yet.
	bool out;
} Slot;

typedef struct {
	float least, most, mean, loud;
	bool untouched;
} Level;

typedef uint32_t (*Status)(void);
typedef uint32_t (*Audio)(void *request, void *event);

static const char *const step_names[EARS_STEPS] = { "off", "ask", "once", "on" };
static const char *const sound_names[EARS_SOUNDS] = { "the mix", "microphone 1", "microphone 2", "microphone 3",
	"microphone 4" };

static Status array_status;
static Audio array_audio;
static Slot slots[SLOTS];
static bool prepared;
static uint16_t last_tic;
static Claps claps;
static uint32_t told_claps;
static uint32_t told_others;

static pthread_t thread;
static bool running;
static uint32_t stop;
static uint32_t ended;
static uint32_t goal = EARS_OFF;
static uint32_t clapping;

// Guards what the other threads read.
static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
static EarsState shared = { .there = UINT32_MAX, .why = "" };
// When a microphone last gave sound.
static double heard_at;

static bool wanted(EarsStep step)
{
	return !__atomic_load_n(&stop, __ATOMIC_ACQUIRE) && __atomic_load_n(&goal, __ATOMIC_ACQUIRE) == (uint32_t)step;
}

static void set_step(EarsStep step)
{
	pthread_mutex_lock(&lock);
	shared.step = step;
	pthread_mutex_unlock(&lock);
}

static void give_up(const char *why)
{
	app_log("ears: %s; nothing more is asked until the app starts again", why);
	pthread_mutex_lock(&lock);
	shared.stuck = true;
	pthread_mutex_unlock(&lock);
}

// Asking --------------------------------------------------------------------------------------------------------------

static bool prepare(void)
{
	if (prepared)
		return true;
	uint8_t *const memory = MmAllocatePhysicalMemoryEx(0, SLOTS * SLOT_BYTES, PAGE_READWRITE, 0, UINT32_MAX, 0);
	bool good = memory != NULL;
	for (uint32_t i = 0; good && i < SLOTS; i++) {
		slots[i].memory = memory + i * SLOT_BYTES;
		good = NT_SUCCESS(NtCreateEvent(&slots[i].event, NULL, SYNCHRONIZATION_EVENT, 0)) &&
			NT_SUCCESS(ObReferenceObjectByHandle(slots[i].event, 0, &slots[i].object));
	}
	if (!good)
		give_up("no memory or no events for the sound");
	prepared = good;
	return good;
}

// Whether the console says that it has the microphones.
static bool ask_there(void)
{
	// First, so that a console that stands still says why.
	app_log("ears: asking: whether there are microphones");
	const uint32_t there = array_status();
	app_log("ears: the microphones: %u%s", (unsigned)there, there == NO_MICROPHONES ? ", so there are none" : "");
	pthread_mutex_lock(&lock);
	shared.there = there;
	pthread_mutex_unlock(&lock);
	return there != NO_MICROPHONES;
}

// Asks for the next piece of sound. The system has the slot from then on, until its event is set.
static bool ask_for(Slot *slot, bool say)
{
	Request *const request = &slot->request;
	memset(request, 0, sizeof *request);
	memset(slot->memory, NOBODYS, SLOT_BYTES);
	request->bytes = sizeof *request;
	uint32_t at = (uint32_t)(uintptr_t)slot->memory;
	for (uint32_t i = 0; i < EARS_SOUNDS; i++) {
		request->at[i] = at;
		request->room[i] = i == 0 ? MIX_BYTES : MICROPHONE_BYTES;
		at += request->room[i];
	}
	flush(slot->memory, SLOT_BYTES);
	if (say)
		app_log("ears: asking: a piece of sound");
	slot->asked_us = clock_us();
	const uint32_t answer = array_audio(request, (void *)(uintptr_t)slot->object);
	slot->out = !(answer >> 31);
	if (say || !slot->out)
		app_log("ears: a piece of sound: 0x%08X after %u us", (unsigned)answer, (unsigned)(clock_us() - slot->asked_us));
	pthread_mutex_lock(&lock);
	shared.result = answer;
	pthread_mutex_unlock(&lock);
	return slot->out;
}

// Waits for a slot's sound. One that doesn't come in time is the system's for good.
static bool wait_for(Slot *slot)
{
	for (uint32_t waited = 0; waited < LATE_MS; waited += IDLE_MS) {
		const int64_t wait = -(int64_t)IDLE_MS * 10000;
		if (NtWaitForSingleObjectEx(slot->event, USER_MODE, 0, &wait) == STATUS_SUCCESS) {
			slot->out = false;
			return true;
		}
	}
	give_up("a piece of sound hasn't come");
	return false;
}

// Listening -----------------------------------------------------------------------------------------------------------

static double decibels(float square)
{
	return 10.0 * log10((double)square + 1e-12);
}

// One line for each sharp sound, as long as there haven't been too many.
static void tell_of_clap(void)
{
	const bool clap = claps.fate >= CLAPS_ONE;
	if (clap ? told_claps++ >= TOLD_CLAPS : told_others++ >= TOLD_OTHERS)
		return;
	app_log("ears: %s: %.1f dB, %.1f above before and %.1f above the calm, left %.2f and %.2f, low %.1f, %.2f s after the last",
		claps_why(&claps), decibels(claps.loud), decibels(claps.loud) - decibels(claps.before),
		decibels(claps.loud) - decibels(claps.calm), (double)claps.left_soon, (double)claps.left_later, (double)claps.stamp,
		(double)claps.apart);
}

// Hands a piece on to the one who waits for two claps, after those that were lost before it; NULL for one without sound. True
// for two claps.
static bool listen_for_claps(const float *sound, uint32_t lost)
{
	const bool exercise = __atomic_load_n(&clapping, __ATOMIC_ACQUIRE) != 0;
	const uint32_t least = tune(TUNE_CLAP_LEAST);
	claps.over = powf(10.0f, (float)tune(TUNE_CLAP_OVER) / 10.0f);
	claps.least = least < 99 ? powf(10.0f, -(float)least / 10.0f) : 0.0f;
	const uint32_t before = claps.looked_at;
	bool pair = false;
	if (lost > LOST_MOST)
		claps_start(&claps);
	for (uint32_t i = 0; i < lost && lost <= LOST_MOST; i++)
		pair = claps_take(&claps, NULL, exercise) || pair;
	pair = claps_take(&claps, sound, exercise) || pair;
	if (claps.looked_at != before && claps.looked_at > 0)
		tell_of_clap();
	return pair;
}

// How loud one of the sounds is, which goes to `at` as shares of the loudest there can be.
static Level measure(const Slot *slot, uint32_t sound, float at[SAMPLES])
{
	const uint8_t *const memory = slot->memory + (sound ? MIX_BYTES + (sound - 1) * MICROPHONE_BYTES : 0);
	const uint32_t bytes = sound ? MICROPHONE_BYTES : MIX_BYTES;
	Level level = { .least = 1.0f, .most = -1.0f, .untouched = true };
	for (uint32_t i = 0; i < bytes; i++)
		level.untouched = level.untouched && memory[i] == NOBODYS;
	for (uint32_t i = 0; i < SAMPLES; i++) {
		at[i] = sound ? (float)((const int32_t *)(const void *)memory)[i] / 2147483648.0f :
			(float)((const int16_t *)(const void *)memory)[i] / 32768.0f;
		level.least = fminf(level.least, at[i]);
		level.most = fmaxf(level.most, at[i]);
		level.mean += at[i] / SAMPLES;
	}
	float squares = 0.0f;
	for (uint32_t i = 0; i < SAMPLES; i++)
		squares += (at[i] - level.mean) * (at[i] - level.mean) / SAMPLES;
	level.loud = sqrtf(squares);
	return level;
}

static void take(const Slot *slot, bool say)
{
	const Request *const request = &slot->request;
	const uint32_t took = clock_us() - slot->asked_us;
	Level levels[EARS_SOUNDS];
	// The first microphone that gives sound is the one that claps are heard by.
	static float sounds[EARS_SOUNDS][SAMPLES];
	const float *heard = NULL;
	for (uint32_t i = 0; i < EARS_SOUNDS; i++) {
		levels[i] = measure(slot, i, sounds[i]);
		if (i > 0 && !heard && !levels[i].untouched && levels[i].most > levels[i].least)
			heard = sounds[i];
	}
	const uint16_t on = (uint16_t)(request->tic - last_tic);
	const uint32_t lost = shared.pieces > 0 && on > TICS ? on / TICS - 1u : 0;
	last_tic = request->tic;
	const bool pair = listen_for_claps(heard, lost);
	const double now = clock_seconds();
	pthread_mutex_lock(&lock);
	shared.lost += lost;
	shared.pieces++;
	shared.took_us = took;
	shared.why = claps_why(&claps);
	if (heard)
		heard_at = now;
	if (pair) {
		shared.pairs++;
		shared.pair_at = now - (double)claps.ago;
	}
	for (uint32_t i = 0; i < EARS_SOUNDS; i++) {
		const float peak = fmaxf(levels[i].most - levels[i].mean, levels[i].mean - levels[i].least);
		shared.loud[i] += ((levels[i].untouched ? 0.0f : levels[i].loud) - shared.loud[i]) * 0.1f;
		shared.peak[i] = fmaxf(shared.peak[i] * 0.98f, levels[i].untouched ? 0.0f : peak);
	}
	pthread_mutex_unlock(&lock);
	if (!say)
		return;
	app_log("ears: a piece came after %u us: tic %u, time %08X:%08X, formats %u %u %u %u %u", (unsigned)took,
		(unsigned)request->tic, (unsigned)request->time_high, (unsigned)request->time_low, (unsigned)request->format[0],
		(unsigned)request->format[1], (unsigned)request->format[2], (unsigned)request->format[3],
		(unsigned)request->format[4]);
	for (uint32_t i = 0; i < EARS_SOUNDS; i++)
		app_log("ears: %s: %s, from %.5f to %.5f, mean %.5f, loud %.6f", sound_names[i],
			levels[i].untouched ? "not written" : "written", (double)levels[i].least, (double)levels[i].most,
			(double)levels[i].mean, (double)levels[i].loud);
	app_check("ears: the Kinect's microphones give sound", heard != NULL);
}

// The thread ----------------------------------------------------------------------------------------------------------

// One piece, or one after another for as long as that is wanted.
static void listen(EarsStep step)
{
	const uint32_t most = step == EARS_ONCE ? 1 : SLOTS;
	claps_start(&claps);
	pthread_mutex_lock(&lock);
	shared.pieces = 0;
	shared.lost = 0;
	shared.why = claps_why(&claps);
	pthread_mutex_unlock(&lock);
	uint32_t out = 0;
	while (out < most && ask_for(&slots[out], out == 0))
		out++;
	bool going = out == most;
	// The slots come back in the order they went; whatever is out when it ends is still waited for.
	for (uint32_t i = 0; out > 0; i = (i + 1) % most) {
		if (!wait_for(&slots[i]))
			return;
		out--;
		take(&slots[i], shared.pieces == 0);
		going = going && step == EARS_ON && wanted(step) && ask_for(&slots[i], false);
		out += going;
	}
	app_log("ears: %u pieces came, %u were lost between them; %u times two claps since the app began", (unsigned)shared.pieces,
		(unsigned)shared.lost, (unsigned)shared.pairs);
}

static void *work(void *context)
{
	(void)context;
	threads_move(THREAD_SENSOR, "the ears'");
	while (!__atomic_load_n(&stop, __ATOMIC_ACQUIRE)) {
		uint32_t step = __atomic_load_n(&goal, __ATOMIC_ACQUIRE);
		if (step != EARS_OFF && !shared.stuck) {
			set_step((EarsStep)step);
			if (ask_there() && step >= EARS_ONCE && prepare())
				listen((EarsStep)step);
			set_step(EARS_OFF);
			// Done, or refused: nothing is asked twice for one command, unless there has been another meanwhile.
			(void)__atomic_compare_exchange_n(&goal, &step, EARS_OFF, false, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE);
		}
		(void)xsdk_thread_sleep(IDLE_MS);
	}
	__atomic_store_n(&ended, 1, __ATOMIC_RELEASE);
	return NULL;
}

static void *find(HANDLE xam, uint32_t ordinal, const char *name)
{
	void *address = NULL;
	const NTSTATUS status = XexGetProcedureAddress(xam, ordinal, &address);
	if (!NT_SUCCESS(status) || !address) {
		app_log("ears: xam has no %s: 0x%08X", name, (unsigned)status);
		return NULL;
	}
	return address;
}

void ears_open(void)
{
	HANDLE xam = 0;
	const uint32_t error = XexGetModuleHandle("xam.xex", &xam);
	if (error != 0) {
		app_log("ears: XexGetModuleHandle(xam.xex) failed: 0x%08X", (unsigned)error);
		return;
	}
	array_status = (Status)find(xam, ARRAY_STATUS, "XamVoiceGetMicArrayStatus");
	array_audio = (Audio)find(xam, ARRAY_AUDIO, "XamVoiceGetMicArrayAudioEx");
	shared.known = array_status && array_audio;
	app_check("ears: xam has the microphones' calls", shared.known);
	running = shared.known && pthread_create(&thread, NULL, work, NULL) == 0;
	if (shared.known && !running)
		app_log("ears: pthread_create failed");
}

void ears_close(void)
{
	if (!running)
		return;
	__atomic_store_n(&stop, 1, __ATOMIC_RELEASE);
	for (uint32_t waited = 0; !__atomic_load_n(&ended, __ATOMIC_ACQUIRE) && waited < CLOSE_MS; waited += 10)
		(void)xsdk_thread_sleep(10);
	if (__atomic_load_n(&ended, __ATOMIC_ACQUIRE))
		(void)pthread_join(thread, NULL);
	else
		app_log("ears: the sound asked for hasn't come; the thread is left behind");
	running = false;
}

void ears_go(EarsStep to)
{
	__atomic_store_n(&goal, to, __ATOMIC_RELEASE);
}

void ears_clapping(bool on)
{
	__atomic_store_n(&clapping, on, __ATOMIC_RELEASE);
}

bool ears_command(const char *name, const char *value)
{
	if (strcmp(name, "ears") != 0)
		return false;
	for (uint32_t i = 0; i < EARS_STEPS; i++) {
		if (strcmp(value, step_names[i]) == 0) {
			ears_go((EarsStep)i);
			return true;
		}
	}
	return false;
}

void ears_read(EarsState *state)
{
	pthread_mutex_lock(&lock);
	*state = shared;
	const double heard = heard_at;
	pthread_mutex_unlock(&lock);
	state->goal = (EarsStep)__atomic_load_n(&goal, __ATOMIC_ACQUIRE);
	state->hears = state->step == EARS_ON && heard > 0.0 && clock_seconds() - heard < HEARD_SECONDS;
}

size_t ears_describe(char *text, size_t bytes)
{
	EarsState now;
	ears_read(&now);
	size_t used = put(text, bytes,
		"\"known\":%s,\"goal\":\"%s\",\"step\":\"%s\",\"there\":%d,\"result\":\"%08X\",\"stuck\":%s,\"pieces\":%u,"
		"\"lost\":%u,\"took_us\":%u,\"loud\":[",
		now.known ? "true" : "false", step_names[now.goal], step_names[now.step], (int)now.there, (unsigned)now.result,
		now.stuck ? "true" : "false", (unsigned)now.pieces, (unsigned)now.lost, (unsigned)now.took_us);
	for (uint32_t i = 0; i < EARS_SOUNDS; i++)
		used = put_more(text, bytes, used, "%s%.5f", i ? "," : "", (double)now.loud[i]);
	used = put_more(text, bytes, used, "],\"peak\":[");
	for (uint32_t i = 0; i < EARS_SOUNDS; i++)
		used = put_more(text, bytes, used, "%s%.5f", i ? "," : "", (double)now.peak[i]);
	return put_more(text, bytes, used, "],\"hears\":%s,\"pairs\":%u,\"why\":\"%s\"", now.hears ? "true" : "false",
		(unsigned)now.pairs, now.why);
}
