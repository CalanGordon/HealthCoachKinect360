// Health Coach for a modified Xbox 360 with a Kinect: opens the display and runs the frames. The coach itself
// (src/coach.h) knows nothing of the console; this hands it the time, the buttons and what the Kinect says, shows and
// plays what it asks for, and keeps its file. The other parts held together here are the guard (src/guard_watch.h),
// which starts the app again if it stops, the sensor (src/sensor.h), the controllers (src/pad.h), the sound
// (src/sound.h), the one who watches the player through the Kinect (src/player_watch.h), and the live link (src/link.h),
// through which the owner's computer follows and drives it all.

#include <errno.h>
#include <pthread.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "app_log.h"
#include "camera.h"
#include "clock.h"
#include "coach.h"
#include "draw_console.h"
#include "ears.h"
#include "files.h"
#include "guard_watch.h"
#include "link.h"
#include "pad.h"
#include "player_watch.h"
#include "put.h"
#include "sensor.h"
#include "shot.h"
#include "sound.h"
#include "tune.h"
#include "ui.h"
#include "xsdk/gpu.h"
#include "xsdk/log.h"
#include "xsdk/present.h"
#include "xsdk/splash.h"
#include "xsdk/texture.h"
#include "xsdk/thread.h"
#include "xsdk/xam.h"

// The commit the workflow built.
#ifndef APP_BUILD
#define APP_BUILD "unnamed"
#endif

// The store's file, and where one goes that doesn't read as one, so that it isn't lost.
#define STORE_ODD_PATH "coach-unread.txt"

enum {
	BUFFERS = 2,
	SWAP_INTERVAL = 1,
	BEGIN_TIMEOUT_MS = 3000,
	FENCE_TIMEOUT_MS = 2000,
	SPLASH_MS = 1200,
	// The first frames show the app's name alone, and the second of them is read back.
	OPENING_FRAMES = 2,
	SOUND_CHECK_FRAME = 300,
	// The sensor's readings the coach is shown.
	STRAYS = 180,
	COMMANDS = 8,
	STATE_BYTES = 4096,
	STATE_WAIT_MS = 200,
	BAR_X = 520,
	BAR_Y = 400,
	BAR_WIDTH = 240,
	BAR_HEIGHT = 6,
	// Below the bar a picture of two halves, so many dots wide and high, each dot so many pixels.
	HALVES_Y = 420,
	HALVES_ACROSS = 60,
	HALVES_DOWN = 4,
	HALVES_DOT = 4,
};

// The halves' colours: little more than the ground's, and each of a colour's three parts another.
static const uint32_t HALF_LEFT = 0x00203448;
static const uint32_t HALF_RIGHT = 0x00482C18;

// How long the camera may take to come to rest before the app ends all the same: longer than a start and a stop together,
// both by a sensor that hardly answers.
static const double CAMERA_REST_SECONDS = 35.0;

static const char TITLE[] = "Health Coach";

typedef struct {
	char name[24];
	char value[40];
} Command;

static uint32_t screen_width;
static uint32_t screen_height;
static Coach coach;
static CoachInput input;
static float strays[STRAYS];
static DrawList list;
static CoachResume resume;
// When someone last pressed a button of a controller, rather than over the link, or clapped twice.
static double touched_at;

// The time from one frame to the next, smoothed, and how long the last frame's parts took: the coach's thinking, making
// the list of shapes, and giving it to the GPU, us.
static volatile uint32_t frame_us;
static volatile uint32_t think_us;
static volatile uint32_t list_us;
static volatile uint32_t play_us;

// Between the link's thread and the drawing thread.
static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
static Command commands[COMMANDS];
static uint32_t command_count;
static char state_text[STATE_BYTES];
static volatile uint32_t state_wanted;

// The link's side ----------------------------------------------------------------------------------------------------

static bool link_command(const char *name, const char *value)
{
	if (camera_command(name, value) || player_watch_command(name, value) || sensor_command(name, value) ||
		ears_command(name, value)) {
		app_log("app: %s %s, over the link", name, value);
		return true;
	}
	if (!coach_knows(name))
		return false;
	pthread_mutex_lock(&lock);
	const bool room = command_count < COMMANDS;
	if (room) {
		Command *const command = &commands[command_count++];
		(void)put(command->name, sizeof command->name, "%s", name);
		(void)put(command->value, sizeof command->value, "%s", value);
	}
	pthread_mutex_unlock(&lock);
	return room;
}

// The app's part of the state, as the drawing thread tells it between two frames, or as it last did if that stands.
static size_t link_state(char *text, size_t bytes)
{
	state_wanted = 1;
	for (uint32_t waited = 0; state_wanted && waited < STATE_WAIT_MS; waited += 5)
		(void)xsdk_thread_sleep(5);
	pthread_mutex_lock(&lock);
	const size_t used = put(text, bytes, "%s", state_text);
	pthread_mutex_unlock(&lock);
	return used;
}

static void answer_state(void)
{
	if (!state_wanted)
		return;
	XsdkPresentStats stats;
	xsdk_present_stats(&stats);
	SoundState sound;
	sound_read(&sound);
	const uint32_t frame = frame_us;
	pthread_mutex_lock(&lock);
	size_t used = put(state_text, sizeof state_text,
		",\"fps\":%.1f,\"think_ms\":%.2f,\"list_ms\":%.2f,\"play_ms\":%.2f,\"corners\":%u,\"dropped\":%u,\"flips\":%u,"
		"\"missed\":%u,\"touched_s\":%.0f,\"sound\":{\"on\":%s,\"played\":%u,\"silent\":%u,\"fewest\":%u,\"fill_us\":%u,\"slowest_us\":%u}",
		frame ? 1e6 / frame : 0.0, think_us / 1000.0, list_us / 1000.0, play_us / 1000.0, (unsigned)list.corner_count,
		(unsigned)list.dropped, (unsigned)stats.flips, (unsigned)stats.missed,
		touched_at > 0.0 ? clock_seconds() - touched_at : -1.0, sound.on ? "true" : "false",
		(unsigned)sound.played, (unsigned)sound.silent, (unsigned)sound.fewest, (unsigned)sound.fill_us,
		(unsigned)sound.slowest_us);
	if (used < sizeof state_text)
		used += coach_state(&coach, state_text + used, sizeof state_text - used);
	used = put_more(state_text, sizeof state_text, used, ",\"player\":{");
	if (used < sizeof state_text)
		used += player_watch_describe(state_text + used, sizeof state_text - used);
	used = put_more(state_text, sizeof state_text, used, "},\"ears\":{");
	if (used < sizeof state_text)
		used += ears_describe(state_text + used, sizeof state_text - used);
	(void)put_more(state_text, sizeof state_text, used, "}");
	pthread_mutex_unlock(&lock);
	state_wanted = 0;
}

static void take_commands(CoachOutput *output)
{
	Command taken[COMMANDS];
	pthread_mutex_lock(&lock);
	const uint32_t count = command_count;
	memcpy(taken, commands, count * sizeof taken[0]);
	command_count = 0;
	pthread_mutex_unlock(&lock);
	for (uint32_t i = 0; i < count; i++) {
		const bool done = coach_command(&coach, taken[i].name, taken[i].value, output);
		app_log("app: %s %s over the link%s", taken[i].name, taken[i].value, done ? "" : ": not here, or no such thing");
	}
}

// The coach's file ---------------------------------------------------------------------------------------------------

static void open_coach(void)
{
	size_t bytes = 0;
	uint8_t *const file = files_read(STORE_PATH, STORE_BYTES, &bytes);
	static char text[STORE_BYTES + 1];
	if (file)
		memcpy(text, file, bytes);
	free(file);
	static Store store;
	const bool reads = file && store_parse(&store, text);
	if (!reads && files_there(STORE_PATH))
		app_log("app: %s doesn't read; %s", STORE_PATH, files_copy(STORE_PATH, STORE_ODD_PATH)
			? "kept as " STORE_ODD_PATH : "and couldn't be copied");
	static GuardCarry carry;
	const bool started = guard_started_by(&carry);
	// One that keeps stopping starts from its first screen, in case the one it was on is what stops it.
	const bool again = started && carry.resume_bytes == sizeof resume && !(carry.kind == CARRY_STOPPED && carry.restarts > 1);
	if (again)
		memcpy(&resume, carry.resume, sizeof resume);
	coach_open(&coach, reads ? text : NULL, again ? &resume : NULL, &input);
	app_log("app: %u workouts and %u pulses remembered; on the %s screen", (unsigned)coach.store.done_count,
		(unsigned)coach.store.pulse_count, screen_name(coach.screen));
}

// What the console's own settings make of the time, for when the clock on screen is off.
static void log_clock(void)
{
	const time_t now = time(NULL);
	struct tm world;
	const char *const zone = getenv("TZ");
	if (now == (time_t)-1 || !gmtime_r(&now, &world))
		app_log("app: the console has no time");
	else
		app_log("app: it is %02d:%02d UTC by the console's clock, %02u:%02u in its time zone, %s", world.tm_hour, world.tm_min,
			(unsigned)(input.when.minute / 60), (unsigned)(input.when.minute % 60), zone ? zone : "none");
}

static void keep_store(void)
{
	static char text[STORE_BYTES];
	const size_t bytes = store_write(&coach.store, text, sizeof text);
	if (!files_keep(STORE_PATH, text, bytes))
		app_log("app: couldn't keep %s: errno %d", STORE_PATH, errno);
}

// The frames ---------------------------------------------------------------------------------------------------------

static When wall_clock(void)
{
	const time_t now = time(NULL);
	struct tm local;
	if (now == (time_t)-1 || !localtime_r(&now, &local))
		return (When){ .day = 0 };
	return (When){ .day = day_of(local.tm_year + 1900, local.tm_mon + 1, local.tm_mday),
		.minute = (uint32_t)(local.tm_hour * 60 + local.tm_min) };
}

static void read_input(const Pad *pad, bool guide_open, bool shot, double passed)
{
	static double clock_at;
	input.passed = passed;
	input.now = clock_seconds();
	input.speed = tune(TUNE_SPEED);
	if (input.now >= clock_at) {
		input.when = wall_clock();
		clock_at = input.now + 1.0;
	}
	input.pressed = pad->pressed;
	input.repeated = pad->repeated | (pad->pressed & PAD_DIRECTIONS);
	input.pad_connected = pad->connected;
	input.guide_open = guide_open;
	SensorState sensor;
	sensor_read(&sensor);
	input.kinect = (CoachKinect){ .known = sensor.known,
		.plugged = sensor.plugged,
		.ready = sensor.ready,
		.angle = sensor.angle,
		.reads = sensor.reads,
		.thuds = sensor.thuds,
		.stray = sensor.stray,
		.threshold = sensor.threshold,
		.strays = strays,
		.stray_count = coach.screen == SCREEN_KINECT ? sensor_strays(strays, STRAYS) : 0 };
	EarsState ears;
	ears_read(&ears);
	input.claps = (CoachClaps){ .on = ears.hears, .pairs = ears.pairs, .began = ears.pair_at };
	input.player = player_watch_see();
	input.pale = shot && !player_watch_drawn();
	LinkState link;
	link_read(&link);
	input.link_on = link.on;
	input.link_used = link.last_at > 0.0 && input.now - link.last_at < 60.0;
}

static void act_on(const CoachOutput *output)
{
	sound_levels(coach.store.music, coach.store.sounds);
	sound_music(output->music, output->resting);
	sound_listen(input.claps.on);
	sound_play(output->sounds);
	ears_clapping(output->clapping);
	if (output->shake_ms > 0)
		pad_rumble(output->shake_low, output->shake_high, output->shake_ms);
	if (output->keep)
		keep_store();
	player_watch_set(&output->task);
	if (output->look_again)
		player_watch_forget_room();
	CoachResume now;
	memset(&now, 0, sizeof now);
	coach_resume(&coach, &now);
	if (memcmp(&now, &resume, sizeof now) != 0) {
		resume = now;
		guard_resume(&resume, sizeof resume);
	}
}

// The name, a bar and a picture on a plain ground.
static void draw_opening(void)
{
	static uint32_t halves[HALVES_DOWN][DRAW_PICTURE_WIDTH];
	for (uint32_t row = 0; row < HALVES_DOWN; row++) {
		// Beyond the last dot as well, which the one before goes over into.
		for (uint32_t i = 0; i < DRAW_PICTURE_WIDTH; i++)
			halves[row][i] = i < HALVES_ACROSS / 2 ? HALF_LEFT : HALF_RIGHT;
	}
	draw_start(&list);
	draw_rect(&list, 0.0f, 0.0f, DRAW_WIDTH, DRAW_HEIGHT, UI_INK, UI_INK);
	(void)draw_text(&list, FONT_TITLE, DRAW_WIDTH / 2.0f, BAR_Y - 34.0f, DRAW_CENTRE, UI_TEXT, TITLE);
	draw_rect(&list, BAR_X, BAR_Y, BAR_WIDTH, BAR_HEIGHT, UI_GOOD, UI_GOOD);
	const float right = BAR_X + (float)HALVES_ACROSS * HALVES_DOT;
	const float below = HALVES_Y + (float)HALVES_DOWN * HALVES_DOT;
	const float u = (float)HALVES_ACROSS / DRAW_PICTURE_WIDTH;
	const float v = (float)HALVES_DOWN / DRAW_PICTURE_HEIGHT;
	draw_picture_strip(&list, (const DrawLetter[2]){ { BAR_X, HALVES_Y, 0.0f, 0.0f }, { right, HALVES_Y, u, 0.0f } },
		(const DrawLetter[2]){ { BAR_X, below, 0.0f, v }, { right, below, u, v } }, 2);
	draw_picture(&list, halves[0], 0, HALVES_DOWN, 1.0f);
}

// Row y of a frame the GPU has resolved into row, each pixel as 0xAARRGGBB. The frame lies in memory as a tiled texture
// does, so a download untiles it, and holds each pixel's bytes B, G, R, then A (xsdk:docs/HARDWARE.md, "A title's
// buffer on screen").
static bool frame_row(uint32_t address, uint32_t y, uint32_t row[DRAW_WIDTH])
{
	XsdkTexture frame;
	if (screen_width != DRAW_WIDTH || y >= screen_height ||
		!NT_SUCCESS(xsdk_texture_init(&frame, XSDK_FORMAT_A8R8G8B8, screen_width, screen_height, 1, true)))
		return false;
	xsdk_texture_attach(&frame, xsdk_present_pixels(address));
	xsdk_texture_download_rows(&frame, 0, y, 1, row, DRAW_WIDTH * sizeof row[0]);
	for (uint32_t x = 0; x < DRAW_WIDTH; x++)
		row[x] = __builtin_bswap32(row[x]);
	return true;
}

// The pixels of a row that hold a colour, give or take what rounding does to it. Their alpha isn't the frame's to say.
static uint32_t count_colour(const uint32_t row[DRAW_WIDTH], uint32_t from, uint32_t to, uint32_t argb)
{
	uint32_t count = 0;
	for (uint32_t x = from; x < to; x++) {
		bool same = true;
		for (uint32_t shift = 0; shift < 24; shift += 8)
			same = same && abs((int)(row[x] >> shift & 0xFF) - (int)(argb >> shift & 0xFF)) <= 1;
		count += same;
	}
	return count;
}

// Once the GPU has finished the opening's second frame: the bar is where it belongs and as wide as it should be, the
// ground is about it, a row through the name holds both its colour and the ground's, and the picture's halves lie side by side
// in their own colours.
static void check_frame(uint32_t address)
{
	const NTSTATUS status = xsdk_gpu_wait(xsdk_gpu_fence(), FENCE_TIMEOUT_MS);
	if (!NT_SUCCESS(status))
		app_log("app: xsdk_gpu_wait failed: 0x%08X", (unsigned)status);
	static uint32_t row[DRAW_WIDTH];
	bool got = NT_SUCCESS(status) && frame_row(address, BAR_Y + BAR_HEIGHT / 2, row);
	const uint32_t bar = got ? count_colour(row, BAR_X, BAR_X + BAR_WIDTH, UI_GOOD) : 0;
	const uint32_t about = got ? count_colour(row, 0, BAR_X, UI_INK) + count_colour(row, BAR_X + BAR_WIDTH, DRAW_WIDTH, UI_INK) : 0;
	app_check("app: a frame holds a shape, pixel for pixel, on its ground", bar == BAR_WIDTH && about == DRAW_WIDTH - BAR_WIDTH);
	if (got && (bar != BAR_WIDTH || about != DRAW_WIDTH - BAR_WIDTH))
		app_log("app: the bar has %u pixels of its colour, the rest %u; row %08X %08X %08X", (unsigned)bar, (unsigned)about,
			(unsigned)row[0], (unsigned)row[BAR_X], (unsigned)row[BAR_X + BAR_WIDTH / 2]);
	got = NT_SUCCESS(status) && frame_row(address, BAR_Y - 34 - (uint32_t)(font_cap(FONT_TITLE) / 2.0f), row);
	const uint32_t ink = got ? count_colour(row, 0, DRAW_WIDTH, UI_TEXT) : 0;
	const uint32_t ground = got ? count_colour(row, 0, DRAW_WIDTH, UI_INK) : 0;
	app_check("app: a frame holds the name's letters on their ground", ink > 20 && ground > DRAW_WIDTH / 2);
	got = NT_SUCCESS(status) && frame_row(address, HALVES_Y + HALVES_DOWN * HALVES_DOT / 2, row);
	const uint32_t half = HALVES_ACROSS / 2 * HALVES_DOT;
	const uint32_t left = got ? count_colour(row, BAR_X, BAR_X + half, HALF_LEFT) : 0;
	const uint32_t right = got ? count_colour(row, BAR_X + half, BAR_X + 2 * half, HALF_RIGHT) : 0;
	// Where they meet the one goes over into the other, half a dot to either side.
	const bool halves = left >= half - HALVES_DOT && right >= half - HALVES_DOT;
	app_check("app: a frame holds a picture in its colours", halves);
	if (got && !halves)
		app_log("app: the picture has %u and %u pixels of its colours, of %u each; row %08X %08X", (unsigned)left, (unsigned)right,
			(unsigned)half, (unsigned)row[BAR_X + half / 2], (unsigned)row[BAR_X + half + half / 2]);
}

static void check_sound(void)
{
	SoundState sound;
	sound_read(&sound);
	// Nearly five seconds in, at 187.5 frames a second.
	app_check("sound: the kernel plays what it's given, and never waits for it", sound.played > 600 && sound.silent == 0);
	app_log("sound: %u frames played, %u silent, at least %u waiting; making one takes %u us, at most %u",
		(unsigned)sound.played, (unsigned)sound.silent, (unsigned)sound.fewest, (unsigned)sound.fill_us,
		(unsigned)sound.slowest_us);
}

// Whether the camera has come to rest, so that the app may end. That can take it seconds, so it is waited for while the
// picture still moves: over one that stands still somebody may press the Guide's button, and a title that ends under the
// Guide hangs the console (xsdk:docs/PITFALLS.md).
static bool camera_rests(void)
{
	static double since;
	camera_go(CAMERA_OFF);
	if (since == 0.0)
		since = clock_seconds();
	return camera_off() || clock_seconds() - since > CAMERA_REST_SECONDS;
}

// Runs frames until the app is asked to end, by its user or over the link; returns what was asked.
static LinkAsk run(void)
{
	Pad pad;
	LinkAsk asked = LINK_ASKS_NOTHING;
	uint32_t last_us = clock_us();
	for (uint32_t frame = 0;; frame++) {
		guard_mark(GUARD_INPUT);
		const uint32_t now_us = clock_us();
		const uint32_t passed_us = now_us - last_us;
		last_us = now_us;
		frame_us = frame_us ? (frame_us * 15 + passed_us) / 16 : passed_us;
		const bool guide_open = xsdk_system_ui_open();
		guard_frame(guide_open);
		pad_poll(guide_open, &pad);
		if (asked == LINK_ASKS_NOTHING)
			asked = link_asked();
		// Whatever was asked waits until the Guide has closed.
		const bool trial = asked == LINK_ASKS_FAULT || asked == LINK_ASKS_STALL;
		if (trial && !guide_open) {
			if (asked == LINK_ASKS_FAULT)
				guard_try_fault();
			else
				guard_try_stall();
			asked = LINK_ASKS_NOTHING;
		}
		if (!trial && asked != LINK_ASKS_NOTHING && camera_rests() && !guide_open)
			return asked;
		guard_mark(GUARD_THINK);
		// Settled for the whole frame, as it may be asked for at any time: one that is taken is drawn for that.
		const bool shot = shot_wanted();
		read_input(&pad, guide_open, shot, passed_us / 1e6);
		if (pad.pressed && !pad.from_link)
			touched_at = input.now;
		CoachOutput output;
		coach_step(&coach, &input, &output);
		if (output.clapped) {
			touched_at = input.now;
			app_log("app: two claps, taken for Start");
		}
		take_commands(&output);
		act_on(&output);
		if (output.leave && asked == LINK_ASKS_NOTHING) {
			app_log("app: left by %s", pad.from_link ? "the link" : "its user");
			asked = LINK_ASKS_EXIT;
		}
		const uint32_t thought_us = clock_us();
		if (frame < OPENING_FRAMES)
			draw_opening();
		else
			screens_draw(&coach, &list);
		const uint32_t listed_us = clock_us();
		think_us = thought_us - now_us;
		list_us = listed_us - thought_us;
		answer_state();
		guard_mark(GUARD_PRESENT);
		uint32_t address;
		const NTSTATUS status = xsdk_present_begin(&address, BEGIN_TIMEOUT_MS);
		if (!NT_SUCCESS(status)) {
			app_log("app: xsdk_present_begin failed: 0x%08X", (unsigned)status);
			guard_restart("no front buffer came off the screen: the GPU has hung");
			// Back from there only if the Guide is open: the guard starts the app again once it has closed.
			for (;;)
				(void)xsdk_thread_sleep(1000);
		}
		guard_mark(GUARD_DRAW);
		const uint32_t began_us = clock_us();
		// A resolve undoes the target and all that draws into it, so they are set again every frame.
		xsdk_gpu_set_target(screen_width, screen_height);
		draw_play(&list, DRAW_WIDTH, DRAW_HEIGHT);
		// The resolve copies eDRAM into the front buffer, then clears eDRAM for the next frame.
		xsdk_gpu_resolve(address, screen_width, screen_height, UI_INK);
		play_us = clock_us() - began_us;
		if (frame + 1 == OPENING_FRAMES || shot)
			guard_mark(GUARD_CHECK);
		if (frame + 1 == OPENING_FRAMES)
			check_frame(address);
		if (frame == SOUND_CHECK_FRAME)
			check_sound();
		if (shot)
			shot_frame(address, screen_width, screen_height);
		guard_mark(GUARD_PRESENT_END);
		xsdk_present_end();
	}
}

static bool open_display(void)
{
	const NTSTATUS splash = xsdk_splash_show(SPLASH_MS);
	if (!NT_SUCCESS(splash))
		app_log("app: xsdk_splash_show failed: 0x%08X", (unsigned)splash);
	NTSTATUS status = xsdk_gpu_open();
	if (!NT_SUCCESS(status)) {
		app_log("app: xsdk_gpu_open failed: 0x%08X", (unsigned)status);
		return false;
	}
	// From here the title's exit gives back whatever is still open.
	if (!draw_open())
		return false;
	status = xsdk_present_open(XSDK_DISPLAY_720P, BUFFERS, SWAP_INTERVAL, &screen_width, &screen_height);
	if (!NT_SUCCESS(status)) {
		app_log("app: xsdk_present_open failed: 0x%08X", (unsigned)status);
		return false;
	}
	app_log("app: the display is %ux%u", (unsigned)screen_width, (unsigned)screen_height);
	return true;
}

int main(void)
{
	app_log("app: %s, build %s", TITLE, APP_BUILD);
	guard_start(APP_BUILD);
	if (!open_display())
		return 1;
	sensor_start();
	camera_open();
	ears_open();
	player_watch_start();
	sound_start();
	input.when = wall_clock();
	log_clock();
	open_coach();
	link_start(APP_BUILD, &(LinkHooks){ .state = link_state, .command = link_command });
	const LinkAsk asked = run();

	const bool update = asked == LINK_ASKS_UPDATE;
	const bool again = update || asked == LINK_ASKS_RELAUNCH;
	const char *const next = update ? link_image() : guard_image();
	guard_leave(update ? CARRY_UPDATE : again ? CARRY_ASKED : CARRY_NONE, next,
		update ? "a new build arrived" : "asked to");
	pad_quiet();
	sound_stop();
	link_stop();
	player_watch_stop();
	ears_close();
	camera_close();
	sensor_stop();
	xsdk_present_close();
	draw_close();
	const NTSTATUS closed = xsdk_gpu_close();
	if (!NT_SUCCESS(closed))
		app_log("app: xsdk_gpu_close failed: 0x%08X", (unsigned)closed);
	static GuardCarry carry;
	guard_finish(&carry);
	app_log_checks();
	if (again) {
		app_log("app: starting %s", next);
		(void)xsdk_launch(next, &carry, sizeof carry);
		app_log("app: xsdk_launch(%s) failed: errno %d", next, errno);
		return 1;
	}
	app_log("app: done");
	return 0;
}
