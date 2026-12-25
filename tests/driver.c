#include "driver.h"

#include <errno.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "../src/pscam.h"
#include "../src/threads.h"
#include "xsdk/kernel.h"
#include "xsdk/thread.h"

enum {
	THREADS = 4,
	READS = 16,
	ROOMS = 8,
	ROOM_BYTES = 0x97000,
	PAGE_BYTES = 0x1000,
	PICTURE_US = 33333,
	// Of a packed depth picture.
	ROW_BYTES = 640 * 11 / 8,

	EVENT = 0x40,
	EVENT_OBJECT = 0x5000,
	KERNEL = 0x100,
	XAM = 0x200,
	XAM_MESSAGE = 0x1F4,

	// What fills a room while it is the driver's; no picture has it.
	NOBODYS = 0xEE,
	COLOUR = 0,
	DEPTH = 1,
};

static const uint32_t NOT_READY = 0xC00000A3;
static const uint32_t GONE = 0xC000009D;
static const uint32_t CANCELLED = 0xC0000120;
static const uint32_t WRONG_FIELD = 0xC000000D;
static const uint32_t NO_SUCH_CODE = 0xC0000010;
static const uint32_t NOT_FOUND = 0xC0000139;

#define NEVER UINT64_MAX
// The app's count of microseconds goes back to 0 some 5 s after this.
#define BEGIN UINT64_C(4290000000)

DriverHabits habits = { .start_ms = 700, .stop_ms = 100, .no_depth_ms = 5000, .first_number = 1, .rooms = ROOMS };
DriverSeen seen;

static void wrong(const char *what, uint32_t with)
{
	printf("driver: WRONG: %s: 0x%X\n", what, (unsigned)with);
	seen.wrong++;
}

// Time, and whose turn it is -----------------------------------------------------------------------------------------

typedef struct {
	bool here;
	// Waits until then, and for the event if that comes first.
	uint64_t until;
	bool for_event;
	bool woken;
} Waiter;

static uint64_t now = BEGIN;
static Waiter waiters[THREADS] = { { .here = true } };
static _Thread_local uint32_t me;
static uint32_t turn;
static bool event_set;
static bool in_routine;
static pthread_mutex_t hand = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t handed = PTHREAD_COND_INITIALIZER;

static uint64_t driver_due(void);
static void driver_do(void);

// Whose turn is next: time goes on to whatever is due first, a thread or something of the driver's.
static uint32_t choose(void)
{
	for (;;) {
		uint64_t first = driver_due();
		uint32_t next = THREADS;
		for (uint32_t i = 0; i < THREADS; i++) {
			Waiter *const waiter = &waiters[i];
			if (!waiter->here)
				continue;
			if (waiter->for_event && event_set) {
				event_set = false;
				waiter->woken = true;
				return i;
			}
			if (waiter->until < first) {
				first = waiter->until;
				next = i;
			}
		}
		if (first == NEVER) {
			printf("driver: WRONG: everyone waits for ever\n");
			exit(1);
		}
		now = first > now ? first : now;
		if (next < THREADS)
			return next;
		driver_do();
	}
}

static void take_turns(void)
{
	(void)pthread_mutex_lock(&hand);
	turn = choose();
	(void)pthread_cond_broadcast(&handed);
	while (waiters[me].here && turn != me)
		(void)pthread_cond_wait(&handed, &hand);
	(void)pthread_mutex_unlock(&hand);
}

// Whether it was the event that ended the wait.
static bool wait_until(uint64_t until, bool for_event)
{
	if (in_routine)
		wrong("something waits in the routine", 0);
	waiters[me].until = until;
	waiters[me].for_event = for_event;
	waiters[me].woken = false;
	take_turns();
	return waiters[me].woken;
}

typedef struct {
	void *(*run)(void *);
	void *with;
	uint32_t number;
} Start;

static void *run_thread(void *context)
{
	const Start *const start = context;
	me = start->number;
	(void)pthread_mutex_lock(&hand);
	while (turn != me)
		(void)pthread_cond_wait(&handed, &hand);
	(void)pthread_mutex_unlock(&hand);
	void *const result = start->run(start->with);
	waiters[me].here = false;
	take_turns();
	return result;
}

int __real_pthread_create(pthread_t *thread, const pthread_attr_t *attributes, void *(*run)(void *), void *with);

int __wrap_pthread_create(pthread_t *thread, const pthread_attr_t *attributes, void *(*run)(void *), void *with)
{
	static Start starts[THREADS];
	uint32_t number = 1;
	while (number < THREADS && starts[number].run)
		number++;
	if (number == THREADS)
		return EAGAIN;
	starts[number] = (Start){ .run = run, .with = with, .number = number };
	waiters[number] = (Waiter){ .here = true, .until = now };
	return __real_pthread_create(thread, attributes, run_thread, &starts[number]);
}

int __wrap_clock_gettime(clockid_t clock, struct timespec *to)
{
	(void)clock;
	to->tv_sec = (time_t)(now / 1000000);
	to->tv_nsec = (long)(now % 1000000) * 1000;
	return 0;
}

int32_t xsdk_thread_sleep(uint32_t milliseconds)
{
	(void)wait_until(now + (uint64_t)milliseconds * 1000, false);
	return STATUS_SUCCESS;
}

void driver_wait(uint32_t ms)
{
	(void)xsdk_thread_sleep(ms);
}

uint32_t driver_ms(void)
{
	return (uint32_t)((now - BEGIN) / 1000);
}

void threads_move(AppThread to, const char *name)
{
	(void)to;
	(void)name;
}

// The kernel's few calls ---------------------------------------------------------------------------------------------

int32_t KeSetEvent(void *event, int32_t increment, uint32_t wait)
{
	(void)increment;
	if ((uintptr_t)event != EVENT_OBJECT || wait != 0)
		wrong("KeSetEvent of something else", (uint32_t)(uintptr_t)event);
	event_set = true;
	return 0;
}

NTSTATUS NtCreateEvent(HANDLE *event, const OBJECT_ATTRIBUTES *attributes, uint32_t event_type, uint32_t initial_state)
{
	if (attributes || event_type != SYNCHRONIZATION_EVENT || initial_state != 0)
		wrong("NtCreateEvent of another kind", event_type);
	*event = EVENT;
	return STATUS_SUCCESS;
}

NTSTATUS NtSetEvent(HANDLE event, int32_t *previous_state)
{
	(void)previous_state;
	if (event != EVENT || in_routine)
		wrong("NtSetEvent of something else, or in the routine", event);
	event_set = true;
	return STATUS_SUCCESS;
}

NTSTATUS NtWaitForSingleObjectEx(HANDLE object, uint32_t wait_mode, uint32_t alertable, const int64_t *timeout)
{
	(void)wait_mode;
	if (object != EVENT || alertable || *timeout > 0)
		wrong("NtWaitForSingleObjectEx for something else", object);
	const bool woken = wait_until(now + (uint64_t)-*timeout / 10, true);
	if (woken && habits.late_ms)
		(void)wait_until(now + (uint64_t)habits.late_ms * 1000, false);
	return woken ? STATUS_SUCCESS : STATUS_TIMEOUT;
}

NTSTATUS ObReferenceObjectByHandle(HANDLE handle, uint32_t object_type, uint32_t *out_object)
{
	if (handle != EVENT || object_type != 0)
		wrong("ObReferenceObjectByHandle of something else", handle);
	*out_object = EVENT_OBJECT;
	return STATUS_SUCCESS;
}

// In the program itself, so that their addresses have 32 bits like the console's (tests/run.sh).
static _Alignas(PAGE_BYTES) uint8_t rooms[ROOMS][ROOM_BYTES];
static uint32_t room_bytes[ROOMS];

void *MmAllocatePhysicalMemoryEx(uint32_t flags, uint32_t size_bytes, uint32_t protect, uint32_t min_address,
	uint32_t max_address, uint32_t alignment)
{
	if (flags || protect != PAGE_READWRITE || min_address != 0 || max_address != UINT32_MAX || alignment != 0 ||
		size_bytes > ROOM_BYTES)
		wrong("memory of another kind", protect);
	for (uint32_t i = 0; i < ROOMS && i < habits.rooms; i++) {
		if (!room_bytes[i]) {
			room_bytes[i] = size_bytes;
			return rooms[i];
		}
	}
	return NULL;
}

// The driver ---------------------------------------------------------------------------------------------------------

typedef void (*Routine)(void *block, uint32_t status, uint32_t bytes);

// A request that it has, and how that looked when it came.
typedef struct {
	PscamHeader *block;
	uint32_t length;
	PscamRead copy;
	uint64_t due;
} Held;

static uint32_t state = PSCAM_READY;
static uint64_t ready_at;
// When it begins to send, if that is later than the start's end.
static uint64_t sends_at = NEVER;
// A start or a stop.
static Held change;
// Those waiting, the oldest first, and the one of each kind whose picture is coming in.
static Held waiting[READS];
static uint32_t waiting_count;
static Held filling[2];
static uint64_t picture_at[2] = { NEVER, NEVER };
static uint32_t numbers[2];
static bool raw_kept;
static bool packed;

uint32_t driver_state(void)
{
	return state;
}

uint32_t driver_out(void)
{
	return waiting_count + (filling[COLOUR].block != NULL) + (filling[DEPTH].block != NULL);
}

uint32_t driver_left(void)
{
	return driver_out() + (change.block != NULL);
}

uint16_t driver_mm(uint32_t raw)
{
	// About a sensor's, but not the usual table's.
	const double mm = 1000.0 / (3.36 - raw * 0.0031);
	return raw > 0 && raw < 1080 && mm > 800.0 && mm < 4000.0 ? (uint16_t)mm : 0;
}

static uint32_t kind_of(const Held *held)
{
	return held->copy.stream == PSCAM_DEPTH ? DEPTH : COLOUR;
}

static bool has(const void *block)
{
	bool found = change.block == block || filling[COLOUR].block == block || filling[DEPTH].block == block;
	for (uint32_t i = 0; i < waiting_count; i++)
		found = found || waiting[i].block == block;
	return found;
}

static Held hold(void *block, uint32_t length, uint64_t due)
{
	Held held = { .block = block, .length = length, .due = due };
	memcpy(&held.copy, block, length);
	return held;
}

static void finish(const Held *held, uint32_t status, uint32_t bytes)
{
	if (memcmp(held->block, &held->copy, held->length) != 0)
		wrong("a block changed while it was the driver's, that of code", held->copy.header.code);
	in_routine = true;
	((Routine)(uintptr_t)held->copy.header.routine)(held->block, status, bytes);
	in_routine = false;
}

static void send_pictures(void)
{
	picture_at[DEPTH] = now + PICTURE_US;
	picture_at[COLOUR] = now + PICTURE_US + PICTURE_US / 3;
	numbers[DEPTH] = numbers[COLOUR] = habits.first_number - 1;
}

// The requests for pictures are ended, or put back where they waited.
static void end_pictures(uint32_t status)
{
	picture_at[COLOUR] = picture_at[DEPTH] = NEVER;
	Held all[READS + 2] = { 0 };
	uint32_t count = 0;
	for (uint32_t kind = 0; kind < 2; kind++) {
		if (filling[kind].block)
			all[count++] = filling[kind];
		filling[kind].block = NULL;
	}
	memcpy(all + count, waiting, waiting_count * sizeof waiting[0]);
	count += waiting_count;
	waiting_count = 0;
	for (uint32_t i = 0; i < count; i++) {
		if (habits.keeps)
			waiting[waiting_count++] = all[i];
		else
			finish(&all[i], status, 0);
	}
}

void driver_sensor(uint32_t to, uint32_t ms)
{
	printf("driver: the sensor's state is %u now, at %u ms\n", (unsigned)to, (unsigned)driver_ms());
	const uint32_t before = state;
	state = to;
	sends_at = NEVER;
	if (to == PSCAM_READY)
		ready_at = now - (uint64_t)ms * 1000;
	if (change.block) {
		const Held held = change;
		change.block = NULL;
		finish(&held, GONE, 0);
	}
	if (before == PSCAM_STREAMING && to != PSCAM_STREAMING)
		end_pictures(GONE);
	if (before != PSCAM_STREAMING && to == PSCAM_STREAMING)
		send_pictures();
}

static void fill_depth(uint8_t *room, uint32_t raw)
{
	if (!packed) {
		const uint16_t number = raw_kept ? (uint16_t)raw : driver_mm(raw);
		for (uint32_t i = 0; i < PSCAM_DEPTH_ROOM; i += 2)
			memcpy(room + i, &number, 2);
		return;
	}
	uint8_t eight[11] = { 0 };
	for (uint32_t bit = 0; bit < 88; bit++) {
		if (raw >> (10 - bit % 11) & 1)
			eight[bit / 8] |= (uint8_t)(0x80 >> bit % 8);
	}
	for (uint32_t i = 0; i < ROW_BYTES; i += 11)
		memcpy(room + i, eight, 11);
	if (habits.edge != DRIVER_NO_EDGE)
		memset(room + (habits.edge == DRIVER_LAST_EDGE ? ROW_BYTES - 11 : 0), 0xFF, 11);
	for (uint32_t i = ROW_BYTES; i < PSCAM_DEPTH_PACKED_BYTES; i += ROW_BYTES)
		memcpy(room + i, room, ROW_BYTES);
}

// A picture has come to its end.
static void give(const Held *held, uint32_t kind)
{
	uint8_t *const room = (uint8_t *)(uintptr_t)held->copy.buffer;
	if (room[0] != NOBODYS || memcmp(room, room + 1, held->copy.bytes - 1) != 0)
		wrong("a room was written to while it was the driver's, for", held->copy.stream);
	static uint32_t come;
	come++;
	if (habits.fails[PSCAM_READ] && (!habits.fails_every || come % habits.fails_every == 0)) {
		finish(held, habits.fails[PSCAM_READ], 0);
		return;
	}
	PscamPicture *const picture = (PscamPicture *)(uintptr_t)held->copy.picture;
	picture->number = habits.one_number ? 0 : numbers[kind];
	picture->time_high = 0;
	picture->time_low = driver_ms() + 1;
	seen.given[kind]++;
	if (kind == COLOUR) {
		memset(room, (int)(numbers[kind] & 0x7F), PSCAM_BAYER_BYTES);
		finish(held, STATUS_SUCCESS, PSCAM_BAYER_BYTES);
		return;
	}
	seen.last_raw = 700 + numbers[kind] % 200;
	fill_depth(room, seen.last_raw);
	finish(held, STATUS_SUCCESS, packed ? PSCAM_DEPTH_PACKED_BYTES : PSCAM_DEPTH_ROOM);
}

// One picture ends, and the next begins: in the oldest request for its kind, or lost if there is none.
static void next_picture(uint32_t kind)
{
	picture_at[kind] += PICTURE_US;
	if (filling[kind].block && !habits.silent) {
		const Held held = filling[kind];
		filling[kind].block = NULL;
		give(&held, kind);
	}
	numbers[kind]++;
	if (filling[kind].block || (kind == DEPTH && now < ready_at + (uint64_t)habits.no_depth_ms * 1000))
		return;
	uint32_t i = 0;
	while (i < waiting_count && kind_of(&waiting[i]) != kind)
		i++;
	if (i == waiting_count) {
		seen.missed[kind]++;
		return;
	}
	filling[kind] = waiting[i];
	waiting_count--;
	memmove(waiting + i, waiting + i + 1, (waiting_count - i) * sizeof waiting[0]);
}

static void begin_to_send(void)
{
	sends_at = NEVER;
	state = PSCAM_STREAMING;
	send_pictures();
}

static uint64_t driver_due(void)
{
	uint64_t due = change.block && change.due < sends_at ? change.due : sends_at;
	for (uint32_t kind = 0; kind < 2; kind++)
		due = picture_at[kind] < due ? picture_at[kind] : due;
	return due;
}

static void driver_do(void)
{
	if (change.block && change.due <= now) {
		const Held held = change;
		change.block = NULL;
		const uint32_t code = held.copy.header.code;
		const uint32_t status = habits.fails[code];
		if (code == PSCAM_START && !status) {
			sends_at = now + (uint64_t)habits.sends_ms * 1000;
			if (!habits.sends_ms)
				begin_to_send();
		}
		if (code == PSCAM_STOP && status) {
			state = PSCAM_STREAMING;
			send_pictures();
		} else if (code == PSCAM_STOP) {
			state = PSCAM_READY;
			end_pictures(CANCELLED);
		}
		printf("driver: code %u comes to 0x%08X, at %u ms\n", (unsigned)code, (unsigned)status, (unsigned)driver_ms());
		finish(&held, status, 0);
		return;
	}
	if (sends_at <= now)
		begin_to_send();
	else
		next_picture(picture_at[COLOUR] <= now ? COLOUR : DEPTH);
}

static NTSTATUS begin_change(PscamHeader *block, uint32_t needs, uint32_t ms)
{
	if (habits.marked && !*habits.marked)
		wrong("a start or stop that isn't marked, code", block->code);
	if (change.block)
		wrong("a start or stop while another is under way, code", block->code);
	if (state != needs) {
		wrong("a start or stop in the sensor's state", state);
		return (NTSTATUS)NOT_READY;
	}
	if (block->code == PSCAM_STOP) {
		seen.out_at_stop = driver_out();
		state = 5;
		picture_at[COLOUR] = picture_at[DEPTH] = NEVER;
	}
	const uint32_t length = block->code == PSCAM_START ? sizeof(PscamStart) : sizeof(PscamHeader);
	change = hold(block, length, habits.never[block->code] ? NEVER : now + (uint64_t)ms * 1000);
	return STATUS_PENDING;
}

static NTSTATUS take_read(PscamRead *read)
{
	const uint32_t kind = read->stream == PSCAM_DEPTH ? DEPTH : COLOUR;
	seen.reads[kind]++;
	if (read->stream != PSCAM_DEPTH && read->stream != PSCAM_COLOUR)
		wrong("a request for another kind of picture", read->stream);
	// Colour with more room than a picture's is never finished, and with less it comes in pieces.
	const uint32_t needs = kind == DEPTH ? PSCAM_DEPTH_ROOM : PSCAM_BAYER_BYTES;
	if (read->bytes != needs)
		wrong("a request with room for bytes", read->bytes);
	if (read->unused || read->settings || read->padding[0] || read->padding[1] || read->padding[2])
		wrong("a request with more in it than is known, for", read->stream);
	if (!read->picture || read->picture % 8 != 0)
		wrong("a request without room for the picture's number", read->picture);
	uint32_t room = 0;
	while (room < ROOMS && (uintptr_t)rooms[room] != read->buffer)
		room++;
	if (room == ROOMS || room_bytes[room] < read->bytes) {
		wrong("a request with a room that isn't one", read->buffer);
		return (NTSTATUS)WRONG_FIELD;
	}
	for (uint32_t i = 0; i < waiting_count + 2; i++) {
		const Held *const other = i < waiting_count ? &waiting[i] : &filling[i - waiting_count];
		if (other->block && (other->copy.buffer == read->buffer || other->copy.picture == read->picture))
			wrong("two requests with one room", read->buffer);
	}
	if (waiting_count == READS) {
		wrong("too many requests", waiting_count);
		return (NTSTATUS)WRONG_FIELD;
	}
	if (state == PSCAM_ABSENT)
		return (NTSTATUS)GONE;
	memset(rooms[room], NOBODYS, read->bytes);
	waiting[waiting_count++] = hold(read, sizeof *read, NEVER);
	return STATUS_PENDING;
}

static NTSTATUS answer(PscamHeader *block)
{
	switch (block->code) {
	case PSCAM_STATE:
		if (state == PSCAM_ABSENT && habits.absent_is)
			return (NTSTATUS)habits.absent_is;
		if (!habits.mute)
			((PscamState *)block)->state = state;
		return STATUS_SUCCESS;
	case PSCAM_START:
		if (((PscamStart *)block)->colour != PSCAM_COLOUR_BAYER || ((PscamStart *)block)->unused)
			wrong("a start with colour as", ((PscamStart *)block)->colour);
		return begin_change(block, PSCAM_READY, habits.start_ms);
	case PSCAM_STOP:
		return begin_change(block, PSCAM_STREAMING, habits.stop_ms);
	case PSCAM_READ:
		return take_read((PscamRead *)block);
	case PSCAM_DEPTH_TABLE: {
		const PscamDepthTable *const asked = (const PscamDepthTable *)block;
		if (asked->entries != PSCAM_TABLE_ENTRIES || !asked->table || asked->table % 2 != 0 || asked->mode != PSCAM_TABLE_RAW) {
			wrong("a table with entries", asked->entries);
			return (NTSTATUS)WRONG_FIELD;
		}
		raw_kept = true;
		for (uint32_t raw = 0; raw < PSCAM_TABLE_ENTRIES; raw++)
			((uint16_t *)(uintptr_t)asked->table)[raw] = habits.empty_table ? 0 : driver_mm(raw);
		return STATUS_SUCCESS;
	}
	case PSCAM_PACKED:
		packed = ((PscamPacked *)block)->packed != 0;
		return STATUS_SUCCESS;
	case PSCAM_VERSION:
		if (state == PSCAM_ABSENT)
			return (NTSTATUS)NOT_READY;
		((PscamVersion *)block)->major = 5;
		((PscamVersion *)block)->minor = 1;
		return STATUS_SUCCESS;
	case PSCAM_REGISTRATION:
		((PscamRegistration *)block)->distance = 120.0;
		((PscamRegistration *)block)->pixel_size = 0.1042;
		((PscamRegistration *)block)->width = 640;
		return STATUS_SUCCESS;
	case PSCAM_TIMING:
		((PscamTiming *)block)->depth_period = ((PscamTiming *)block)->colour_period = PICTURE_US;
		return STATUS_SUCCESS;
	case PSCAM_COUNTS:
		for (uint32_t kind = 0; kind < 2; kind++) {
			((PscamCounts *)block)->given[kind] = seen.given[kind];
			((PscamCounts *)block)->no_room[kind] = seen.missed[kind];
		}
		return STATUS_SUCCESS;
	case PSCAM_EVENT:
		((PscamEvent *)block)->event = state == PSCAM_ABSENT ? GONE : 0;
		return STATUS_SUCCESS;
	default:
		wrong("a code that isn't to be sent", block->code);
		return (NTSTATUS)NO_SUCH_CODE;
	}
}

static void note(uint32_t what)
{
	if (seen.ordered < DRIVER_ORDER)
		seen.order[seen.ordered] = (uint16_t)what;
	seen.ordered++;
}

static bool asked_anything(void)
{
	bool any = false;
	for (uint32_t i = 0; i < DRIVER_CODES; i++)
		any = any || seen.asked[i];
	return any;
}

static NTSTATUS camera_request(void *block)
{
	PscamHeader *const header = block;
	const uint32_t code = header->code;
	if (in_routine)
		wrong("a request in the routine, code", code);
	if ((uintptr_t)block % 16 != 0)
		wrong("a block that isn't aligned", (uint32_t)(uintptr_t)block);
	if (has(block)) {
		wrong("a block that the driver still has, for code", code);
		return (NTSTATUS)WRONG_FIELD;
	}
	if (code >= DRIVER_CODES)
		return answer(header);
	const bool later = code == PSCAM_START || code == PSCAM_STOP || code == PSCAM_READ;
	if (later && (!header->routine || header->unused[0] || header->unused[1] || header->unused[2]))
		wrong("a block without a routine, or with more in it than is known, for code", code);
	if (habits.marked && !*habits.marked && !asked_anything())
		wrong("the first question of all isn't marked, code", code);
	seen.asked[code]++;
	if (code != PSCAM_STATE)
		note(code);
	if (code != PSCAM_STATE && code != PSCAM_READ)
		printf("driver: code %u, at %u ms\n", (unsigned)code, (unsigned)driver_ms());
	while (habits.hangs[code])
		(void)wait_until(NEVER, false);
	if (habits.refuses[code] && seen.asked[code] > habits.after[code])
		return (NTSTATUS)habits.refuses[code];
	if (habits.never[code] && !later)
		return STATUS_PENDING;
	return answer(header);
}

static uint32_t xam_message(uint32_t app, uint32_t message, void *with, uint32_t bytes)
{
	static const uint32_t KNOWN[6] = { 0, 5, 0, 0x511C, 0x40000830, 0 };
	note(DRIVER_XAM);
	const bool begins = message == 0x2B003;
	if (habits.marked && !*habits.marked)
		wrong("a word to xam that isn't marked", message);
	if (app != 0xFE || (!begins && message != 0x2B004) || bytes != 0 || (begins && memcmp(with, KNOWN, sizeof KNOWN) != 0) ||
		begins == seen.told)
		wrong("another message to xam", message);
	while (habits.xam_hangs)
		(void)wait_until(NEVER, false);
	seen.told_times += begins;
	seen.told = begins && NT_SUCCESS((NTSTATUS)habits.xam_answers);
	return habits.xam_answers;
}

uint32_t XexGetModuleHandle(const char *module_name, HANDLE *module)
{
	*module = strcmp(module_name, "xboxkrnl.exe") == 0 ? KERNEL : strcmp(module_name, "xam.xex") == 0 ? XAM : 0;
	return *module ? 0 : NOT_FOUND;
}

NTSTATUS XexGetProcedureAddress(HANDLE module, uint32_t ordinal, void **address)
{
	*address = NULL;
	if (module == KERNEL && ordinal == PSCAM_ORDINAL && !habits.no_call)
		*address = (void *)(uintptr_t)camera_request;
	if (module == XAM && ordinal == XAM_MESSAGE)
		*address = (void *)(uintptr_t)xam_message;
	return *address ? STATUS_SUCCESS : (NTSTATUS)NOT_FOUND;
}
