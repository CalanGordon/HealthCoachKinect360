// The live link on GitHub's machine: src/link.c and src/update.c as the console runs them, with stand-ins for the
// console around them, for tests/link_test.sh to talk to with curl as the Mac does. Runs in an empty folder of its own,
// which plays the app's; ends when the link is asked to end the app, or after a minute.

#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "../src/app_log.h"
#include "../src/camera.h"
#include "../src/clock.h"
#include "../src/colour.h"
#include "../src/files.h"
#include "../src/guard_watch.h"
#include "../src/link.h"
#include "../src/pad.h"
#include "../src/put.h"
#include "../src/sensor.h"
#include "../src/shot.h"
#include "../src/threads.h"
#include "xsdk/log.h"
#include "xsdk/net.h"
#include "xsdk/thread.h"

enum { WIDTH = 1280, HEIGHT = 720 };

static uint32_t picture[WIDTH * HEIGHT];

const char *xsdk_log_path(void)
{
	return "default.log";
}

int xsdk_net_address(struct in_addr *address)
{
	address->s_addr = htonl(0xC0A80102);
	return 0;
}

int32_t xsdk_thread_sleep(uint32_t milliseconds)
{
	const struct timespec time = { .tv_sec = milliseconds / 1000, .tv_nsec = (long)(milliseconds % 1000) * 1000000 };
	(void)nanosleep(&time, NULL);
	return 0;
}

void threads_move(AppThread to, const char *name)
{
	(void)to;
	(void)name;
}

void guard_counts(GuardCounts *counts)
{
	*counts = (GuardCounts){ .handler_set = true, .free_mb = 400, .lowest_mb = 399, .stage = GUARD_DRAW, .frames = 7 };
}

bool guard_started_by(GuardCarry *carry)
{
	memset(carry, 0, sizeof *carry);
	carry->kind = CARRY_STOPPED;
	(void)put(carry->reason, sizeof carry->reason, "a \"quoted\" reason with a \\ in it");
	(void)put(carry->build, sizeof carry->build, "before");
	return true;
}

const char *guard_image(void)
{
	return GUARD_IMAGE;
}

void guard_restart(const char *reason)
{
	app_log("host: guard_restart: %s", reason);
}

void sensor_read(SensorState *state)
{
	*state = (SensorState){ .known = true, .plugged = true, .ready = true, .gravity = { 1, 800, 90 }, .angle = -3 };
}

size_t sensor_trace(char *text, size_t bytes, uint32_t since_ms)
{
	return put(text, bytes, "ms,x,y,z,us\n%u,1,800,90,250\n", (unsigned)since_ms + 1);
}

size_t camera_describe(char *text, size_t bytes)
{
	return put(text, bytes, "\"known\":true,\"step\":\"depth\"");
}

// Every place of the left half the same raw number, and of the right half none; the colour picture red alone.
bool camera_look(CameraLook what, uint32_t timeout_ms, const uint8_t **with, uint32_t *bytes, DepthTable *table)
{
	(void)timeout_ms;
	static uint8_t seen[DEPTH_BYTES];
	memset(seen, 0, sizeof seen);
	depth_table_usual(table);
	*with = seen;
	*bytes = what == CAMERA_LOOK_DEPTH ? DEPTH_BYTES : COLOUR_BYTES;
	if (what == CAMERA_LOOK_COLOUR) {
		for (uint32_t i = 0; i < COLOUR_BYTES; i++)
			seen[i] = i / COLOUR_WIDTH % 2 == 0 && i % 2 == 1 ? 255 : 0;
		return true;
	}
	for (uint32_t bit = 0; bit < DEPTH_BYTES * 8; bit++) {
		const uint32_t raw = bit / DEPTH_BITS % DEPTH_WIDTH < DEPTH_WIDTH / 2 ? 840 : DEPTH_RAW_NONE;
		if (raw >> (DEPTH_BITS - 1 - bit % DEPTH_BITS) & 1)
			seen[bit / 8] |= (uint8_t)(0x80 >> bit % 8);
	}
	return true;
}

void camera_look_done(void)
{
}

void camera_go(CameraStep step)
{
	app_log("host: camera_go %d", (int)step);
}

bool camera_off(void)
{
	return true;
}

// Red on the left and blue on the right, the top row all green; each word blue, green, red, alpha from its top byte.
bool shot_take(Shot *shot, uint32_t timeout_ms)
{
	(void)timeout_ms;
	for (uint32_t i = 0; i < WIDTH * HEIGHT; i++)
		picture[i] = i < WIDTH ? 0x00FF00FF : i % WIDTH < WIDTH / 2 ? 0x0000FFFF : 0xFF0000FF;
	*shot = (Shot){ .pixels = picture, .width = WIDTH, .height = HEIGHT };
	return true;
}

void shot_done(void)
{
}

bool pad_send(PadPress press)
{
	app_log("host: press %04X for %u ms, then %u ms", (unsigned)press.buttons, (unsigned)press.hold_ms,
		(unsigned)press.gap_ms);
	return true;
}

static size_t state_part(char *text, size_t bytes)
{
	return put(text, bytes, ",\"screen\":\"host\"");
}

static bool command(const char *name, const char *value)
{
	app_log("host: command %s, value %s", name, value);
	return strcmp(name, "go") == 0;
}

int main(void)
{
	// The console has no signals: there a send to a closed connection fails, and that is all.
	(void)signal(SIGPIPE, SIG_IGN);
	(void)setvbuf(stdout, NULL, _IOLBF, 0);
	link_start("host-build", &(LinkHooks){ .state = state_part, .command = command });
	const double began = clock_seconds();
	LinkAsk asked = LINK_ASKS_NOTHING;
	while (clock_seconds() - began < 60.0 && asked != LINK_ASKS_EXIT) {
		(void)xsdk_thread_sleep(20);
		asked = link_asked();
		if (asked != LINK_ASKS_NOTHING)
			app_log("host: asked %d, image %s", (int)asked, link_image());
	}
	link_stop();
	return asked == LINK_ASKS_EXIT ? 0 : 1;
}
