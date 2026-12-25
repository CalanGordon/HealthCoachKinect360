// Tests src/camera.c on GitHub's machine, against a stand-in for the console's kernel and its driver for the Kinect
// (tests/driver.h): how the camera's code goes about it when all is well, and when the sensor, the driver or the user
// does anything else. Each story runs in a process of its own, as the app begins the camera once.

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>

#include "../src/app_log.h"
#include "../src/camera.h"
#include "../src/pscam.h"
#include "driver.h"

enum { COLOUR, DEPTH, SMALL = DEPTH_ROWS * DEPTH_COLUMNS };

static bool failed;

static void expect(bool holds, const char *what, int line)
{
	if (holds)
		return;
	printf("line %d, at %u ms, not so: %s\n", line, (unsigned)driver_ms(), what);
	failed = true;
}
#define EXPECT(condition) expect(condition, #condition, __LINE__)

static CameraState look(void)
{
	CameraState state;
	camera_read(&state);
	return state;
}

// Whether the last small picture is the one distance everywhere.
static bool small_is(uint32_t mm)
{
	static uint16_t small[SMALL];
	uint32_t came_us;
	if (!camera_depth(small, 0, &came_us))
		return false;
	for (uint32_t i = 0; i < SMALL; i++) {
		if (small[i] != mm)
			return false;
	}
	return true;
}

// Whether the newest of the pictures that came together is the one made small, whenever the thread gets round to them.
static bool newest_is_small(void)
{
	bool newest = true;
	for (uint32_t i = 0; i < 12; i++) {
		habits.late_ms = 90;
		driver_wait(500 + i * 7);
		habits.silent = true;
		habits.late_ms = 0;
		driver_wait(300);
		newest = newest && small_is(driver_mm(seen.last_raw));
		habits.silent = false;
	}
	return newest;
}

// When the last depth picture came.
static uint32_t depth_came(void)
{
	static uint16_t small[SMALL];
	uint32_t came_us = 0;
	EXPECT(camera_depth(small, 0, &came_us) != 0);
	return came_us;
}

// The number that a colour picture is full of, or -1 if it isn't the same everywhere.
static int number_of(const uint8_t *picture)
{
	for (uint32_t i = 0; i < PSCAM_BAYER_BYTES; i++) {
		if (picture[i] != picture[0])
			return -1;
	}
	return picture[0];
}

// How long it took to come to rest once it was told to, ms, or `most`.
static uint32_t time_to_rest(uint32_t most)
{
	const uint32_t begin = driver_ms();
	camera_go(CAMERA_OFF);
	while (!camera_off() && driver_ms() - begin < most)
		driver_wait(10);
	return driver_ms() - begin;
}

static uint32_t time_to_close(void)
{
	const uint32_t begin = driver_ms();
	camera_close();
	return driver_ms() - begin;
}

// The mark that the app keeps on the disk while something is tried that might stop the console, how often it was made, and whether
// it can't be.
static bool marked;
static uint32_t marks;
static bool no_room;

static bool mark(void)
{
	if (no_room)
		return false;
	marked = true;
	marks++;
	return true;
}

static void unmark(void)
{
	marked = false;
}

// From here on whatever might stop the console is wrong without it.
static void open_marked(void)
{
	camera_marks(mark, unmark);
	habits.marked = &marked;
	camera_open();
}

// Whether a picture the link asked for is one whole picture: the one number everywhere.
static bool is_whole(CameraLook what)
{
	const uint8_t *picture = NULL;
	uint32_t bytes = 0;
	static DepthTable table;
	if (!camera_look(what, 1500, &picture, &bytes, &table))
		return false;
	bool same = bytes == (what == CAMERA_LOOK_DEPTH ? DEPTH_BYTES : (uint32_t)PSCAM_BAYER_BYTES);
	if (what == CAMERA_LOOK_COLOUR) {
		for (uint32_t i = 0; same && i < bytes; i++)
			same = picture[i] == picture[0];
	}
	uint16_t first[DEPTH_WIDTH];
	uint16_t row[DEPTH_WIDTH];
	depth_row(picture, DEPTH_BYTES, 0, first);
	for (uint32_t y = 0; same && what == CAMERA_LOOK_DEPTH && y < DEPTH_HEIGHT; y++) {
		depth_row(picture, bytes, y, row);
		for (uint32_t x = 0; same && x < DEPTH_WIDTH; x++)
			same = row[x] == first[0];
	}
	same = same && table.mm[800] == driver_mm(800);
	camera_look_done();
	return same;
}

// When all is well ---------------------------------------------------------------------------------------------------

static void all_is_well(void)
{
	camera_open();
	driver_wait(1000);
	// Nothing at all is asked by itself.
	EXPECT(seen.ordered == 0 && seen.asked[PSCAM_STATE] == 0);
	EXPECT(look().known && camera_off() && look().state == UINT32_MAX);

	camera_go(CAMERA_COLOUR);
	EXPECT(!camera_off());
	driver_wait(3000);
	static const uint16_t ORDER[] = { DRIVER_XAM, PSCAM_START, PSCAM_DEPTH_TABLE, PSCAM_PACKED, PSCAM_READ, PSCAM_READ,
		PSCAM_READ, PSCAM_READ, PSCAM_READ, PSCAM_READ, PSCAM_READ, PSCAM_READ };
	EXPECT(memcmp(seen.order, ORDER, sizeof ORDER) == 0);
	CameraState now = look();
	EXPECT(now.step == CAMERA_COLOUR && now.goal == CAMERA_COLOUR && now.state == PSCAM_STREAMING && now.told);
	EXPECT(now.own_table && !now.stuck && now.out == 8);
	EXPECT(now.depth.pictures > 60 && now.depth.pictures == seen.given[DEPTH] && now.colour.pictures == seen.given[COLOUR]);
	EXPECT(now.depth.lost == 0 && now.depth.skipped == 0 && now.depth.failed == 0 && seen.missed[DEPTH] == 0);
	EXPECT(now.colour.lost == 0 && now.colour.skipped == 0 && now.colour.failed == 0 && seen.missed[COLOUR] == 0);
	EXPECT(now.depth.gap_us > 33000 && now.depth.gap_us < 33700 && now.colour.gap_us > 33000 && now.colour.gap_us < 33700);
	EXPECT(now.depth.bytes == PSCAM_DEPTH_PACKED_BYTES && now.colour.bytes == PSCAM_BAYER_BYTES && now.said == SMALL);
	EXPECT(small_is(driver_mm(seen.last_raw)));

	EXPECT(is_whole(CAMERA_LOOK_DEPTH) && is_whole(CAMERA_LOOK_COLOUR) && is_whole(CAMERA_LOOK_DEPTH));
	char text[1024];
	const size_t length = camera_describe(text, sizeof text);
	EXPECT(length == strlen(text) && length < sizeof text - 1);
	EXPECT(strstr(text, "\"step\":\"colour\"") && strstr(text, "\"fps\":30.0"));

	// Off, with every request back before the stop; and all of it once more, without colour.
	EXPECT(time_to_rest(5000) < 700);
	EXPECT(seen.asked[PSCAM_STOP] == 1 && seen.out_at_stop == 0 && driver_state() == PSCAM_READY && !seen.told);
	now = look();
	EXPECT(now.out == 0 && now.depth.gap_us == 0 && !now.told && now.state == PSCAM_READY);
	const uint32_t asked = seen.ordered;
	driver_wait(60000);
	EXPECT(seen.ordered == asked && camera_off());

	const uint32_t colours = seen.reads[COLOUR];
	camera_go(CAMERA_DEPTH);
	driver_wait(3000);
	now = look();
	EXPECT(now.step == CAMERA_DEPTH && now.depth.pictures > 60 && now.depth.pictures < 75 && now.depth.lost == 0);
	EXPECT(now.colour.gap_us == 0);
	EXPECT(seen.reads[COLOUR] == colours && seen.asked[PSCAM_START] == 2 && seen.told);
	EXPECT(small_is(driver_mm(seen.last_raw)));

	// The app ends without a word.
	EXPECT(time_to_close() < 1000);
	EXPECT(seen.asked[PSCAM_STOP] == 2 && seen.out_at_stop == 0 && driver_out() == 0 && driver_state() == PSCAM_READY);
	EXPECT(!seen.told && camera_off());
}

// Whether the last three colour pictures are kept, and each is lent when one of its time is asked for: of the times of the three
// depth pictures before the last, as what goes with that may still be to come.
static bool three_are_kept(void)
{
	enum { PICTURE_US = 33333 };
	const uint32_t came_us = depth_came() - PICTURE_US;
	int numbers[3];
	for (uint32_t i = 0; i < 3; i++) {
		const uint8_t *const picture = camera_colour(came_us - i * PICTURE_US);
		numbers[i] = picture ? number_of(picture) : -1;
	}
	camera_colour_done();
	return numbers[0] >= 0 && numbers[1] == ((numbers[0] + 127) & 127) && numbers[2] == ((numbers[0] + 126) & 127);
}

// Whoever wants the player's own colours borrows one colour picture after another.
static void colours_are_lent(void)
{
	camera_open();
	camera_go(CAMERA_COLOUR);
	driver_wait(3000);
	// None is kept that nobody wants.
	EXPECT(!camera_colour(depth_came()));
	uint32_t found = 0;
	uint32_t whole = 0;
	for (uint32_t i = 0; i < 40; i++) {
		driver_wait(40 + i * 7 % 90);
		const uint8_t *const picture = camera_colour(depth_came());
		if (!picture)
			continue;
		found++;
		const int number = number_of(picture);
		// However long it is kept, nobody writes to it.
		driver_wait(i * 13 % 300);
		whole += number >= 0 && number_of(picture) == number;
	}
	EXPECT(found == 40 && whole == 40);

	// The one nearest to a time, of the last few; and none from another time.
	camera_colour_done();
	driver_wait(200);
	EXPECT(three_are_kept());
	const uint32_t came_us = depth_came();
	EXPECT(!camera_colour(came_us + 100000) && !camera_colour(came_us - 1000000));
	camera_colour_done();

	// After a while without a word no more are kept.
	driver_wait(3000);
	EXPECT(!camera_colour(depth_came()));
	driver_wait(100);
	EXPECT(camera_colour(depth_came()) != NULL);
	// One that is lent as the pictures end stays as it is, too.
	const uint8_t *const last = camera_colour(depth_came());
	const int number = last ? number_of(last) : -1;
	EXPECT(time_to_rest(5000) < 700);
	EXPECT(number >= 0 && number_of(last) == number);
	camera_go(CAMERA_COLOUR);
	driver_wait(2000);
	EXPECT(number_of(last) == number);
	EXPECT(time_to_close() < 1000);
}

// The clock counts microseconds in 32 bits, which go round every 72 minutes: after a pause of more than half of that, what was
// kept before it mustn't pass for what is new.
static void colours_after_a_pause(void)
{
	camera_open();
	camera_go(CAMERA_COLOUR);
	driver_wait(3000);
	(void)camera_colour(depth_came());
	driver_wait(300);
	EXPECT(three_are_kept());
	EXPECT(time_to_rest(5000) < 700);
	driver_wait(40 * 60 * 1000);
	camera_go(CAMERA_COLOUR);
	driver_wait(3000);
	EXPECT(!camera_colour(depth_came()));
	camera_colour_done();
	driver_wait(300);
	EXPECT(three_are_kept());
	EXPECT(time_to_close() < 1000);
}

static void step_by_step(void)
{
	camera_open();
	camera_go(CAMERA_STATE);
	driver_wait(5000);
	EXPECT(look().step == CAMERA_STATE && look().state == PSCAM_READY && seen.asked[PSCAM_STATE] == 1 && seen.ordered == 0);
	camera_go(CAMERA_TITLE);
	driver_wait(1000);
	EXPECT(look().step == CAMERA_TITLE && seen.told && seen.ordered == 1);
	camera_go(CAMERA_START);
	driver_wait(5000);
	EXPECT(look().step == CAMERA_START && look().state == PSCAM_STREAMING && seen.ordered == 2);
	EXPECT(driver_state() == PSCAM_STREAMING);
	camera_go(CAMERA_TABLE);
	driver_wait(1000);
	EXPECT(look().step == CAMERA_TABLE && seen.asked[PSCAM_DEPTH_TABLE] == 1 && seen.ordered == 3 && look().own_table);
	camera_go(CAMERA_PACKED);
	driver_wait(1000);
	EXPECT(look().step == CAMERA_PACKED && seen.asked[PSCAM_PACKED] == 1 && seen.ordered == 4);
	camera_go(CAMERA_DEPTH);
	driver_wait(1000);
	EXPECT(look().step == CAMERA_DEPTH && look().depth.pictures > 20 && seen.reads[COLOUR] == 0);
	camera_go(CAMERA_COLOUR);
	driver_wait(1000);
	EXPECT(look().step == CAMERA_COLOUR && look().colour.pictures > 20 && seen.asked[PSCAM_START] == 1);

	// The questions beside the way are asked once each, and the pictures don't mind.
	static const uint8_t CODES[CAMERA_ASKS] = { [CAMERA_ASK_VERSION] = PSCAM_VERSION,
		[CAMERA_ASK_REGISTRATION] = PSCAM_REGISTRATION,
		[CAMERA_ASK_TIMING] = PSCAM_TIMING,
		[CAMERA_ASK_COUNTS] = PSCAM_COUNTS,
		[CAMERA_ASK_EVENT] = PSCAM_EVENT };
	for (uint32_t i = CAMERA_ASK_TITLE; i < CAMERA_ASKS; i++) {
		camera_ask((CameraAsk)i);
		driver_wait(500);
		EXPECT(!CODES[i] || seen.asked[CODES[i]] == 1);
	}
	EXPECT(seen.told_times == 1 && look().depth.lost == 0 && look().colour.lost == 0 && look().depth.gap_us != 0);

	// Back to a step before the pictures ends them.
	camera_go(CAMERA_STATE);
	driver_wait(2000);
	EXPECT(look().step == CAMERA_STATE && driver_state() == PSCAM_READY);
	EXPECT(seen.asked[PSCAM_STOP] == 1 && seen.out_at_stop == 0);
	EXPECT(time_to_rest(1000) < 200 && !seen.told);
}

static void asked_with_the_camera_off(void)
{
	camera_open();
	// How the cameras lie is asked only of a sensor that has said it is new enough.
	camera_ask(CAMERA_ASK_REGISTRATION);
	driver_wait(500);
	EXPECT(seen.ordered == 0);
	camera_ask(CAMERA_ASK_VERSION);
	driver_wait(500);
	camera_ask(CAMERA_ASK_REGISTRATION);
	driver_wait(500);
	EXPECT(seen.asked[PSCAM_VERSION] == 1 && seen.asked[PSCAM_REGISTRATION] == 1 && seen.ordered == 2);
	// Told so, xam is told the end of it too, though the camera was never on.
	camera_ask(CAMERA_ASK_TITLE);
	driver_wait(500);
	EXPECT(seen.told && look().told && camera_off());
	camera_go(CAMERA_OFF);
	driver_wait(500);
	EXPECT(!seen.told && !look().told && seen.told_times == 1);
}

static void by_name(void)
{
	camera_open();
	EXPECT(!camera_command("camera", "") && !camera_command("camera", "title!") && !camera_command("camera", "version"));
	EXPECT(!camera_command("camera-ask", "") && !camera_command("camera-ask", "depth") && !camera_command("camera-keep", "1"));
	EXPECT(!camera_command("start", "depth") && !camera_command("", "off"));
	driver_wait(1000);
	EXPECT(seen.asked[PSCAM_STATE] == 0 && seen.ordered == 0);
	EXPECT(camera_command("camera-keep", "on") && camera_command("camera", "depth"));
	driver_wait(3000);
	EXPECT(look().step == CAMERA_DEPTH && look().keep && look().depth.pictures > 20);
	EXPECT(camera_command("camera-ask", "counts") && camera_command("camera-keep", "off"));
	// One question at a time: the link is told that this one isn't taken.
	EXPECT(!camera_command("camera-ask", "event"));
	driver_wait(1000);
	EXPECT(!look().keep && seen.asked[PSCAM_COUNTS] == 1 && seen.asked[PSCAM_EVENT] == 0);
	EXPECT(camera_command("camera", "off"));
	driver_wait(1000);
	EXPECT(camera_off());
}

// When something is refused ------------------------------------------------------------------------------------------

// The very first question is: whoever doesn't want it isn't asked again and again.
static void state_refused(void)
{
	habits.refuses[PSCAM_STATE] = 0xC0000022;
	camera_open();
	camera_go(CAMERA_DEPTH);
	driver_wait(20000);
	EXPECT(seen.asked[PSCAM_STATE] == 1 && seen.ordered == 0 && camera_off() && look().result == 0xC0000022);
	habits.refuses[PSCAM_STATE] = 0;
	camera_go(CAMERA_DEPTH);
	driver_wait(3000);
	EXPECT(look().step == CAMERA_DEPTH && look().depth.pictures > 20);
}

// Or it is put off, and its block is the driver's for good.
static void state_put_off(void)
{
	habits.never[PSCAM_STATE] = true;
	camera_open();
	camera_keep(true);
	camera_go(CAMERA_DEPTH);
	driver_wait(20000);
	EXPECT(look().stuck && seen.asked[PSCAM_STATE] == 1 && seen.ordered == 0 && look().step == CAMERA_OFF);
	EXPECT(time_to_rest(1000) < 200 && time_to_close() < 500 && seen.asked[PSCAM_STATE] == 1);
}

// The same while pictures come: that block isn't touched again, and nothing more is asked.
static void state_put_off_later(void)
{
	camera_open();
	camera_keep(true);
	camera_go(CAMERA_DEPTH);
	driver_wait(3000);
	const uint32_t before = seen.asked[PSCAM_STATE];
	habits.never[PSCAM_STATE] = true;
	driver_wait(20000);
	EXPECT(look().stuck && look().step == CAMERA_OFF && look().out == 0 && seen.asked[PSCAM_STATE] == before + 1);
	EXPECT(time_to_rest(1000) < 200 && time_to_close() < 500 && seen.asked[PSCAM_STATE] == before + 1);
}

// A question beside the way is, while pictures come: they are ended as they should be, and nothing follows.
static void question_put_off(void)
{
	habits.never[PSCAM_COUNTS] = true;
	camera_open();
	camera_keep(true);
	camera_go(CAMERA_COLOUR);
	driver_wait(3000);
	camera_ask(CAMERA_ASK_COUNTS);
	driver_wait(3000);
	EXPECT(look().stuck && look().step == CAMERA_OFF && look().out == 0 && driver_state() == PSCAM_READY);
	EXPECT(seen.asked[PSCAM_STOP] == 1 && seen.out_at_stop == 0);
	const uint32_t asked = seen.asked[PSCAM_STATE] + seen.ordered;
	camera_ask(CAMERA_ASK_VERSION);
	driver_wait(20000);
	EXPECT(seen.asked[PSCAM_STATE] + seen.ordered == asked);
	EXPECT(time_to_close() < 500 && !seen.told);
}

static void table_refused(void)
{
	habits.refuses[PSCAM_DEPTH_TABLE] = 0xC000000D;
	camera_open();
	camera_go(CAMERA_DEPTH);
	driver_wait(3000);
	static DepthTable usual;
	depth_table_usual(&usual);
	EXPECT(look().step == CAMERA_DEPTH && !look().own_table && look().depth.pictures > 20);
	EXPECT(small_is(usual.mm[seen.last_raw]) && usual.mm[seen.last_raw] != driver_mm(seen.last_raw));
}

// The driver's own says nothing beyond 4 m, where many a room's wall is.
static void table_goes_on(void)
{
	camera_open();
	camera_go(CAMERA_DEPTH);
	driver_wait(3000);
	const uint8_t *picture;
	uint32_t bytes;
	static DepthTable table;
	const bool looked = camera_look(CAMERA_LOOK_DEPTH, 1500, &picture, &bytes, &table);
	EXPECT(looked && look().own_table && driver_mm(1003) > 3900 && driver_mm(1020) == 0);
	EXPECT(table.mm[1003] == driver_mm(1003) && abs((int)table.mm[1020] - 5051) < 20 && table.mm[1045] == 0 && table.mm[2047] == 0);
	camera_look_done();
}

static bool ends_are(bool first, bool last)
{
	static uint16_t small[SMALL];
	uint32_t came_us;
	return camera_depth(small, 0, &came_us) && (small[0] != 0) == first && (small[1] != 0) == first && small[2] &&
		small[DEPTH_COLUMNS - 3] && (small[DEPTH_COLUMNS - 2] != 0) == last && (small[DEPTH_COLUMNS - 1] != 0) == last;
}

static void turned_round(void)
{
	habits.edge = DRIVER_FIRST_EDGE;
	camera_open();
	EXPECT(!camera_command("camera-turn", "") && !camera_command("camera-turn", "1"));
	camera_go(CAMERA_DEPTH);
	driver_wait(3000);
	EXPECT(!look().turned && ends_are(false, true));
	EXPECT(camera_command("camera-turn", "on"));
	driver_wait(200);
	EXPECT(look().turned && ends_are(true, false));
	EXPECT(camera_command("camera-turn", "off"));
	driver_wait(200);
	EXPECT(!look().turned && ends_are(false, true));
}

static void table_empty(void)
{
	habits.empty_table = true;
	camera_open();
	camera_go(CAMERA_DEPTH);
	driver_wait(3000);
	static DepthTable usual;
	depth_table_usual(&usual);
	EXPECT(!look().own_table && look().depth.pictures > 20 && small_is(usual.mm[seen.last_raw]));
}

static void packed_refused(void)
{
	habits.refuses[PSCAM_PACKED] = 0xC0000010;
	camera_open();
	camera_go(CAMERA_DEPTH);
	driver_wait(3000);
	EXPECT(look().step == CAMERA_DEPTH && look().depth.bytes == PSCAM_DEPTH_ROOM && look().depth.pictures > 20);
	EXPECT(small_is(driver_mm(seen.last_raw)));
}

static void xam_refuses(void)
{
	habits.xam_answers = 0x80004005;
	camera_open();
	camera_go(CAMERA_DEPTH);
	driver_wait(3000);
	EXPECT(!look().told && look().depth.pictures > 20 && seen.told_times == 1);
	EXPECT(time_to_rest(2000) < 700);
}

// A start that doesn't work, at once or in the end, isn't made again by itself.
static void start_goes_wrong(void)
{
	camera_open();
	camera_go(CAMERA_COLOUR);
	driver_wait(100000);
	EXPECT(seen.asked[PSCAM_START] == 1 && seen.asked[PSCAM_STOP] == 0 && seen.asked[PSCAM_READ] == 0);
	CameraState now = look();
	EXPECT(camera_off() && !now.stuck && now.goal == CAMERA_OFF && !seen.told && now.result != 0);
	// Told to, it is.
	camera_go(CAMERA_COLOUR);
	driver_wait(5000);
	EXPECT(seen.asked[PSCAM_START] == 2 && camera_off());
	EXPECT(time_to_close() < 500);
}

static void start_refused(void)
{
	habits.refuses[PSCAM_START] = 0xC000009C;
	start_goes_wrong();
}

static void start_fails(void)
{
	habits.fails[PSCAM_START] = 0xC000009C;
	start_goes_wrong();
}

static void start_refused_and_kept_at(void)
{
	habits.refuses[PSCAM_START] = 0xC00000A3;
	camera_open();
	camera_keep(true);
	camera_go(CAMERA_DEPTH);
	driver_wait(100000);
	// After 2 s, 4 s, 8 s and so on.
	EXPECT(seen.asked[PSCAM_START] == 6 && look().goal == CAMERA_DEPTH && !camera_off() && seen.told_times == 1);
	habits.refuses[PSCAM_START] = 0;
	driver_wait(64000);
	EXPECT(look().step == CAMERA_DEPTH && look().depth.pictures > 100 && seen.told_times == 1);
	// A picture having come, the next failure is the first of its kind again.
	driver_sensor(PSCAM_READY, 60000);
	driver_wait(12000);
	EXPECT(seen.asked[PSCAM_START] == 8 && look().step == CAMERA_DEPTH && look().depth.gap_us != 0);
	EXPECT(time_to_rest(5000) < 700);
}

// Called off while it waits to try again: it is off only once xam has been told so.
static void called_off_between_two_tries(void)
{
	habits.refuses[PSCAM_START] = 0xC00000A3;
	camera_open();
	camera_keep(true);
	camera_go(CAMERA_DEPTH);
	driver_wait(5000);
	EXPECT(seen.told && look().step == CAMERA_OFF && !camera_off());
	EXPECT(time_to_rest(1000) < 200 && !seen.told);
}

// The start is done, but the sensor takes its time to send, or doesn't.
static void slow_to_send(void)
{
	habits.sends_ms = 2000;
	camera_open();
	camera_go(CAMERA_DEPTH);
	driver_wait(5000);
	EXPECT(look().step == CAMERA_DEPTH && look().depth.pictures > 40 && look().depth.lost == 0);
	EXPECT(seen.asked[PSCAM_START] == 1);
}

static void never_sends(void)
{
	habits.sends_ms = 60000;
	camera_open();
	camera_go(CAMERA_DEPTH);
	driver_wait(20000);
	EXPECT(camera_off() && seen.asked[PSCAM_START] == 1 && seen.asked[PSCAM_STOP] == 0 && seen.asked[PSCAM_READ] == 0);
}

static void start_never_ends(void)
{
	habits.never[PSCAM_START] = true;
	camera_open();
	camera_keep(true);
	camera_go(CAMERA_DEPTH);
	driver_wait(30000);
	EXPECT(look().stuck && look().late && seen.asked[PSCAM_START] == 1 && look().step == CAMERA_OFF);
	const uint32_t asked = seen.asked[PSCAM_STATE] + seen.ordered;
	// The driver still has the start's block, so the camera isn't at rest.
	EXPECT(time_to_rest(5000) == 5000 && !seen.told && driver_left() == 1);
	// No more requests, whatever is asked for: just the end of it, to xam.
	camera_go(CAMERA_COLOUR);
	camera_ask(CAMERA_ASK_COUNTS);
	driver_wait(30000);
	EXPECT(seen.asked[PSCAM_STATE] + seen.ordered == asked + 1);
	EXPECT(time_to_close() < 500);
}

// It ends later than most, but in time: the app doesn't end before the driver has let go of it.
static void start_ends_late(void)
{
	habits.start_ms = 12000;
	camera_open();
	camera_go(CAMERA_COLOUR);
	driver_wait(1000);
	EXPECT(time_to_rest(30000) < 14000 && driver_left() == 0 && driver_state() == PSCAM_READY && !look().stuck);
	EXPECT(seen.asked[PSCAM_STOP] == 1 && seen.asked[PSCAM_READ] == 0 && !seen.told && time_to_close() < 500);
}

// Or only once it was given up.
static void start_ends_too_late(void)
{
	habits.start_ms = 25000;
	camera_open();
	camera_go(CAMERA_DEPTH);
	driver_wait(21000);
	EXPECT(look().stuck && look().late && driver_left() == 1);
	const uint32_t took = time_to_rest(15000);
	EXPECT(took > 3000 && took < 5000 && !look().late && driver_left() == 0 && seen.asked[PSCAM_STOP] == 0);
	EXPECT(time_to_close() < 500);
}

static void stop_never_ends(void)
{
	habits.never[PSCAM_STOP] = true;
	camera_open();
	camera_go(CAMERA_DEPTH);
	driver_wait(3000);
	EXPECT(time_to_rest(15000) == 15000 && look().late && driver_left() == 1);
	EXPECT(look().stuck && seen.asked[PSCAM_STOP] == 1 && seen.out_at_stop == 0);
	camera_go(CAMERA_DEPTH);
	driver_wait(5000);
	EXPECT(seen.asked[PSCAM_START] == 1);
	EXPECT(time_to_close() < 500 && seen.asked[PSCAM_STOP] == 1);
}

static void stop_ends_late(void)
{
	habits.stop_ms = 3000;
	camera_open();
	camera_go(CAMERA_DEPTH);
	driver_wait(3000);
	const uint32_t took = time_to_rest(15000);
	EXPECT(took > 2900 && took < 4000 && driver_left() == 0 && !look().stuck && driver_state() == PSCAM_READY);
	camera_go(CAMERA_DEPTH);
	driver_wait(3000);
	EXPECT(seen.asked[PSCAM_START] == 2 && look().depth.pictures > 20);
	EXPECT(time_to_close() < 5000 && driver_left() == 0 && seen.asked[PSCAM_STOP] == 2);
}

static void stop_refused(void)
{
	habits.refuses[PSCAM_STOP] = 0xC0000001;
	camera_open();
	camera_go(CAMERA_DEPTH);
	driver_wait(3000);
	EXPECT(time_to_rest(10000) < 1000 && !look().stuck && look().out == 0);
	// It sends still, and that is taken as it is.
	camera_go(CAMERA_DEPTH);
	driver_wait(3000);
	EXPECT(seen.asked[PSCAM_START] == 1 && look().step == CAMERA_DEPTH && look().depth.gap_us != 0);
}

// Requests for pictures ----------------------------------------------------------------------------------------------

static void reads_refused(void)
{
	habits.refuses[PSCAM_READ] = 0xC000000D;
	camera_open();
	camera_go(CAMERA_COLOUR);
	driver_wait(20000);
	EXPECT(seen.asked[PSCAM_READ] == 1 && seen.asked[PSCAM_START] == 1 && seen.asked[PSCAM_STOP] == 1);
	EXPECT(camera_off() && look().result == 0 && look().depth.failed == 1 && driver_state() == PSCAM_READY);
}

// The third is; the first two come back before the stop.
static void third_read_refused(void)
{
	habits.refuses[PSCAM_READ] = 0xC000009A;
	habits.after[PSCAM_READ] = 2;
	camera_open();
	camera_go(CAMERA_DEPTH);
	driver_wait(20000);
	EXPECT(seen.asked[PSCAM_READ] == 3 && seen.asked[PSCAM_STOP] == 1 && seen.out_at_stop == 0 && camera_off());
	EXPECT(look().out == 0 && driver_out() == 0);
}

static void later_read_refused(void)
{
	habits.refuses[PSCAM_READ] = 0xC000009A;
	habits.after[PSCAM_READ] = 40;
	camera_open();
	camera_go(CAMERA_COLOUR);
	driver_wait(20000);
	EXPECT(seen.asked[PSCAM_READ] == 41 && seen.asked[PSCAM_STOP] == 1 && seen.out_at_stop == 0 && camera_off());
	EXPECT(look().depth.failed + look().colour.failed == 1 && driver_out() == 0);
}

static void reads_fail(void)
{
	habits.fails[PSCAM_READ] = 0xC000009C;
	camera_open();
	camera_go(CAMERA_DEPTH);
	driver_wait(20000);
	EXPECT(camera_off() && look().depth.failed == 8 && look().depth.pictures == 0 && seen.asked[PSCAM_STOP] == 1);
	EXPECT(seen.asked[PSCAM_START] == 1 && driver_out() == 0);
	// Told to, it begins afresh, and one in three doesn't matter.
	habits.fails_every = 3;
	camera_go(CAMERA_DEPTH);
	driver_wait(4000);
	EXPECT(look().step == CAMERA_DEPTH && look().depth.pictures > 20 && look().depth.failed > 10);
}

// Now and then one does, and the pictures go on.
static void some_reads_fail(void)
{
	habits.fails[PSCAM_READ] = 0xC000009C;
	habits.fails_every = 3;
	camera_open();
	camera_go(CAMERA_DEPTH);
	driver_wait(10000);
	EXPECT(look().step == CAMERA_DEPTH && look().depth.failed > 50 && look().depth.pictures > 150);
	EXPECT(seen.asked[PSCAM_START] == 1 && look().out == 4);
}

// Told to go on while it puts things back, it does.
static void told_to_go_on_meanwhile(void)
{
	habits.refuses[PSCAM_READ] = 0xC000009A;
	habits.after[PSCAM_READ] = 2;
	camera_open();
	camera_go(CAMERA_DEPTH);
	while (seen.asked[PSCAM_READ] < 3)
		driver_wait(10);
	EXPECT(seen.asked[PSCAM_STOP] == 0 && driver_out() == 2);
	habits.refuses[PSCAM_READ] = 0;
	camera_go(CAMERA_COLOUR);
	driver_wait(4000);
	EXPECT(look().step == CAMERA_COLOUR && look().colour.pictures > 20 && seen.asked[PSCAM_START] == 2);
	EXPECT(seen.asked[PSCAM_STOP] == 1 && seen.out_at_stop == 0);
}

// Or to do the same again.
static void told_the_same_meanwhile(void)
{
	habits.refuses[PSCAM_READ] = 0xC000009A;
	habits.after[PSCAM_READ] = 2;
	camera_open();
	camera_go(CAMERA_DEPTH);
	while (seen.asked[PSCAM_READ] < 3)
		driver_wait(10);
	habits.refuses[PSCAM_READ] = 0;
	camera_go(CAMERA_DEPTH);
	driver_wait(4000);
	EXPECT(look().step == CAMERA_DEPTH && look().depth.pictures > 20 && seen.asked[PSCAM_START] == 2);
}

static void no_memory(void)
{
	habits.rooms = 2;
	camera_open();
	camera_go(CAMERA_DEPTH);
	driver_wait(20000);
	EXPECT(camera_off() && seen.asked[PSCAM_READ] == 2 && seen.asked[PSCAM_STOP] == 1 && seen.out_at_stop == 0);
}

// No picture comes, and the requests stay out: then the sensor isn't stopped over them, and a picture may still come.
static void off_with_requests_out(void)
{
	habits.silent = true;
	camera_open();
	camera_go(CAMERA_DEPTH);
	driver_wait(3000);
	EXPECT(look().step == CAMERA_DEPTH && look().out == 4 && look().depth.pictures == 0);
	const uint32_t took = time_to_rest(15000);
	EXPECT(took > 5900 && took < 7000 && seen.asked[PSCAM_STOP] == 0 && !look().stuck);
	EXPECT(look().out == 4 && driver_out() == 4 && driver_state() == PSCAM_STREAMING);
	habits.silent = false;
	camera_go(CAMERA_DEPTH);
	driver_wait(3000);
	EXPECT(look().depth.pictures > 20 && look().out == 4 && driver_out() == 4 && seen.asked[PSCAM_START] == 1);
	EXPECT(small_is(driver_mm(seen.last_raw)));
	EXPECT(time_to_rest(5000) < 700 && seen.asked[PSCAM_STOP] == 1 && seen.out_at_stop == 0 && driver_out() == 0);
}

// An app that is to keep at it does stop it, to begin again: the driver keeps the requests over that, or ends them.
static void stop_with_requests_out(void)
{
	habits.silent = true;
	camera_open();
	camera_keep(true);
	camera_go(CAMERA_DEPTH);
	while (seen.asked[PSCAM_START] < 2 && driver_ms() < 40000)
		driver_wait(100);
	EXPECT(driver_ms() < 25000 && seen.asked[PSCAM_STOP] == 1 && seen.out_at_stop == 4 && !look().stuck);
	driver_wait(2000);
	EXPECT(look().out == 4 && driver_out() == 4 && look().depth.pictures == 0);
	habits.silent = false;
	driver_wait(3000);
	EXPECT(look().depth.pictures > 20 && look().out == 4 && driver_out() == 4 && seen.asked[PSCAM_START] == 2);
	EXPECT(small_is(driver_mm(seen.last_raw)));
	EXPECT(time_to_rest(5000) < 700 && seen.out_at_stop == 0 && driver_out() == 0);
}

static void stop_keeps_requests(void)
{
	habits.keeps = true;
	stop_with_requests_out();
}

static void stop_ends_requests(void)
{
	stop_with_requests_out();
}

// Off while the driver has them, and the app ends.
static void ends_with_requests_out(void)
{
	habits.silent = true;
	habits.keeps = true;
	camera_open();
	camera_go(CAMERA_COLOUR);
	driver_wait(3000);
	EXPECT(time_to_close() < 7000 && seen.asked[PSCAM_STOP] == 0 && driver_state() == PSCAM_STREAMING);
}

// How pictures come --------------------------------------------------------------------------------------------------

static void one_number(void)
{
	habits.one_number = true;
	camera_open();
	camera_go(CAMERA_DEPTH);
	driver_wait(3000);
	EXPECT(look().depth.pictures == seen.given[DEPTH] && look().depth.lost == 0 && small_is(driver_mm(seen.last_raw)));
	habits.late_ms = 90;
	driver_wait(2000);
	EXPECT(look().depth.skipped > 20 && look().depth.lost == 0);
	EXPECT(newest_is_small());
}

static void numbers_go_round(void)
{
	habits.first_number = UINT32_MAX - 20;
	camera_open();
	camera_go(CAMERA_COLOUR);
	driver_wait(3000);
	EXPECT(look().depth.pictures == seen.given[DEPTH] && look().depth.lost == 0 && look().colour.lost == 0);
	EXPECT(look().depth.pictures > 40 && small_is(driver_mm(seen.last_raw)));
	// Of several at once, the newest may have the smallest number.
	habits.late_ms = 90;
	for (uint32_t i = 0; i < 4; i++) {
		EXPECT(time_to_rest(5000) < 2000);
		habits.first_number = UINT32_MAX - 10 - i;
		seen.last_raw = 0;
		camera_go(CAMERA_DEPTH);
		// Until number 0 has come: the driver's raw numbers go by the picture's.
		while (seen.last_raw != 700)
			driver_wait(1);
		habits.silent = true;
		driver_wait(300);
		EXPECT(small_is(driver_mm(seen.last_raw)));
		habits.silent = false;
	}
}

// The thread gets to run too seldom: the newest of what has come is what counts.
static void thread_is_late(void)
{
	camera_open();
	camera_go(CAMERA_DEPTH);
	driver_wait(2000);
	habits.late_ms = 90;
	driver_wait(6000);
	CameraState now = look();
	EXPECT(now.depth.pictures > 200 && now.depth.skipped > 50 && now.depth.lost == 0 && seen.missed[DEPTH] == 0);
	EXPECT(now.depth.gap_us > 28000 && now.depth.gap_us < 40000);
	habits.late_ms = 250;
	driver_wait(6000);
	now = look();
	EXPECT(now.depth.lost > 20 && now.depth.lost <= seen.missed[DEPTH] && now.depth.lost + 8 >= seen.missed[DEPTH]);
	habits.late_ms = 0;
	driver_wait(1000);
	EXPECT(small_is(driver_mm(seen.last_raw)));
	EXPECT(is_whole(CAMERA_LOOK_DEPTH));
	EXPECT(newest_is_small());
}

// The sensor comes and goes ------------------------------------------------------------------------------------------

static void absent_at_first(void)
{
	driver_sensor(PSCAM_ABSENT, 0);
	camera_open();
	camera_go(CAMERA_DEPTH);
	driver_wait(60000);
	EXPECT(seen.asked[PSCAM_STATE] >= 28 && seen.asked[PSCAM_STATE] <= 32 && seen.ordered == 0);
	EXPECT(look().goal == CAMERA_DEPTH && look().state == PSCAM_ABSENT);
	driver_sensor(8, 0);
	driver_wait(14000);
	EXPECT(seen.ordered == 0);
	driver_sensor(PSCAM_READY, 0);
	driver_wait(10000);
	EXPECT(look().step == CAMERA_DEPTH && look().depth.pictures > 60 && look().depth.lost == 0);
	EXPECT(seen.asked[PSCAM_START] == 1);
}

static void absent_at_first_and_refused(void)
{
	habits.absent_is = 0xC000009D;
	absent_at_first();
}

// The driver says yes to the question, but nothing of the sensor: nobody is to take that for an answer.
static void mute(void)
{
	habits.mute = true;
	camera_open();
	camera_go(CAMERA_DEPTH);
	driver_wait(20000);
	EXPECT(seen.asked[PSCAM_STATE] >= 8 && seen.asked[PSCAM_STATE] <= 12 && seen.ordered == 0 && look().step == CAMERA_OFF);
	habits.mute = false;
	driver_wait(6000);
	EXPECT(look().step == CAMERA_DEPTH && look().depth.pictures > 20);
}

// It was ready a while ago, and is gone when it is to be started.
static void gone_before_the_start(void)
{
	camera_open();
	camera_go(CAMERA_TITLE);
	driver_wait(1000);
	driver_sensor(PSCAM_ABSENT, 0);
	camera_go(CAMERA_DEPTH);
	driver_wait(5000);
	EXPECT(seen.asked[PSCAM_START] == 0 && camera_off() && !seen.told);
}

static void called_off_while_it_waits(void)
{
	driver_sensor(1, 0);
	camera_open();
	camera_go(CAMERA_DEPTH);
	driver_wait(3000);
	EXPECT(!camera_off() && time_to_rest(5000) < 300 && seen.ordered == 0);
	camera_go(CAMERA_DEPTH);
	driver_wait(3000);
	EXPECT(time_to_close() < 300);
}

static void unplugged(void)
{
	camera_open();
	camera_go(CAMERA_COLOUR);
	driver_wait(3000);
	driver_sensor(PSCAM_ABSENT, 0);
	driver_wait(10000);
	EXPECT(camera_off() && seen.asked[PSCAM_STOP] == 0 && !look().stuck && look().state == PSCAM_ABSENT && !seen.told);
	driver_sensor(PSCAM_READY, 0);
	driver_wait(20000);
	EXPECT(camera_off() && seen.asked[PSCAM_START] == 1);
	camera_go(CAMERA_COLOUR);
	driver_wait(3000);
	EXPECT(look().depth.pictures > 20 && look().colour.pictures > 20 && look().depth.lost == 0);
}

// Pulled out and put back while the app keeps at it: the pictures come again by themselves.
static void plugged_in_again(void)
{
	camera_open();
	camera_keep(true);
	camera_go(CAMERA_COLOUR);
	driver_wait(3000);
	driver_sensor(PSCAM_ABSENT, 0);
	driver_wait(20000);
	EXPECT(!camera_off() && seen.asked[PSCAM_START] == 1 && look().state == PSCAM_ABSENT);
	driver_sensor(1, 0);
	driver_wait(3000);
	driver_sensor(PSCAM_READY, 0);
	driver_wait(4000);
	// Colour comes first: the sensor gives no depth in its first 5 s.
	EXPECT(look().step == CAMERA_COLOUR && look().colour.pictures > 20 && look().depth.pictures == 0);
	driver_wait(5000);
	EXPECT(look().depth.pictures > 60 && look().depth.lost == 0 && seen.asked[PSCAM_START] == 2 && seen.told_times == 1);
	EXPECT(small_is(driver_mm(seen.last_raw)));
	EXPECT(time_to_rest(5000) < 700 && seen.out_at_stop == 0);
}

static void plugged_in_again_with_requests_kept(void)
{
	habits.keeps = true;
	plugged_in_again();
}

static void plugged_in_again_and_refused(void)
{
	habits.absent_is = 0xC00000A3;
	plugged_in_again();
}

// It stops sending without a word, its state no longer what it was.
static void falls_asleep(void)
{
	camera_open();
	camera_go(CAMERA_DEPTH);
	driver_wait(3000);
	driver_sensor(PSCAM_READY, 60000);
	driver_wait(10000);
	EXPECT(camera_off() && seen.asked[PSCAM_STOP] == 0 && seen.asked[PSCAM_START] == 1 && !look().stuck);
}

// Its state is another for a moment, now and then, and the pictures go on.
static void away_for_a_moment(void)
{
	camera_open();
	camera_go(CAMERA_DEPTH);
	driver_wait(3000);
	for (uint32_t i = 0; i < 3; i++) {
		driver_sensor(8, 0);
		driver_wait(1700);
		driver_sensor(PSCAM_STREAMING, 0);
		driver_wait(2000);
		EXPECT(look().step == CAMERA_DEPTH && look().depth.gap_us != 0 && look().out == 4);
	}
	EXPECT(seen.asked[PSCAM_START] == 1 && time_to_rest(5000) < 700);
}

static void goes_silent(void)
{
	camera_open();
	camera_go(CAMERA_DEPTH);
	driver_wait(3000);
	const uint32_t pictures = look().depth.pictures;
	habits.silent = true;
	driver_wait(30000);
	// Left as it is, to be looked into.
	EXPECT(look().step == CAMERA_DEPTH && look().depth.pictures == pictures && look().depth.gap_us == 0 && look().out == 4);
	EXPECT(seen.asked[PSCAM_START] == 1 && !is_whole(CAMERA_LOOK_DEPTH));
	habits.silent = false;
	driver_wait(2000);
	EXPECT(look().depth.pictures > pictures + 40 && is_whole(CAMERA_LOOK_DEPTH));
	// Or begun again.
	camera_keep(true);
	habits.silent = true;
	driver_wait(13500);
	EXPECT(seen.asked[PSCAM_STOP] == 1);
	habits.silent = false;
	driver_wait(8000);
	EXPECT(seen.asked[PSCAM_START] == 2 && look().step == CAMERA_DEPTH && look().depth.gap_us != 0);
}

static void sends_already(void)
{
	driver_sensor(PSCAM_STREAMING, 0);
	camera_open();
	camera_go(CAMERA_DEPTH);
	driver_wait(3000);
	EXPECT(seen.asked[PSCAM_START] == 0 && look().depth.pictures > 60);
	EXPECT(time_to_rest(5000) < 700 && seen.asked[PSCAM_STOP] == 1);
}

// The end ------------------------------------------------------------------------------------------------------------

static void called_off_during_the_start(void)
{
	habits.start_ms = 3000;
	camera_open();
	camera_go(CAMERA_COLOUR);
	driver_wait(1000);
	const uint32_t took = time_to_rest(10000);
	EXPECT(took > 1900 && took < 3500 && seen.asked[PSCAM_STOP] == 1 && driver_state() == PSCAM_READY && !seen.told);
	EXPECT(seen.asked[PSCAM_READ] == 0);
}

// The start is over, but the sensor doesn't send yet: it is waited for, as it can't be stopped before.
static void called_off_before_it_sends(void)
{
	habits.sends_ms = 2000;
	camera_open();
	camera_go(CAMERA_COLOUR);
	driver_wait(1000);
	EXPECT(seen.asked[PSCAM_START] == 1 && driver_state() != PSCAM_STREAMING);
	EXPECT(time_to_rest(10000) < 3000 && seen.asked[PSCAM_STOP] == 1 && driver_state() == PSCAM_READY);
	EXPECT(seen.asked[PSCAM_READ] == 0);
}

static void ends_during_the_start(void)
{
	habits.start_ms = 5000;
	camera_open();
	camera_go(CAMERA_COLOUR);
	driver_wait(1000);
	EXPECT(driver_state() == PSCAM_READY && seen.asked[PSCAM_START] == 1);
	const uint32_t took = time_to_close();
	EXPECT(took > 3500 && took < 6000 && seen.asked[PSCAM_STOP] == 1 && driver_state() == PSCAM_READY && !seen.told);
	EXPECT(seen.asked[PSCAM_READ] == 0);
}

// A request that never returns: the app ends without its thread, and doesn't wait for it twice.
static void never_returns(void)
{
	habits.hangs[PSCAM_DEPTH_TABLE] = true;
	camera_open();
	camera_go(CAMERA_DEPTH);
	driver_wait(3000);
	EXPECT(!camera_off() && time_to_rest(15000) == 15000);
	const uint32_t took = time_to_close();
	EXPECT(took >= 900 && took < 1200);
}

static void never_returns_and_ends_at_once(void)
{
	habits.hangs[PSCAM_DEPTH_TABLE] = true;
	camera_open();
	camera_go(CAMERA_DEPTH);
	driver_wait(3000);
	char text[1024];
	(void)camera_describe(text, sizeof text);
	EXPECT(strstr(text, "\"asking\":\"the table of distances\"") && strstr(text, "\"step\":\"start\",\"taking\":\"table\""));
	const uint32_t took = time_to_close();
	EXPECT(took >= 13900 && took < 14500);
}

// A question asked beside the way to the pictures is waited for as well, so that the app's picture moves meanwhile.
static void question_never_returns(void)
{
	habits.hangs[PSCAM_VERSION] = true;
	camera_open();
	EXPECT(camera_ask(CAMERA_ASK_VERSION));
	driver_wait(1000);
	EXPECT(!camera_off() && time_to_rest(15000) == 15000);
	const uint32_t took = time_to_close();
	EXPECT(took >= 900 && took < 1200);
}

static void xam_never_answers(void)
{
	habits.xam_hangs = true;
	camera_open();
	EXPECT(camera_ask(CAMERA_ASK_TITLE));
	driver_wait(1000);
	char text[1024];
	(void)camera_describe(text, sizeof text);
	EXPECT(strstr(text, "\"asking\":\"xam\""));
	EXPECT(!camera_off() && time_to_rest(15000) == 15000);
	const uint32_t took = time_to_close();
	EXPECT(took >= 900 && took < 1200);
}

static void no_such_call(void)
{
	habits.no_call = true;
	camera_open();
	EXPECT(camera_off() && !look().known);
	camera_go(CAMERA_DEPTH);
	camera_ask(CAMERA_ASK_VERSION);
	driver_wait(3000);
	EXPECT(camera_off() && seen.ordered == 0 && seen.asked[PSCAM_STATE] == 0);
	const uint8_t *picture;
	uint32_t bytes;
	static DepthTable table;
	EXPECT(!camera_look(CAMERA_LOOK_DEPTH, 100, &picture, &bytes, &table));
	static uint16_t small[SMALL];
	uint32_t came_us;
	EXPECT(camera_depth(small, 0, &came_us) == 0 && !camera_colour(came_us));
	camera_colour_done();
	camera_close();
}

// The mark for whatever might stop the console -------------------------------------------------------------------------

// It is there while the kernel is asked for the first time, from before a start until pictures have come for ten seconds, and for as
// long as a stop takes.
static void marked_while_it_tries(void)
{
	open_marked();
	driver_wait(1000);
	// To ask how the sensor is is no risk once that has come back.
	camera_go(CAMERA_STATE);
	driver_wait(2000);
	EXPECT(look().step == CAMERA_STATE && !marked && marks == 1 && !look().trying);
	camera_go(CAMERA_OFF);
	driver_wait(1000);
	camera_go(CAMERA_STATE);
	driver_wait(2000);
	EXPECT(look().step == CAMERA_STATE && marks == 1 && seen.asked[PSCAM_STATE] > 1);
	camera_go(CAMERA_DEPTH);
	driver_wait(8000);
	EXPECT(marked && marks == 2 && look().trying && look().depth.pictures > 200 && look().depth.pictures < 300);
	driver_wait(4000);
	EXPECT(!marked && marks == 2 && !look().trying && look().depth.pictures > 300);
	driver_wait(60000);
	EXPECT(!marked && marks == 2);
	EXPECT(time_to_rest(5000) < 700 && seen.asked[PSCAM_STOP] == 1 && !seen.told);
	EXPECT(!marked && marks > 2);

	// Stopped before it has proved good, it ends well all the same.
	camera_go(CAMERA_DEPTH);
	driver_wait(3000);
	EXPECT(marked && look().depth.pictures < 300);
	EXPECT(time_to_rest(5000) < 700 && !marked && driver_state() == PSCAM_READY);
	// So does one that never came to pictures, and one that the app ends.
	camera_go(CAMERA_TITLE);
	driver_wait(1000);
	EXPECT(marked && seen.told);
	EXPECT(time_to_rest(1000) < 200 && !marked && !seen.told);
	camera_go(CAMERA_COLOUR);
	driver_wait(2000);
	EXPECT(marked && look().step == CAMERA_COLOUR);
	EXPECT(time_to_close() < 1000 && !marked && driver_state() == PSCAM_READY && !seen.told);
}

// The sensor is pulled out and put back: that is another start.
static void marked_after_it_was_away(void)
{
	open_marked();
	camera_keep(true);
	camera_go(CAMERA_DEPTH);
	driver_wait(15000);
	EXPECT(!marked && marks == 2);
	driver_sensor(PSCAM_ABSENT, 0);
	driver_wait(60000);
	EXPECT(!marked && marks == 2 && look().step == CAMERA_OFF);
	driver_sensor(PSCAM_READY, 0);
	for (uint32_t i = 0; i < 2000 && seen.asked[PSCAM_START] < 2; i++)
		driver_wait(10);
	EXPECT(marked && marks == 3 && seen.asked[PSCAM_START] == 2);
	driver_wait(30000);
	EXPECT(!marked && marks == 3 && look().step == CAMERA_DEPTH);
	EXPECT(time_to_close() < 1000 && !marked);
}

// Whatever never comes to its end leaves it there, for the next run to find.
static void mark_stays(uint32_t code, bool hangs)
{
	open_marked();
	camera_go(CAMERA_DEPTH);
	if (code == PSCAM_STOP) {
		driver_wait(15000);
		EXPECT(!marked && look().step == CAMERA_DEPTH);
	}
	(hangs ? habits.hangs : habits.never)[code] = true;
	if (code == PSCAM_STOP)
		(void)time_to_rest(1000);
	driver_wait(20000);
	EXPECT(!look().hangs);
	driver_wait(20000);
	EXPECT(marked && look().stuck != hangs && look().hangs == hangs && seen.asked[code] == 1);
	(void)time_to_close();
	EXPECT(marked);
}

// So is the first question of all if it is one beside the way: how the sensor is is asked before it.
static void marked_beside_the_way(void)
{
	no_room = true;
	open_marked();
	EXPECT(camera_ask(CAMERA_ASK_VERSION));
	driver_wait(1000);
	EXPECT(marks == 0 && seen.asked[PSCAM_STATE] == 0 && seen.asked[PSCAM_VERSION] == 0 && !look().stuck);
	no_room = false;
	EXPECT(camera_ask(CAMERA_ASK_VERSION));
	driver_wait(1000);
	EXPECT(marks == 1 && !marked && seen.asked[PSCAM_STATE] == 1 && seen.asked[PSCAM_VERSION] == 1);
	EXPECT(camera_ask(CAMERA_ASK_COUNTS));
	driver_wait(1000);
	EXPECT(marks == 1 && !marked && seen.asked[PSCAM_STATE] == 1 && seen.asked[PSCAM_COUNTS] == 1);
	EXPECT(time_to_close() < 1000);
}

static void mark_stays_after_the_first_question(void)
{
	mark_stays(PSCAM_STATE, false);
}

static void mark_stays_after_a_first_question_that_hangs(void)
{
	mark_stays(PSCAM_STATE, true);
}

static void mark_stays_after_a_start(void)
{
	mark_stays(PSCAM_START, false);
}

static void mark_stays_after_a_start_that_hangs(void)
{
	mark_stays(PSCAM_START, true);
}

static void mark_stays_after_a_stop(void)
{
	mark_stays(PSCAM_STOP, false);
}

static void mark_stays_after_a_stop_that_hangs(void)
{
	mark_stays(PSCAM_STOP, true);
}

// So does a picture that is asked for and never comes back, as the sensor isn't stopped then.
static void mark_stays_with_requests_out(void)
{
	habits.keeps = true;
	habits.silent = true;
	open_marked();
	camera_go(CAMERA_DEPTH);
	driver_wait(3000);
	EXPECT(marked && look().out == 4);
	(void)time_to_close();
	EXPECT(marked && seen.asked[PSCAM_STOP] == 0 && driver_out() == 4);
}

// Where it can't be made nothing is asked or started, and it is tried again by and by.
static void no_mark_no_start(void)
{
	no_room = true;
	open_marked();
	camera_keep(true);
	camera_go(CAMERA_DEPTH);
	driver_wait(60000);
	EXPECT(seen.asked[PSCAM_STATE] == 0 && seen.ordered == 0 && driver_state() == PSCAM_READY && !look().stuck);
	no_room = false;
	driver_wait(120000);
	EXPECT(look().step == CAMERA_DEPTH && look().depth.pictures > 300 && !marked && marks == 2);
	// A stop is made in any case.
	no_room = true;
	EXPECT(seen.wrong == 0);
	habits.marked = NULL;
	EXPECT(time_to_rest(5000) < 700 && seen.asked[PSCAM_STOP] == 1 && !seen.told);
}

// Anything at all in any order -----------------------------------------------------------------------------------------

static uint32_t chance(uint32_t *seed, uint32_t of)
{
	*seed = *seed * 1664525 + 1013904223;
	return (*seed >> 8) % of;
}

static void anything(uint32_t seed)
{
	habits.keeps = chance(&seed, 2);
	habits.start_ms = 50 + chance(&seed, 3000);
	habits.no_depth_ms = chance(&seed, 2) ? 5000 : 0;
	open_marked();
	while (driver_ms() < 40000) {
		switch (chance(&seed, 10)) {
		case 0:
			camera_go(CAMERA_OFF);
			break;
		case 1:
			camera_go((CameraStep)chance(&seed, CAMERA_STEPS));
			break;
		case 2:
			camera_go(CAMERA_COLOUR);
			break;
		case 3:
			camera_ask((CameraAsk)chance(&seed, CAMERA_ASKS));
			break;
		case 4:
			camera_keep(chance(&seed, 2));
			break;
		case 5:
			driver_sensor(PSCAM_ABSENT, 0);
			break;
		case 6:
		case 7:
			if (driver_state() == PSCAM_ABSENT)
				driver_sensor(PSCAM_READY, 0);
			break;
		case 8:
			habits.silent = !habits.silent && chance(&seed, 3) == 0;
			break;
		default:
			habits.late_ms = chance(&seed, 2) ? chance(&seed, 200) : 0;
			break;
		}
		driver_wait(chance(&seed, 2) ? chance(&seed, 50) : chance(&seed, 1500));
	}
	EXPECT(!look().stuck);
	// And after all of it, a picture.
	EXPECT(time_to_rest(15000) < 15000);
	habits.silent = false;
	habits.late_ms = 0;
	if (driver_state() == PSCAM_ABSENT)
		driver_sensor(PSCAM_READY, 60000);
	camera_go(CAMERA_COLOUR);
	driver_wait(10000);
	EXPECT(look().step == CAMERA_COLOUR && look().depth.gap_us != 0 && look().colour.gap_us != 0 && look().depth.lost == 0);
	EXPECT(small_is(driver_mm(seen.last_raw)));
	EXPECT(time_to_close() < 5000 && driver_out() == 0 && driver_state() == PSCAM_READY && !seen.told);
	EXPECT(!marked && marks > 0);
}

static void anything_1(void)
{
	anything(1);
}

static void anything_2(void)
{
	anything(2);
}

static void anything_3(void)
{
	anything(3);
}

static void anything_4(void)
{
	anything(4);
}

static void anything_5(void)
{
	anything(5);
}

static void anything_6(void)
{
	anything(6);
}

// --------------------------------------------------------------------------------------------------------------------

typedef struct {
	const char *name;
	void (*run)(void);
	FILE *said;
	pid_t process;
} Story;

static Story stories[] = {
	{ .name = "when all is well, pictures come, stop and come again", .run = all_is_well },
	{ .name = "colour pictures are lent", .run = colours_are_lent },
	{ .name = "colour pictures are lent after a long pause", .run = colours_after_a_pause },
	{ .name = "it goes a step at a time, and is asked things beside that", .run = step_by_step },
	{ .name = "it is asked things while it is off", .run = asked_with_the_camera_off },
	{ .name = "the link's commands do what they are called", .run = by_name },
	{ .name = "the first question is refused", .run = state_refused },
	{ .name = "the first question is put off", .run = state_put_off },
	{ .name = "the state is put off while pictures come", .run = state_put_off_later },
	{ .name = "a question beside the way is put off", .run = question_put_off },
	{ .name = "the table is refused", .run = table_refused },
	{ .name = "the table is empty", .run = table_empty },
	{ .name = "distances beyond the table's", .run = table_goes_on },
	{ .name = "a picture as in a looking-glass", .run = turned_round },
	{ .name = "packed pictures are refused", .run = packed_refused },
	{ .name = "xam refuses", .run = xam_refuses },
	{ .name = "the start is refused", .run = start_refused },
	{ .name = "the start fails in the end", .run = start_fails },
	{ .name = "the start is refused, and the app keeps at it", .run = start_refused_and_kept_at },
	{ .name = "it is called off between two tries", .run = called_off_between_two_tries },
	{ .name = "the sensor is slow to send", .run = slow_to_send },
	{ .name = "the sensor never sends", .run = never_sends },
	{ .name = "the start never ends", .run = start_never_ends },
	{ .name = "the start ends late", .run = start_ends_late },
	{ .name = "the start ends once it was given up", .run = start_ends_too_late },
	{ .name = "the stop never ends", .run = stop_never_ends },
	{ .name = "the stop ends late", .run = stop_ends_late },
	{ .name = "the stop is refused", .run = stop_refused },
	{ .name = "requests for pictures are refused", .run = reads_refused },
	{ .name = "the third request is refused", .run = third_read_refused },
	{ .name = "a later request is refused", .run = later_read_refused },
	{ .name = "requests come to nothing", .run = reads_fail },
	{ .name = "some requests come to nothing", .run = some_reads_fail },
	{ .name = "it is told to go on while it puts things back", .run = told_to_go_on_meanwhile },
	{ .name = "it is told the same again while it puts things back", .run = told_the_same_meanwhile },
	{ .name = "there is no memory", .run = no_memory },
	{ .name = "it is called off while requests are out", .run = off_with_requests_out },
	{ .name = "the driver keeps requests over a stop", .run = stop_keeps_requests },
	{ .name = "the driver ends requests at a stop", .run = stop_ends_requests },
	{ .name = "the app ends while requests are out", .run = ends_with_requests_out },
	{ .name = "every picture has the same number", .run = one_number },
	{ .name = "the numbers go round", .run = numbers_go_round },
	{ .name = "the thread is late", .run = thread_is_late },
	{ .name = "the sensor isn't there at first", .run = absent_at_first },
	{ .name = "the same, and the driver refuses to say so", .run = absent_at_first_and_refused },
	{ .name = "the driver says yes and nothing else", .run = mute },
	{ .name = "the sensor is gone before the start", .run = gone_before_the_start },
	{ .name = "it is called off while it waits for the sensor", .run = called_off_while_it_waits },
	{ .name = "the sensor is pulled out", .run = unplugged },
	{ .name = "the sensor is pulled out and put back", .run = plugged_in_again },
	{ .name = "the same, and the driver keeps the requests", .run = plugged_in_again_with_requests_kept },
	{ .name = "the same, and the driver refuses to say that it is gone", .run = plugged_in_again_and_refused },
	{ .name = "the sensor falls asleep", .run = falls_asleep },
	{ .name = "the sensor is away for a moment", .run = away_for_a_moment },
	{ .name = "the sensor goes silent", .run = goes_silent },
	{ .name = "the sensor sends already", .run = sends_already },
	{ .name = "it is called off during the start", .run = called_off_during_the_start },
	{ .name = "it is called off before the sensor sends", .run = called_off_before_it_sends },
	{ .name = "the app ends during the start", .run = ends_during_the_start },
	{ .name = "a request never returns", .run = never_returns },
	{ .name = "the same, and the app ends without having told it to rest", .run = never_returns_and_ends_at_once },
	{ .name = "a question asked beside it never returns", .run = question_never_returns },
	{ .name = "xam never answers", .run = xam_never_answers },
	{ .name = "the kernel has no such call", .run = no_such_call },
	{ .name = "what might stop the console is marked", .run = marked_while_it_tries },
	{ .name = "the same after the sensor was away", .run = marked_after_it_was_away },
	{ .name = "the first question of all may be one beside the way", .run = marked_beside_the_way },
	{ .name = "a first question that is put off leaves its mark", .run = mark_stays_after_the_first_question },
	{ .name = "a first question that never returns leaves its mark", .run = mark_stays_after_a_first_question_that_hangs },
	{ .name = "a start that never ends leaves its mark", .run = mark_stays_after_a_start },
	{ .name = "a start that never returns leaves its mark", .run = mark_stays_after_a_start_that_hangs },
	{ .name = "a stop that never ends leaves its mark", .run = mark_stays_after_a_stop },
	{ .name = "a stop that never returns leaves its mark", .run = mark_stays_after_a_stop_that_hangs },
	{ .name = "requests that stay out leave the mark", .run = mark_stays_with_requests_out },
	{ .name = "without a mark there is no start", .run = no_mark_no_start },
	{ .name = "anything at all, 1", .run = anything_1 },
	{ .name = "anything at all, 2", .run = anything_2 },
	{ .name = "anything at all, 3", .run = anything_3 },
	{ .name = "anything at all, 4", .run = anything_4 },
	{ .name = "anything at all, 5", .run = anything_5 },
	{ .name = "anything at all, 6", .run = anything_6 },
};

enum { STORIES = sizeof stories / sizeof stories[0] };

// All at once; what a story has said is shown if it went wrong.
int main(void)
{
	for (uint32_t i = 0; i < STORIES; i++) {
		Story *const story = &stories[i];
		story->said = tmpfile();
		if (!story->said) {
			perror("tmpfile");
			return 1;
		}
		(void)fflush(stdout);
		story->process = fork();
		if (story->process == 0) {
			(void)dup2(fileno(story->said), STDOUT_FILENO);
			(void)dup2(fileno(story->said), STDERR_FILENO);
			// Line by line, so that nothing is missing should it crash; and one that stands still is ended.
			(void)setvbuf(stdout, NULL, _IOLBF, 0);
			(void)alarm(100);
			story->run();
			EXPECT(seen.wrong == 0);
			exit(failed ? 1 : 0);
		}
	}
	for (uint32_t i = 0; i < STORIES; i++) {
		int status = -1;
		(void)waitpid(stories[i].process, &status, 0);
		char name[128];
		(void)snprintf(name, sizeof name, "camera: %s", stories[i].name);
		app_check(name, status == 0);
		if (status == 0)
			continue;
		printf("  ended with %d; it said:\n", status);
		rewind(stories[i].said);
		char line[512];
		while (fgets(line, sizeof line, stories[i].said))
			printf("  %s", line);
	}
	app_log_checks();
	uint32_t passed;
	uint32_t wrong;
	app_check_counts(&passed, &wrong);
	return wrong == 0 ? 0 : 1;
}
