// Tests src/ears.c, which listens to the Kinect's microphones, on GitHub's machine: xam's two calls and the few of the
// kernel's that it makes are played here, as those who have read them say that they behave. In real time, but with waits a
// tenth as long and sound that comes faster than a console's.

#include <math.h>
#include <pthread.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

#include "../src/clock.h"
#include "../src/ears.h"
#include "../src/threads.h"
#include "xsdk/kernel.h"
#include "xsdk/thread.h"

enum { EVENTS = 8, HELD = 8, BLOCK = 0x68, MIX = 0x200, MICROPHONE = 0x400, PIECE_US = 2000, NOBODYS = 0xA5 };

typedef struct {
	uint8_t *block;
	uint8_t copy[BLOCK];
	uint32_t object;
} Held;

static unsigned passed;
static unsigned failed;

// What the stand-in does, and what it has seen; `lock` guards all of it.
static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t changed = PTHREAD_COND_INITIALIZER;
static uint32_t says_there;
static uint32_t refuses_with;
static uint32_t refuses_after;
static bool silent;
static uint32_t skips;
static uint32_t asked_there;
static uint32_t asked;
static uint32_t given;
static uint32_t most_out;
static uint32_t wrong;
static Held held[HELD];
static uint32_t out;
static bool set[EVENTS];
static uint32_t events;
static _Alignas(4096) uint8_t room[0x8000];
static uint32_t room_bytes;
// Instead of their one loudness the microphones say that it is calm, but for a clap in each of these pieces; the one before
// `lost_before` is lost. Counted from 1 once `piece` is 0.
static bool calm;
static uint32_t claps_in[3];
static uint32_t lost_before;
static uint32_t piece;

static void check(bool good, const char *what)
{
	passed += good;
	failed += !good;
	if (!good)
		printf("FAIL: %s\n", what);
}

static void odd(const char *what)
{
	printf("the stand-in: WRONG: %s\n", what);
	wrong++;
}

static uint32_t word(const uint8_t *block, uint32_t at)
{
	uint32_t value;
	memcpy(&value, block + at, sizeof value);
	return value;
}

static void sleep_us(uint32_t us)
{
	const struct timespec time = { .tv_sec = us / 1000000, .tv_nsec = (long)(us % 1000000) * 1000 };
	(void)nanosleep(&time, NULL);
}

int32_t xsdk_thread_sleep(uint32_t milliseconds)
{
	sleep_us(milliseconds * 100);
	return 0;
}

void threads_move(AppThread to, const char *name)
{
	(void)to;
	(void)name;
}

NTSTATUS NtCreateEvent(HANDLE *event, const OBJECT_ATTRIBUTES *attributes, uint32_t event_type, uint32_t initial_state)
{
	if (attributes || event_type != SYNCHRONIZATION_EVENT || initial_state || events == EVENTS)
		odd("an event of another kind");
	*event = 0x40 + events++;
	return STATUS_SUCCESS;
}

NTSTATUS ObReferenceObjectByHandle(HANDLE handle, uint32_t object_type, uint32_t *out_object)
{
	if (handle < 0x40 || handle >= 0x40 + events || object_type)
		odd("an object of something else");
	*out_object = 0x5000 + (handle - 0x40);
	return STATUS_SUCCESS;
}

NTSTATUS NtWaitForSingleObjectEx(HANDLE object, uint32_t wait_mode, uint32_t alertable, const int64_t *timeout)
{
	if (object < 0x40 || object >= 0x40 + events || wait_mode != USER_MODE || alertable || *timeout >= 0)
		odd("a wait for something else");
	struct timespec until;
	(void)clock_gettime(CLOCK_REALTIME, &until);
	// A tenth of what is asked for, which is in steps of 100 ns.
	until.tv_nsec += (long)(-*timeout * 10);
	until.tv_sec += until.tv_nsec / 1000000000;
	until.tv_nsec %= 1000000000;
	pthread_mutex_lock(&lock);
	int over = 0;
	while (!set[object - 0x40] && !over)
		over = pthread_cond_timedwait(&changed, &lock, &until);
	const bool was = set[object - 0x40];
	set[object - 0x40] = false;
	pthread_mutex_unlock(&lock);
	return was ? STATUS_SUCCESS : STATUS_TIMEOUT;
}

void *MmAllocatePhysicalMemoryEx(uint32_t flags, uint32_t size_bytes, uint32_t protect, uint32_t min_address,
	uint32_t max_address, uint32_t alignment)
{
	if (flags || protect != PAGE_READWRITE || min_address || max_address != UINT32_MAX || alignment || room_bytes ||
		size_bytes > sizeof room)
		odd("memory of another kind");
	room_bytes = size_bytes;
	return room;
}

static bool nobodys(uint32_t at, uint32_t bytes)
{
	const uint8_t *const memory = (const uint8_t *)(uintptr_t)at;
	bool all = true;
	for (uint32_t i = 0; i < bytes; i++)
		all = all && memory[i] == NOBODYS;
	return all;
}

static bool buffers_good(const uint8_t *block)
{
	uint32_t end = (uint32_t)(uintptr_t)room;
	const uint32_t last = end + room_bytes;
	for (uint32_t i = 0; i < EARS_SOUNDS; i++) {
		const uint32_t at = word(block, 0x04 + 4 * i);
		const uint32_t bytes = word(block, 0x18 + 4 * i);
		if (bytes != (i ? MICROPHONE : MIX) || at < end || at + bytes > last || at % 128 || !nobodys(at, bytes))
			return false;
		end = at + bytes;
	}
	return true;
}

static uint32_t array_status(void)
{
	pthread_mutex_lock(&lock);
	asked_there++;
	const uint32_t there = says_there;
	pthread_mutex_unlock(&lock);
	return there;
}

static uint32_t array_audio(void *request, void *event)
{
	uint8_t *const block = request;
	const uint32_t object = (uint32_t)(uintptr_t)event;
	pthread_mutex_lock(&lock);
	asked++;
	const uint32_t answer = refuses_with && asked > refuses_after ? refuses_with : 0;
	if (word(block, 0) != BLOCK || !buffers_good(block) || object < 0x5000 || object >= 0x5000 + events)
		odd("a request of another shape");
	for (uint32_t i = 0; i < out; i++) {
		if (held[i].block == block || held[i].object == object || word(held[i].copy, 4) == word(block, 4))
			odd("a request that uses what is still out");
	}
	if (!answer && out < HELD) {
		for (uint32_t i = 0; i < EARS_SOUNDS; i++)
			memcpy(block + 0x2C + 4 * i, &(uint32_t){ i ? 5 : 0 }, 4);
		held[out] = (Held){ .block = block, .object = object };
		memcpy(held[out++].copy, block, BLOCK);
		most_out = out > most_out ? out : most_out;
		set[object - 0x5000] = false;
	}
	pthread_mutex_unlock(&lock);
	return answer;
}

uint32_t XexGetModuleHandle(const char *module_name, HANDLE *module)
{
	*module = strcmp(module_name, "xam.xex") == 0;
	return !*module;
}

NTSTATUS XexGetProcedureAddress(HANDLE module, uint32_t ordinal, void **address)
{
	*address = !module ? NULL : ordinal == 0x318 ? (void *)(uintptr_t)array_status :
		ordinal == 0x490 ? (void *)(uintptr_t)array_audio : NULL;
	return *address ? STATUS_SUCCESS : (NTSTATUS)0xC0000139;
}

static float loudness(uint32_t microphone)
{
	return 0.1f * (float)microphone;
}

// How loud a microphone is in a sample of a piece while claps are listened for.
static float clap_loudness(uint32_t k)
{
	float loud = 0.0002f;
	for (uint32_t i = 0; i < 3; i++)
		loud += claps_in[i] == piece && piece ? 0.5f * expf(-(float)k / 60.0f) : 0.0f;
	return loud;
}

// The microphones say plus and minus their loudness in turn, a little off the middle; the mix stays unwritten, as it may.
static void fill(const Held *of)
{
	for (uint32_t i = 1; i < EARS_SOUNDS; i++) {
		int32_t *const to = (int32_t *)(uintptr_t)word(of->copy, 0x04 + 4 * i);
		for (uint32_t k = 0; k < MICROPHONE / 4; k++)
			to[k] = (int32_t)((0.02f + (k % 2 ? -1.0f : 1.0f) * (calm ? clap_loudness(k) : loudness(i))) * 2147483000.0f);
	}
}

// Gives the oldest request its sound, one every so often.
static void *sensor(void *context)
{
	const uint32_t *const over = context;
	uint16_t tic = 65000;
	while (!__atomic_load_n(over, __ATOMIC_ACQUIRE)) {
		sleep_us(PIECE_US);
		pthread_mutex_lock(&lock);
		if (out && !silent) {
			const Held first = held[0];
			memmove(held, held + 1, --out * sizeof held[0]);
			if (memcmp(first.block, first.copy, BLOCK) != 0 || !buffers_good(first.copy))
				odd("a request was changed while it was the system's");
			piece++;
			fill(&first);
			tic = (uint16_t)(tic + (skips || (calm && piece == lost_before) ? 6 : 3));
			skips -= skips > 0;
			memcpy(first.block + 0x40, &tic, sizeof tic);
			set[first.object - 0x5000] = true;
			given++;
			(void)pthread_cond_broadcast(&changed);
		}
		pthread_mutex_unlock(&lock);
	}
	return NULL;
}

static EarsState now_is(void)
{
	EarsState state;
	ears_read(&state);
	return state;
}

static uint32_t count(const uint32_t *of)
{
	pthread_mutex_lock(&lock);
	const uint32_t value = *of;
	pthread_mutex_unlock(&lock);
	return value;
}

// Waits up to 5 s for something to be so.
#define UNTIL(what) \
	for (uint32_t i = 0; i < 5000 && !(what); i++) \
	sleep_us(1000)

static bool rests(void)
{
	const EarsState state = now_is();
	return state.goal == EARS_OFF && state.step == EARS_OFF;
}

static void tell(const char *step)
{
	check(ears_command("ears", step), step);
	if (strcmp(step, "on") != 0) {
		UNTIL(rests());
		check(rests(), "it comes to rest");
	}
}

static void refuse(uint32_t with, uint32_t after)
{
	pthread_mutex_lock(&lock);
	refuses_with = with;
	refuses_after = asked + after;
	pthread_mutex_unlock(&lock);
}

static void test_steps(void)
{
	sleep_us(50000);
	check(now_is().known && count(&asked_there) == 0 && count(&asked) == 0, "nothing is asked until somebody says so");
	check(!ears_command("ears", "loud") && !ears_command("eyes", "on"), "only its own commands are taken");
	tell("ask");
	check(count(&asked_there) == 1 && count(&asked) == 0 && now_is().there == 0, "a question asks for no sound");
	says_there = 2;
	tell("once");
	check(count(&asked) == 0 && now_is().there == 2, "no sound is asked for where there are no microphones");
	says_there = 0;
	tell("once");
	const EarsState state = now_is();
	check(count(&asked) == 1 && count(&given) == 1 && state.pieces == 1 && !state.stuck, "once is one piece");
	check(state.peak[0] == 0.0f && fabsf(state.peak[4] - loudness(4)) < 0.002f, "its loudest is measured");
}

static void test_stream(void)
{
	skips = 2;
	tell("on");
	UNTIL(now_is().pieces >= 120);
	const EarsState state = now_is();
	check(state.pieces >= 120 && state.step == EARS_ON, "the sound goes on");
	// Two are skipped: before the first piece, which has none before it to tell by, and after it.
	check(state.lost == 1, "what is lost between two pieces is counted");
	for (uint32_t i = 1; i < EARS_SOUNDS; i++)
		check(fabsf(state.loud[i] - loudness(i)) < 0.003f, "each microphone's loudness is measured");
	check(count(&most_out) == 4, "four requests are out at a time");
	tell("off");
	check(count(&out) == 0 && count(&asked) == count(&given), "nothing is left with the system");
	char text[512];
	check(ears_describe(text, sizeof text) < sizeof text - 1 && strstr(text, "\"pieces\":") && strstr(text, "\"hears\":false") &&
		text[strlen(text) - 1] == '"', "it describes itself");
}

// Listens to so many pieces, with claps in these and, if `lost`, the one before that lost.
static EarsState hear(uint32_t first, uint32_t second, uint32_t third, uint32_t lost)
{
	pthread_mutex_lock(&lock);
	calm = true;
	claps_in[0] = first;
	claps_in[1] = second;
	claps_in[2] = third;
	lost_before = lost;
	piece = 0;
	pthread_mutex_unlock(&lock);
	check(ears_command("ears", "on"), "on");
	// Four at the most are given but not taken yet.
	UNTIL(count(&piece) >= 240);
	const EarsState state = now_is();
	check(state.pieces >= 236 && state.hears, "claps are listened for");
	tell("off");
	check(!now_is().hears, "and no longer once it rests");
	pthread_mutex_lock(&lock);
	calm = false;
	pthread_mutex_unlock(&lock);
	return state;
}

static void test_claps(void)
{
	check(now_is().pairs == 0, "nobody has clapped so far");
	EarsState state = hear(100, 120, 0, 0);
	check(state.pairs == 1, "two claps are heard");
	const double ago = clock_seconds() - state.pair_at;
	check(ago > 0.7 && ago < 3.0, "and when they were");
	state = hear(100, 120, 0, 110);
	check(state.pairs == 2 && state.lost == 1, "and with a piece lost between them");
	state = hear(100, 120, 140, 0);
	check(state.pairs == 2, "but three are no two");
	state = hear(65, 135, 155, 0);
	check(state.pairs == 3, "one a good second before them doesn't matter");
	ears_clapping(true);
	state = hear(65, 135, 155, 0);
	check(state.pairs == 3, "but in an exercise that claps it does");
	state = hear(65, 170, 0, 0);
	check(state.pairs == 3, "where one alone is none");
	state = hear(150, 170, 0, 0);
	check(state.pairs == 4, "and two with nothing before them are heard");
	ears_clapping(false);
}

static void test_refusals(void)
{
	const uint32_t before = count(&asked);
	refuse(0x80004005, 0);
	tell("once");
	check(count(&asked) == before + 1 && now_is().result == 0x80004005, "a refusal ends it, and isn't asked again");
	refuse(0x80004005, 10);
	tell("on");
	UNTIL(rests());
	check(rests() && count(&out) == 0 && count(&asked) == before + 12 && !now_is().stuck, "so does one in between");
	refuse(0, 0);
	tell("once");
	check(now_is().pieces == 1, "after which it can be asked anew");
}

// Last, as nothing is asked any more after it.
static void test_silence(void)
{
	pthread_mutex_lock(&lock);
	silent = true;
	pthread_mutex_unlock(&lock);
	check(ears_command("ears", "once"), "once");
	UNTIL(now_is().stuck);
	check(now_is().stuck && count(&out) == 1, "sound that never comes is given up");
	const uint32_t before = count(&asked);
	check(ears_command("ears", "on"), "on");
	sleep_us(100000);
	check(count(&asked) == before, "nothing is asked after that");
}

int main(void)
{
	setvbuf(stdout, NULL, _IOLBF, 0);
	uint32_t over = 0;
	pthread_t thread;
	if (pthread_create(&thread, NULL, sensor, &over) != 0)
		return 1;
	ears_open();
	test_steps();
	test_stream();
	test_claps();
	test_refusals();
	test_silence();
	ears_close();
	__atomic_store_n(&over, 1, __ATOMIC_RELEASE);
	(void)pthread_join(thread, NULL);
	check(wrong == 0, "nothing was done that the console mightn't forgive");
	printf("ears tests: %u passed, %u failed\n", passed, failed);
	return failed ? 1 : 0;
}
