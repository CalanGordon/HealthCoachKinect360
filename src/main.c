// Health Coach for a modified Xbox 360 with a Kinect: opens the display and runs the frames. The parts it holds
// together are the guard (src/guard_watch.h), which starts the app again if it stops, the sensor (src/sensor.h), the
// controllers (src/pad.h) and the live link (src/link.h), through which its owner's computer follows and drives it.

#include <errno.h>
#include <stdbool.h>
#include <stdint.h>
#include <string.h>

#include "app_log.h"
#include "clock.h"
#include "guard_watch.h"
#include "link.h"
#include "pad.h"
#include "put.h"
#include "sensor.h"
#include "shot.h"
#include "xsdk/gpu.h"
#include "xsdk/log.h"
#include "xsdk/present.h"
#include "xsdk/splash.h"
#include "xsdk/text.h"
#include "xsdk/texture.h"
#include "xsdk/xam.h"

// The commit the workflow built.
#ifndef APP_BUILD
#define APP_BUILD "unnamed"
#endif

enum {
	BUFFERS = 2,
	SWAP_INTERVAL = 1,
	BEGIN_TIMEOUT_MS = 3000,
	FENCE_TIMEOUT_MS = 2000,
	SPLASH_MS = 1200,
	MAX_WIDTH = 1280,
	LINES = 8,
	LINE_BYTES = 80,
};

static const char TITLE[] = "Health Coach";
static const uint32_t BACKGROUND_ARGB = 0xFF10151F;
static const uint32_t TITLE_ARGB = 0xFF7CE0B8;
static const uint32_t TEXT_ARGB = 0xFFE9EDF2;
static const uint32_t DIM_ARGB = 0xFF8A97A8;

typedef struct {
	uint32_t width;
	uint32_t height;
	uint32_t line_scale;
	uint32_t title_scale;
	int32_t margin_x;
	int32_t title_y;
	int32_t lines_y;
	int32_t line_step;
} Layout;

static Layout layout;
static char lines[LINES][LINE_BYTES];
static uint32_t line_count;
// The time from one frame to the next, smoothed, and the last frame's work before it was handed over, us.
static volatile uint32_t frame_us;
static volatile uint32_t work_us;

static Layout layout_for(uint32_t width, uint32_t height)
{
	Layout made = { .width = width, .height = height };
	made.line_scale = width >= MAX_WIDTH ? 2 : 1;
	made.title_scale = made.line_scale * 2;
	const int32_t line_height = (int32_t)(XSDK_TEXT_CELL_HEIGHT * made.line_scale);
	// A twentieth of the width at each side stays clear, for televisions that cut the edges off: 57 columns are left.
	made.margin_x = (int32_t)(width / 20);
	made.title_y = line_height;
	made.lines_y = line_height * 4;
	made.line_step = line_height + line_height / 4;
	return made;
}

// What the screen says, a line at a time, 57 characters at most each.
static void write_lines(const Pad *pad)
{
	SensorState sensor;
	sensor_read(&sensor);
	LinkState link;
	link_read(&link);
	line_count = 0;
	(void)put(lines[line_count++], LINE_BYTES, "Kinect     %s", !sensor.known ? "looking for it"
		: !sensor.plugged ? "not plugged in" : sensor.ready ? "plugged in and ready" : "plugged in, warming up");
	(void)put(lines[line_count++], LINE_BYTES, "Controller %s", pad->connected ? "connected" : "none connected");
	(void)put(lines[line_count++], LINE_BYTES, "Live link  %s", !link.on ? "off"
		: !link.listening ? "waiting for the network"
		: link.last_at > 0.0 ? "connected to your Mac" : "on, waiting for your Mac");
	lines[line_count++][0] = 0;
	(void)put(lines[line_count++], LINE_BYTES, "%s", link.on
		? "You can put the controller down. The coach itself will"
		: "Press B to go back to Aurora.");
	(void)put(lines[line_count++], LINE_BYTES, "%s", link.on ? "arrive here by itself, over your network." : "");
	(void)put(lines[line_count++], LINE_BYTES, "%s", link.on ? "Press B if you want to leave." : "");
}

static void draw_lines(void)
{
	xsdk_text_draw(layout.margin_x, layout.title_y, layout.title_scale, TITLE_ARGB, TITLE);
	for (uint32_t i = 0; i < line_count; i++) {
		if (lines[i][0])
			xsdk_text_draw(layout.margin_x, layout.lines_y + (int32_t)i * layout.line_step, layout.line_scale,
				i >= 4 ? DIM_ARGB : TEXT_ARGB, lines[i]);
	}
}

// Row y of a frame the GPU has resolved into row, each pixel as 0xAARRGGBB. The frame lies in memory as a tiled texture
// does, so a download untiles it, and holds each pixel's bytes B, G, R, then A (xsdk:docs/HARDWARE.md, "A title's
// buffer on screen").
static bool frame_row(uint32_t address, uint32_t y, uint32_t row[MAX_WIDTH])
{
	XsdkTexture frame;
	if (layout.width > MAX_WIDTH || y >= layout.height ||
		!NT_SUCCESS(xsdk_texture_init(&frame, XSDK_FORMAT_A8R8G8B8, layout.width, layout.height, 1, true)))
		return false;
	xsdk_texture_attach(&frame, xsdk_present_pixels(address));
	xsdk_texture_download_rows(&frame, 0, y, 1, row, MAX_WIDTH * sizeof row[0]);
	for (uint32_t x = 0; x < layout.width; x++)
		row[x] = __builtin_bswap32(row[x]);
	return true;
}

// Once the GPU has finished the frame: the row above the title holds the background alone, and a row through the
// middle of the title holds the title's colour on the background.
static void check_frame(uint32_t address)
{
	const NTSTATUS status = xsdk_gpu_wait(xsdk_gpu_fence(), FENCE_TIMEOUT_MS);
	if (!NT_SUCCESS(status))
		app_log("app: xsdk_gpu_wait failed: 0x%08X", (unsigned)status);
	static uint32_t row[MAX_WIDTH];
	uint32_t background = 0;
	bool got = NT_SUCCESS(status) && frame_row(address, (uint32_t)layout.title_y / 2, row);
	for (uint32_t x = 0; got && x < layout.width; x++)
		background += row[x] == BACKGROUND_ARGB;
	app_check("app: a resolved frame holds the background above the title", got && background == layout.width);
	uint32_t title = 0;
	background = 0;
	got = NT_SUCCESS(status) &&
		frame_row(address, (uint32_t)layout.title_y + XSDK_TEXT_CELL_HEIGHT * layout.title_scale / 2, row);
	for (uint32_t x = 0; got && x < layout.width; x++) {
		// The colour alone: what blending leaves in a pixel's alpha isn't the text's to say.
		title += (row[x] & 0x00FFFFFF) == (TITLE_ARGB & 0x00FFFFFF);
		background += row[x] == BACKGROUND_ARGB;
	}
	app_check("app: a resolved frame holds the title on the background", got && title > 0 && background > 0);
}

// The live link's part of the app's state.
static size_t link_state(char *text, size_t bytes)
{
	const uint32_t frame = frame_us;
	XsdkPresentStats stats;
	xsdk_present_stats(&stats);
	return put(text, bytes, ",\"screen\":\"status\",\"fps\":%.1f,\"work_ms\":%.2f,\"flips\":%u,\"missed\":%u",
		frame ? 1e6 / frame : 0.0, work_us / 1000.0, (unsigned)stats.flips, (unsigned)stats.missed);
}

// Runs frames until the app is asked to end, by a button or over the link; returns what was asked.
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
		if (pad.pressed & (PAD_B | PAD_BACK)) {
			app_log("app: %s pressed%s", pad.pressed & PAD_B ? "B" : "Back", pad.from_link ? " over the link" : "");
			return LINK_ASKS_EXIT;
		}
		// A title that ends under the Guide hangs the console (xsdk:docs/PITFALLS.md), so whatever was asked waits.
		if (asked != LINK_ASKS_NOTHING && !guide_open) {
			if (asked == LINK_ASKS_FAULT)
				guard_try_fault();
			else if (asked == LINK_ASKS_STALL)
				guard_try_stall();
			else
				return asked;
			asked = LINK_ASKS_NOTHING;
		}
		guard_mark(GUARD_THINK);
		write_lines(&pad);
		guard_mark(GUARD_PRESENT);
		uint32_t address;
		const NTSTATUS status = xsdk_present_begin(&address, BEGIN_TIMEOUT_MS);
		if (!NT_SUCCESS(status)) {
			app_log("app: xsdk_present_begin failed: 0x%08X", (unsigned)status);
			guard_restart("no front buffer came off the screen: the GPU has hung");
			return LINK_ASKS_EXIT;
		}
		guard_mark(GUARD_DRAW);
		const uint32_t began_us = clock_us();
		// A resolve undoes the target and the text's state, so both are set again every frame.
		xsdk_gpu_set_target(layout.width, layout.height);
		draw_lines();
		// The resolve copies eDRAM into the front buffer, then clears eDRAM for the next frame.
		xsdk_gpu_resolve(address, layout.width, layout.height, BACKGROUND_ARGB);
		work_us = clock_us() - began_us;
		// Frame 0's text lands on whatever eDRAM held; frame 1's, on the first clear.
		if (frame == 1 || shot_wanted())
			guard_mark(GUARD_CHECK);
		if (frame == 1)
			check_frame(address);
		shot_frame(address, layout.width, layout.height);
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
	status = xsdk_text_open();
	if (!NT_SUCCESS(status)) {
		app_log("app: xsdk_text_open failed: 0x%08X", (unsigned)status);
		return false;
	}
	uint32_t width = 0;
	uint32_t height = 0;
	status = xsdk_present_open(XSDK_DISPLAY_720P, BUFFERS, SWAP_INTERVAL, &width, &height);
	if (!NT_SUCCESS(status)) {
		app_log("app: xsdk_present_open failed: 0x%08X", (unsigned)status);
		return false;
	}
	app_log("app: the display is %ux%u", (unsigned)width, (unsigned)height);
	layout = layout_for(width, height);
	return true;
}

int main(void)
{
	app_log("app: %s, build %s", TITLE, APP_BUILD);
	guard_start(APP_BUILD);
	if (!open_display())
		return 1;
	sensor_start();
	link_start(APP_BUILD, &(LinkHooks){ .state = link_state });
	const LinkAsk asked = run();

	const bool update = asked == LINK_ASKS_UPDATE;
	const bool again = update || asked == LINK_ASKS_RELAUNCH;
	const char *const next = update ? link_image() : guard_image();
	guard_leave(update ? CARRY_UPDATE : again ? CARRY_ASKED : CARRY_NONE, next,
		update ? "a new build arrived" : "asked to");
	pad_quiet();
	link_stop();
	sensor_stop();
	xsdk_present_close();
	xsdk_text_close();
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
