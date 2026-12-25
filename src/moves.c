#include "moves.h"

#include <math.h>
#include <string.h>

static const float PI = 3.14159265f;
static const float TAU = 6.28318531f;

// How high an ankle is over toes that touch the floor, the heel up by `pitch`.
static float over_toes(float pitch)
{
	return 0.030f + 0.055f * cosf(pitch) + 0.135f * sinf(pitch);
}

static float sign(int side)
{
	return side == LEFT ? -1.0f : 1.0f;
}

static float ease(float t)
{
	return t <= 0.0f ? 0.0f : t >= 1.0f ? 1.0f : t * t * (3.0f - 2.0f * t);
}

// From 0 to 1 and back, without a rest.
static float wave(float t)
{
	return 0.5f - 0.5f * cosf(TAU * t);
}

// The same with a rest at both ends, as a repetition goes: there, hold, back, hold.
static float press(float t)
{
	return t < 0.40f ? ease(t / 0.40f) : t < 0.52f ? 1.0f : t < 0.92f ? 1.0f - ease((t - 0.52f) / 0.40f) : 0.0f;
}

float move_breath(float t)
{
	t -= floorf(t);
	return t < 0.4f ? ease(t / 0.4f) : 1.0f - ease((t - 0.4f) / 0.6f);
}

// Out for a long while: a stretch.
static float linger(float t)
{
	return t < 0.22f ? ease(t / 0.22f) : t < 0.78f ? 1.0f : 1.0f - ease((t - 0.78f) / 0.22f);
}

static float part(float t, float times)
{
	const float whole = t * times;
	return whole - floorf(whole);
}

// Vectors are given for the right side, x outward.
static Vec to_side(int side, Vec way)
{
	return vec(sign(side) * way.x, way.y, way.z);
}

static void arm_ways(Pose *pose, int side, Vec upper, Vec lower)
{
	pose->arm[side] = (Limb){ .planted = false, .a = to_side(side, upper), .b = to_side(side, lower) };
}

static void arm_plant(Pose *pose, int side, Vec at, Vec elbow)
{
	pose->arm[side] = (Limb){ .planted = true, .a = to_side(side, at), .b = to_side(side, elbow) };
}

static void leg_plant(Pose *pose, int side, Vec at, Vec knee)
{
	pose->leg[side] = (Limb){ .planted = true, .a = to_side(side, at), .b = to_side(side, knee) };
}

static void leg_ways(Pose *pose, int side, Vec upper, Vec lower)
{
	pose->leg[side] = (Limb){ .planted = false, .a = to_side(side, upper), .b = to_side(side, lower) };
}

// A leg stretched out that way from the hip, which must be where it belongs by now.
static void leg_straight(Pose *pose, int side, Vec way, Vec knee)
{
	pose->leg[side] = (Limb){ .planted = true,
		.a = vec_along(figure_hip(pose, side), vec_unit(to_side(side, way), vec(0.0f, -1.0f, 0.0f)), 0.8270f),
		.b = to_side(side, knee) };
}

static void both_arms(Pose *pose, Vec upper, Vec lower)
{
	arm_ways(pose, LEFT, upper, lower);
	arm_ways(pose, RIGHT, upper, lower);
}


static void hands_on_hips(Pose *pose)
{
	both_arms(pose, vec(0.78f, -0.62f, -0.18f), vec(-0.70f, -0.72f, 0.26f));
}

// An arm bent as a runner's, swung from behind, -1, to in front, 1.
static void runner_arm(Pose *pose, int side, float swing)
{
	const float a = swing * 0.70f;
	arm_ways(pose, side, vec(0.14f, -cosf(a), sinf(a)), vec(-0.18f, sinf(a) + 0.10f, cosf(a)));
}

// A knee brought up in front, 0 to 1.
static void knee_up(Pose *pose, int side, float lift)
{
	leg_plant(pose, side, vec(0.10f, 0.085f + 0.42f * lift, 0.32f * lift), vec(0.10f, 0.0f, 1.0f));
	pose->foot[side].pitch = 0.45f * lift;
}

static void march(float t, int side, Pose *pose)
{
	(void)side;
	const float beat = sinf(TAU * t);
	knee_up(pose, LEFT, fmaxf(beat, 0.0f));
	knee_up(pose, RIGHT, fmaxf(-beat, 0.0f));
	runner_arm(pose, LEFT, -beat);
	runner_arm(pose, RIGHT, beat);
	// A little below straight, so that a knee doesn't snap as it takes the weight.
	pose->hips.x = beat * 0.022f;
	pose->hips.y -= 0.022f;
	pose->twist = beat * 0.10f;
}

static void step_touch(float t, int side, Pose *pose)
{
	(void)side;
	// Right and back left: one foot steps out, the other follows and touches.
	const float s = sinf(TAU * t);
	const float across = 0.26f * sinf(TAU * t);
	const float dip = 0.5f + 0.5f * cosf(2.0f * TAU * t);
	pose->hips.x = across;
	pose->hips.y -= 0.055f - 0.03f * dip;
	const float apart = 0.10f + 0.13f * dip;
	for (int i = LEFT; i <= RIGHT; i++) {
		const float up = fmaxf(0.0f, i == RIGHT ? cosf(TAU * t) * (s < 0.0f ? 1.0f : 0.4f) : -cosf(TAU * t) * (s > 0.0f ? 1.0f : 0.4f));
		pose->leg[i] = (Limb){ .planted = true, .a = vec(across + sign(i) * apart, 0.085f + 0.05f * up, 0.0f),
			.b = vec(sign(i) * 0.2f, 0.0f, 1.0f) };
		pose->foot[i].pitch = 0.35f * up;
	}
	// The hands meet as the feet do.
	const float clap = 1.0f - dip;
	both_arms(pose, vec(0.62f - 0.40f * clap, -0.60f, 0.45f), vec(0.35f - 1.0f * clap, 0.25f, 0.85f));
	pose->roll = s * 0.04f;
}

static void jacks(float t, int side, Pose *pose)
{
	(void)side;
	const float open = wave(t);
	const float hop = fabsf(sinf(TAU * t));
	pose->hips.y += 0.075f * hop - 0.055f * open - 0.012f;
	for (int i = LEFT; i <= RIGHT; i++) {
		leg_plant(pose, i, vec(0.075f + 0.285f * open, 0.085f + 0.075f * hop, 0.0f), vec(0.35f, 0.0f, 1.0f));
		pose->foot[i].pitch = 0.55f * hop;
		pose->foot[i].out = 0.15f + 0.30f * open;
		const float upper = 0.16f + 2.72f * open;
		const float lower = upper + 0.10f + 0.42f * open;
		arm_ways(pose, i, vec(sinf(upper), -cosf(upper), 0.06f), vec(sinf(lower), -cosf(lower), 0.12f));
	}
}

static void high_knees(float t, int side, Pose *pose)
{
	(void)side;
	const float beat = sinf(TAU * t);
	const float hop = 0.050f * fabsf(cosf(TAU * t));
	knee_up(pose, LEFT, 1.10f * fmaxf(beat, 0.0f));
	knee_up(pose, RIGHT, 1.10f * fmaxf(-beat, 0.0f));
	pose->hips.y += hop - 0.010f;
	for (int i = LEFT; i <= RIGHT; i++) {
		pose->foot[i].pitch = fmaxf(pose->foot[i].pitch, 0.30f);
		pose->leg[i].a.y += hop + over_toes(0.30f) - 0.085f;
	}
	runner_arm(pose, LEFT, -beat * 1.25f);
	runner_arm(pose, RIGHT, beat * 1.25f);
	pose->pitch = 0.05f;
	pose->twist = beat * 0.14f;
}

static void butt_kicks(float t, int side, Pose *pose)
{
	(void)side;
	const float beat = sinf(TAU * t);
	const float hop = 0.045f * fabsf(cosf(TAU * t));
	pose->hips.y += hop - 0.008f;
	pose->pitch = 0.10f;
	for (int i = LEFT; i <= RIGHT; i++) {
		const float lift = fmaxf(i == LEFT ? beat : -beat, 0.0f);
		leg_plant(pose, i, vec(0.10f, over_toes(0.25f) + hop + 0.48f * lift, -0.37f * lift), vec(0.06f, -0.35f * lift, 1.0f));
		pose->foot[i].pitch = 0.25f + 1.25f * lift;
	}
	runner_arm(pose, LEFT, -beat);
	runner_arm(pose, RIGHT, beat);
}

static void boxing(float t, int side, Pose *pose)
{
	(void)side;
	const float left = ease(fminf(part(t, 1.0f) * 5.0f, 1.0f)) * (1.0f - ease((t - 0.24f) / 0.2f));
	const float right = t < 0.5f ? 0.0f : ease((t - 0.5f) * 5.0f) * (1.0f - ease((t - 0.74f) / 0.2f));
	const float bounce = 0.5f + 0.5f * cosf(2.0f * TAU * t);
	pose->hips.y -= 0.06f + 0.018f * bounce;
	pose->yaw = 0.38f;
	pose->twist = 0.10f + 0.42f * left - 0.95f * right;
	pose->pitch = 0.10f;
	pose->leg[LEFT] = (Limb){ .planted = true, .a = vec(-0.13f, 0.085f, 0.20f), .b = vec(0.1f, 0.0f, 1.0f) };
	pose->leg[RIGHT] = (Limb){ .planted = true, .a = vec(0.15f, 0.085f + 0.03f, -0.20f), .b = vec(0.3f, 0.0f, 1.0f) };
	pose->foot[LEFT].out = 0.25f;
	pose->foot[RIGHT].out = 0.35f;
	pose->foot[RIGHT].pitch = 0.25f + 0.25f * right;
	const float out[2] = { left, right };
	for (int i = LEFT; i <= RIGHT; i++) {
		// From in front of the chin straight out.
		const Vec upper = vec_mix(vec(0.30f, -0.92f, 0.30f), vec(-0.16f, 0.06f, 1.0f), out[i]);
		const Vec lower = vec_mix(vec(-0.34f, 0.86f, 0.42f), vec(-0.22f, 0.03f, 1.0f), out[i]);
		arm_ways(pose, i, upper, lower);
	}
	pose->look = -pose->twist - 0.30f;
	pose->nod = 0.05f;
}

static void skaters(float t, int side, Pose *pose)
{
	(void)side;
	// From one foot to the other and back, each landing on the outer foot with the other crossed behind.
	const float swing = cosf(TAU * t);
	const float across = swing >= 0.0f ? ease(fminf(swing * 1.35f, 1.0f)) : -ease(fminf(-swing * 1.35f, 1.0f));
	const float air = 1.0f - across * across;
	pose->hips = vec(across * 0.34f, 0.80f + 0.12f * air, -0.06f);
	pose->pitch = 0.52f - 0.15f * air;
	pose->roll = across * 0.10f;
	for (int i = LEFT; i <= RIGHT; i++) {
		const float s = sign(i);
		// 1 while it carries, 0 while it trails.
		const float on = 0.5f + 0.5f * s * across;
		// In the air each foot is on its own side; only as the other lands does it swing across behind.
		const float x = s * (-0.44f + 1.58f * on - 0.78f * on * on);
		pose->leg[i] = (Limb){ .planted = true, .a = vec(x, 0.085f + 0.115f * (1.0f - on) + 0.10f * air, 0.02f - 0.36f * (1.0f - on)),
			.b = vec(s * 0.15f, -0.1f, 1.0f) };
		pose->foot[i].pitch = 0.85f * (1.0f - on) + 0.2f * air;
		// The arm of the trailing leg reaches across in front.
		const Vec back = vec(0.62f, -0.60f, -0.55f);
		const Vec front = vec(-0.12f, -0.62f, 0.80f);
		arm_ways(pose, i, vec_mix(front, back, on), vec_mix(vec(-0.62f, -0.55f, 0.50f), vec(0.35f, -0.60f, -0.75f), on));
	}
	pose->nod = -0.25f;
}

static void squat(float t, int side, Pose *pose)
{
	(void)side;
	const float down = press(t);
	pose->hips = vec(0.0f, 0.945f - 0.435f * down, -0.235f * down);
	pose->pitch = 0.66f * down;
	pose->bend = -0.10f * down;
	pose->nod = -0.35f * down;
	for (int i = LEFT; i <= RIGHT; i++) {
		leg_plant(pose, i, vec(0.165f, 0.085f, 0.0f), vec(0.42f, 0.0f, 1.0f));
		pose->foot[i].out = 0.38f;
	}
	// The hands come up in front, level with the shoulders, whichever way the chest leans.
	const float raise = down * (PI / 2.0f + 0.56f);
	both_arms(pose, vec(0.10f - 0.10f * down, -cosf(raise), sinf(raise)), vec(0.02f - 0.22f * down, -cosf(raise), sinf(raise) + 0.12f));
}

static void lunge(float t, int side, Pose *pose)
{
	(void)side;
	const int back = t < 0.5f ? LEFT : RIGHT;
	const int front = back == LEFT ? RIGHT : LEFT;
	const float down = press(part(t, 2.0f));
	pose->hips = vec(0.0f, 0.948f - 0.385f * down, -0.27f * down);
	pose->pitch = 0.10f * down;
	leg_plant(pose, front, vec(0.10f, 0.085f, 0.0f), vec(0.10f, 0.0f, 1.0f));
	const float lift = 0.07f * sinf(PI * fminf(down * 1.0f, 1.0f));
	leg_plant(pose, back, vec(0.10f, 0.085f + 0.10f * down + lift * (1.0f - down), -0.80f * down),
		vec(0.05f, -1.1f * down, 1.0f));
	pose->foot[back].pitch = 0.95f * down;
	hands_on_hips(pose);
}

// A straight line from the ankles, at feet_z, up to the chest: a plank's.
static void prone(Pose *pose, float chest_y, float feet_z)
{
	const float feet_y = 0.175f;
	const float to_hips = 0.868f;
	const float rise = asinf((chest_y - feet_y) / (to_hips + 0.46f));
	const Vec up = vec(0.0f, sinf(rise), cosf(rise));
	pose->pitch = PI / 2.0f - rise;
	pose->hips = vec_along(vec(0.0f, feet_y, feet_z), up, to_hips);
	for (int i = LEFT; i <= RIGHT; i++) {
		leg_plant(pose, i, vec(0.075f, feet_y, feet_z), vec(0.0f, -1.0f, 0.0f));
		pose->foot[i] = (Foot){ .pitch = 1.25f };
	}
	pose->nod = -0.30f;
}

static void hands_down(Pose *pose, float apart, float z)
{
	for (int i = LEFT; i <= RIGHT; i++) {
		arm_plant(pose, i, vec(apart, 0.055f, z), vec(0.75f, 0.55f, -0.70f));
		pose->palm[i] = vec(0.0f, -0.28f, 1.0f);
	}
}

static void push_up(float t, int side, Pose *pose)
{
	(void)side;
	const float down = press(t);
	prone(pose, 0.575f - 0.345f * down, -0.66f);
	hands_down(pose, 0.245f, 0.60f);
}

static void knee_push_up(float t, int side, Pose *pose)
{
	(void)side;
	const float down = press(t);
	const float chest_y = 0.575f - 0.345f * down;
	const float knee_y = 0.065f;
	const float rise = asinf((chest_y - knee_y) / 0.92f);
	const Vec up = vec(0.0f, sinf(rise), cosf(rise));
	const Vec knee = vec(0.0f, knee_y, -0.24f);
	pose->pitch = PI / 2.0f - rise;
	pose->hips = vec_along(knee, up, 0.46f);
	for (int i = LEFT; i <= RIGHT; i++) {
		// The shins cross up behind.
		leg_plant(pose, i, vec(0.075f, knee_y + 0.24f, knee.z - 0.33f), vec(0.0f, -1.0f, 0.1f));
		pose->foot[i] = (Foot){ .hung = true, .pitch = 0.75f };
	}
	hands_down(pose, 0.245f, 0.56f);
	pose->nod = -0.30f;
}

// On the back, the head away from where the feet stand, the knees up.
static void supine(Pose *pose)
{
	pose->pitch = -PI / 2.0f;
	pose->hips = vec(0.0f, 0.108f, 0.10f);
	for (int i = LEFT; i <= RIGHT; i++) {
		leg_plant(pose, i, vec(0.11f, 0.085f, 0.50f), vec(0.05f, 1.0f, 0.2f));
		pose->foot[i].out = 0.05f;
		arm_plant(pose, i, vec(0.33f, 0.050f, 0.10f), vec(1.0f, 0.05f, 0.0f));
	}
}

static void bridge(float t, int side, Pose *pose)
{
	(void)side;
	const float up = press(t);
	supine(pose);
	// The shoulders stay where they are, the hips rise, and the head stays level.
	const float chest_y = 0.112f + 0.016f * up;
	const float high = 0.112f + 0.300f * up;
	const float slope = asinf((high - chest_y) / 0.46f);
	pose->hips = vec(0.0f, high, -0.36f + 0.46f * cosf(slope));
	pose->pitch = -PI / 2.0f - slope;
	pose->nod = slope + 0.05f * up;
}

static void hands_behind_head(Pose *pose)
{
	both_arms(pose, vec(0.88f, 0.52f, 0.10f), vec(-0.70f, 0.62f, -0.12f));
}

static void crunch(float t, int side, Pose *pose)
{
	(void)side;
	const float up = press(t);
	supine(pose);
	pose->bend = 0.08f + 0.62f * up;
	pose->nod = 0.12f;
	hands_behind_head(pose);
}

static void bicycle(float t, int side, Pose *pose)
{
	(void)side;
	const float beat = sinf(TAU * t);
	supine(pose);
	pose->bend = 0.58f;
	pose->twist = -0.55f * beat;
	pose->nod = 0.12f;
	hands_behind_head(pose);
	for (int i = LEFT; i <= RIGHT; i++) {
		// 1 drawn in, 0 stretched out low.
		const float in = 0.5f + 0.5f * (i == LEFT ? beat : -beat);
		leg_ways(pose, i, vec_mix(vec(0.08f, -0.88f, 0.46f), vec(0.06f, 0.42f, 0.90f), in),
			vec_mix(vec(0.02f, -0.96f, 0.20f), vec(0.0f, -0.98f, 0.10f), in));
		pose->foot[i] = (Foot){ .hung = true, .pitch = 0.55f };
	}
}

static void dead_bug(float t, int side, Pose *pose)
{
	(void)side;
	const int far = t < 0.5f ? LEFT : RIGHT;
	const float out = press(part(t, 2.0f));
	supine(pose);
	for (int i = LEFT; i <= RIGHT; i++) {
		// The arm of one side and the leg of the other go out together.
		const float leg = i == far ? out : 0.0f;
		const float arm = i == far ? 0.0f : out;
		leg_ways(pose, i, vec_mix(vec(0.05f, 0.05f, 1.0f), vec(0.03f, -0.95f, 0.36f), leg),
			vec_mix(vec(0.0f, -1.0f, 0.05f), vec(0.0f, -0.98f, 0.20f), leg));
		pose->foot[i] = (Foot){ .hung = true, .pitch = 0.20f + 0.4f * leg };
		const Vec way = vec_mix(vec(0.0f, 0.0f, 1.0f), vec(0.04f, 0.97f, 0.20f), arm);
		arm_ways(pose, i, way, way);
	}
}

static void wall_sit(float t, int side, Pose *pose)
{
	(void)side;
	pose->hips = vec(0.0f, 0.530f, -0.06f);
	pose->breath = wave(t);
	for (int i = LEFT; i <= RIGHT; i++) {
		leg_plant(pose, i, vec(0.115f, 0.085f, 0.385f), vec(0.05f, 1.0f, 0.75f));
		pose->foot[i].out = 0.08f;
		arm_plant(pose, i, vec(0.125f, 0.625f, 0.23f), vec(0.8f, -0.2f, -0.6f));
		pose->palm[i] = vec(0.0f, -0.12f, 1.0f);
	}
}

static void calf_raise(float t, int side, Pose *pose)
{
	(void)side;
	const float up = press(t);
	pose->hips.y += 0.088f * up;
	pose->hips.z = 0.035f * up;
	for (int i = LEFT; i <= RIGHT; i++) {
		leg_plant(pose, i, vec(0.085f, 0.085f + 0.088f * up, 0.035f * up), vec(0.10f, 0.0f, 1.0f));
		pose->foot[i].pitch = 0.72f * up;
	}
	hands_on_hips(pose);
}

static void side_leg(float t, int side, Pose *pose)
{
	const float up = press(t);
	const float s = sign(side);
	const float angle = 0.06f + 0.66f * up;
	pose->hips.x = -s * 0.045f;
	pose->roll = -s * 0.10f * up;
	pose->side = s * 0.06f * up;
	const Vec hip = vec(pose->hips.x + s * 0.095f, 0.912f + 0.010f * up, 0.0f);
	pose->leg[side] = (Limb){ .planted = true,
		.a = vec(hip.x + s * 0.822f * sinf(angle), hip.y - 0.822f * cosf(angle), 0.0f), .b = vec(0.0f, 0.0f, 1.0f) };
	pose->foot[side] = (Foot){ .hung = true, .pitch = 0.10f };
	hands_on_hips(pose);
}

static void plank(float t, int side, Pose *pose)
{
	(void)side;
	prone(pose, 0.330f + 0.004f * wave(t), -0.62f);
	pose->breath = wave(t);
	const float shoulders = pose->hips.z + 0.46f * sinf(pose->pitch);
	for (int i = LEFT; i <= RIGHT; i++) {
		arm_plant(pose, i, vec(0.150f, 0.042f, shoulders + 0.265f), vec(0.10f, -1.0f, -0.30f));
		pose->palm[i] = vec(0.0f, 0.0f, 1.0f);
	}
	pose->nod = -0.12f;
}

static void side_plank(float t, int side, Pose *pose)
{
	const float s = sign(side);
	const float breathing = wave(t);
	// On this side's elbow, the feet stacked, the other arm to the ceiling.
	const float roll = 1.265f;
	const Vec chest = vec(s * 0.50f, 0.497f + 0.003f * breathing, 0.0f);
	const Vec up = vec(s * sinf(roll), cosf(roll), 0.0f);
	pose->roll = s * roll;
	pose->breath = breathing;
	pose->hips = vec_along(chest, up, -0.46f);
	const Vec feet = vec_along(chest, up, -1.325f);
	const int top = side == LEFT ? RIGHT : LEFT;
	pose->leg[side] = (Limb){ .planted = true, .a = vec(feet.x, 0.055f, 0.05f), .b = vec(0.0f, 0.2f, 1.0f) };
	pose->leg[top] = (Limb){ .planted = true, .a = vec(feet.x, 0.150f, -0.03f), .b = vec(0.0f, 0.2f, 1.0f) };
	pose->foot[LEFT] = pose->foot[RIGHT] = (Foot){ .hung = true, .pitch = 0.05f };
	pose->arm[side] = (Limb){ .planted = true, .a = vec(chest.x + s * 0.05f, 0.042f, 0.26f), .b = vec(0.0f, -1.0f, -0.25f) };
	pose->palm[side] = vec(0.0f, 0.0f, 1.0f);
	arm_ways(pose, top, vec(1.0f, 0.10f, 0.0f), vec(1.0f, 0.10f, 0.05f));
}

static void climbers(float t, int side, Pose *pose)
{
	(void)side;
	const float beat = sinf(TAU * t);
	prone(pose, 0.575f, -0.66f);
	pose->hips.y += 0.02f;
	hands_down(pose, 0.205f, 0.60f);
	for (int i = LEFT; i <= RIGHT; i++) {
		const float in = ease(fmaxf(i == LEFT ? beat : -beat, 0.0f));
		leg_plant(pose, i, vec_mix(vec(0.075f, 0.175f, -0.66f), vec(0.085f, 0.180f, 0.0f), in), vec(0.05f, -0.55f, in + 0.05f));
		pose->foot[i].pitch = 1.25f - 0.30f * in;
	}
}

// On hands and knees.
static void on_fours(Pose *pose)
{
	pose->hips = vec(0.0f, 0.508f, -0.02f);
	pose->pitch = PI / 2.0f - 0.15f;
	for (int i = LEFT; i <= RIGHT; i++) {
		leg_plant(pose, i, vec(0.095f, 0.070f, -0.43f), vec(0.0f, -1.0f, 0.12f));
		pose->foot[i] = (Foot){ .hung = true, .pitch = 0.95f };
		arm_plant(pose, i, vec(0.190f, 0.055f, 0.445f), vec(0.5f, 0.1f, -1.0f));
		pose->palm[i] = vec(0.0f, -0.28f, 1.0f);
	}
	pose->nod = -0.15f;
}

static void bird_dog(float t, int side, Pose *pose)
{
	(void)side;
	const int leg = t < 0.5f ? LEFT : RIGHT;
	const int arm = leg == LEFT ? RIGHT : LEFT;
	const float out = press(part(t, 2.0f));
	on_fours(pose);
	const float over = 0.05f * sinf(PI * out);
	pose->leg[leg].a = vec_mix(pose->leg[leg].a, vec(sign(leg) * 0.095f, 0.520f, -0.865f), out);
	pose->leg[leg].a.y += over;
	pose->arm[arm].a = vec_mix(pose->arm[arm].a, vec(sign(arm) * 0.19f, 0.630f, 0.955f), out);
	pose->arm[arm].a.y += over;
	pose->palm[arm] = vec_mix(vec(0.0f, -0.28f, 1.0f), vec(0.0f, 0.10f, 1.0f), out);
	pose->hips.x = sign(arm) * 0.02f * out;
}

static void superman(float t, int side, Pose *pose)
{
	(void)side;
	const float up = press(t);
	pose->pitch = PI / 2.0f - 0.02f - 0.05f * up;
	pose->hips = vec(0.0f, 0.108f, -0.05f);
	pose->bend = -0.42f * up;
	pose->nod = -0.10f - 0.10f * up;
	for (int i = LEFT; i <= RIGHT; i++) {
		leg_straight(pose, i, vec(0.01f, -0.035f + 0.29f * up, -1.0f), vec(0.0f, -1.0f, 0.0f));
		pose->foot[i] = (Foot){ .hung = true, .pitch = 0.95f };
	}
	both_arms(pose, vec(0.12f, 1.0f, 0.02f + 0.05f * up), vec(-0.05f, 1.0f, 0.02f + 0.05f * up));
}

static void arm_circles(float t, int side, Pose *pose)
{
	(void)side;
	const float a = TAU * part(t, 2.0f);
	const Vec way = vec(1.0f, 0.10f + 0.27f * sinf(a), 0.27f * cosf(a));
	both_arms(pose, way, vec_add(way, vec(0.0f, 0.02f, 0.04f)));
	for (int i = LEFT; i <= RIGHT; i++)
		leg_plant(pose, i, vec(0.14f, 0.085f, 0.0f), vec(0.2f, 0.0f, 1.0f));
	pose->hips.y -= 0.006f;
}

static void twist(float t, int side, Pose *pose)
{
	(void)side;
	const float turn = sinf(TAU * t);
	pose->yaw = 0.18f * turn;
	pose->twist = 0.80f * turn;
	pose->look = 0.15f * turn;
	pose->hips.y -= 0.02f;
	for (int i = LEFT; i <= RIGHT; i++) {
		leg_plant(pose, i, vec(0.17f, 0.085f, 0.0f), vec(0.25f, 0.0f, 1.0f));
		pose->foot[i].out = 0.25f;
	}
	// The hands together in front of the chest.
	both_arms(pose, vec(0.72f, -0.62f, 0.34f), vec(-0.92f, 0.26f, 0.30f));
}

static void hip_circles(float t, int side, Pose *pose)
{
	(void)side;
	const float x = 0.085f * cosf(TAU * t);
	const float z = 0.075f * sinf(TAU * t);
	pose->hips = vec(x, 0.925f, z);
	// The chest stays over the feet.
	pose->roll = -x * 1.6f;
	pose->pitch = -z * 1.6f;
	pose->side = -x * 0.8f;
	pose->bend = -z * 0.8f;
	for (int i = LEFT; i <= RIGHT; i++) {
		leg_plant(pose, i, vec(0.17f, 0.085f, 0.0f), vec(0.25f, 0.0f, 1.0f));
		pose->foot[i].out = 0.25f;
	}
	hands_on_hips(pose);
}

static void neck(float t, int side, Pose *pose)
{
	(void)side;
	const float lean = t < 0.5f ? linger(part(t, 2.0f)) : -linger(part(t, 2.0f));
	pose->tilt = 0.58f * lean;
	pose->breath = wave(t * 2.0f);
}

static void chest_opener(float t, int side, Pose *pose)
{
	(void)side;
	const float open = linger(t);
	pose->bend = 0.10f - 0.24f * open;
	pose->nod = 0.08f - 0.16f * open;
	pose->breath = open;
	both_arms(pose, vec_mix(vec(-0.12f, -0.08f, 1.0f), vec(1.0f, 0.08f, -0.34f), open),
		vec_mix(vec(-0.42f, 0.02f, 1.0f), vec(1.0f, 0.12f, -0.42f), open));
}

static void side_reach(float t, int side, Pose *pose)
{
	(void)side;
	const int up = t < 0.5f ? RIGHT : LEFT;
	const float reach = linger(part(t, 2.0f));
	const float s = sign(up);
	pose->hips = vec(s * 0.05f * reach, 0.938f, 0.0f);
	pose->roll = -s * 0.10f * reach;
	pose->side = -s * 0.42f * reach;
	pose->tilt = -s * 0.12f * reach;
	for (int i = LEFT; i <= RIGHT; i++) {
		leg_plant(pose, i, vec(0.17f, 0.085f, 0.0f), vec(0.25f, 0.0f, 1.0f));
		pose->foot[i].out = 0.25f;
	}
	hands_on_hips(pose);
	// Out to the side and over the head.
	const float a = 0.14f + 2.86f * reach;
	arm_ways(pose, up, vec(sinf(a), -cosf(a), 0.05f), vec(sinf(a + 0.35f * reach), -cosf(a + 0.35f * reach), 0.08f));
}

static void forward_fold(float t, int side, Pose *pose)
{
	(void)side;
	const float down = linger(t);
	pose->pitch = 1.62f * down;
	pose->bend = 0.62f * down;
	pose->nod = 0.20f * down;
	pose->hips = vec(0.0f, 0.952f - 0.068f * down, -0.12f * down);
	for (int i = LEFT; i <= RIGHT; i++)
		leg_plant(pose, i, vec(0.10f, 0.085f, 0.0f), vec(0.10f, 0.0f, 1.0f));
	// The arms hang straight down, whichever way the chest leans.
	const float lean = pose->pitch + pose->bend;
	both_arms(pose, vec(0.10f - 0.04f * down, -cosf(lean), sinf(lean)), vec(0.02f, -cosf(lean), sinf(lean) + 0.16f * (1.0f - down)));
}

static void quad(float t, int side, Pose *pose)
{
	const float s = sign(side);
	const float held = wave(t);
	pose->hips.x = -s * 0.035f;
	pose->pitch = 0.03f;
	pose->bend = -0.03f;
	pose->breath = held;
	pose->leg[side] = (Limb){ .planted = true, .a = vec(s * 0.075f, 0.775f + 0.012f * held, -0.245f), .b = vec(0.0f, -1.0f, 0.42f) };
	pose->foot[side] = (Foot){ .hung = true, .pitch = 0.70f };
	pose->arm[side] = (Limb){ .planted = true, .a = vec(s * 0.130f, 0.930f + 0.012f * held, -0.215f), .b = vec(s * 0.8f, 0.0f, -0.8f) };
	// The other arm out for balance.
	const int other = side == LEFT ? RIGHT : LEFT;
	arm_ways(pose, other, vec(0.95f, -0.10f, 0.25f), vec(0.90f, 0.10f, 0.35f));
}

static void cat_cow(float t, int side, Pose *pose)
{
	(void)side;
	const float arch = sinf(TAU * t);
	on_fours(pose);
	// Up for the cat, down for the cow; the hands and the knees stay.
	pose->pitch -= 0.62f * arch;
	pose->bend = 0.92f * arch;
	pose->hips.y += arch > 0.0f ? -0.012f * arch : 0.010f * arch;
	pose->hips.z += 0.02f * fabsf(arch);
	pose->nod = -0.10f + 0.55f * arch;
	pose->breath = 0.5f - 0.5f * arch;
}

static void child(float t, int side, Pose *pose)
{
	(void)side;
	// The shins flat, the seat on the heels.
	pose->hips = vec(0.0f, 0.268f, -0.325f);
	pose->pitch = 1.70f;
	pose->bend = 0.08f;
	pose->nod = 0.02f;
	pose->breath = wave(t);
	for (int i = LEFT; i <= RIGHT; i++) {
		leg_plant(pose, i, vec(0.115f, 0.062f, -0.41f), vec(0.10f, -0.10f, 1.0f));
		pose->foot[i] = (Foot){ .hung = true, .pitch = 0.95f };
		arm_plant(pose, i, vec(0.190f, 0.050f, 0.625f), vec(0.6f, 0.5f, 0.0f));
		pose->palm[i] = vec(0.0f, -0.10f, 1.0f);
	}
}

static void cobra(float t, int side, Pose *pose)
{
	(void)side;
	const float up = linger(t);
	pose->pitch = PI / 2.0f - 0.02f - 0.10f * up;
	pose->hips = vec(0.0f, 0.108f + 0.012f * up, -0.10f);
	pose->bend = -0.86f * up;
	pose->nod = -0.10f - 0.12f * up;
	pose->breath = up;
	for (int i = LEFT; i <= RIGHT; i++) {
		leg_straight(pose, i, vec(0.0f, -0.035f - 0.015f * up, -1.0f), vec(0.0f, -1.0f, 0.0f));
		pose->foot[i] = (Foot){ .hung = true, .pitch = 0.95f };
		arm_plant(pose, i, vec(0.235f, 0.050f, 0.285f), vec(0.35f, 0.45f, -1.0f));
		pose->palm[i] = vec(0.0f, -0.25f, 1.0f);
	}
}

static void breathe(float t, int side, Pose *pose)
{
	(void)side;
	// Cross-legged, hands on the knees; in for four tenths of the round and out for six.
	const float full = move_breath(t);
	pose->hips = vec(0.0f, 0.115f, 0.0f);
	pose->pitch = -0.02f;
	pose->bend = 0.04f - 0.05f * full;
	pose->nod = 0.06f - 0.05f * full;
	pose->breath = full * 1.6f;
	for (int i = LEFT; i <= RIGHT; i++) {
		// Each foot under the other knee.
		pose->leg[i] = (Limb){ .planted = true, .a = vec(-sign(i) * 0.10f, 0.075f + (i == LEFT ? 0.0f : 0.05f), 0.33f + (i == LEFT ? 0.0f : -0.06f)),
			.b = vec(sign(i) * 1.0f, 0.18f, 0.15f) };
		pose->foot[i] = (Foot){ .hung = true, .pitch = 0.60f };
		arm_plant(pose, i, vec(0.315f, 0.250f + 0.006f * full, 0.190f), vec(0.9f, -0.25f, -0.35f));
		pose->palm[i] = vec(sign(i) * 0.25f, -0.35f, 1.0f);
	}
}

typedef struct {
	const char *key;
	Move move;
} Entry;

static const Entry entries[MOVES] = {
	[MOVE_MARCH] = { "march", { "March on the spot", "Lift your knees and swing your arms", "Stand tall, breathe easy",
		KIND_CARDIO, 1.10f, 2, false, false, false, 28.0f, 1.0f, march } },
	[MOVE_STEP_TOUCH] = { "step", { "Step and clap", "Step side to side and clap each time",
		"Keep your knees soft", KIND_CARDIO, 1.90f, 2, false, false, false, 0.0f, 1.0f, step_touch } },
	[MOVE_JACKS] = { "jacks", { "Jumping jacks", "Jump your feet out as your arms go up",
		"Too much? Step out instead of jumping", KIND_CARDIO, 0.95f, 1, false, true, false, 0.0f, 0.94f, jacks } },
	[MOVE_HIGH_KNEES] = { "high-knees", { "High knees", "Run on the spot, knees up to your hips",
		"Land softly on the balls of your feet", KIND_CARDIO, 0.76f, 2, false, true, false, 32.0f, 1.0f, high_knees } },
	[MOVE_BUTT_KICKS] = { "butt-kicks", { "Heel kicks", "Jog on the spot, heels up behind you",
		"Keep your knees pointing down", KIND_CARDIO, 0.72f, 2, false, true, false, 72.0f, 1.0f, butt_kicks } },
	[MOVE_BOXING] = { "boxing", { "Shadow boxing", "Left, right, left, right: punch the air",
		"Turn your hips and bring your hands back to your chin", KIND_CARDIO, 1.15f, 2, false, false, false, 38.0f, 1.0f,
		boxing } },
	[MOVE_SKATERS] = { "skaters", { "Skaters", "Leap side to side, the free foot behind you",
		"Push off sideways and land with a soft knee", KIND_CARDIO, 1.70f, 2, false, true, false, 0.0f, 1.0f, skaters } },

	[MOVE_SQUAT] = { "squat", { "Squats", "Sit back as if onto a chair, then stand up",
		"Weight in your heels, chest up", KIND_STRENGTH, 3.0f, 1, false, false, false, 52.0f, 1.0f, squat } },
	[MOVE_LUNGE] = { "lunge", { "Reverse lunges", "Step back, lower your knee, then swap",
		"Keep your front knee over your foot", KIND_STRENGTH, 5.2f, 2, false, false, false, 66.0f, 1.0f, lunge } },
	[MOVE_PUSH_UP] = { "push-up", { "Push-ups", "Lower your chest to the floor and push up",
		"One straight line from head to heels", KIND_STRENGTH, 2.8f, 1, false, false, true, 72.0f, 1.06f, push_up } },
	[MOVE_KNEE_PUSH_UP] = { "knee-push-up", { "Knee push-ups", "Push-ups with your knees on the floor",
		"Keep your hips in line with your back", KIND_STRENGTH, 2.8f, 1, false, false, true, 72.0f, 1.12f, knee_push_up } },
	[MOVE_BRIDGE] = { "bridge", { "Glute bridge", "On your back, push your hips up and squeeze",
		"Press through your heels", KIND_STRENGTH, 3.0f, 1, false, false, true, 72.0f, 1.12f, bridge } },
	[MOVE_WALL_SIT] = { "wall-sit", { "Wall sit", "Back flat on a wall, thighs level, and hold",
		"Keep breathing", KIND_STRENGTH, 4.0f, 0, false, false, false, 70.0f, 1.0f, wall_sit } },
	[MOVE_CALF_RAISE] = { "calf-raise", { "Calf raises", "Rise onto your toes, pause, lower slowly",
		"Hold a chair if you wobble", KIND_STRENGTH, 2.4f, 1, false, false, false, 60.0f, 1.0f, calf_raise } },
	[MOVE_SIDE_LEG] = { "side-leg", { "Side leg raises", "Lift one leg out to the side, slowly",
		"Stand tall and don't lean", KIND_STRENGTH, 2.4f, 1, true, false, false, 0.0f, 1.0f, side_leg } },

	[MOVE_PLANK] = { "plank", { "Plank", "On your forearms and toes, hold a straight line",
		"Squeeze your belly and keep breathing", KIND_CORE, 4.0f, 0, false, false, true, 70.0f, 1.08f, plank } },
	[MOVE_SIDE_PLANK] = { "side-plank", { "Side plank", "On one elbow, hips up, and hold",
		"Too hard? Put your lower knee down", KIND_CORE, 4.0f, 0, true, false, true, 0.0f, 1.06f, side_plank } },
	[MOVE_CRUNCH] = { "crunch", { "Crunches", "Curl your shoulders off the floor",
		"Look at the ceiling, don't pull your neck", KIND_CORE, 2.6f, 1, false, false, true, 72.0f, 1.16f, crunch } },
	[MOVE_CLIMBERS] = { "climbers", { "Mountain climbers", "From a push-up, run your knees to your chest",
		"Hips low, shoulders over your hands", KIND_CORE, 1.20f, 2, false, false, true, 72.0f, 1.06f, climbers } },
	[MOVE_DEAD_BUG] = { "dead-bug", { "Dead bug", "Stretch one arm and the other leg, then swap",
		"Keep your lower back on the floor", KIND_CORE, 5.6f, 2, false, false, true, 72.0f, 1.04f, dead_bug } },
	[MOVE_BIRD_DOG] = { "bird-dog", { "Bird dog", "On all fours, reach one arm and the other leg",
		"Keep your hips level", KIND_CORE, 6.0f, 2, false, false, true, 72.0f, 1.02f, bird_dog } },
	[MOVE_SUPERMAN] = { "superman", { "Superman", "On your belly, lift your arms and legs",
		"Look at the floor, lift gently", KIND_CORE, 3.0f, 1, false, false, true, 72.0f, 1.0f, superman } },
	[MOVE_BICYCLE] = { "bicycle", { "Bicycle crunches", "Elbow to the other knee, like pedalling",
		"Slow is harder, and better", KIND_CORE, 2.2f, 2, false, false, true, 66.0f, 1.10f, bicycle } },

	[MOVE_ARM_CIRCLES] = { "arm-circles", { "Arm circles", "Arms out wide, draw circles in the air",
		"Shoulders down, away from your ears", KIND_STRETCH, 3.0f, 0, false, false, false, 24.0f, 0.98f, arm_circles } },
	[MOVE_TWIST] = { "twist", { "Easy twists", "Turn your chest from side to side",
		"Let your head follow", KIND_STRETCH, 3.4f, 0, false, false, false, 0.0f, 1.0f, twist } },
	[MOVE_HIP_CIRCLES] = { "hip-circles", { "Hip circles", "Hands on your hips, draw big circles",
		"Swap direction half way", KIND_STRETCH, 3.0f, 0, false, false, false, 0.0f, 1.0f, hip_circles } },
	[MOVE_NECK] = { "neck", { "Neck stretch", "Tip your ear towards your shoulder, then swap",
		"Gently: no pulling, no rolling back", KIND_STRETCH, 12.0f, 0, false, false, false, 0.0f, 1.0f, neck } },
	[MOVE_CHEST] = { "chest", { "Chest opener", "Sweep your arms wide and open your chest",
		"Breathe in as you open", KIND_STRETCH, 6.0f, 0, false, false, false, 34.0f, 0.98f, chest_opener } },
	[MOVE_SIDE_REACH] = { "side-reach", { "Side reach", "Reach over your head to one side, then swap",
		"Lean sideways, not forwards", KIND_STRETCH, 9.0f, 0, false, false, false, 0.0f, 0.94f, side_reach } },
	[MOVE_FOLD] = { "fold", { "Forward fold", "Hang down from your hips and let go",
		"Bend your knees as much as you like", KIND_STRETCH, 10.0f, 0, false, false, false, 66.0f, 1.0f, forward_fold } },
	[MOVE_QUAD] = { "quad", { "Thigh stretch", "Hold your foot behind you, knees together",
		"Hold on to something if you wobble", KIND_STRETCH, 5.0f, 0, true, false, false, 62.0f, 1.0f, quad } },
	[MOVE_CAT_COW] = { "cat-cow", { "Cat and cow", "Round your back up, then let it sink",
		"Move with your breath", KIND_STRETCH, 6.0f, 0, false, false, true, 74.0f, 1.12f, cat_cow } },
	[MOVE_CHILD] = { "child", { "Child's pose", "Sit back on your heels and reach forward",
		"Let your forehead sink", KIND_STRETCH, 6.0f, 0, false, false, true, 74.0f, 1.14f, child } },
	[MOVE_COBRA] = { "cobra", { "Cobra", "On your belly, press your chest up",
		"Hips stay on the floor", KIND_STRETCH, 9.0f, 0, false, false, true, 70.0f, 1.02f, cobra } },
	[MOVE_BREATHE] = { "breathe", { "Breathe", "Sit comfortably and follow the circle",
		"In through your nose, out through your mouth", KIND_BREATH, 10.0f, 0, false, false, true, 0.0f, 1.25f, breathe } },
};

const Move *move_get(MoveId id)
{
	return &entries[id > MOVE_NONE && id < MOVES ? id : MOVE_MARCH].move;
}

bool move_claps(MoveId id)
{
	return id == MOVE_JACKS || id == MOVE_STEP_TOUCH;
}

bool move_moves(MoveId id)
{
	return id == MOVE_ARM_CIRCLES || id == MOVE_TWIST || id == MOVE_HIP_CIRCLES || id == MOVE_NECK ||
		id == MOVE_CHEST || id == MOVE_SIDE_REACH || id == MOVE_CAT_COW;
}

const char *move_key(MoveId id)
{
	return id > MOVE_NONE && id < MOVES ? entries[id].key : "none";
}

MoveId move_find(const char *key)
{
	for (int i = MOVE_NONE + 1; i < MOVES; i++) {
		if (strcmp(entries[i].key, key) == 0)
			return (MoveId)i;
	}
	return MOVE_NONE;
}

void move_pose(MoveId id, float t, int side, Pose *pose)
{
	pose_stand(pose);
	if (id > MOVE_NONE && id < MOVES)
		entries[id].move.pose(part(t, 1.0f), side, pose);
}

View move_view(MoveId id, int side, float x, float y, float scale)
{
	const Move *const move = move_get(id);
	const float yaw = move->yaw * PI / 180.0f;
	return (View){ .x = x, .y = y, .scale = scale * move->zoom, .yaw = move->sided && side == RIGHT ? -yaw : yaw,
		.pitch = 0.17f };
}

static void draw_slab(DrawList *list, const View *view, const Vec corners[4], uint32_t argb)
{
	float points[4][2];
	for (int i = 0; i < 4; i++)
		view_place(view, corners[i], &points[i][0], &points[i][1]);
	draw_shape(list, (const float (*)[2])points, 4, argb);
}

void move_scene(DrawList *list, MoveId id, const View *view, uint32_t argb)
{
	if (id == MOVE_WALL_SIT) {
		const float back = -0.19f;
		draw_slab(list, view, (const Vec[]){ { -0.62f, 0.0f, back }, { -0.62f, 1.75f, back }, { 0.62f, 1.75f, back },
			{ 0.62f, 0.0f, back } }, argb_fade(argb, 0.22f));
	}
	if (!move_get(id)->mat)
		return;
	// As long as the figure lies, across it or along it.
	const bool across = id == MOVE_SIDE_PLANK;
	const float wide = across ? 0.98f : id == MOVE_BREATHE ? 0.62f : 0.36f;
	const float far = across ? 0.34f : id == MOVE_BREATHE ? 0.44f : 1.02f;
	draw_slab(list, view, (const Vec[]){ { -wide, 0.0f, -far }, { -wide, 0.0f, far }, { wide, 0.0f, far },
		{ wide, 0.0f, -far } }, argb_fade(argb, 0.30f));
}
