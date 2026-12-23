#include "camera.h"

#include <pthread.h>
#include <stdlib.h>
#include <string.h>

#include "app_log.h"
#include "clock.h"
#include "pscam.h"
#include "put.h"
#include "threads.h"
#include "xsdk/kernel.h"
#include "xsdk/thread.h"

enum {
	// As many requests as games keep waiting for each kind of picture.
	SLOTS = 4,
	COLOUR_ROOM = PSCAM_BAYER_BYTES,
	// A request is finished within a frame or two; one that takes this long never will be.
	ANSWER_MS = 5000,
	STOP_MS = 2000,
	IDLE_MS = 100,
	READY_TRIES = 40,
	READY_MS = 250,
	// After a step that failed: twice as long each time in a row.
	AGAIN_SECONDS = 2,
	AGAIN_SECONDS_MOST = 64,
	CACHE_LINE = 128,
	// The fewest of a small place's sixteen that must say something.
	LEAST = 6,
};

typedef NTSTATUS (*Request)(void *block);

// What a request that is finished later came to, as the kernel's call of on_finished leaves it.
typedef struct {
	volatile uint32_t status;
	volatile uint32_t bytes;
	volatile uint32_t finished;
} Outcome;

typedef struct {
	_Alignas(CACHE_LINE) PscamRead read;
	uint32_t spare[4];
	PscamPicture picture;
	Outcome outcome;
	uint8_t *memory;
	bool queued;
} Slot;

typedef struct {
	const char *name;
	uint32_t stream;
	uint32_t room;
	Slot slots[SLOTS];
	uint32_t number;
	uint32_t came_us;
	CameraStream seen;
} Ring;

static const char *const step_names[CAMERA_STEPS] = { "off", "state", "start", "table", "packed", "version",
	"registration", "timing", "depth", "colour" };

static Request request;
static HANDLE event;
static uint32_t event_object;

static pthread_t thread;
static bool running;
static uint32_t stop;
static uint32_t ended;
static uint32_t goal = CAMERA_OFF;

// The camera's thread's own.
static CameraStep step;
static bool started;
static bool stuck;
static uint32_t device;
static uint32_t result;
static bool own_table;
static double again_at;
static uint32_t again_seconds = AGAIN_SECONDS;
static Ring depth = { .name = "depth", .stream = PSCAM_DEPTH, .room = PSCAM_DEPTH_ROOM };
static Ring colour = { .name = "colour", .stream = PSCAM_COLOUR, .room = COLOUR_ROOM };

// Guards what the other threads read.
static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
static CameraState shared;
static DepthTable table;
static uint16_t small[DEPTH_ROWS * DEPTH_COLUMNS];
static uint32_t small_number;

enum { LOOK_IDLE, LOOK_WANTED, LOOK_READY };
static uint32_t look_state = LOOK_IDLE;
static CameraLook look_what;
static uint8_t *look_memory;
static uint32_t look_bytes;

static uint32_t address_of(const volatile void *memory)
{
	return (uint32_t)(uintptr_t)memory;
}

// The kernel calls this wherever it finishes a request, perhaps in an interrupt: whole numbers only, and nothing that
// waits (xsdk:docs/GUIDE.md, "Input and audio through the kernel").
static void on_finished(const PscamHeader *block, uint32_t status, uint32_t bytes)
{
	Outcome *const outcome = (Outcome *)(uintptr_t)block->context;
	outcome->status = status;
	outcome->bytes = bytes;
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

static PscamHeader header(uint32_t code, Outcome *outcome)
{
	*outcome = (Outcome){ .finished = 0 };
	return (PscamHeader){ .code = code,
		.context = address_of(outcome),
		.routine = (uint32_t)(uintptr_t)on_finished };
}

// Makes a request and waits for its end where that comes later; what it came to.
static NTSTATUS ask(void *block, const char *what, Outcome *later, uint32_t most_ms)
{
	app_log("camera: asking: %s", what);
	const uint32_t before = clock_us();
	NTSTATUS status = request(block);
	const uint32_t took = clock_us() - before;
	const NTSTATUS first = status;
	if (status == STATUS_PENDING && later) {
		const double until = clock_seconds() + most_ms / 1000.0;
		while (!finished(later) && clock_seconds() < until)
			wait_ms(IDLE_MS);
		if (!finished(later)) {
			app_log("camera: %s: never finished; no more requests", what);
			stuck = true;
			result = STATUS_PENDING;
			return STATUS_IO_TIMEOUT;
		}
		status = (NTSTATUS)later->status;
	}
	result = (uint32_t)status;
	app_log("camera: %s: 0x%08X, 0x%08X in the end, %u us, then %u ms", what, (unsigned)first, (unsigned)status,
		(unsigned)took, (unsigned)((clock_us() - before - took) / 1000));
	return status;
}

// The steps ----------------------------------------------------------------------------------------------------------

static bool ask_state(void)
{
	for (uint32_t i = 0; i < READY_TRIES && !__atomic_load_n(&stop, __ATOMIC_ACQUIRE); i++) {
		static _Alignas(CACHE_LINE) PscamState block;
		memset(&block, 0, sizeof block);
		block.code = PSCAM_STATE;
		if (i == 0)
			app_log("camera: asking: the state");
		const NTSTATUS status = request(&block);
		const uint32_t before = device;
		device = block.state;
		result = (uint32_t)status;
		if (i == 0 || device != before)
			app_log("camera: the state: 0x%08X, %u; %08X %08X", (unsigned)status, (unsigned)block.state,
				(unsigned)block.spare[0], (unsigned)block.spare[1]);
		if (!NT_SUCCESS(status))
			return false;
		if (device == PSCAM_READY || device == PSCAM_STREAMING)
			return true;
		if (device != PSCAM_WAITING)
			return false;
		wait_ms(READY_MS);
	}
	return false;
}

static bool ask_start(void)
{
	static _Alignas(CACHE_LINE) PscamStart block;
	static Outcome outcome;
	memset(&block, 0, sizeof block);
	block.header = header(PSCAM_START, &outcome);
	block.colour = PSCAM_COLOUR_BAYER;
	started = true;
	return NT_SUCCESS(ask(&block, "start", &outcome, ANSWER_MS)) && ask_state();
}

static bool ask_table(void)
{
	static _Alignas(CACHE_LINE) uint16_t entries[PSCAM_TABLE_ENTRIES];
	static _Alignas(CACHE_LINE) PscamDepthTable block;
	memset(entries, 0, sizeof entries);
	block = (PscamDepthTable){ .code = PSCAM_DEPTH_TABLE,
		.mode = 1,
		.table = address_of(entries),
		.entries = PSCAM_TABLE_ENTRIES };
	const NTSTATUS status = ask(&block, "the table of distances", NULL, 0);
	static DepthTable said;
	memcpy(said.mm, entries, sizeof said.mm);
	own_table = NT_SUCCESS(status) && depth_table_sound(&said);
	app_log("camera: raw 500 to 1000 is %u, %u, %u, %u, %u, %u mm: %s", said.mm[500], said.mm[600], said.mm[700],
		said.mm[800], said.mm[900], said.mm[1000], own_table ? "a table" : "not a table, so the usual one");
	if (own_table) {
		pthread_mutex_lock(&lock);
		table = said;
		pthread_mutex_unlock(&lock);
	}
	return NT_SUCCESS(status);
}

static bool ask_packed(void)
{
	static _Alignas(CACHE_LINE) PscamPacked block;
	static Outcome outcome;
	memset(&block, 0, sizeof block);
	// Answered at once, as far as is known; the routine is there in case it isn't.
	block.header = header(PSCAM_PACKED, &outcome);
	block.packed = 1;
	return NT_SUCCESS(ask(&block, "packed pictures", &outcome, ANSWER_MS));
}

static bool ask_version(void)
{
	static _Alignas(CACHE_LINE) PscamVersion block;
	memset(&block, 0, sizeof block);
	block.code = PSCAM_VERSION;
	const NTSTATUS status = ask(&block, "the version", NULL, 0);
	app_log("camera: version %u.%u", block.major, block.minor);
	return NT_SUCCESS(status);
}

static bool ask_registration(void)
{
	static _Alignas(CACHE_LINE) PscamRegistration block;
	memset(&block, 0, sizeof block);
	block.code = PSCAM_REGISTRATION;
	const NTSTATUS status = ask(&block, "how the cameras lie", NULL, 0);
	app_log("camera: %.4f mm of reference, %.6f mm a place, %u wide, shift %u, offset %.4f, %.4f apart", block.distance,
		block.pixel_size, block.width, block.shift, block.offset, block.apart);
	return NT_SUCCESS(status);
}

static bool ask_timing(void)
{
	static _Alignas(CACHE_LINE) PscamTiming block;
	memset(&block, 0, sizeof block);
	block.code = PSCAM_TIMING;
	const NTSTATUS status = ask(&block, "the timing", NULL, 0);
	app_log("camera: depth every %u us, colour every %u us, sync %u", (unsigned)block.depth_period,
		(unsigned)block.colour_period, (unsigned)block.sync);
	return NT_SUCCESS(status);
}

// The pictures -------------------------------------------------------------------------------------------------------

// Nothing of a picture's memory may be waiting in the CPU's cache once the driver writes it.
static void flush(const uint8_t *memory, uint32_t bytes)
{
	for (uint32_t i = 0; i < bytes; i += CACHE_LINE)
		__asm__ volatile("dcbf 0, %0" ::"r"(memory + i) : "memory");
	__asm__ volatile("sync" ::: "memory");
}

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
	const NTSTATUS status = request(&slot->read);
	if (status == STATUS_PENDING)
		return true;
	// Finished at once, or refused: the routine isn't called for either.
	if (ring->seen.failed == 0 || NT_SUCCESS(status))
		app_log("camera: a request for %s answered 0x%08X at once", ring->name, (unsigned)status);
	result = (uint32_t)status;
	slot->queued = false;
	if (!NT_SUCCESS(status))
		ring->seen.failed++;
	return NT_SUCCESS(status);
}

static bool open_ring(Ring *ring)
{
	app_log("camera: asking: %s", ring->name);
	ring->number = 0;
	ring->came_us = clock_us();
	for (uint32_t i = 0; i < SLOTS; i++) {
		Slot *const slot = &ring->slots[i];
		if (!slot->memory)
			slot->memory = MmAllocatePhysicalMemoryEx(0, ring->room, PAGE_READWRITE, 0, UINT32_MAX, 0);
		if (!slot->memory) {
			app_log("camera: no memory for %s", ring->name);
			return false;
		}
		if (!queue(ring, slot))
			return false;
	}
	return true;
}

static uint32_t waiting(const Ring *ring)
{
	uint32_t count = 0;
	for (uint32_t i = 0; i < SLOTS; i++)
		count += ring->slots[i].queued && !finished(&ring->slots[i].outcome);
	return count;
}

static void give_look(const Ring *ring, const Slot *slot, uint32_t bytes)
{
	const uint32_t stream = look_what == CAMERA_LOOK_DEPTH ? PSCAM_DEPTH : PSCAM_COLOUR;
	if (__atomic_load_n(&look_state, __ATOMIC_ACQUIRE) != LOOK_WANTED || stream != ring->stream)
		return;
	memcpy(look_memory, slot->memory, bytes);
	look_bytes = bytes;
	__atomic_store_n(&look_state, LOOK_READY, __ATOMIC_RELEASE);
}

static void take_depth(const Slot *slot, uint32_t bytes)
{
	if (bytes != DEPTH_BYTES)
		return;
	static uint16_t made[DEPTH_ROWS * DEPTH_COLUMNS];
	const uint32_t before = clock_us();
	const uint32_t said = depth_shrink(slot->memory, &table, LEAST, made);
	const uint32_t took = clock_us() - before;
	pthread_mutex_lock(&lock);
	memcpy(small, made, sizeof small);
	small_number++;
	shared.said = said;
	shared.work_us = took;
	pthread_mutex_unlock(&lock);
}

// Takes up the pictures that have come, the newest of them to be used, and asks for as many more. False if one came to
// nothing.
static bool gather(Ring *ring)
{
	Slot *newest = NULL;
	bool good = true;
	for (uint32_t i = 0; i < SLOTS; i++) {
		Slot *const slot = &ring->slots[i];
		if (!slot->queued || !finished(&slot->outcome))
			continue;
		if (!NT_SUCCESS((NTSTATUS)slot->outcome.status)) {
			slot->queued = false;
			result = slot->outcome.status;
			if (ring->seen.failed++ == 0)
				app_log("camera: a request for %s came to 0x%08X", ring->name, (unsigned)slot->outcome.status);
			good = false;
		} else if (!newest || (int32_t)(slot->picture.number - newest->picture.number) > 0) {
			newest = slot;
		}
	}
	if (newest) {
		const uint32_t now = clock_us();
		const uint32_t bytes = newest->outcome.bytes;
		if (ring->seen.pictures == 0)
			app_log("camera: the first %s picture: %u bytes, number %u, time %u:%u, spare %08X", ring->name, (unsigned)bytes,
				(unsigned)newest->picture.number, (unsigned)newest->picture.time_high, (unsigned)newest->picture.time_low,
				(unsigned)newest->picture.unused);
		const uint32_t gap = now - ring->came_us;
		ring->came_us = now;
		ring->seen.gap_us = ring->seen.gap_us ? (ring->seen.gap_us * 15 + gap) / 16 : gap;
		if (ring->number && newest->picture.number - ring->number > 1)
			ring->seen.lost += newest->picture.number - ring->number - 1;
		ring->number = newest->picture.number;
		ring->seen.pictures++;
		ring->seen.bytes = bytes;
		if (bytes <= ring->room)
			give_look(ring, newest, bytes);
		if (ring == &depth)
			take_depth(newest, bytes);
	}
	for (uint32_t i = 0; good && i < SLOTS; i++) {
		Slot *const slot = &ring->slots[i];
		if (slot->queued && finished(&slot->outcome))
			good = queue(ring, slot);
	}
	return good;
}

// Ends the pictures: what still waits is given back first, cancelled.
static void end_pictures(void)
{
	if (!started)
		return;
	if (!stuck) {
		static _Alignas(CACHE_LINE) PscamStop block;
		static Outcome outcome;
		memset(&block, 0, sizeof block);
		block.header = header(PSCAM_STOP, &outcome);
		(void)ask(&block, "stop", &outcome, STOP_MS);
	}
	const double until = clock_seconds() + STOP_MS / 1000.0;
	while (waiting(&depth) + waiting(&colour) > 0 && clock_seconds() < until)
		wait_ms(IDLE_MS);
	const uint32_t left = waiting(&depth) + waiting(&colour);
	if (left > 0) {
		app_log("camera: %u requests are still out; their memory stays", (unsigned)left);
		stuck = true;
	}
	for (uint32_t i = 0; i < SLOTS; i++) {
		if (finished(&depth.slots[i].outcome))
			depth.slots[i].queued = false;
		if (finished(&colour.slots[i].outcome))
			colour.slots[i].queued = false;
	}
	started = false;
	app_log("camera: stopped after %u depth pictures and %u colour ones; %u and %u lost, %u and %u came to nothing",
		(unsigned)depth.seen.pictures, (unsigned)colour.seen.pictures, (unsigned)depth.seen.lost,
		(unsigned)colour.seen.lost, (unsigned)depth.seen.failed, (unsigned)colour.seen.failed);
}

// The thread ---------------------------------------------------------------------------------------------------------

static bool take_step(CameraStep next)
{
	switch (next) {
	case CAMERA_STATE:
		return ask_state();
	case CAMERA_START:
		return ask_start();
	case CAMERA_TABLE:
		return ask_table();
	case CAMERA_PACKED:
		return ask_packed();
	case CAMERA_VERSION:
		return ask_version();
	case CAMERA_REGISTRATION:
		return ask_registration();
	case CAMERA_TIMING:
		return ask_timing();
	case CAMERA_DEPTH:
		return open_ring(&depth);
	case CAMERA_COLOUR:
		return open_ring(&colour);
	default:
		return false;
	}
}

// From the beginning, a while from now: a step failed, or the sensor was pulled out or went to sleep.
static void begin_again(void)
{
	end_pictures();
	step = CAMERA_OFF;
	app_log("camera: trying again in %u s", (unsigned)again_seconds);
	again_at = clock_seconds() + again_seconds;
	again_seconds = again_seconds * 2 < AGAIN_SECONDS_MOST ? again_seconds * 2 : AGAIN_SECONDS_MOST;
}

static void publish(CameraStep wanted)
{
	pthread_mutex_lock(&lock);
	shared.known = request != NULL;
	shared.step = step;
	shared.goal = wanted;
	shared.stuck = stuck;
	shared.state = device;
	shared.result = result;
	shared.depth = depth.seen;
	shared.colour = colour.seen;
	shared.own_table = own_table;
	pthread_mutex_unlock(&lock);
}

static void *work(void *context)
{
	(void)context;
	threads_move(THREAD_CAMERA, "the camera's");
	while (!__atomic_load_n(&stop, __ATOMIC_ACQUIRE)) {
		const CameraStep wanted = (CameraStep)__atomic_load_n(&goal, __ATOMIC_ACQUIRE);
		if (wanted < step) {
			end_pictures();
			step = CAMERA_OFF;
		}
		if (wanted > step && !stuck && clock_seconds() >= again_at) {
			if (take_step((CameraStep)(step + 1))) {
				step = (CameraStep)(step + 1);
				if (step == wanted)
					again_seconds = AGAIN_SECONDS;
			} else {
				app_log("camera: %s didn't work", step_names[step + 1]);
				begin_again();
			}
			publish(wanted);
			continue;
		}
		publish(wanted);
		wait_ms(IDLE_MS);
		if ((step >= CAMERA_DEPTH && !gather(&depth)) || (step >= CAMERA_COLOUR && !gather(&colour)))
			begin_again();
	}
	end_pictures();
	step = CAMERA_OFF;
	publish(CAMERA_OFF);
	__atomic_store_n(&ended, 1, __ATOMIC_RELEASE);
	return NULL;
}

static bool find_call(void)
{
	HANDLE kernel = 0;
	const uint32_t error = XexGetModuleHandle("xboxkrnl.exe", &kernel);
	if (error != 0) {
		app_log("camera: XexGetModuleHandle(xboxkrnl.exe) failed: 0x%08X", (unsigned)error);
		return false;
	}
	void *address = NULL;
	const NTSTATUS status = XexGetProcedureAddress(kernel, PSCAM_ORDINAL, &address);
	if (!NT_SUCCESS(status) || !address) {
		app_log("camera: the kernel has no PsCamDeviceRequest: 0x%08X", (unsigned)status);
		return false;
	}
	request = (Request)address;
	return true;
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

void camera_open(void)
{
	depth_table_usual(&table);
	const bool found = find_call();
	app_check("camera: the kernel has the camera's call", found);
	if (!found || !make_event())
		return;
	running = pthread_create(&thread, NULL, work, NULL) == 0;
	if (!running)
		app_log("camera: pthread_create failed");
}

void camera_close(void)
{
	if (!running)
		return;
	__atomic_store_n(&stop, 1, __ATOMIC_RELEASE);
	(void)NtSetEvent(event, NULL);
	// A request that never returns mustn't keep the app from ending.
	for (uint32_t waited = 0; !__atomic_load_n(&ended, __ATOMIC_ACQUIRE) && waited < ANSWER_MS + 2 * STOP_MS; waited += 10)
		(void)xsdk_thread_sleep(10);
	if (__atomic_load_n(&ended, __ATOMIC_ACQUIRE))
		(void)pthread_join(thread, NULL);
	else
		app_log("camera: a request hasn't returned; its thread is left behind");
	running = false;
}

void camera_go(CameraStep to)
{
	__atomic_store_n(&goal, to, __ATOMIC_RELEASE);
	if (running)
		(void)NtSetEvent(event, NULL);
}

const char *camera_step_name(CameraStep of)
{
	return of < CAMERA_STEPS ? step_names[of] : "?";
}

bool camera_step_named(const char *name, CameraStep *to)
{
	for (uint32_t i = 0; i < CAMERA_STEPS; i++) {
		if (strcmp(step_names[i], name) == 0) {
			*to = (CameraStep)i;
			return true;
		}
	}
	return false;
}

void camera_read(CameraState *state)
{
	pthread_mutex_lock(&lock);
	*state = shared;
	pthread_mutex_unlock(&lock);
}

static size_t describe_stream(char *text, size_t bytes, size_t used, const char *name, const CameraStream *stream)
{
	return put_more(text, bytes, used, ",\"%s\":{\"pictures\":%u,\"lost\":%u,\"failed\":%u,\"bytes\":%u,\"fps\":%.1f}", name,
		(unsigned)stream->pictures, (unsigned)stream->lost, (unsigned)stream->failed, (unsigned)stream->bytes,
		stream->gap_us ? 1e6 / stream->gap_us : 0.0);
}

size_t camera_describe(char *text, size_t bytes)
{
	CameraState now;
	camera_read(&now);
	size_t used = put(text, bytes,
		"\"known\":%s,\"step\":\"%s\",\"goal\":\"%s\",\"stuck\":%s,\"state\":%u,\"result\":\"%08X\",\"own_table\":%s,"
		"\"said\":%u,\"work_us\":%u",
		now.known ? "true" : "false", camera_step_name(now.step), camera_step_name(now.goal), now.stuck ? "true" : "false",
		(unsigned)now.state, (unsigned)now.result, now.own_table ? "true" : "false", (unsigned)now.said,
		(unsigned)now.work_us);
	used = describe_stream(text, bytes, used, "depth", &now.depth);
	return describe_stream(text, bytes, used, "colour", &now.colour);
}

uint32_t camera_depth(uint16_t to[DEPTH_ROWS * DEPTH_COLUMNS])
{
	pthread_mutex_lock(&lock);
	const uint32_t number = small_number;
	if (number)
		memcpy(to, small, sizeof small);
	pthread_mutex_unlock(&lock);
	return number;
}

bool camera_look(CameraLook what, uint32_t timeout_ms, const uint8_t **picture, uint32_t *bytes, DepthTable *with)
{
	if (!look_memory)
		look_memory = malloc(PSCAM_DEPTH_ROOM);
	if (!look_memory || __atomic_load_n(&look_state, __ATOMIC_ACQUIRE) != LOOK_IDLE)
		return false;
	look_what = what;
	__atomic_store_n(&look_state, LOOK_WANTED, __ATOMIC_RELEASE);
	for (uint32_t waited = 0; __atomic_load_n(&look_state, __ATOMIC_ACQUIRE) != LOOK_READY; waited += 5) {
		uint32_t wanted = LOOK_WANTED;
		if (waited >= timeout_ms &&
			__atomic_compare_exchange_n(&look_state, &wanted, LOOK_IDLE, false, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE))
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
	__atomic_store_n(&look_state, LOOK_IDLE, __ATOMIC_RELEASE);
}
