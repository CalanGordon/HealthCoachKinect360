#include "shot.h"

#include <stdlib.h>

#include "app_log.h"
#include "xsdk/gpu.h"
#include "xsdk/present.h"
#include "xsdk/texture.h"
#include "xsdk/thread.h"

enum { IDLE, WANTED, COPYING, READY, FAILED };
enum { FENCE_TIMEOUT_MS = 2000, LOOK_MS = 5, MAX_WIDTH = 1280, MAX_HEIGHT = 720 };

static uint32_t state = IDLE;
static uint32_t *pixels;
static uint32_t shot_width;
static uint32_t shot_height;

static bool move(uint32_t from, uint32_t to)
{
	return __atomic_compare_exchange_n(&state, &from, to, false, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE);
}

bool shot_take(Shot *shot, uint32_t timeout_ms)
{
	if (!pixels)
		pixels = malloc((size_t)MAX_WIDTH * MAX_HEIGHT * sizeof pixels[0]);
	if (!pixels || !move(IDLE, WANTED))
		return false;
	for (uint32_t waited = 0;; waited += LOOK_MS) {
		const uint32_t now = __atomic_load_n(&state, __ATOMIC_ACQUIRE);
		if (now == READY) {
			*shot = (Shot){ .pixels = pixels, .width = shot_width, .height = shot_height };
			return true;
		}
		// Out of time, unless the drawing thread has just begun: then it is soon done.
		if (now == FAILED || (waited >= timeout_ms && move(WANTED, IDLE))) {
			(void)move(FAILED, IDLE);
			return false;
		}
		(void)xsdk_thread_sleep(LOOK_MS);
	}
}

void shot_done(void)
{
	(void)move(READY, IDLE);
}

bool shot_wanted(void)
{
	return __atomic_load_n(&state, __ATOMIC_ACQUIRE) == WANTED;
}

void shot_frame(uint32_t address, uint32_t width, uint32_t height)
{
	if (!move(WANTED, COPYING))
		return;
	const NTSTATUS waited = xsdk_gpu_wait(xsdk_gpu_fence(), FENCE_TIMEOUT_MS);
	// The frame lies in memory as a tiled texture does, so a download untiles it.
	XsdkTexture frame;
	const NTSTATUS laid_out = xsdk_texture_init(&frame, XSDK_FORMAT_A8R8G8B8, width, height, 1, true);
	if (!NT_SUCCESS(waited) || !NT_SUCCESS(laid_out) || width > MAX_WIDTH || height > MAX_HEIGHT) {
		app_log("shot: no picture of a %ux%u frame: 0x%08X, 0x%08X", (unsigned)width, (unsigned)height,
			(unsigned)waited, (unsigned)laid_out);
		(void)move(COPYING, FAILED);
		return;
	}
	xsdk_texture_attach(&frame, xsdk_present_pixels(address));
	xsdk_texture_download_rows(&frame, 0, 0, height, pixels, width * (uint32_t)sizeof pixels[0]);
	shot_width = width;
	shot_height = height;
	(void)move(COPYING, READY);
}
