// What the drawn people do: the exercises, as anybody does them, and whatever people do in between.

#include <math.h>
#include <string.h>

#include "crowd.h"

static const float PI = 3.14159265f;
static const float UPPER_ARM = 0.280f;
static const float FOREARM = 0.260f;
static const float THIGH = 0.420f;
static const float SHIN = 0.410f;
// An ankle over the sole that stands flat, and the hip joints under the hips' middle (src/figure.c).
static const float ANKLE_HIGH = 0.085f;
static const float HIP_DROP = 0.040f;

typedef enum { ACT_SQUAT, ACT_STAND, ACT_ON_FEET, ACT_ON_MAT, ACT_MIX, ACT_WALK, ACT_BEND, ACT_KNEEL, ACT_SIT, ACT_SIT_LOW, ACT_BETWEEN,
	ACT_ONE_LEG, ACT_LUNGE, ACTS } Act;

static float sign(int side)
{
	return side == LEFT ? -1.0f : 1.0f;
}

// There and back again: 0 at 0 and at 1, 1 at a half.
static float to_and_fro(float phase)
{
	return 1.0f - fabsf(2.0f * (phase - floorf(phase)) - 1.0f);
}

static Vec jitter(Dice *dice, float most)
{
	const float x = dice_about(dice, -most, most);
	const float y = dice_about(dice, -most, most);
	return vec(x, y, dice_about(dice, -most, most));
}

// Any way at all.
static Vec any_way(Dice *dice)
{
	const float y = dice_between(dice, -1.0f, 1.0f);
	const float round = dice_between(dice, -PI, PI);
	const float out = sqrtf(1.0f - y * y);
	return vec(out * sinf(round), y, out * cosf(round));
}

static Vec from_room(const Basis *basis, Vec way)
{
	return vec(vec_dot(way, basis->right), vec_dot(way, basis->up), vec_dot(way, basis->forward));
}

static Vec to_room(const Basis *basis, Vec way)
{
	return vec_along(vec_along(vec_scale(basis->right, way.x), basis->up, way.y), basis->forward, way.z);
}

// The end of a bone that points from the way it had to the way it gets; the more opposite those are, the more it swings out between them.
static Vec bone_between(Vec at, Vec from, Vec from_end, Vec to, Vec to_end, float share, Vec out)
{
	const Vec bone = vec_sub(from_end, from);
	const Vec before = vec_unit(bone, out);
	const Vec after = vec_unit(vec_sub(to_end, to), out);
	const float midway = fmaxf(share * (1.0f - share), 0.0f);
	const Vec way = vec_along(vec_mix(before, after, share), out, 0.8f * midway * (1.0f - vec_dot(before, after)));
	return vec_along(at, vec_unit(way, out), vec_length(bone));
}

static Basis basis_between(const Basis *from, const Basis *to, float share)
{
	const float midway = fmaxf(share * (1.0f - share), 0.0f);
	const float turns = 0.8f * midway * (1.0f - vec_dot(from->up, to->up));
	Basis made;
	made.up = vec_unit(vec_along(vec_mix(from->up, to->up, share), vec(0.0f, 1.0f, 0.0f), turns), to->up);
	made.forward = vec_square(vec_along(vec_mix(from->forward, to->forward, share), vec(0.0f, 0.0f, 1.0f), turns), made.up, to->forward);
	made.right = vec_cross(made.up, made.forward);
	return made;
}

// `share` of the way from one to the other. src/figure.c's own bends every joint a little on the way, for the coach's sake: whoever is
// between two poses that are alike would have bent knees by it.
static void between(const Skeleton *from, const Skeleton *to, float share, Skeleton *made)
{
	*made = *from;
	made->hips = basis_between(&from->hips, &to->hips, share);
	made->chest = basis_between(&from->chest, &to->chest, share);
	made->head = basis_between(&from->head, &to->head, share);
	made->hips_at = vec_mix(from->hips_at, to->hips_at, share);
	made->waist = vec_add(made->hips_at, to_room(&made->hips, from_room(&from->hips, vec_sub(from->waist, from->hips_at))));
	made->chest_at = vec_add(made->waist, to_room(&made->chest, from_room(&from->chest, vec_sub(from->chest_at, from->waist))));
	made->neck = vec_add(made->chest_at, to_room(&made->chest, from_room(&from->chest, vec_sub(from->neck, from->chest_at))));
	made->skull = vec_add(made->neck, to_room(&made->head, from_room(&from->head, vec_sub(from->skull, from->neck))));
	for (int side = LEFT; side <= RIGHT; side++) {
		const Vec shoulder = from_room(&from->chest, vec_sub(from->shoulder[side], from->chest_at));
		const Vec hip = from_room(&from->hips, vec_sub(from->hip[side], from->hips_at));
		const Vec out = vec_scale(made->chest.right, sign(side));
		const Vec ahead = made->hips.forward;
		made->shoulder[side] = vec_add(made->chest_at, to_room(&made->chest, shoulder));
		made->elbow[side] = bone_between(made->shoulder[side], from->shoulder[side], from->elbow[side], to->shoulder[side], to->elbow[side],
			share, out);
		made->wrist[side] = bone_between(made->elbow[side], from->elbow[side], from->wrist[side], to->elbow[side], to->wrist[side],
			share, out);
		made->hand[side] = bone_between(made->wrist[side], from->wrist[side], from->hand[side], to->wrist[side], to->hand[side], share,
			out);
		made->hip[side] = vec_add(made->hips_at, to_room(&made->hips, hip));
		made->knee[side] = bone_between(made->hip[side], from->hip[side], from->knee[side], to->hip[side], to->knee[side], share, ahead);
		made->ankle[side] = bone_between(made->knee[side], from->knee[side], from->ankle[side], to->knee[side], to->ankle[side], share,
			vec_scale(ahead, -1.0f));
		made->heel[side] = vec_add(made->ankle[side], vec_mix(vec_sub(from->heel[side], from->ankle[side]),
			vec_sub(to->heel[side], to->ankle[side]), share));
		made->toe[side] = vec_add(made->ankle[side], vec_mix(vec_sub(from->toe[side], from->ankle[side]),
			vec_sub(to->toe[side], to->ankle[side]), share));
	}
}

// The ways that an arm's two halves point, as the chest has them; x is outward.
static void arm_ways(Pose *pose, int side, Vec upper, Vec lower)
{
	pose->arm[side] = (Limb){ .a = vec(sign(side) * upper.x, upper.y, upper.z), .b = vec(sign(side) * lower.x, lower.y, lower.z) };
}

// The same as the room has them, whichever way the chest leans, but for how far it has turned.
static void arm_in_room(Pose *pose, const Skeleton *solved, int side, Vec upper, Vec lower)
{
	const Vec ahead = vec_square(solved->chest.right, vec(0.0f, 1.0f, 0.0f), vec(1.0f, 0.0f, 0.0f));
	const Basis upright = { ahead, vec(0.0f, 1.0f, 0.0f), vec_cross(ahead, vec(0.0f, 1.0f, 0.0f)) };
	const Vec a = to_room(&upright, vec(sign(side) * upper.x, upper.y, upper.z));
	const Vec b = to_room(&upright, vec(sign(side) * lower.x, lower.y, lower.z));
	pose->arm[side] = (Limb){ .a = from_room(&solved->chest, a), .b = from_room(&solved->chest, b) };
}

// A hand at a place in the room, the elbow out that way.
static void arm_to(Pose *pose, int side, Vec at, Vec elbow)
{
	pose->arm[side] = (Limb){ .planted = true, .a = at, .b = elbow };
}

typedef enum { ARM_HANGS, ARM_AHEAD, ARM_CROSSED, ARM_CLASPED, ARM_ON_HIP, ARM_ON_THIGH, ARM_BEHIND_HEAD, ARM_UP, ARM_AT_FACE,
	ARM_IN_POCKET, ARM_BEHIND_BACK, ARM_HOLDS, ARM_WAVES, ARM_ASIDE, ARM_BENT_UP, ARM_TO_FOOT, ARM_ANYWHERE, ARMS } ArmWay;

// An arm held somewhere, the trunk and the legs being as they are.
static void put_arm(Dice *dice, Pose *pose, const Skeleton *solved, int side, ArmWay way)
{
	const Basis *const chest = &solved->chest;
	const Basis *const hips = &solved->hips;
	const Vec out = vec_scale(chest->right, sign(side));
	const float some = dice_even(dice);
	switch (way) {
	case ARM_AHEAD: {
		const float raise = PI * dice_between(dice, 0.25f, 0.62f);
		const float bent = dice_between(dice, 0.0f, 0.5f) * some;
		arm_in_room(pose, solved, side, vec(dice_between(dice, -0.25f, 0.35f), -cosf(raise), sinf(raise)),
			vec(dice_between(dice, -0.45f, 0.15f), -cosf(raise + bent), sinf(raise + bent)));
		break;
	}
	case ARM_CROSSED:
		arm_ways(pose, side, vec(0.10f, -0.92f, 0.38f + 0.08f * sign(side)), vec(-0.95f, 0.10f + 0.12f * sign(side), 0.30f));
		break;
	case ARM_CLASPED:
		arm_ways(pose, side, vec(dice_between(dice, 0.1f, 0.6f), -0.85f, dice_between(dice, 0.15f, 0.7f)),
			vec(-0.60f, dice_between(dice, -0.3f, 0.9f), 0.65f));
		break;
	case ARM_ON_HIP: {
		const Vec at = vec_along(vec_along(solved->hips_at, hips->right, sign(side) * 0.165f), hips->up, dice_between(dice, 0.02f, 0.12f));
		arm_to(pose, side, vec_along(at, hips->forward, dice_between(dice, -0.02f, 0.07f)),
			vec_along(out, chest->forward, dice_between(dice, -0.7f, 0.3f)));
		break;
	}
	case ARM_ON_THIGH: {
		const Vec thigh = vec_sub(solved->knee[side], solved->hip[side]);
		const Vec over = vec_square(vec_add(hips->forward, hips->up), vec_unit(thigh, hips->forward), hips->up);
		const Vec at = vec_along(vec_along(solved->hip[side], thigh, dice_between(dice, 0.45f, 1.0f)), over, 0.10f);
		arm_to(pose, side, at, vec_along(out, chest->forward, -0.5f));
		break;
	}
	case ARM_BEHIND_HEAD:
		arm_ways(pose, side, vec(0.88f, dice_between(dice, 0.2f, 0.8f), dice_between(dice, -0.1f, 0.5f)), vec(-0.75f, 0.60f, -0.20f));
		break;
	case ARM_UP:
		arm_in_room(pose, solved, side, vec(dice_between(dice, -0.1f, 0.6f), 1.0f, dice_between(dice, -0.1f, 0.5f)),
			vec(dice_between(dice, -0.6f, 0.4f), 1.0f, dice_between(dice, -0.1f, 0.5f)));
		break;
	case ARM_AT_FACE:
		arm_ways(pose, side, vec(dice_between(dice, 0.05f, 0.7f), -0.75f, dice_between(dice, 0.3f, 0.9f)),
			vec(-0.32f, 0.88f, dice_between(dice, 0.0f, 0.4f)));
		break;
	case ARM_IN_POCKET: {
		const Vec beside = vec_along(solved->hip[side], hips->right, sign(side) * 0.085f);
		const Vec at = vec_along(beside, hips->up, dice_between(dice, -0.08f, 0.06f));
		arm_to(pose, side, vec_along(at, hips->forward, dice_between(dice, -0.03f, 0.08f)), vec_along(out, chest->forward, -0.8f));
		break;
	}
	case ARM_BEHIND_BACK:
		arm_ways(pose, side, vec(0.25f, -0.95f, -0.35f), vec(-0.85f, dice_between(dice, -0.5f, 0.3f), -0.30f));
		break;
	case ARM_HOLDS:
		arm_ways(pose, side, vec(dice_between(dice, 0.05f, 0.35f), -0.95f, dice_between(dice, 0.0f, 0.4f)),
			vec(-0.40f, dice_between(dice, -0.2f, 0.6f), 0.85f));
		break;
	case ARM_WAVES:
		arm_ways(pose, side, vec(0.85f, dice_between(dice, -0.5f, 0.4f), 0.3f), vec(dice_between(dice, -0.4f, 0.5f), 1.0f, 0.25f));
		break;
	case ARM_ASIDE:
		arm_ways(pose, side, vec(1.0f, dice_between(dice, -0.6f, 0.6f), dice_between(dice, -0.3f, 0.4f)),
			vec(1.0f, dice_between(dice, -0.6f, 0.7f), dice_between(dice, -0.3f, 0.6f)));
		break;
	case ARM_BENT_UP:
		// The elbow out or ahead at about the shoulder's height, the hand beside the head.
		arm_ways(pose, side, vec(dice_between(dice, 0.3f, 1.0f), dice_between(dice, -0.5f, 0.4f), dice_between(dice, 0.0f, 0.8f)),
			vec(dice_between(dice, -0.35f, 0.25f), 1.0f, dice_between(dice, -0.1f, 0.5f)));
		break;
	case ARM_TO_FOOT: {
		const int foot = dice_chance(dice, 0.7f) ? side : 1 - side;
		arm_to(pose, side, vec_add(solved->ankle[foot], vec(0.0f, dice_between(dice, 0.02f, 0.12f), 0.08f)), out);
		break;
	}
	case ARM_ANYWHERE: {
		Vec upper = any_way(dice);
		// Neither across the back nor far behind it.
		upper.x = upper.x < -0.4f ? -upper.x : upper.x;
		upper.z = upper.z < -0.3f ? -upper.z : upper.z;
		// An elbow bends one way only: up, ahead or in.
		const Vec fold = vec_square(vec(dice_between(dice, -0.9f, 0.2f), dice_between(dice, 0.0f, 1.0f), dice_between(dice, 0.1f, 1.0f)),
			vec_unit(upper, vec(0.0f, -1.0f, 0.0f)), vec(0.0f, 0.0f, 1.0f));
		const float bent = dice_between(dice, 0.0f, 2.4f);
		arm_ways(pose, side, upper, vec_along(vec_scale(upper, cosf(bent)), fold, sinf(bent)));
		break;
	}
	case ARM_HANGS:
	default:
		arm_in_room(pose, solved, side, vec(dice_between(dice, 0.02f, 0.30f), -1.0f, dice_between(dice, -0.22f, 0.14f)),
			vec(dice_between(dice, -0.12f, 0.20f), -1.0f, dice_between(dice, 0.0f, 0.45f)));
		break;
	}
	pose->arm[side].a = vec_add(pose->arm[side].a, jitter(dice, pose->arm[side].planted ? 0.02f : 0.12f));
	pose->arm[side].b = vec_add(pose->arm[side].b, jitter(dice, 0.15f));
}

// Both arms, alike as a rule, by how likely each way is.
static void put_arms(Dice *dice, Pose *pose, const float share[ARMS])
{
	Skeleton solved;
	figure_solve(pose, &solved);
	const ArmWay one = (ArmWay)dice_by_share(dice, share, ARMS);
	const ArmWay next = (ArmWay)dice_by_share(dice, share, ARMS);
	const bool alike = dice_chance(dice, 0.7f) || one == ARM_CROSSED || one == ARM_CLASPED;
	const int first = dice_chance(dice, 0.5f) ? LEFT : RIGHT;
	put_arm(dice, pose, &solved, first, one);
	put_arm(dice, pose, &solved, 1 - first, alike ? one : next == ARM_CROSSED ? ARM_HANGS : next);
}

// Nobody holds themselves quite straight, and the eyes go anywhere.
static void hold_loosely(Dice *dice, Pose *pose)
{
	pose->pitch += 0.05f * dice_bell(dice);
	pose->roll += 0.03f * dice_bell(dice);
	pose->bend += 0.06f * dice_bell(dice);
	pose->side += 0.04f * dice_bell(dice);
	pose->twist += 0.08f * dice_bell(dice);
	pose->nod += 0.18f * dice_bell(dice) + (dice_chance(dice, 0.15f) ? dice_between(dice, 0.0f, 0.7f) : 0.0f);
	pose->tilt += 0.08f * dice_bell(dice);
	pose->look += 0.25f * dice_bell(dice);
}

// By how much a hip would have to rise for its leg to be straight but for `slack` metres; more than any does, if its foot isn't planted.
static float rise_of(const Pose *pose, int side, float slack)
{
	const Vec off = vec_sub(figure_hip(pose, side), pose->leg[side].a);
	const float reach = THIGH + SHIN - slack;
	const float flat = off.x * off.x + off.z * off.z;
	return pose->leg[side].planted && flat < reach * reach ? sqrtf(reach * reach - flat) - off.y : 9.0f;
}

// Stands them on legs as straight as people's are, both of them if it can be, unless they are bent by more than `most` metres.
static void straighten(Pose *pose, float slack, float most)
{
	for (uint32_t round = 0; round < 2; round++) {
		const float left = rise_of(pose, LEFT, slack);
		const float right = rise_of(pose, RIGHT, slack);
		if (fmaxf(left, right) > 8.0f)
			break;
		// The hips slant a little, and the trunk above them doesn't.
		const float slants = fmaxf(fminf((right - left) / 0.19f, 0.08f), -0.08f);
		pose->roll -= slants;
		pose->side += slants;
	}
	const float rise = fminf(rise_of(pose, LEFT, slack), rise_of(pose, RIGHT, slack));
	if (rise < most)
		pose->hips.y += rise;
}

// How straight somebody's legs are when they stand: as a rule all but quite.
static float slack_of(Dice *dice)
{
	return dice_chance(dice, 0.8f) ? 0.003f * dice_even(dice) * dice_even(dice) : dice_between(dice, 0.003f, 0.045f);
}

// How far apart the feet are, from the middle to an ankle: together, narrow, as usual or wide.
static float stance(Dice *dice)
{
	static const float share[] = { 0.25f, 0.25f, 0.30f, 0.20f };
	static const float from[] = { 0.035f, 0.060f, 0.110f, 0.200f, 0.360f };
	const uint32_t which = dice_by_share(dice, share, 4);
	return dice_between(dice, from[which], from[which + 1]);
}

// What the arms do while the rest of somebody is as `pose` has it: from one way of holding them to another and back.
static void move_arms(Dice *dice, Pose *pose, const float share[ARMS], float phase, Skeleton *figure)
{
	const bool still = dice_chance(dice, 0.4f);
	Dice next = *dice;
	put_arms(dice, pose, share);
	figure_solve(pose, figure);
	if (still)
		return;
	(void)dice_roll(&next);
	Skeleton one = *figure;
	Skeleton other;
	put_arms(&next, pose, share);
	figure_solve(pose, &other);
	between(&one, &other, to_and_fro(phase), figure);
}

static void squat(Dice *dice, Pose *pose, float phase, Skeleton *figure)
{
	static const float arms[ARMS] = { [ARM_HANGS] = 3.0f, [ARM_AHEAD] = 6.0f, [ARM_CROSSED] = 1.5f, [ARM_CLASPED] = 3.0f,
		[ARM_ON_HIP] = 2.0f, [ARM_ON_THIGH] = 2.5f, [ARM_BEHIND_HEAD] = 0.8f, [ARM_UP] = 1.0f, [ARM_AT_FACE] = 0.4f, [ARM_HOLDS] = 1.5f,
		[ARM_ASIDE] = 1.0f, [ARM_BENT_UP] = 0.8f, [ARM_ANYWHERE] = 1.5f };
	// How high the hips are over the ankles: from nearly standing down to where this one ends.
	const float top = dice_chance(dice, 0.6f) ? 0.83f - slack_of(dice) : dice_between(dice, 0.70f, 0.82f);
	const float bottom = dice_chance(dice, 0.55f) ? dice_between(dice, 0.15f, 0.36f) : dice_between(dice, 0.36f, 0.62f);
	// They turn round slowly down there, and stay a moment; some do up there, too.
	const float way = to_and_fro(phase);
	const float high = top + (bottom - top) * (dice_chance(dice, 0.6f) ? sinf(0.5f * PI * way) : way * way * (3.0f - 2.0f * way));
	const float apart = stance(dice);
	const float deep = 1.0f - high / 0.83f;
	const float heels = (dice_chance(dice, 0.2f) ? dice_between(dice, 0.2f, 0.9f) : 0.0f) * fminf(3.0f * deep, 1.0f);
	const float ankle = ANKLE_HIGH + 0.135f * sinf(heels) - 0.055f * (1.0f - cosf(heels));
	const float arms_ahead = dice_between(dice, 0.0f, 0.06f);
	const float tips = 0.03f * dice_bell(dice);
	// The shins lean forward, the more the deeper and with the heels up, and at least so far that a trunk that leans no farther than people
	// lean keeps all of them over their feet.
	float shin = fminf(dice_between(dice, 0.35f, 1.15f) * powf(deep, 0.8f) + 0.4f * heels, 1.0f);
	const float leans_most = dice_between(dice, 0.55f, 1.05f);
	float up;
	float back;
	float over;
	for (;;) {
		up = fmaxf(fminf(high - SHIN * cosf(shin), 0.999f * THIGH), -0.6f * THIGH);
		const float knee = SHIN * sinf(shin);
		back = knee - sqrtf(THIGH * THIGH - up * up);
		// The trunk with the head and the arms is two thirds of them, the thighs a fifth.
		over = 0.05f + tips - 0.20f * (back + 0.43f * (knee - back)) - 0.12f * 0.57f * knee - 0.68f * (back + arms_ahead);
		over /= 0.68f * 0.30f;
		if (over <= sinf(leans_most) || shin >= 0.95f)
			break;
		shin += 0.04f;
	}
	const float lean = fminf(asinf(fmaxf(fminf(over, 0.99f), -0.15f)), 1.15f);
	const float rounds = dice_between(dice, -0.05f, 0.40f) * lean;
	pose->hips = vec(0.02f * dice_bell(dice), ankle + SHIN * cosf(shin) + up + HIP_DROP, back);
	pose->pitch = lean - 0.5f * rounds;
	pose->bend = rounds;
	pose->nod = -0.6f * lean * dice_even(dice);
	const float knees = dice_between(dice, -0.15f, 0.9f);
	const float toes = dice_between(dice, 0.0f, 0.7f);
	const float ahead = dice_chance(dice, 0.25f) ? 0.10f * dice_bell(dice) : 0.0f;
	for (int side = LEFT; side <= RIGHT; side++) {
		pose->leg[side] = (Limb){ .planted = true, .a = vec(sign(side) * apart, ankle, sign(side) * ahead),
			.b = vec(sign(side) * (knees + 0.05f * dice_bell(dice)), 0.0f, 1.0f) };
		pose->foot[side] = (Foot){ .pitch = heels, .out = toes + 0.08f * dice_bell(dice) };
	}
	hold_loosely(dice, pose);
	put_arms(dice, pose, arms);
	figure_solve(pose, figure);
}

static void stand(Dice *dice, Pose *pose, float phase, Skeleton *figure)
{
	static const float arms[ARMS] = { [ARM_HANGS] = 7.0f, [ARM_AHEAD] = 1.5f, [ARM_CROSSED] = 1.5f, [ARM_CLASPED] = 1.2f,
		[ARM_ON_HIP] = 2.5f, [ARM_ON_THIGH] = 0.3f, [ARM_BEHIND_HEAD] = 1.0f, [ARM_UP] = 1.6f, [ARM_AT_FACE] = 1.6f, [ARM_IN_POCKET] = 1.3f,
		[ARM_BEHIND_BACK] = 0.6f, [ARM_HOLDS] = 2.0f, [ARM_WAVES] = 1.0f, [ARM_ASIDE] = 1.5f, [ARM_BENT_UP] = 1.5f, [ARM_ANYWHERE] = 2.2f };
	const float apart = stance(dice);
	const float slack = slack_of(dice);
	const float ahead = dice_chance(dice, 0.3f) ? 0.15f * dice_bell(dice) : 0.0f;
	// Crossed, one foot is in front of the other.
	const bool crossed = dice_chance(dice, 0.06f);
	const float rest = dice_chance(dice, 0.4f) ? dice_between(dice, -0.08f, 0.08f) : 0.0f;
	// The hips are a little before the feet.
	pose->hips = vec(rest, 0.945f, 0.060f + 0.025f * dice_bell(dice));
	pose->roll = -0.8f * rest;
	pose->side = 0.8f * rest;
	for (int side = LEFT; side <= RIGHT; side++) {
		const float s = sign(side);
		pose->leg[side] = (Limb){ .planted = true,
			.a = crossed ? vec(-s * 0.04f, ANKLE_HIGH, s * 0.07f) : vec(s * apart, ANKLE_HIGH, s * ahead),
			.b = vec(s * dice_between(dice, -0.1f, 0.5f), 0.0f, 1.0f) };
		pose->foot[side].out = dice_between(dice, -0.05f, 0.55f);
	}
	hold_loosely(dice, pose);
	straighten(pose, slack, 1.0f);
	move_arms(dice, pose, arms, phase, figure);
}

static void walk(Dice *dice, Pose *pose, float phase, Skeleton *figure)
{
	const float at = 2.0f * PI * phase;
	const float stride = dice_between(dice, 0.10f, 0.36f);
	const bool swings = dice_chance(dice, 0.75f);
	const float bends = dice_between(dice, 0.1f, 0.9f);
	const float slack = 0.012f * dice_even(dice);
	pose->pitch = dice_between(dice, 0.0f, 0.12f);
	pose->twist = -0.35f * stride * sinf(at);
	for (int side = LEFT; side <= RIGHT; side++) {
		const float step = side == LEFT ? at : at + PI;
		const float swing = fmaxf(cosf(step), 0.0f);
		const float along = stride * sinf(step);
		pose->leg[side] = (Limb){ .planted = true, .a = vec(sign(side) * dice_between(dice, 0.03f, 0.10f),
			ANKLE_HIGH + 0.10f * swing + 0.25f * fmaxf(-along, 0.0f), along), .b = vec(0.0f, -0.3f, 1.0f) };
		pose->foot[side].pitch = along < 0.0f ? -2.0f * along : -0.6f * along * (1.0f - swing);
		const float arm = -1.6f * along;
		arm_ways(pose, side, vec(0.12f, -cosf(arm), sinf(arm)), vec(0.0f, -cosf(arm + bends), sinf(arm + bends)));
	}
	hold_loosely(dice, pose);
	// They go over the leg that stands.
	pose->hips.y += rise_of(pose, cosf(at) > 0.0f ? RIGHT : LEFT, slack);
	if (!swings) {
		static const float arms[ARMS] = { [ARM_IN_POCKET] = 1.0f, [ARM_HOLDS] = 2.0f, [ARM_CROSSED] = 0.6f, [ARM_ANYWHERE] = 1.0f };
		put_arms(dice, pose, arms);
	}
	figure_solve(pose, figure);
}

static void bend(Dice *dice, Pose *pose, float phase, Skeleton *figure)
{
	static const float arms[ARMS] = { [ARM_HANGS] = 5.0f, [ARM_ON_THIGH] = 2.0f, [ARM_AHEAD] = 1.0f, [ARM_TO_FOOT] = 2.0f,
		[ARM_ANYWHERE] = 1.0f };
	const float down = 0.25f + (dice_between(dice, 0.5f, 1.0f) - 0.25f) * to_and_fro(phase);
	const float knees = dice_between(dice, 0.0f, 0.30f) * down;
	const float apart = stance(dice);
	pose->hips = vec(0.0f, 0.94f - knees - 0.3f * apart * apart, -0.16f * down);
	pose->pitch = dice_between(dice, 0.9f, 1.6f) * down;
	pose->bend = dice_between(dice, 0.0f, 0.6f) * down;
	const float ahead = dice_chance(dice, 0.5f) ? 0.15f * dice_bell(dice) : 0.0f;
	for (int side = LEFT; side <= RIGHT; side++) {
		pose->leg[side] = (Limb){ .planted = true, .a = vec(sign(side) * apart, ANKLE_HIGH, sign(side) * ahead),
			.b = vec(sign(side) * 0.15f, 0.0f, 1.0f) };
		pose->foot[side].out = dice_between(dice, 0.0f, 0.4f);
	}
	hold_loosely(dice, pose);
	put_arms(dice, pose, arms);
	figure_solve(pose, figure);
}

static void kneel(Dice *dice, Pose *pose, float phase, Skeleton *figure)
{
	static const float arms[ARMS] = { [ARM_HANGS] = 5.0f, [ARM_ON_THIGH] = 4.0f, [ARM_AHEAD] = 1.0f, [ARM_ON_HIP] = 1.0f,
		[ARM_HOLDS] = 1.0f, [ARM_TO_FOOT] = 1.5f, [ARM_ANYWHERE] = 2.0f };
	const bool one = dice_chance(dice, 0.5f);
	const int up = dice_chance(dice, 0.5f) ? LEFT : RIGHT;
	// From sitting on the heels to upright on the knees.
	const float high = one ? dice_between(dice, 0.40f, 0.52f) : dice_between(dice, 0.24f, 0.52f);
	const float knee_y = 0.06f;
	const float rise = high - HIP_DROP - knee_y;
	const float ahead = sqrtf(fmaxf(THIGH * THIGH - rise * rise, 0.0f));
	pose->hips = vec(0.0f, high, 0.0f);
	pose->pitch = dice_between(dice, -0.1f, 0.5f);
	for (int side = LEFT; side <= RIGHT; side++) {
		const float s = sign(side);
		const float apart = dice_between(dice, 0.06f, 0.18f);
		if (one && side == up) {
			pose->leg[side] = (Limb){ .planted = true, .a = vec(s * apart, ANKLE_HIGH, dice_between(dice, 0.30f, 0.52f)),
				.b = vec(s * 0.2f, 1.0f, 0.6f) };
			pose->foot[side].out = 0.1f;
			continue;
		}
		pose->leg[side] = (Limb){ .planted = true, .a = vec(s * apart, 0.07f, ahead - SHIN), .b = vec(s * 0.15f, -0.4f, 1.0f) };
		pose->foot[side] = (Foot){ .hung = true, .pitch = dice_between(dice, 0.1f, 0.95f) };
	}
	hold_loosely(dice, pose);
	move_arms(dice, pose, arms, phase, figure);
}

static void sit(Dice *dice, Pose *pose, float seat, float phase, Skeleton *figure)
{
	static const float arms[ARMS] = { [ARM_HANGS] = 1.5f, [ARM_ON_THIGH] = 6.0f, [ARM_AHEAD] = 0.6f, [ARM_CROSSED] = 1.2f,
		[ARM_CLASPED] = 1.5f, [ARM_HOLDS] = 3.0f, [ARM_AT_FACE] = 1.2f, [ARM_ASIDE] = 0.6f, [ARM_ANYWHERE] = 2.0f };
	pose->hips = vec(0.0f, seat + 0.10f, 0.0f);
	pose->pitch = dice_between(dice, -0.45f, 0.45f);
	pose->bend = dice_between(dice, 0.0f, 0.35f);
	const bool crossed = dice_chance(dice, 0.15f);
	for (int side = LEFT; side <= RIGHT; side++) {
		const float s = sign(side);
		pose->leg[side] = (Limb){ .planted = true,
			.a = vec(s * dice_between(dice, 0.03f, 0.22f), ANKLE_HIGH, dice_between(dice, 0.25f, 0.65f)),
			.b = vec(s * dice_between(dice, -0.2f, 0.7f), 1.0f, 0.6f) };
		pose->foot[side].out = dice_between(dice, 0.0f, 0.5f);
		// One knee over the other.
		if (crossed && side == RIGHT)
			pose->leg[side] = (Limb){ .planted = true, .a = vec(-0.10f, seat - 0.18f, 0.52f), .b = vec(-0.3f, 1.0f, 0.4f) };
	}
	hold_loosely(dice, pose);
	move_arms(dice, pose, arms, phase, figure);
}

static void sit_low(Dice *dice, Pose *pose, float phase, Skeleton *figure)
{
	static const float arms[ARMS] = { [ARM_HANGS] = 2.0f, [ARM_ON_THIGH] = 5.0f, [ARM_AHEAD] = 1.0f, [ARM_CLASPED] = 1.0f,
		[ARM_HOLDS] = 1.0f, [ARM_TO_FOOT] = 1.5f, [ARM_ANYWHERE] = 2.0f };
	pose->hips = vec(0.0f, 0.115f, 0.0f);
	pose->pitch = dice_between(dice, -0.5f, 0.4f);
	pose->bend = dice_between(dice, 0.0f, 0.4f);
	const uint32_t way = dice_one_of(dice, 3);
	const float reach = dice_between(dice, 0.40f, 0.80f);
	for (int side = LEFT; side <= RIGHT; side++) {
		const float s = sign(side);
		if (way == 0) {
			// Cross-legged.
			pose->leg[side] = (Limb){ .planted = true, .a = vec(-s * 0.10f, side == LEFT ? 0.075f : 0.125f, side == LEFT ? 0.33f : 0.27f),
				.b = vec(s, dice_between(dice, 0.0f, 0.4f), 0.15f) };
			pose->foot[side] = (Foot){ .hung = true, .pitch = 0.6f };
			continue;
		}
		// The legs out before them, or the knees up.
		const float far = way == 1 ? reach : dice_between(dice, 0.35f, 0.80f);
		pose->leg[side] = (Limb){ .planted = true, .a = vec(s * dice_between(dice, 0.05f, 0.30f), ANKLE_HIGH, far),
			.b = vec(s * 0.2f, 1.0f, 0.2f) };
		pose->foot[side] = (Foot){ .pitch = far > 0.7f ? -0.9f : 0.0f, .out = 0.2f };
	}
	hold_loosely(dice, pose);
	move_arms(dice, pose, arms, phase, figure);
}

static void one_leg(Dice *dice, Pose *pose, float phase, Skeleton *figure)
{
	static const float arms[ARMS] = { [ARM_HANGS] = 3.0f, [ARM_AHEAD] = 2.0f, [ARM_ON_HIP] = 2.0f, [ARM_ASIDE] = 3.0f, [ARM_UP] = 1.0f,
		[ARM_CLASPED] = 1.0f, [ARM_BENT_UP] = 1.5f, [ARM_ON_THIGH] = 0.7f, [ARM_BEHIND_HEAD] = 0.7f, [ARM_HOLDS] = 1.0f,
		[ARM_ANYWHERE] = 2.0f };
	const int up = dice_chance(dice, 0.5f) ? LEFT : RIGHT;
	const float s = sign(up);
	const float slack = slack_of(dice);
	// Ahead, aside or behind, and how far.
	const uint32_t which = dice_one_of(dice, 10);
	const float round = (which < 5 ? 0.0f : which < 8 ? 0.5f * PI : PI) + 0.35f * dice_bell(dice);
	const float most = dice_between(dice, 0.2f, which < 5 ? 2.1f : which < 8 ? 1.5f : 0.9f);
	const float way = to_and_fro(phase);
	const float raise = most * (0.2f + 0.8f * way * way * (3.0f - 2.0f * way));
	const float bent = dice_chance(dice, 0.3f) ? 0.25f * dice_even(dice) : dice_between(dice, 0.2f, 2.3f) * (0.4f + 0.6f * way);
	const Vec thigh = vec(s * sinf(raise) * sinf(round), -cosf(raise), sinf(raise) * cosf(round));
	// A knee bends the shin back and down.
	const Vec fold = vec_square(vec(0.0f, -sinf(raise) - 0.2f, -cosf(raise)), thigh, vec(0.0f, 0.0f, -1.0f));
	pose->leg[up] = (Limb){ .a = thigh, .b = vec_along(vec_scale(thigh, cosf(bent)), fold, sinf(bent)) };
	pose->foot[up] = (Foot){ .hung = true, .pitch = dice_between(dice, 0.0f, 0.9f) };
	pose->leg[1 - up] = (Limb){ .planted = true, .a = vec(-s * dice_between(dice, 0.0f, 0.09f), ANKLE_HIGH, 0.0f),
		.b = vec(-s * dice_between(dice, -0.1f, 0.4f), 0.0f, 1.0f) };
	pose->foot[1 - up].out = dice_between(dice, -0.05f, 0.5f);
	pose->hips.z = 0.03f + 0.03f * dice_bell(dice);
	// The trunk leans the other way, to weigh the leg up.
	pose->pitch = -dice_between(dice, 0.0f, 0.35f) * raise * cosf(round);
	pose->roll = -s * dice_between(dice, 0.0f, 0.25f) * raise * sinf(round);
	hold_loosely(dice, pose);
	const float rise = rise_of(pose, 1 - up, slack);
	pose->hips.y += rise < 1.0f ? rise : 0.0f;
	put_arms(dice, pose, arms);
	figure_solve(pose, figure);
}

static void lunge(Dice *dice, Pose *pose, float phase, Skeleton *figure)
{
	static const float arms[ARMS] = { [ARM_HANGS] = 4.0f, [ARM_AHEAD] = 2.0f, [ARM_ON_HIP] = 3.0f, [ARM_CLASPED] = 3.0f, [ARM_UP] = 1.0f,
		[ARM_ON_THIGH] = 2.0f, [ARM_ASIDE] = 1.0f, [ARM_BENT_UP] = 1.0f, [ARM_HOLDS] = 1.0f, [ARM_TO_FOOT] = 0.5f, [ARM_ANYWHERE] = 1.5f };
	const int over = dice_chance(dice, 0.5f) ? LEFT : RIGHT;
	const float s = sign(over);
	const float way = to_and_fro(phase);
	const float deep = way * (2.0f - way);
	const float down = dice_between(dice, 0.1f, 1.0f) * deep;
	float heel = 0.0f;
	if (dice_chance(dice, 0.5f)) {
		// Aside: the one leg stays straight as a rule.
		const float wide = dice_between(dice, 0.35f, 0.62f);
		pose->hips = vec(s * 0.8f * wide * down, 0.9f, -0.15f * down);
		for (int side = LEFT; side <= RIGHT; side++) {
			pose->leg[side] = (Limb){ .planted = true, .a = vec(sign(side) * wide, ANKLE_HIGH, 0.0f),
				.b = vec(sign(side) * dice_between(dice, 0.1f, 0.8f), 0.0f, 1.0f) };
			pose->foot[side].out = dice_between(dice, 0.0f, 0.6f);
		}
		pose->pitch = dice_between(dice, 0.1f, 0.9f) * down;
	} else {
		const float far = dice_between(dice, 0.25f, 0.50f);
		const float apart = dice_between(dice, 0.02f, 0.15f);
		heel = dice_between(dice, 0.3f, 1.1f);
		pose->hips = vec(0.0f, 0.9f, dice_between(dice, -0.12f, 0.12f));
		pose->leg[over] = (Limb){ .planted = true, .a = vec(s * apart, ANKLE_HIGH, far), .b = vec(s * 0.15f, 0.2f, 1.0f) };
		pose->leg[1 - over] = (Limb){ .planted = true, .a = vec(-s * apart, ANKLE_HIGH + 0.135f * sinf(heel) - 0.055f * (1.0f - cosf(heel)),
			-far), .b = vec(-s * 0.1f, -0.5f, 1.0f) };
		pose->foot[1 - over].pitch = heel;
		pose->pitch = dice_between(dice, -0.1f, 0.5f) * down;
		pose->twist = 0.4f * dice_bell(dice);
	}
	hold_loosely(dice, pose);
	const float rise = fminf(rise_of(pose, LEFT, slack_of(dice)), rise_of(pose, RIGHT, slack_of(dice)));
	pose->hips.y += rise < 1.0f ? rise : 0.0f;
	// And lower still, over both knees; the one behind may touch the floor.
	const float lowest = heel > 0.0f ? 0.44f : 0.30f;
	pose->hips.y -= fmaxf(pose->hips.y - lowest, 0.0f) * (heel > 0.0f ? down : 0.35f * dice_even(dice) * down);
	put_arms(dice, pose, arms);
	figure_solve(pose, figure);
}

// An exercise as somebody does it who has seen it: a bit otherwise all over.
static void in_their_own_way(Dice *dice, Pose *pose)
{
	hold_loosely(dice, pose);
	pose->yaw += 0.08f * dice_bell(dice);
	pose->hips = vec_add(pose->hips, jitter(dice, 0.04f));
	for (int side = LEFT; side <= RIGHT; side++) {
		pose->arm[side].a = vec_add(pose->arm[side].a, jitter(dice, pose->arm[side].planted ? 0.10f : 0.35f));
		pose->arm[side].b = vec_add(pose->arm[side].b, jitter(dice, 0.35f));
		pose->leg[side].a = vec_add(pose->leg[side].a, jitter(dice, pose->leg[side].planted ? 0.08f : 0.30f));
		pose->leg[side].b = vec_add(pose->leg[side].b, jitter(dice, 0.30f));
	}
}

// All the places of a figure, to move them one by one.
enum { PLACES = 5 + 2 * 9 };
static void places_of(Skeleton *figure, Vec *place[PLACES])
{
	Vec *const middles[] = { &figure->hips_at, &figure->waist, &figure->chest_at, &figure->neck, &figure->skull };
	Vec *const pairs[] = { figure->shoulder, figure->elbow, figure->wrist, figure->hand, figure->hip, figure->knee, figure->ankle,
		figure->heel, figure->toe };
	for (uint32_t i = 0; i < PLACES; i++)
		place[i] = i < 5 ? middles[i] : &pairs[(i - 5) / 2][(i - 5) & 1];
}

// Down or up until what is lowest is as high as it was, if that is more than a hop.
static void set_down(Skeleton *figure, float low)
{
	const float by = low - figure_lowest(figure);
	Vec *place[PLACES];
	places_of(figure, place);
	for (uint32_t i = 0; i < PLACES; i++)
		place[i]->y += by;
}

// An exercise of the coach's at any moment, done `far` of the way.
static void exercise(Dice *dice, const CrowdAct *act, float phase, Skeleton *figure)
{
	Pose pose;
	Skeleton rest;
	Skeleton whole;
	Skeleton shown;
	const float slack = slack_of(dice);
	move_pose(act->move, phase - floorf(phase), act->side, &pose);
	figure_solve(&pose, &shown);
	const float low = figure_lowest(&shown);
	in_their_own_way(dice, &pose);
	// The coach's knees are soft where most people's are straight.
	straighten(&pose, slack, 0.035f);
	figure_solve(&pose, &whole);
	move_pose(act->move, 0.0f, act->side, &pose);
	straighten(&pose, slack, 0.035f);
	figure_solve(&pose, &rest);
	between(&rest, &whole, act->far, figure);
	set_down(figure, low);
}

static MoveId any_move(Dice *dice, bool mat)
{
	MoveId move;
	do
		move = (MoveId)(1 + dice_one_of(dice, MOVES - 1));
	while (move_get(move)->mat != mat);
	return move;
}

static void mix(Dice *dice, const CrowdAct *act, Pose *pose, float phase, Skeleton *figure)
{
	Pose arms;
	const MoveId other = any_move(dice, false);
	const float later = dice_even(dice);
	move_pose(act->move, phase - floorf(phase), act->side, pose);
	move_pose(other, phase + later - floorf(phase + later), dice_chance(dice, 0.5f) ? LEFT : RIGHT, &arms);
	for (int side = LEFT; side <= RIGHT; side++) {
		if (!arms.arm[side].planted)
			pose->arm[side] = arms.arm[side];
	}
	in_their_own_way(dice, pose);
	straighten(pose, slack_of(dice), 0.035f);
	figure_solve(pose, figure);
}

static void act_plainly(const CrowdAct *act, Act kind, float phase, Skeleton *figure)
{
	Dice dice = act->style;
	Pose pose;
	pose_stand(&pose);
	switch (kind) {
	case ACT_SQUAT: squat(&dice, &pose, phase, figure); break;
	case ACT_ON_FEET:
	case ACT_ON_MAT: exercise(&dice, act, phase, figure); return;
	case ACT_MIX: mix(&dice, act, &pose, phase, figure); break;
	case ACT_WALK: walk(&dice, &pose, phase, figure); break;
	case ACT_BEND: bend(&dice, &pose, phase, figure); break;
	case ACT_KNEEL: kneel(&dice, &pose, phase, figure); break;
	case ACT_SIT: sit(&dice, &pose, act->seat, phase, figure); break;
	case ACT_SIT_LOW: sit_low(&dice, &pose, phase, figure); break;
	case ACT_ONE_LEG: one_leg(&dice, &pose, phase, figure); break;
	case ACT_LUNGE: lunge(&dice, &pose, phase, figure); break;
	case ACT_STAND:
	default: stand(&dice, &pose, phase, figure); break;
	}
	set_down(figure, 0.0f);
}

// A hand, a wrist or an elbow that would be inside the trunk or a thigh comes out of it, the shortest way.
static Vec out_of_trunk(const Skeleton *figure, Vec at, float r)
{
	const Vec trunk = vec_sub(figure->chest_at, figure->hips_at);
	const float length = vec_length(trunk);
	const Vec up = vec_scale(trunk, 1.0f / length);
	const float along = fmaxf(fminf(vec_dot(vec_sub(at, figure->hips_at), up), length), -0.05f);
	const Basis *const ways = along > 0.5f * length ? &figure->chest : &figure->hips;
	// Its middle lies behind the joints, the more the higher.
	const Vec off = vec_sub(at, vec_along(vec_along(figure->hips_at, up, along), ways->forward, -0.05f * fmaxf(along, 0.0f)));
	// The trunk is an oval, wider than it is deep.
	const float wide = 0.150f + r;
	const float deep = 0.105f + r;
	const float x = vec_dot(off, ways->right) / wide;
	const float z = vec_dot(off, ways->forward) / deep;
	const float y = vec_dot(off, ways->up) / deep;
	const float far = sqrtf(x * x + y * y + z * z);
	if (far < 1.0f && far > 0.05f)
		at = vec_along(at, off, 1.0f / far - 1.0f);
	for (int side = LEFT; side <= RIGHT; side++) {
		const Vec thigh = vec_sub(figure->knee[side], figure->hip[side]);
		const float t = fmaxf(fminf(vec_dot(vec_sub(at, figure->hip[side]), thigh) / vec_dot(thigh, thigh), 1.0f), 0.0f);
		const Vec from = vec_sub(at, vec_along(figure->hip[side], thigh, t));
		const float lacks = 0.085f - 0.030f * t + r - vec_length(from);
		if (lacks > 0.0f)
			at = vec_along(at, vec_unit(from, figure->hips.forward), lacks);
	}
	return at;
}

static void part_arms(Skeleton *figure)
{
	for (int side = LEFT; side <= RIGHT; side++) {
		const Vec shoulder = figure->shoulder[side];
		const Vec grip = vec_sub(figure->hand[side], figure->wrist[side]);
		for (uint32_t round = 0; round < 4; round++) {
			const Vec elbow = out_of_trunk(figure, figure->elbow[side], 0.030f);
			figure->elbow[side] = vec_along(shoulder, vec_unit(vec_sub(elbow, shoulder), vec(0.0f, -1.0f, 0.0f)), UPPER_ARM);
			const Vec wrist = out_of_trunk(figure, figure->wrist[side], 0.028f);
			figure->wrist[side] = vec_along(figure->elbow[side], vec_unit(vec_sub(wrist, figure->elbow[side]), grip), FOREARM);
		}
		const Vec hand = out_of_trunk(figure, vec_add(figure->wrist[side], grip), 0.025f);
		figure->hand[side] = vec_along(figure->wrist[side], vec_unit(vec_sub(hand, figure->wrist[side]), grip), vec_length(grip));
	}
}

// The coach's shoulders stay where they are; people's go up with an arm that is raised, and ahead with one that reaches out.
static void raise_shoulders(Skeleton *figure)
{
	for (int side = LEFT; side <= RIGHT; side++) {
		const Vec arm = vec_unit(vec_sub(figure->elbow[side], figure->shoulder[side]), vec(0.0f, -1.0f, 0.0f));
		const float up = fmaxf(vec_dot(arm, figure->chest.up) + 0.35f, 0.0f) / 1.35f;
		const float ahead = fmaxf(vec_dot(arm, figure->chest.forward), 0.0f);
		const Vec by = vec_along(vec_along(vec_scale(figure->chest.up, 0.045f * up), figure->chest.forward, 0.025f * ahead),
			figure->chest.right, -0.02f * sign(side) * up);
		Vec *const moved[] = { &figure->shoulder[side], &figure->elbow[side], &figure->wrist[side], &figure->hand[side] };
		for (uint32_t i = 0; i < 4; i++)
			*moved[i] = vec_add(*moved[i], by);
	}
}

// Whoever stands upright has the hips well before the ankles, over the middle of the feet, and leans back a little above them; the coach is
// straight above. The deeper a squat, the less of it.
static void lean_on_toes(const CrowdAct *act, Skeleton *figure)
{
	// How far before them those of some already are.
	static const float has[ACTS] = { [ACT_STAND] = 0.06f, [ACT_ONE_LEG] = 0.03f };
	const Act kind = (Act)act->kind;
	if (kind != ACT_STAND && kind != ACT_SQUAT && kind != ACT_ON_FEET && kind != ACT_MIX && kind != ACT_ONE_LEG)
		return;
	Dice dice = act->style;
	(void)dice_roll(&dice);
	const float low = fminf(figure->ankle[LEFT].y, figure->ankle[RIGHT].y);
	const float high = figure->hips_at.y - low;
	const float upright = fmaxf(fminf((high - 0.55f) / 0.25f, 1.0f), 0.0f);
	const float hips = upright * (0.085f - has[kind] + 0.020f * dice_bell(&dice));
	const float back = upright * (0.045f + 0.030f * dice_bell(&dice));
	const Vec ahead = vec_unit(vec(figure->hips.forward.x, 0.0f, figure->hips.forward.z), vec(0.0f, 0.0f, 1.0f));
	Vec *place[PLACES];
	places_of(figure, place);
	for (uint32_t i = 0; i < PLACES; i++) {
		const float up = (place[i]->y - low) / fmaxf(high, 0.1f);
		*place[i] = vec_along(*place[i], ahead, up < 1.0f ? hips * fmaxf(up, 0.0f) : hips - back * fminf(up - 1.0f, 1.0f));
	}
}

void crowd_act_at(const CrowdAct *act, float phase, Skeleton *figure)
{
	if (act->kind != ACT_BETWEEN) {
		act_plainly(act, (Act)act->kind, phase, figure);
		lean_on_toes(act, figure);
		if (act->kind != ACT_ON_MAT) {
			part_arms(figure);
			raise_shoulders(figure);
		}
		return;
	}
	static const Act from[] = { ACT_STAND, ACT_SQUAT, ACT_KNEEL, ACT_BEND };
	static const Act to[] = { ACT_ON_MAT, ACT_ON_MAT, ACT_KNEEL, ACT_SIT_LOW, ACT_SQUAT, ACT_STAND };
	Dice dice = act->style;
	Skeleton before;
	Skeleton after;
	const Act one = from[dice_one_of(&dice, 4)];
	const Act other = to[dice_one_of(&dice, 6)];
	act_plainly(act, one, 0.4f, &before);
	act_plainly(act, other, 0.3f, &after);
	between(&before, &after, 0.1f + 0.8f * to_and_fro(phase), figure);
	// Never through the floor.
	if (figure_lowest(figure) < -0.03f)
		set_down(figure, -0.03f);
}

void crowd_act_any(Dice *dice, bool can_sit, CrowdAct *act)
{
	// The finder takes those who sit for a part of the sofa more often than not, so there have to be more of them.
	static const float share[ACTS] = { [ACT_SQUAT] = 0.25f, [ACT_STAND] = 0.17f, [ACT_ON_FEET] = 0.15f, [ACT_ON_MAT] = 0.12f,
		[ACT_MIX] = 0.04f, [ACT_WALK] = 0.04f, [ACT_BEND] = 0.04f, [ACT_KNEEL] = 0.03f, [ACT_SIT] = 0.14f, [ACT_SIT_LOW] = 0.02f,
		[ACT_BETWEEN] = 0.04f, [ACT_ONE_LEG] = 0.03f, [ACT_LUNGE] = 0.03f };
	static const uint32_t what[ACTS] = { [ACT_SQUAT] = DOES_SQUAT, [ACT_STAND] = DOES_STAND, [ACT_MIX] = DOES_MIX,
		[ACT_WALK] = DOES_WALK, [ACT_BEND] = DOES_BEND, [ACT_KNEEL] = DOES_KNEEL, [ACT_SIT] = DOES_SIT, [ACT_SIT_LOW] = DOES_SIT_LOW,
		[ACT_BETWEEN] = DOES_BETWEEN, [ACT_ONE_LEG] = DOES_ONE_LEG, [ACT_LUNGE] = DOES_LUNGE };
	do
		act->kind = dice_by_share(dice, share, ACTS);
	while (act->kind == ACT_SIT && !can_sit);
	act->move = any_move(dice, act->kind == ACT_ON_MAT || act->kind == ACT_BETWEEN);
	act->side = dice_chance(dice, 0.5f) ? LEFT : RIGHT;
	act->far = dice_chance(dice, 0.4f) ? 1.0f : dice_between(dice, 0.2f, 1.15f);
	act->style = (Dice){ (uint64_t)dice_roll(dice) << 32 | dice_roll(dice) };
	act->seat = 0.44f;
	act->what = act->kind == ACT_ON_FEET || act->kind == ACT_ON_MAT ? (uint32_t)act->move : what[act->kind];
}

const char *crowd_does(uint32_t what)
{
	static const char *const names[] = { "own-squat", "stand", "walk", "mix", "bend", "kneel", "sit", "sit-low", "between", "one-leg",
		"lunge" };
	if (what > MOVE_NONE && what < MOVES)
		return move_key((MoveId)what);
	return what >= DOES_SQUAT && what < DOES_END ? names[what - DOES_SQUAT] : NULL;
}
