#include "pad.h"

#include <string.h>

static const double REPEAT_FIRST_SECONDS = 0.42;
static const double REPEAT_SECONDS = 0.12;

// The queued press's buttons, if one is being held now.
static uint16_t played(PadState *state, double now)
{
	if (state->holding && now >= state->hold_until) {
		// Held for long enough: the press leaves the queue, and nothing is down for this frame at least.
		state->holding = false;
		state->first = (state->first + 1) % PAD_QUEUE;
		state->count--;
		return 0;
	}
	if (!state->holding && state->count > 0 && now >= state->gap_until) {
		const PadPress *const press = &state->queue[state->first];
		state->holding = true;
		state->hold_until = now + press->hold_ms / 1000.0;
		state->gap_until = state->hold_until + press->gap_ms / 1000.0;
	}
	return state->holding ? state->queue[state->first].buttons : 0;
}

static uint16_t stick_direction(const PadRaw *raw)
{
	uint16_t bits = 0;
	if (raw->left_y > PAD_STICK_FAR)
		bits |= PAD_UP;
	if (raw->left_y < -PAD_STICK_FAR)
		bits |= PAD_DOWN;
	if (raw->left_x < -PAD_STICK_FAR)
		bits |= PAD_LEFT;
	if (raw->left_x > PAD_STICK_FAR)
		bits |= PAD_RIGHT;
	return bits;
}

void pad_step(PadState *state, const PadRaw *raw, bool guide_open, double now, Pad *pad)
{
	const uint16_t real = raw->buttons | stick_direction(raw);
	if (!state->started || guide_open)
		state->ignored |= real;
	state->started = true;
	state->ignored &= real;
	// The link's presses wait for the Guide to close.
	const uint16_t linked = guide_open ? 0 : played(state, now);
	const uint16_t down = (uint16_t)((real & ~state->ignored) | linked);
	*pad = (Pad){
		.down = down,
		.pressed = (uint16_t)(down & ~state->held),
		.released = (uint16_t)(state->held & ~down),
		.connected = raw->connected,
		.from_link = linked != 0,
	};
	state->held = down;
	pad->repeated = pad->pressed & PAD_DIRECTIONS;
	if (pad->repeated) {
		state->repeat_at = now + REPEAT_FIRST_SECONDS;
	} else if ((down & PAD_DIRECTIONS) && now >= state->repeat_at) {
		pad->repeated = down & PAD_DIRECTIONS;
		state->repeat_at = now + REPEAT_SECONDS;
	}
}

bool pad_queue(PadState *state, PadPress press)
{
	if (state->count >= PAD_QUEUE)
		return false;
	state->queue[(state->first + state->count) % PAD_QUEUE] = press;
	state->count++;
	return true;
}
