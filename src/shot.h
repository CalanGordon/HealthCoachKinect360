// The picture on the television, for the live link: the link's thread asks for a frame, and the drawing thread copies
// out the next one the GPU finishes.

#ifndef APP_SHOT_H
#define APP_SHOT_H

#include <stdbool.h>
#include <stdint.h>

typedef struct {
	// Rows from the top, each word blue, green, red, then alpha from its top byte down.
	const uint32_t *pixels;
	uint32_t width;
	uint32_t height;
} Shot;

// The link's thread: waits for a frame; false if none came in time. shot_done gives the picture's memory back.
bool shot_take(Shot *shot, uint32_t timeout_ms);
void shot_done(void);

// The drawing thread, after a frame's resolve and before xsdk_present_end. Costs nothing unless a picture is wanted.
bool shot_wanted(void);
void shot_frame(uint32_t address, uint32_t width, uint32_t height);

#endif
