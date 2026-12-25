// Runs src/camera.c among real threads, on GitHub's machine and in real time, under the thread sanitizer. By tests/driver.c only
// one thread runs at a time, so tests/camera_test.c can't tell whether two would get in each other's way. Here the kernel has a
// thread of its own and does no more than give pictures, faster than a sensor, and as many others take them as in the app.

#include <pthread.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

#include "../src/app_log.h"
#include "../src/camera.h"
#include "../src/clock.h"
#include "../src/pscam.h"
#include "../src/threads.h"
#include "xsdk/kernel.h"
#include "xsdk/thread.h"

enum {
	ROOMS = 8,
	ROOM_BYTES = 0x97000,
	READS = 8,
	PICTURE_MS = 9,
	// Of a packed depth picture, the raw numbers of eight places.
	EIGHT_BYTES = 11,

	EVENT = 0x40,
	EVENT_OBJECT = 0x5000,
	KERNEL = 0x100,
	XAM = 0x200,
	XAM_MESSAGE = 0x1F4,
	COLOUR = 0,
	DEPTH = 1,
};

static const uint32_t CANCELLED = 0xC0000120;
static const uint32_t NO_SUCH_CODE = 0xC0000010;
static const uint32_t NOT_FOUND = 0xC0000139;

typedef void (*Routine)(void *block, uint32_t status, uint32_t bytes);

// The kernel's lock guards what it was asked for, and nothing of the app's: it is never held while the app is called.
static pthread_mutex_t kernel = PTHREAD_MUTEX_INITIALIZER;
static uint32_t state = PSCAM_READY;
static PscamHeader *change;
static PscamRead *waiting[2][READS];
static uint32_t waiting_count[2];
static uint32_t event_set;
static uint32_t ended;
static unsigned passed;
static unsigned failed;

static void check(bool good, const char *what)
{
	passed += good;
	failed += !good;
	if (!good)
		printf("FAIL: %s\n", what);
}

int32_t xsdk_thread_sleep(uint32_t milliseconds)
{
	const struct timespec time = { .tv_sec = milliseconds / 1000, .tv_nsec = (long)(milliseconds % 1000) * 1000000 };
	return nanosleep(&time, NULL);
}

void threads_move(AppThread to, const char *name)
{
	(void)to;
	(void)name;
}

// The event wakes and does no more: were it made with a lock, it would hide from the sanitizer whatever the app forgets to order.
int32_t KeSetEvent(void *event, int32_t increment, uint32_t wait)
{
	(void)event;
	(void)increment;
	(void)wait;
	__atomic_store_n(&event_set, 1, __ATOMIC_RELAXED);
	return 0;
}

NTSTATUS NtSetEvent(HANDLE event, int32_t *previous_state)
{
	(void)event;
	(void)previous_state;
	__atomic_store_n(&event_set, 1, __ATOMIC_RELAXED);
	return STATUS_SUCCESS;
}

NTSTATUS NtWaitForSingleObjectEx(HANDLE object, uint32_t wait_mode, uint32_t alertable, const int64_t *timeout)
{
	(void)object;
	(void)wait_mode;
	(void)alertable;
	const double until = clock_seconds() + (double)-*timeout / 1e7;
	while (!__atomic_exchange_n(&event_set, 0, __ATOMIC_RELAXED)) {
		if (clock_seconds() >= until)
			return STATUS_TIMEOUT;
		const struct timespec time = { .tv_nsec = 200000 };
		(void)nanosleep(&time, NULL);
	}
	return STATUS_SUCCESS;
}

NTSTATUS NtCreateEvent(HANDLE *event, const OBJECT_ATTRIBUTES *attributes, uint32_t event_type, uint32_t initial_state)
{
	(void)attributes;
	(void)event_type;
	(void)initial_state;
	*event = EVENT;
	return STATUS_SUCCESS;
}

NTSTATUS ObReferenceObjectByHandle(HANDLE handle, uint32_t object_type, uint32_t *out_object)
{
	(void)handle;
	(void)object_type;
	*out_object = EVENT_OBJECT;
	return STATUS_SUCCESS;
}

// In the program itself, so that their addresses have 32 bits like the console's (tests/run.sh).
void *MmAllocatePhysicalMemoryEx(uint32_t flags, uint32_t size_bytes, uint32_t protect, uint32_t min_address,
	uint32_t max_address, uint32_t alignment)
{
	static _Alignas(0x1000) uint8_t rooms[ROOMS][ROOM_BYTES];
	static uint32_t used;
	(void)flags;
	(void)protect;
	(void)min_address;
	(void)max_address;
	(void)alignment;
	return used < ROOMS && size_bytes <= ROOM_BYTES ? rooms[used++] : NULL;
}

static uint16_t mm_of(uint32_t raw)
{
	const double mm = 1000.0 / (3.36 - raw * 0.0031);
	return raw > 0 && raw < 1080 && mm > 800.0 && mm < 4000.0 ? (uint16_t)mm : 0;
}

static NTSTATUS camera_request(void *block)
{
	PscamHeader *const header = block;
	NTSTATUS answer = STATUS_SUCCESS;
	pthread_mutex_lock(&kernel);
	switch (header->code) {
	case PSCAM_STATE:
		((PscamState *)block)->state = state;
		break;
	case PSCAM_START:
	case PSCAM_STOP:
		change = header;
		answer = STATUS_PENDING;
		break;
	case PSCAM_READ: {
		PscamRead *const read = block;
		const uint32_t kind = read->stream == PSCAM_DEPTH ? DEPTH : COLOUR;
		waiting[kind][waiting_count[kind]++] = read;
		answer = STATUS_PENDING;
		break;
	}
	case PSCAM_DEPTH_TABLE:
		for (uint32_t raw = 0; raw < PSCAM_TABLE_ENTRIES; raw++)
			((uint16_t *)(uintptr_t)((PscamDepthTable *)block)->table)[raw] = mm_of(raw);
		break;
	case PSCAM_PACKED:
	case PSCAM_COUNTS:
	case PSCAM_EVENT:
	case PSCAM_TIMING:
		break;
	default:
		answer = (NTSTATUS)NO_SUCH_CODE;
		break;
	}
	pthread_mutex_unlock(&kernel);
	return answer;
}

static uint32_t xam_message(uint32_t app, uint32_t message, void *with, uint32_t bytes)
{
	(void)app;
	(void)message;
	(void)with;
	(void)bytes;
	return 0;
}

uint32_t XexGetModuleHandle(const char *module_name, HANDLE *module)
{
	*module = strcmp(module_name, "xboxkrnl.exe") == 0 ? KERNEL : XAM;
	return 0;
}

NTSTATUS XexGetProcedureAddress(HANDLE module, uint32_t ordinal, void **address)
{
	*address = module == KERNEL && ordinal == PSCAM_ORDINAL ? (void *)(uintptr_t)camera_request
		: module == XAM && ordinal == XAM_MESSAGE ? (void *)(uintptr_t)xam_message : NULL;
	return *address ? STATUS_SUCCESS : (NTSTATUS)NOT_FOUND;
}

static void finish(PscamHeader *block, uint32_t status, uint32_t bytes)
{
	((Routine)(uintptr_t)block->routine)(block, status, bytes);
}

// One picture, the same all over: whoever finds two numbers in it was let to it too early or for too long.
static void give(PscamRead *read, uint32_t kind, uint32_t number)
{
	uint8_t *const room = (uint8_t *)(uintptr_t)read->buffer;
	PscamPicture *const picture = (PscamPicture *)(uintptr_t)read->picture;
	picture->number = number;
	picture->time_high = 0;
	picture->time_low = clock_us() / 1000;
	if (kind == COLOUR) {
		memset(room, (int)(1 + number % 200), PSCAM_BAYER_BYTES);
		finish(&read->header, STATUS_SUCCESS, PSCAM_BAYER_BYTES);
		return;
	}
	const uint32_t raw = 700 + number % 200;
	uint8_t eight[EIGHT_BYTES] = { 0 };
	for (uint32_t bit = 0; bit < 8 * EIGHT_BYTES; bit++) {
		if (raw >> (10 - bit % 11) & 1)
			eight[bit / 8] |= (uint8_t)(0x80 >> bit % 8);
	}
	for (uint32_t i = 0; i < PSCAM_DEPTH_PACKED_BYTES; i += EIGHT_BYTES)
		memcpy(room + i, eight, EIGHT_BYTES);
	finish(&read->header, STATUS_SUCCESS, PSCAM_DEPTH_PACKED_BYTES);
}

// The kernel's thread: ends a start or a stop, and gives a picture of each kind to whoever waits for one.
static void *run_kernel(void *context)
{
	(void)context;
	for (uint32_t number = 1; !__atomic_load_n(&ended, __ATOMIC_ACQUIRE); number++) {
		(void)xsdk_thread_sleep(PICTURE_MS);
		PscamRead *next[2] = { NULL, NULL };
		pthread_mutex_lock(&kernel);
		PscamHeader *const changed = change;
		change = NULL;
		if (changed)
			state = changed->code == PSCAM_START ? PSCAM_STREAMING : PSCAM_READY;
		for (uint32_t kind = 0; kind < 2; kind++) {
			if (waiting_count[kind] == 0)
				continue;
			next[kind] = waiting[kind][0];
			memmove(&waiting[kind][0], &waiting[kind][1], --waiting_count[kind] * sizeof waiting[0][0]);
		}
		const bool sends = state == PSCAM_STREAMING;
		pthread_mutex_unlock(&kernel);
		if (changed)
			finish(changed, STATUS_SUCCESS, 0);
		for (uint32_t kind = 0; kind < 2; kind++) {
			if (next[kind] && sends)
				give(next[kind], kind, number);
			else if (next[kind])
				finish(&next[kind]->header, CANCELLED, 0);
		}
	}
	return NULL;
}

static bool all_alike(const uint8_t *bytes, uint32_t count)
{
	return memcmp(bytes, bytes + 1, count - 1) == 0;
}

// Lets the others go on for a while, up to 2 to the power of `most` microseconds, a short one as likely as a long one: two
// threads that always meet at the same moments show nothing.
static void rest(uint32_t most)
{
	static _Thread_local uint32_t seed = 1;
	seed = seed * 1664525 + 1013904223;
	const struct timespec time = { .tv_nsec = (long)(1u << ((seed >> 16) % (most + 1))) * 1000 };
	(void)nanosleep(&time, NULL);
}

// What each of the app's threads finds, which only it writes until it has ended.
static struct {
	uint32_t pictures, coloured, torn, changed;
} player;
static struct {
	uint32_t looks[2], torn, told;
} link;

// As src/player_watch.c does, but that it asks for colours at any time, not only when a depth picture has come. Now and then it
// keeps one for as long as it takes the camera to write to all the others.
static void *run_player(void *context)
{
	(void)context;
	uint32_t last = 0;
	while (!__atomic_load_n(&ended, __ATOMIC_ACQUIRE)) {
		static uint16_t mm[DEPTH_ROWS * DEPTH_COLUMNS];
		uint32_t came_us;
		rest(11);
		const uint32_t number = camera_depth(mm, last, &came_us);
		const bool fresh = number != last;
		last = number;
		if (fresh) {
			player.pictures++;
			player.torn += mm[0] == 0 || memcmp(mm, mm + 1, sizeof mm - sizeof mm[0]) != 0;
		}
		const uint8_t *const colours = camera_colour(fresh ? came_us : clock_us());
		if (colours) {
			const uint8_t first = colours[0];
			player.coloured++;
			player.torn += !all_alike(colours, PSCAM_BAYER_BYTES);
			if (fresh && player.pictures % 16 == 0)
				(void)xsdk_thread_sleep(250);
			player.changed += colours[0] != first || !all_alike(colours, PSCAM_BAYER_BYTES);
		}
		camera_colour_done();
	}
	return NULL;
}

// As the live link does while somebody at the computer looks at everything.
static void *run_link(void *context)
{
	(void)context;
	for (uint32_t i = 0; !__atomic_load_n(&ended, __ATOMIC_ACQUIRE); i++) {
		char text[1024];
		link.told += camera_describe(text, sizeof text) > 100;
		(void)camera_command("camera-turn", i % 2 ? "on" : "off");
		(void)camera_command("camera-keep", i % 3 ? "on" : "off");
		if (i % 4 == 0)
			(void)camera_command("camera-ask", i % 8 ? "counts" : "event");
		static DepthTable table;
		const uint8_t *picture;
		uint32_t bytes;
		if (camera_look(i % 2 ? CAMERA_LOOK_COLOUR : CAMERA_LOOK_DEPTH, 200, &picture, &bytes, &table)) {
			link.looks[i % 2]++;
			link.torn += i % 2 ? !all_alike(picture, bytes) : memcmp(picture, picture + EIGHT_BYTES, bytes - EIGHT_BYTES) != 0;
			camera_look_done();
		}
		rest(14);
	}
	return NULL;
}

// Lets the pictures come for a while, as the drawing thread does, which looks at the state in every frame.
static void go_on(double seconds)
{
	const double until = clock_seconds() + seconds;
	while (clock_seconds() < until) {
		CameraState now;
		camera_read(&now);
		(void)xsdk_thread_sleep(4);
	}
}

static bool comes_to(CameraStep step)
{
	for (uint32_t i = 0; i < 4000; i++) {
		CameraState now;
		camera_read(&now);
		if (now.step == step && (step != CAMERA_OFF || camera_off()))
			return true;
		(void)xsdk_thread_sleep(5);
	}
	return false;
}

int main(void)
{
	pthread_t threads[3];
	void *(*const runs[3])(void *) = { run_kernel, run_player, run_link };
	camera_open();
	for (uint32_t i = 0; i < 3; i++) {
		if (pthread_create(&threads[i], NULL, runs[i], NULL) != 0) {
			printf("FAIL: pthread_create\n");
			return 1;
		}
	}
	// On, off and on again, and off as the app ends.
	camera_go(CAMERA_COLOUR);
	check(comes_to(CAMERA_COLOUR), "the pictures come");
	go_on(2.5);
	camera_go(CAMERA_OFF);
	check(comes_to(CAMERA_OFF), "they end");
	camera_go(CAMERA_COLOUR);
	check(comes_to(CAMERA_COLOUR), "and come again");
	go_on(1.5);
	CameraState last;
	camera_read(&last);
	check(last.depth.pictures > 10 && last.colour.pictures > 10, "of both kinds");
	// The kernel goes on until the camera has come to rest.
	camera_go(CAMERA_OFF);
	check(comes_to(CAMERA_OFF), "and end again");
	__atomic_store_n(&ended, 1, __ATOMIC_RELEASE);
	for (uint32_t i = 0; i < 3; i++)
		(void)pthread_join(threads[i], NULL);
	camera_close();
	printf("the player's thread had %u depth pictures and %u colour ones, the link %u and %u; %u depth pictures the second time, %u "
		"requests came to nothing\n", (unsigned)player.pictures, (unsigned)player.coloured, (unsigned)link.looks[0],
		(unsigned)link.looks[1], (unsigned)last.depth.pictures, (unsigned)(last.depth.failed + last.colour.failed));
	check(player.pictures > 20 && player.coloured > 10 && link.looks[0] > 3 && link.looks[1] > 3 && link.told > 10,
		"everybody gets theirs");
	check(player.torn == 0 && link.torn == 0, "no picture is given before it is whole");
	check(player.changed == 0, "nor written to while it is lent");
	uint32_t good;
	uint32_t bad;
	app_check_counts(&good, &bad);
	check(bad == 0, "what the app checks of itself is right as well");
	printf("%u passed, %u failed\n", passed, failed);
	return failed != 0;
}
