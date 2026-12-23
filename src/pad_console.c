#include <pthread.h>

#include "app_log.h"
#include "clock.h"
#include "pad.h"
#include "xsdk/kernel.h"

enum { CONTROLLERS = 4 };

#define SAME(ours, theirs) ((int)(ours) == (int)(theirs))
_Static_assert(SAME(PAD_UP, INPUT_GAMEPAD_DPAD_UP) && SAME(PAD_DOWN, INPUT_GAMEPAD_DPAD_DOWN) &&
		SAME(PAD_LEFT, INPUT_GAMEPAD_DPAD_LEFT) && SAME(PAD_RIGHT, INPUT_GAMEPAD_DPAD_RIGHT) &&
		SAME(PAD_START, INPUT_GAMEPAD_START) && SAME(PAD_BACK, INPUT_GAMEPAD_BACK) &&
		SAME(PAD_LB, INPUT_GAMEPAD_LEFT_SHOULDER) && SAME(PAD_RB, INPUT_GAMEPAD_RIGHT_SHOULDER) &&
		SAME(PAD_A, INPUT_GAMEPAD_A) && SAME(PAD_B, INPUT_GAMEPAD_B) && SAME(PAD_X, INPUT_GAMEPAD_X) &&
		SAME(PAD_Y, INPUT_GAMEPAD_Y),
	"the buttons' bits are the console's");

// Guards the state between the drawing thread and the link's.
static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
static PadState state;
static bool connected[CONTROLLERS];
static bool shaking;
static double shake_until;

static void set_motors(uint16_t low, uint16_t high)
{
	const INPUT_VIBRATION vibration = { .left_motor_speed = low, .right_motor_speed = high };
	for (uint32_t i = 0; i < CONTROLLERS; i++) {
		if (connected[i])
			(void)XamInputSetState(i, 0, &vibration);
	}
}

void pad_poll(bool guide_open, Pad *pad)
{
	PadRaw raw = { .buttons = 0 };
	for (uint32_t i = 0; i < CONTROLLERS; i++) {
		INPUT_STATE input = { 0 };
		const bool there = XamInputGetState(i, 0, &input) == ERROR_SUCCESS;
		if (there != connected[i])
			app_log("pad: controller %u %s", (unsigned)i + 1, there ? "connected" : "gone");
		connected[i] = there;
		if (!there)
			continue;
		raw.connected = true;
		raw.buttons |= input.gamepad.buttons;
		if (raw.left_x == 0 && raw.left_y == 0) {
			raw.left_x = input.gamepad.thumb_lx;
			raw.left_y = input.gamepad.thumb_ly;
		}
	}
	const double now = clock_seconds();
	pthread_mutex_lock(&lock);
	pad_step(&state, &raw, guide_open, now, pad);
	pthread_mutex_unlock(&lock);
	if (shaking && now >= shake_until)
		pad_quiet();
}

bool pad_send(PadPress press)
{
	pthread_mutex_lock(&lock);
	const bool taken = pad_queue(&state, press);
	pthread_mutex_unlock(&lock);
	return taken;
}

static uint16_t motor_speed(float share)
{
	return share <= 0.0f ? 0 : share >= 1.0f ? 65535 : (uint16_t)(share * 65535.0f);
}

void pad_rumble(float low, float high, uint32_t ms)
{
	set_motors(motor_speed(low), motor_speed(high));
	shaking = true;
	shake_until = clock_seconds() + ms / 1000.0;
}

void pad_quiet(void)
{
	if (shaking)
		set_motors(0, 0);
	shaking = false;
}
