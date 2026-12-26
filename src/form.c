#include "form.h"

#include <math.h>
#include <string.h>

// What isn't seen as much as this isn't judged.
static const float SEEN_LEAST = 0.25f;
// How high somebody is at rest is forgotten little by little, in about so many seconds: what is found of the floor isn't always the same.
static const float REST_FORGET = 12.0f;
// And it is no farther than this, metres on a person of 1.75 m, from where the coach is: above, as whoever is found that much too high for
// a moment would come down by it again without doing a thing; or below, as their legs may be shorter. Until they have been seen at rest it
// is nearer: they may have gone some of the way before anybody looked. On the mat the floor is less sure.
static const float REST_OVER = 0.05f;
static const float REST_UNDER = 0.10f;
static const float REST_AT_FIRST = 0.05f;
static const float REST_LYING = 0.14f;
// Nobody's neck bends by more than this, degrees, and the coach's by half of it: whoever is found so has been folded up by the tracker.
static const float NECK_MOST = 80.0f;
// So much of what the hips have come down by, against the coach's squat, is told of the thighs as well: legs that are close together
// hide each other, and then the hips know better.
static const float HIPS_TELL = 0.66f;
// How high the hips are, metres, as the coach stands and at the bottom of her squat.
static const float HIPS_STAND = 0.945f;
static const float HIPS_SQUAT = 0.510f;

// The lists. What must be gone is told in shares of the coach's way: for strength whoever goes half as far hasn't done one, and
// whoever goes 7 tenths as far has; for all else half is enough. On the mat the tracker makes a way out to be shorter than it is, by
// as much as a fifth. Exercises that it follows too badly to judge have no list, and are counted by how like the coach's they are.
// tests/reps_test.c and tests/count_test.c hold them to that.
static const Want wants[MOVES][WANTS_MAX] = {
	[MOVE_MARCH] = { { WANT_GOES, SIGN_THIGH_ONE, 0.40f, "Lift your knees higher" } },
	[MOVE_STEP_TOUCH] = { { WANT_GOES, SIGN_FEET_WIDE, 0.40f, "Step wider" } },
	[MOVE_JACKS] = { { WANT_GOES, SIGN_FEET_WIDE, 0.40f, "Feet wider apart" },
		{ WANT_GOES, SIGN_ARM_BOTH, 0.40f, "Arms up, too" } },
	[MOVE_HIGH_KNEES] = { { WANT_GOES, SIGN_THIGH_ONE, 0.40f, "Lift your knees higher" } },
	[MOVE_BUTT_KICKS] = { { WANT_GOES, SIGN_KNEE_ONE, 0.40f, "Kick your heels up higher" } },
	[MOVE_BOXING] = { { WANT_GOES, SIGN_REACH, 0.35f, "Punch all the way out" } },
	[MOVE_SKATERS] = { { WANT_GOES, SIGN_FEET_LONG, 0.30f, "Free foot behind you" } },

	// Whoever bows has their top half as far forward as the coach has or farther, but their legs straight and their hips up.
	[MOVE_SQUAT] = { { WANT_NOT_ABOVE, SIGN_BOWED, 14.0f, "Bend your knees, not your back" },
		{ WANT_NOT_ABOVE, SIGN_LEAN, 32.0f, "Keep your chest up" },
		{ WANT_GOES, SIGN_THIGHS, 0.58f, "Go a little lower" },
		{ WANT_GOES, SIGN_HIPS_HIGH, 0.52f, "Go a little lower" } },
	// People lean 21 to 37 degrees forward in one, and the coach 6, which comes on top of what is said here.
	[MOVE_LUNGE] = { { WANT_NOT_ABOVE, SIGN_LEAN, 38.0f, "Keep your back upright" },
		{ WANT_GOES, SIGN_FEET_LONG, 0.38f, "Step farther back" },
		{ WANT_GOES, SIGN_HIPS_HIGH, 0.52f, "Lower your back knee more" } },
	[MOVE_PUSH_UP] = { { WANT_ABOUT, SIGN_FOLD, 32.0f, "Keep your body in one line" },
		{ WANT_GOES, SIGN_CHEST_HIGH, 0.56f, "Go a little lower" } },
	[MOVE_KNEE_PUSH_UP] = { { WANT_RESTS, SIGN_HIPS_HIGH, 0.12f, "Lift your hips, too" },
		{ WANT_GOES, SIGN_CHEST_HIGH, 0.56f, "Go a little lower" } },
	[MOVE_BRIDGE] = { { WANT_GOES, SIGN_HIPS_HIGH, 0.56f, "Push your hips up higher" } },
	[MOVE_CALF_RAISE] = { { WANT_GOES, SIGN_FEET_HIGH, 0.28f, "Higher onto your toes" } },
	[MOVE_SIDE_LEG] = { { WANT_NOT_ABOVE, SIGN_LEAN_ASIDE, 15.0f, "Stand tall, don't lean" },
		{ WANT_GOES, SIGN_LEG_OUT, 0.55f, "Lift your leg higher" } },

	[MOVE_CRUNCH] = { { WANT_GOES, SIGN_RISE, 0.40f, "Curl up a little more" } },
	[MOVE_CLIMBERS] = { { WANT_GOES, SIGN_DRAWN_UP, 0.40f, "Knee closer to your chest" } },
	[MOVE_DEAD_BUG] = { { WANT_GOES, SIGN_KNEE_BOTH, 0.40f, "Stretch your leg out more" },
		{ WANT_GOES, SIGN_ARM_BOTH, 0.40f, "Reach your arm back more" } },
	[MOVE_BIRD_DOG] = { { WANT_GOES, SIGN_KNEE_BOTH, 0.40f, "Stretch your leg out more" },
		{ WANT_GOES, SIGN_ARM_ONE, 0.40f, "Reach your arm out more" } },
	[MOVE_SUPERMAN] = { { WANT_GOES, SIGN_RISE, 0.35f, "Lift your chest more" } },

	// Held, or gone through slowly without a count: measured from somebody who stands, or from how the coach begins on the mat.
	[MOVE_WALL_SIT] = { { WANT_NOT_ABOVE, SIGN_LEAN, 25.0f, "Back flat on the wall" },
		{ WANT_GOES, SIGN_THIGHS, 0.72f, "Slide a little lower" } },
	// Whoever stands there has their hips high and their body in one line as well.
	[MOVE_PLANK] = { { WANT_ABOUT, SIGN_LEAN, 35.0f, "Down onto the mat" },
		{ WANT_NOT_BELOW, SIGN_HIPS_HIGH, 0.11f, "Lift your hips" },
		{ WANT_ABOUT, SIGN_FOLD, 28.0f, "Keep your body in one line" } },
	[MOVE_SIDE_PLANK] = { { WANT_ABOUT, SIGN_LEAN, 35.0f, "Down onto the mat" },
		{ WANT_NOT_BELOW, SIGN_HIPS_HIGH, 0.12f, "Lift your hips" },
		{ WANT_ABOUT, SIGN_FOLD, 30.0f, "Keep your body in one line" } },
	[MOVE_ARM_CIRCLES] = { { WANT_GOES, SIGN_ARM_BOTH, 0.60f, "Arms up to your shoulders" } },
	// The shoulders are found to turn about 4 tenths as far as they do.
	[MOVE_TWIST] = { { WANT_GOES, SIGN_TURN, 0.25f, "Turn a little farther" } },
	// The head is found to tip about 6 tenths as far as it does.
	[MOVE_NECK] = { { WANT_NOT_ABOVE, SIGN_LEAN_ASIDE, 7.0f, "Keep your shoulders level" },
		{ WANT_GOES, SIGN_HEAD_ASIDE, 0.30f, "Tip your head a little more" } },
	[MOVE_CHEST] = { { WANT_GOES, SIGN_HANDS_WIDE, 0.60f, "Open your arms wider" },
		{ WANT_GOES, SIGN_ARM_BOTH, 0.60f, "Arms up to your shoulders" } },
	[MOVE_SIDE_REACH] = { { WANT_GOES, SIGN_ARM_ONE, 0.60f, "Reach over your head" },
		{ WANT_GOES, SIGN_LEAN_ASIDE, 0.45f, "Lean farther to the side" } },
	[MOVE_FOLD] = { { WANT_GOES, SIGN_LEAN, 0.50f, "Hang down lower" } },
	[MOVE_QUAD] = { { WANT_GOES, SIGN_FOOT_HIGHER, 0.55f, "Heel up to your seat" } },
	[MOVE_COBRA] = { { WANT_NOT_ABOVE, SIGN_HIPS_HIGH, 0.12f, "Hips down on the mat" },
		{ WANT_GOES, SIGN_RISE, 0.45f, "Press your chest up" } },
};

const Want *form_wants(MoveId move, uint32_t *count)
{
	const Want *const list = wants[move > MOVE_NONE && move < MOVES ? move : MOVE_NONE];
	*count = 0;
	while (*count < WANTS_MAX && list[*count].kind != WANT_NOTHING)
		(*count)++;
	return list;
}

const char *form_sign_name(Sign sign)
{
	static const char *const names[SIGNS] = { "thighs", "thigh", "knees", "knee", "arms", "arm", "leans", "bowed", "leans aside", "head aside",
		"turned", "rises", "folded", "drawn up", "leg out", "hips", "chest", "feet", "foot up", "feet wide", "feet long", "hands wide",
		"reach" };
	return sign < SIGNS ? names[sign] : "?";
}

bool form_is_height(Sign sign)
{
	return sign == SIGN_HIPS_HIGH || sign == SIGN_CHEST_HIGH || sign == SIGN_FEET_HIGH;
}

static float degrees(float radians)
{
	return radians * 57.29578f;
}

static float between(Vec one, Vec other)
{
	const float long_ = sqrtf(vec_dot(one, one) * vec_dot(other, other)) + 1e-9f;
	return degrees(acosf(fminf(fmaxf(vec_dot(one, other) / long_, -1.0f), 1.0f)));
}

// How far the way from one joint to another is from straight down.
static float from_down(Vec from, Vec to)
{
	return between(vec_sub(to, from), vec(0.0f, -1.0f, 0.0f));
}

// How far it isn't straight on, at the middle one of three.
static float bent(Vec from, Vec at, Vec to)
{
	return between(vec_sub(at, from), vec_sub(to, at));
}

static Vec middle_of(const Vec joint[JOINTS], uint32_t left)
{
	return vec_mix(joint[left], joint[left + 1], 0.5f);
}

// Of both sides the lesser or the greater.
static float of_two(const float two[2], bool both)
{
	return both ? fminf(two[LEFT], two[RIGHT]) : fmaxf(two[LEFT], two[RIGHT]);
}

// The way from the left hip to the right one along the floor, 1 long.
static Vec hips_across(const Vec joint[JOINTS])
{
	const Vec line = vec_sub(joint[JOINT_HIP + RIGHT], joint[JOINT_HIP + LEFT]);
	return vec_unit(vec(line.x, 0.0f, line.z), vec(1.0f, 0.0f, 0.0f));
}

static float limb_sign(Sign sign, const Vec joint[JOINTS])
{
	float two[2];
	for (uint32_t side = LEFT; side <= RIGHT; side++) {
		const Vec shoulder = joint[JOINT_SHOULDER + side];
		const Vec elbow = joint[JOINT_ELBOW + side];
		const Vec hand = joint[JOINT_HAND + side];
		const Vec hip = joint[JOINT_HIP + side];
		const Vec knee = joint[JOINT_KNEE + side];
		const Vec ankle = joint[JOINT_ANKLE + side];
		two[side] = sign == SIGN_THIGH_ONE ? from_down(hip, knee)
			: sign == SIGN_KNEE_BOTH || sign == SIGN_KNEE_ONE ? bent(hip, knee, ankle)
			: sign == SIGN_ARM_BOTH || sign == SIGN_ARM_ONE ? from_down(shoulder, elbow)
			: sign == SIGN_DRAWN_UP ? bent(joint[JOINT_CHEST], joint[JOINT_HIPS], vec_add(joint[JOINT_HIPS], vec_sub(knee, hip)))
			: sign == SIGN_REACH ? vec_length(vec_sub(hand, shoulder)) : 0.0f;
	}
	return of_two(two, sign == SIGN_KNEE_BOTH || sign == SIGN_ARM_BOTH);
}

// How far both thighs are from hanging straight down.
static float thighs_of(const Vec joint[JOINTS], float per)
{
	const float found = 0.5f * (from_down(joint[JOINT_HIP + LEFT], joint[JOINT_KNEE + LEFT]) +
		from_down(joint[JOINT_HIP + RIGHT], joint[JOINT_KNEE + RIGHT]));
	return fmaxf(found, HIPS_TELL * 90.0f * (HIPS_STAND - joint[JOINT_HIPS].y * per) / (HIPS_STAND - HIPS_SQUAT));
}

bool form_broken(const Vec joint[JOINTS])
{
	return bent(joint[JOINT_HIPS], joint[JOINT_CHEST], joint[JOINT_HEAD]) > NECK_MOST;
}

static float leg_out(const Vec joint[JOINTS], Vec across)
{
	float two[2];
	for (uint32_t side = LEFT; side <= RIGHT; side++) {
		const Vec leg = vec_unit(vec_sub(joint[JOINT_ANKLE + side], joint[JOINT_HIP + side]), vec(0.0f, -1.0f, 0.0f));
		two[side] = degrees(asinf(fminf(fmaxf((side == RIGHT ? 1.0f : -1.0f) * vec_dot(leg, across), -1.0f), 1.0f)));
	}
	return of_two(two, false);
}

// How far a part of the body leans to the one side or the other.
static float aside(Vec from, Vec to, Vec across)
{
	const Vec way = vec_unit(vec_sub(to, from), vec(0.0f, 1.0f, 0.0f));
	return degrees(asinf(fminf(fabsf(vec_dot(way, across)), 1.0f)));
}

static float turn_of(const Vec joint[JOINTS], Vec across)
{
	const Vec line = vec_sub(joint[JOINT_SHOULDER + RIGHT], joint[JOINT_SHOULDER + LEFT]);
	return between(vec(line.x, 0.0f, line.z), across);
}

float form_sign(Sign sign, const Vec joint[JOINTS], float size)
{
	const float per = 1.0f / size;
	const Vec hips = joint[JOINT_HIPS];
	const Vec waist = joint[JOINT_WAIST];
	const Vec chest = joint[JOINT_CHEST];
	const Vec head = joint[JOINT_HEAD];
	const Vec across = hips_across(joint);
	const Vec feet = vec_sub(joint[JOINT_ANKLE + RIGHT], joint[JOINT_ANKLE + LEFT]);
	switch (sign) {
	case SIGN_THIGHS:
		return thighs_of(joint, per);
	case SIGN_LEAN:
		return 180.0f - from_down(hips, chest);
	case SIGN_BOWED:
		return fmaxf(180.0f - from_down(hips, chest) - thighs_of(joint, per), 0.0f);
	case SIGN_LEAN_ASIDE:
		return aside(hips, chest, across);
	case SIGN_HEAD_ASIDE:
		return aside(chest, head, across);
	case SIGN_TURN:
		return turn_of(joint, across);
	case SIGN_RISE:
		return from_down(waist, head) - 90.0f;
	case SIGN_FOLD:
		return bent(chest, hips, middle_of(joint, JOINT_ANKLE));
	case SIGN_LEG_OUT:
		return leg_out(joint, across);
	case SIGN_HIPS_HIGH:
		return hips.y * per;
	case SIGN_CHEST_HIGH:
		return chest.y * per;
	case SIGN_FEET_HIGH:
		return fminf(joint[JOINT_ANKLE + LEFT].y, joint[JOINT_ANKLE + RIGHT].y) * per;
	case SIGN_FOOT_HIGHER:
		return fabsf(feet.y) * per;
	case SIGN_FEET_WIDE:
		return fabsf(vec_dot(feet, across)) * per;
	case SIGN_FEET_LONG:
		// Square to the hips along the floor.
		return fabsf(feet.z * across.x - feet.x * across.z) * per;
	case SIGN_HANDS_WIDE:
		return vec_length(vec_sub(joint[JOINT_HAND + RIGHT], joint[JOINT_HAND + LEFT])) * per;
	case SIGN_REACH:
		return limb_sign(sign, joint) * per;
	default:
		return limb_sign(sign, joint);
	}
}

// How well the joints are seen that a sign goes by, 0 to 1; the trunk always is.
static float seen_of(Sign sign, const float seen[JOINTS])
{
	float two[2];
	for (uint32_t side = LEFT; side <= RIGHT; side++) {
		const float knee = seen[JOINT_KNEE + side];
		const float ankle = seen[JOINT_ANKLE + side];
		const float elbow = seen[JOINT_ELBOW + side];
		const float hand = seen[JOINT_HAND + side];
		two[side] = 1.0f;
		switch (sign) {
		case SIGN_THIGHS:
		case SIGN_THIGH_ONE:
		case SIGN_DRAWN_UP:
		case SIGN_BOWED:
			two[side] = knee;
			break;
		case SIGN_KNEE_BOTH:
		case SIGN_KNEE_ONE:
			two[side] = fminf(knee, ankle);
			break;
		case SIGN_ARM_BOTH:
		case SIGN_ARM_ONE:
			two[side] = elbow;
			break;
		case SIGN_REACH:
		case SIGN_HANDS_WIDE:
			two[side] = hand;
			break;
		case SIGN_FOLD:
		case SIGN_LEG_OUT:
		case SIGN_FEET_HIGH:
		case SIGN_FOOT_HIGHER:
		case SIGN_FEET_WIDE:
		case SIGN_FEET_LONG:
			two[side] = ankle;
			break;
		default:
			break;
		}
	}
	// A foot that is held behind its owner can't be seen from the front; where it is instead of beside the other can.
	return of_two(two, sign != SIGN_FOOT_HIGHER);
}

void form_start(Form *form, MoveId move, const Vec rest[JOINTS], const Vec near[JOINTS], const Vec far[JOINTS])
{
	memset(form, 0, sizeof *form);
	form->wants = form_wants(move, &form->count);
	form->mat = move_get(move)->mat;
	for (uint32_t i = 0; i < form->count; i++) {
		form->rest[i] = form_sign(form->wants[i].sign, rest, 1.0f);
		form->there[0][i] = form_sign(form->wants[i].sign, near, 1.0f);
		form->there[1][i] = form_sign(form->wants[i].sign, far, 1.0f);
	}
}

void form_widen(Form *form, const Vec joint[JOINTS])
{
	for (uint32_t i = 0; i < form->count; i++) {
		const float sign = form_sign(form->wants[i].sign, joint, 1.0f);
		if (fabsf(sign - form->rest[i]) > fabsf(form->there[1][i] - form->rest[i]))
			form->there[1][i] = sign;
	}
}

void form_see(const Form *form, const Body *body, FormSeen *now)
{
	for (uint32_t i = 0; i < form->count; i++) {
		now->sign[i] = form_sign(form->wants[i].sign, body->joint, body->size);
		now->seen[i] = seen_of(form->wants[i].sign, body->seen) >= SEEN_LEAST;
	}
}

void form_rest(const Form *form, bool anew, float passed, FormSeen *now)
{
	for (uint32_t i = 0; i < form->count; i++) {
		if (!form_is_height(form->wants[i].sign)) {
			now->rest[i] = form->rest[i];
			continue;
		}
		// Whichever of the two ends is farther from rest says which way it goes.
		const float near = form->there[0][i] - form->rest[i];
		const float far = form->there[1][i] - form->rest[i];
		const bool falls = (fabsf(near) > fabsf(far) ? near : far) < 0.0f;
		const float nearer = now->rest[i] + (now->sign[i] - now->rest[i]) * passed / REST_FORGET;
		const float rest = anew ? now->sign[i] : falls ? fmaxf(nearer, now->sign[i]) : fminf(nearer, now->sign[i]);
		const float under = form->mat ? REST_LYING : anew && falls ? REST_AT_FIRST : REST_UNDER;
		const float over = form->mat ? REST_LYING : anew && !falls ? REST_AT_FIRST : REST_OVER;
		now->rest[i] = fminf(fmaxf(rest, form->rest[i] - under), form->rest[i] + over);
	}
}

float form_gone(const Form *form, const FormSeen *now, uint32_t entry, bool far)
{
	const float way = form->there[far][entry] - form->rest[entry];
	return fabsf(way) > 1e-3f ? (now->sign[entry] - now->rest[entry]) / way : 1.0f;
}

// How far the player is on the way as a whole, 0 to 1, by the first entry that has to go somewhere.
static float point_of(const Form *form, const FormSeen *now, bool far)
{
	for (uint32_t i = 0; i < form->count; i++) {
		if (form->wants[i].kind == WANT_GOES && now->seen[i])
			return fminf(fmaxf(form_gone(form, now, i, far), 0.0f), 1.0f);
	}
	return 1.0f;
}

// By what share of what is asked an entry is missed, 0 or less if it isn't.
static float missed_by(const Form *form, const FormSeen *now, uint32_t entry, float point, bool far)
{
	const Want *const want = &form->wants[entry];
	if (want->kind == WANT_GOES)
		return 1.0f - form_gone(form, now, entry, far) / want->much;
	if (want->kind == WANT_RESTS)
		return (form->rest[entry] - now->rest[entry]) / want->much - 1.0f;
	const float coach = form->rest[entry] + (form->there[far][entry] - form->rest[entry]) * point;
	const float over = now->sign[entry] - coach;
	const float by = want->kind == WANT_NOT_ABOVE ? over : want->kind == WANT_NOT_BELOW ? -over : fabsf(over);
	return by / want->much - 1.0f;
}

bool form_has(const Form *form, const FormSeen *now, uint32_t entry, bool far)
{
	return missed_by(form, now, entry, point_of(form, now, far), far) <= 0.0f;
}

// Of what mustn't be, or of what must have gone somewhere, the entry that is missed by the most.
static uint32_t worst_of(const Form *form, const FormSeen *now, bool goes, bool far)
{
	const float point = point_of(form, now, far);
	uint32_t worst = WANTS_MAX;
	float most = 0.0f;
	for (uint32_t i = 0; i < form->count; i++) {
		if (!now->seen[i] || (form->wants[i].kind == WANT_GOES) != goes)
			continue;
		const float by = missed_by(form, now, i, point, far);
		if (by > most) {
			most = by;
			worst = i;
		}
	}
	return worst;
}

uint32_t form_wrong(const Form *form, const FormSeen *now, bool far)
{
	return worst_of(form, now, false, far);
}

uint32_t form_lacks(const Form *form, const FormSeen *now, bool far)
{
	// Whoever bows isn't told to go lower.
	const uint32_t wrong = form_wrong(form, now, far);
	return wrong < WANTS_MAX ? wrong : worst_of(form, now, true, far);
}
