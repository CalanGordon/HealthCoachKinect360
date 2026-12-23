#include "sensor.h"

#include <pthread.h>
#include <stdlib.h>
#include <string.h>

#include "aim.h"
#include "app_log.h"
#include "clock.h"
#include "put.h"
#include "threads.h"
#include "thud.h"
#include "tune.h"
#include "xsdk/kernel.h"
#include "xsdk/thread.h"

// The calls' shapes are xenia-canary's (src/xenia/kernel/xam/xam_nui.cc, src/xenia/kernel/nui.h, branch
// canary_experimental, read 2026-12-23), each answered by this console, kernel 2.0.17559.0, the same day.
enum {
	GET_STATUS = 0x885,
	IS_READY = 0x890,
	TILT_STATUS = 0x870,
	GET_ANGLE = 0x881,
	// Takes the angle as a whole number, degrees above level, and nothing else; 0x10000000 if all is well. By
	// davicarlos/kixenia's reading of this system version (docs/kixenia/xam/funcoes) and by what 35 games were seen to send.
	// Not tried on this console before 2026-12-24, so it is made only when somebody asks for it.
	SET_ANGLE = 0x880,
	// More than any of them writes.
	SCRATCH_WORDS = 64,
	// X_NUI_TILT_STATUS: its size, then where its gravity vector and flags lie.
	TILT_BYTES = 0x50,
	TILT_GRAVITY_WORD = 8,
	TILT_FLAGS_WORD = 11,
	SAMPLES = 8192,
	STRAYS = 256,
	IDLE_MS = 50,
};

// "XtSs", which XamNuiCameraTiltGetStatus wants in its buffer's second word.
static const uint32_t TILT_SIGNATURE = 0x58745373;
static const double STATUS_SECONDS = 0.5;
// How long the head may take to turn, and the angle's averages to follow it; and how near it has to come, degrees.
static const double TURN_SECONDS = 4.0;
enum { TURNED_WITHIN = 3 };

// XAM answers with an HRESULT, which failed only if its top bit is set: this console's tilt calls answer 0x10000000 when
// all is well.
static bool succeeded(uint32_t result)
{
	return (int32_t)result >= 0;
}

// Each takes at most two arguments; the rest go in as zeros, which a function taking fewer ignores.
typedef uint32_t (*Call)(uintptr_t first, uintptr_t second, uintptr_t third, uintptr_t fourth);

typedef struct {
	uint32_t at_ms;
	int16_t gravity[3];
	uint16_t took_us;
} Sample;

static Call get_status;
static Call is_ready;
static Call tilt_status;
static Call get_angle;
static Call set_angle;

// Guards what the other threads read.
static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
static SensorState shared;
static Sample samples[SAMPLES];
static uint32_t sample_count;
static Aim aim;
static Thud thud;
static float strays[STRAYS];
static uint32_t strayed;

static pthread_t thread;
static bool running;
static volatile uint32_t stop;
static volatile uint32_t ended;
static double started;

static Call find(HANDLE xam, uint32_t ordinal, const char *name)
{
	void *address = NULL;
	const NTSTATUS status = XexGetProcedureAddress(xam, ordinal, &address);
	if (!NT_SUCCESS(status) || !address) {
		app_log("sensor: XAM has no %s: 0x%08X", name, (unsigned)status);
		return NULL;
	}
	return (Call)address;
}

static bool find_calls(void)
{
	HANDLE xam = 0;
	const uint32_t error = XexGetModuleHandle("xam.xex", &xam);
	if (error != 0) {
		app_log("sensor: XexGetModuleHandle(xam.xex) failed: 0x%08X", (unsigned)error);
		return false;
	}
	get_status = find(xam, GET_STATUS, "XamNuiGetDeviceStatus");
	is_ready = find(xam, IS_READY, "XamNuiIsDeviceReady");
	tilt_status = find(xam, TILT_STATUS, "XamNuiCameraTiltGetStatus");
	get_angle = find(xam, GET_ANGLE, "XamNuiCameraElevationGetAngle");
	set_angle = find(xam, SET_ANGLE, "XamNuiCameraElevationSetAngle");
	return get_status && is_ready && tilt_status && get_angle;
}

// Whether the sensor is there; the camera's status is 0 once it is, and 0xC000009D while it isn't.
static bool ask_status(void)
{
	static uint32_t words[SCRATCH_WORDS];
	memset(words, 0, sizeof words);
	const uint32_t result = get_status((uintptr_t)words, 0, 0, 0);
	// It takes no argument by xenia-canary; it gets memory to write to in case it does, as when this console answered it.
	static uint32_t spare[SCRATCH_WORDS];
	const bool ready = is_ready((uintptr_t)spare, 0, 0, 0) != 0;
	const bool plugged = result == 0 && words[0] == 0;
	static uint32_t angle[SCRATCH_WORDS];
	static uint32_t moving[SCRATCH_WORDS];
	const bool have_angle = plugged && succeeded(get_angle((uintptr_t)angle, (uintptr_t)moving, 0, 0));
	pthread_mutex_lock(&lock);
	const bool changed = !shared.known || shared.plugged != plugged || shared.ready != ready;
	if (shared.known && shared.plugged != plugged)
		shared.plug_changes++;
	shared.known = true;
	shared.plugged = plugged;
	shared.ready = ready;
	shared.camera_status = words[0];
	shared.tilt_status = words[1];
	shared.microphone_status = words[2];
	shared.bits = words[3];
	if (have_angle)
		shared.angle = (int32_t)angle[0];
	pthread_mutex_unlock(&lock);
	if (changed)
		app_log("sensor: %s, %s; status 0x%08X: camera %08X, tilt %08X, microphones %08X, bits %08X",
			plugged ? "plugged in" : "not plugged in", ready ? "ready" : "not ready", (unsigned)result,
			(unsigned)words[0], (unsigned)words[1], (unsigned)words[2], (unsigned)words[3]);
	return plugged;
}

static void ask_tilt(void)
{
	static uint32_t words[SCRATCH_WORDS];
	memset(words, 0, sizeof words);
	words[0] = TILT_BYTES;
	words[1] = TILT_SIGNATURE;
	const uint32_t before = clock_us();
	const uint32_t result = tilt_status((uintptr_t)words, 0, 0, 0);
	const uint32_t took = clock_us() - before;
	static bool asked;
	const bool good = succeeded(result);
	if (!asked)
		app_check("sensor: the accelerometer answers", good);
	if (!asked || result != shared.tilt_result)
		app_log("sensor: XamNuiCameraTiltGetStatus gave 0x%08X", (unsigned)result);
	asked = true;
	pthread_mutex_lock(&lock);
	shared.tilt_result = result;
	pthread_mutex_unlock(&lock);
	if (!good)
		return;
	int32_t gravity[3];
	for (uint32_t i = 0; i < 3; i++)
		gravity[i] = (int32_t)words[TILT_GRAVITY_WORD + i];
	pthread_mutex_lock(&lock);
	int32_t step = 0;
	for (uint32_t i = 0; i < 3; i++)
		step += abs(gravity[i] - shared.gravity[i]);
	if (shared.reads == 0)
		step = 0;
	shared.reads++;
	shared.changes += step != 0;
	shared.shake += ((float)step - shared.shake) * 0.1f;
	memcpy(shared.gravity, gravity, sizeof shared.gravity);
	if (thud_add(&thud, gravity, clock_seconds()))
		shared.thud_at_ms = (uint32_t)((clock_seconds() - started) * 1000.0);
	shared.thuds = thud.count;
	shared.stray = thud.stray;
	shared.threshold = thud.threshold;
	shared.strength = thud.strength;
	strays[strayed++ % STRAYS] = thud.stray;
	shared.motor_flags = words[TILT_FLAGS_WORD];
	shared.read_us = took;
	if (took > shared.slowest_us)
		shared.slowest_us = took;
	Sample *const sample = &samples[sample_count % SAMPLES];
	*sample = (Sample){ .at_ms = (uint32_t)((clock_seconds() - started) * 1000.0),
		.gravity = { (int16_t)gravity[0], (int16_t)gravity[1], (int16_t)gravity[2] },
		.took_us = (uint16_t)(took < UINT16_MAX ? took : UINT16_MAX) };
	sample_count++;
	pthread_mutex_unlock(&lock);
}

// Turns the head if somebody has asked for it, and sees later whether it got there.
static void turn_head(double now)
{
	static int32_t to;
	static double look_at;
	int32_t degrees = 0;
	pthread_mutex_lock(&lock);
	const bool due = aim_due(&aim, now, &degrees);
	const int32_t is = shared.angle;
	pthread_mutex_unlock(&lock);
	if (due && set_angle) {
		// First, so that a console that stands still says why.
		app_log("sensor: asking: the motor, from %d to %d degrees", (int)is, (int)degrees);
		const uint32_t before = clock_us();
		const uint32_t result = set_angle((uintptr_t)(intptr_t)degrees, 0, 0, 0);
		app_log("sensor: the motor: 0x%08X after %u us", (unsigned)result, (unsigned)(clock_us() - before));
		to = degrees;
		look_at = succeeded(result) ? now + TURN_SECONDS : 0.0;
	} else if (look_at > 0.0 && now >= look_at) {
		look_at = 0.0;
		app_check("sensor: the motor turns its head to where it is asked to", abs(is - to) <= TURNED_WITHIN);
		app_log("sensor: the head looks %d degrees up, and was to look %d", (int)is, (int)to);
	}
}

static void *watch(void *context)
{
	(void)context;
	threads_move(THREAD_SENSOR, "the sensor's");
	double status_at = 0.0;
	double tilt_at = 0.0;
	bool plugged = false;
	while (!stop) {
		double now = clock_seconds();
		if (now >= status_at) {
			plugged = ask_status();
			status_at = now + STATUS_SECONDS;
		}
		const uint32_t hz = tune(TUNE_TILT_HZ);
		if (plugged && hz > 0 && now >= tilt_at) {
			ask_tilt();
			// On time where it can be; a reading missed isn't made up for.
			tilt_at += 1.0 / hz;
			if (tilt_at < now)
				tilt_at = now + 1.0 / hz;
		}
		if (plugged)
			turn_head(now);
		now = clock_seconds();
		double wait_ms = (plugged && hz > 0 && tilt_at < status_at ? tilt_at - now : status_at - now) * 1000.0;
		if (wait_ms > IDLE_MS)
			wait_ms = IDLE_MS;
		// A sleep lasts up to a millisecond longer than asked (xsdk:docs/PITFALLS.md).
		(void)xsdk_thread_sleep(wait_ms > 2.0 ? (uint32_t)wait_ms - 1 : 1);
	}
	ended = 1;
	return NULL;
}

void sensor_start(void)
{
	started = clock_seconds();
	const bool found = find_calls();
	app_check("sensor: XAM has the four Kinect calls the app makes", found);
	if (!found)
		return;
	running = pthread_create(&thread, NULL, watch, NULL) == 0;
	if (!running)
		app_log("sensor: pthread_create failed");
}

void sensor_stop(void)
{
	if (!running)
		return;
	stop = 1;
	// A call that never returns mustn't keep the app from ending.
	for (uint32_t waited = 0; !ended && waited < 1000; waited += 10)
		(void)xsdk_thread_sleep(10);
	if (ended)
		(void)pthread_join(thread, NULL);
	else
		app_log("sensor: a call to XAM hasn't returned; its thread is left behind");
	running = false;
	SensorState state;
	sensor_read(&state);
	app_log("sensor: %u readings, %u of them new, the slowest %u us; plugged in or out %u times", (unsigned)state.reads,
		(unsigned)state.changes, (unsigned)state.slowest_us, (unsigned)state.plug_changes);
}

void sensor_read(SensorState *state)
{
	pthread_mutex_lock(&lock);
	*state = shared;
	pthread_mutex_unlock(&lock);
}

void sensor_look(int32_t degrees)
{
	pthread_mutex_lock(&lock);
	aim_at(&aim, degrees);
	pthread_mutex_unlock(&lock);
}

bool sensor_command(const char *name, const char *value)
{
	char *end;
	const long degrees = strtol(value, &end, 10);
	if (strcmp(name, "tilt") != 0 || end == value || *end || degrees < AIM_LEAST || degrees > AIM_MOST)
		return false;
	sensor_look((int32_t)degrees);
	return true;
}

uint32_t sensor_strays(float *to, uint32_t most)
{
	pthread_mutex_lock(&lock);
	uint32_t count = strayed < STRAYS ? strayed : STRAYS;
	count = count < most ? count : most;
	for (uint32_t i = 0; i < count; i++)
		to[i] = strays[(strayed - count + i) % STRAYS];
	pthread_mutex_unlock(&lock);
	return count;
}

size_t sensor_trace(char *text, size_t bytes, uint32_t since_ms)
{
	size_t used = put(text, bytes, "ms,x,y,z,us\n");
	pthread_mutex_lock(&lock);
	const uint32_t count = sample_count;
	const uint32_t first = count > SAMPLES ? count - SAMPLES : 0;
	for (uint32_t i = first; i < count; i++) {
		const Sample *const sample = &samples[i % SAMPLES];
		if (sample->at_ms > since_ms && used + 64 < bytes)
			used = put_more(text, bytes, used, "%u,%d,%d,%d,%u\n", (unsigned)sample->at_ms, sample->gravity[0],
				sample->gravity[1], sample->gravity[2], (unsigned)sample->took_us);
	}
	pthread_mutex_unlock(&lock);
	return used;
}
