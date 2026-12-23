// The controllers as one: all four and the live link's presses together. This part has no xsdk call in it, so
// GitHub's machine tests it (tests/host_test.c); src/pad_console.c reads the controllers and turns their motors.

#ifndef APP_PAD_H
#define APP_PAD_H

#include <stdbool.h>
#include <stdint.h>

// INPUT_GAMEPAD_*'s bits (xsdk:include/xsdk/kernel.h), which src/pad_console.c checks these against.
enum {
	PAD_UP = 0x0001,
	PAD_DOWN = 0x0002,
	PAD_LEFT = 0x0004,
	PAD_RIGHT = 0x0008,
	PAD_START = 0x0010,
	PAD_BACK = 0x0020,
	PAD_LB = 0x0100,
	PAD_RB = 0x0200,
	PAD_A = 0x1000,
	PAD_B = 0x2000,
	PAD_X = 0x4000,
	PAD_Y = 0x8000,
	PAD_DIRECTIONS = PAD_UP | PAD_DOWN | PAD_LEFT | PAD_RIGHT,
	PAD_QUEUE = 64,
	// Of the most the stick gives, 32767.
	PAD_STICK_FAR = 18000,
};

// What the controllers say now.
typedef struct {
	uint16_t buttons;
	int16_t left_x;
	int16_t left_y;
	bool connected;
} PadRaw;

typedef struct {
	uint16_t buttons;
	uint16_t hold_ms;
	uint16_t gap_ms;
} PadPress;

typedef struct {
	// Held, gone down since the last frame, gone up since; and the directions, from the pad's cross or its left stick,
	// again and again while held.
	uint16_t down;
	uint16_t pressed;
	uint16_t released;
	uint16_t repeated;
	// Whether a controller is connected, and whether a press came over the live link.
	bool connected;
	bool from_link;
} Pad;

typedef struct {
	bool started;
	uint16_t held;
	// Buttons that count for nothing until they have been let go: those down as the app starts, or under the Guide.
	uint16_t ignored;
	double repeat_at;
	PadPress queue[PAD_QUEUE];
	uint32_t first;
	uint32_t count;
	// The first press while it is held: until when, and until when nothing is after it.
	bool holding;
	double hold_until;
	double gap_until;
} PadState;

// One frame's step.
void pad_step(PadState *state, const PadRaw *raw, bool guide_open, double now, Pad *pad);
// Adds a press for the frames to come; false when too many wait.
bool pad_queue(PadState *state, PadPress press);

// On the console (src/pad_console.c). pad_poll is the drawing thread's, once a frame; pad_send any thread's.
void pad_poll(bool guide_open, Pad *pad);
bool pad_send(PadPress press);
// Runs every connected controller's motors, low the heavy one and high the light one, 0 to 1, for so long.
void pad_rumble(float low, float high, uint32_t ms);
// Stops the motors, before the app ends.
void pad_quiet(void);

#endif
