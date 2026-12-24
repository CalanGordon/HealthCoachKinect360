#include "reps.h"

#include <math.h>
#include <string.h>

#include "figure.h"

// Whoever swaps sides is at one within so much of the way, and at the other from as much before it. To be at the same one again
// they must have been in the middle, or this near to it, for so many seconds, and have gone so far out from there.
static const float NEAR_END = 0.32f;
static const float FAR_END = 0.68f;
static const float MIDDLE = 0.06f;
static const float MIDDLE_FOR = 0.20f;
static const float AGAIN = 0.22f;
// Nobody goes more than so many times as fast as the coach at their fastest, nor turns round at once: only what the tracker gets
// wrong for a moment does. They are where they have come to for this share of the time that the coach takes from end to end.
static const float FASTER_MOST = 2.5f;
static const float HOLDS_SHARE = 0.08f;
// Whoever goes out and back has gone somewhere once it is so much of the coach's way, and is back again once they have come
// back by that and by this share of how far they went.
static const float SWING_LEAST = 0.40f;
static const float BACK_SHARE = 0.60f;
// The two poses must be at least this far apart, metres, all the parts of a posture together.
static const float WIDE_LEAST = 0.10f;
// Where the trunk and the legs go so far by themselves, the arms don't count: everyone holds them in their own way. Where they
// go less, but this far, they must do their part of it, for whoever only stretches their arms.
static const float REST_LEAST = 0.45f;
static const float REST_SOME = 0.15f;
static const float REST_SWING = 0.35f;
// Where all but the arms go no farther than this, metres, and the heels rise by so much, the heels must rise as well as the
// rest; neither tells more than so much beyond the coach's way, or whoever bends down has done one when they are up again.
static const float HEELS_WIDE = 0.25f;
static const float HEELS_LEAST = 0.05f;
static const float HEELS_BEYOND = 0.30f;
// Where all but the arms go little, and the feet so much farther apart or closer together, metres, the feet alone tell: whoever
// steps to the side and back has done it, whether they clap or not.
static const float FEET_LEAST = 0.20f;
// Joints that fit as badly as this say nothing: that isn't somebody, or not where they are.
static const float FITS_MOST = 0.35f;
// Whoever is less like any of the coach's poses than this, metres for each part of the posture that is seen, does
// something else.
static const float UNLIKE_MOST = 0.24f;
// The share of the way that must be seen to tell where on it the player is.
static const float SEEN_LEAST = 0.25f;
// Where the coach's hips are so much lower or higher at an end, metres, the player's must go there too, by so much of that:
// whoever bends down for a glass does no squat, and a step back is no lunge yet.
static const float LOWER = 0.10f;
static const float LOWER_SHARE = 0.40f;
static const float LOWER_SWING = 0.25f;
// Whoever's hips are this far, metres, from where they were on average over about the last so many seconds is walking about, and
// for a second more: more than the coach's go to either side.
static const float GOES_LEAST = 0.33f;
static const float GOES_OVER = 0.65f;
static const float GOES_ON = 1.0f;

static bool of_arms(uint32_t part)
{
	return part >= POSTURE_ARMS && part < POSTURE_LEGS;
}

// How far two postures are apart, metres, by the arms alone or by all but them.
static float apart(const Posture *one, const Posture *other, bool arms)
{
	float sum = 0.0f;
	for (uint32_t i = 0; i < POSTURE_PARTS; i++) {
		const Vec off = vec_sub(one->part[i], other->part[i]);
		sum += of_arms(i) == arms ? vec_dot(off, off) : 0.0f;
	}
	return sqrtf(sum);
}

static float weight_of(float arms, const float seen[JOINTS], uint32_t part)
{
	const uint32_t joint = posture_joint(part);
	const float weight = joint < JOINTS && seen ? seen[joint] : 1.0f;
	return of_arms(part) ? weight * arms : weight;
}

// How far a posture is on the way from the one pose to the other, by what of it is seen, or by all of it, the arms counting
// for so much; and what share of the way that is.
static float along(const Reps *reps, uint32_t which, const Posture *posture, const float seen[JOINTS], float arms, float *share)
{
	const Vec *const near = reps->round[which][reps->near].part;
	const Vec *const far = reps->round[which][reps->far].part;
	float gone = 0.0f;
	float there = 0.0f;
	float all = 0.0f;
	for (uint32_t i = 0; i < POSTURE_PARTS; i++) {
		const float weight = weight_of(arms, seen, i);
		const Vec way = vec_sub(far[i], near[i]);
		const float long_ = vec_dot(way, way);
		gone += weight * vec_dot(vec_sub(posture->part[i], near[i]), way);
		there += weight * long_;
		all += weight_of(arms, NULL, i) * long_;
	}
	*share = there / (all + 1e-9f);
	return gone / (there + 1e-9f);
}

// The same by how high the heels are.
static float up_on_toes(const Reps *reps, float heel)
{
	return (heel - reps->heel[reps->near]) / (reps->heel[reps->far] - reps->heel[reps->near]);
}

// How far the right ankle is to the right of the left one, as the hips see them, metres.
static float feet_apart(const Posture *posture)
{
	return posture->part[POSTURE_LEGS + 3].x - posture->part[POSTURE_LEGS + 2].x;
}

// The same by how far the feet are apart.
static float by_feet(const Reps *reps, const Posture *posture)
{
	const float near = feet_apart(&reps->round[0][reps->near]);
	return (feet_apart(posture) - near) / (feet_apart(&reps->round[0][reps->far]) - near);
}

// How unlike a posture is to the one of the coach's poses it is most like, metres for each part, by what of it is seen.
static float unlike(const Reps *reps, uint32_t which, const Posture *posture, const float seen[JOINTS])
{
	float least = 1e9f;
	for (uint32_t k = 0; k < REPS_ROUND; k++) {
		float sum = 0.0f;
		float weights = 0.0f;
		for (uint32_t i = 0; i < POSTURE_PARTS; i++) {
			const float weight = weight_of(reps->arms, seen, i);
			const Vec off = vec_sub(posture->part[i], reps->round[which][k].part[i]);
			sum += weight * vec_dot(off, off);
			weights += weight;
		}
		least = fminf(least, sum / weights);
	}
	return sqrtf(least);
}

static int end_of(float at)
{
	return at < NEAR_END ? -1 : at > FAR_END ? 1 : 0;
}

static float lower_ankle(const Vec joint[JOINTS])
{
	return fminf(joint[JOINT_ANKLE + LEFT].y, joint[JOINT_ANKLE + RIGHT].y);
}

static void take_round(Reps *reps, uint32_t which, int side)
{
	Vec least = vec(1e9f, 0.0f, 1e9f);
	Vec most = vec(-1e9f, 0.0f, -1e9f);
	for (uint32_t i = 0; i < REPS_ROUND; i++) {
		Pose pose;
		Skeleton figure;
		Vec joint[JOINTS];
		move_pose(reps->move, (float)i / REPS_ROUND, side, &pose);
		figure_solve(&pose, &figure);
		follow_joints(&figure, joint);
		posture_of(joint, 1.0f, &reps->round[which][i]);
		reps->heel[i] = lower_ankle(joint);
		const Vec hips = joint[JOINT_HIPS];
		least = vec(fminf(least.x, hips.x), 0.0f, fminf(least.z, hips.z));
		most = vec(fmaxf(most.x, hips.x), 0.0f, fmaxf(most.z, hips.z));
	}
	reps->roams = fmaxf(most.x - least.x, most.z - least.z) / 2.0f;
}

// The two poses of the round that are farthest apart, the arms left out or not; how far that is.
static float find_ends(Reps *reps, bool arms)
{
	const Posture *const round = reps->round[0];
	float wide = 0.0f;
	for (uint32_t i = 0; i < REPS_ROUND; i++) {
		for (uint32_t k = i + 1; k < REPS_ROUND; k++) {
			const float rest = apart(&round[i], &round[k], false);
			const float here = arms ? hypotf(rest, apart(&round[i], &round[k], true)) : rest;
			if (here > wide) {
				wide = here;
				reps->near = i;
				reps->far = k;
			}
		}
	}
	// The near one is that which the round begins closer to.
	if (apart(&round[0], &round[reps->far], false) + (arms ? apart(&round[0], &round[reps->far], true) : 0.0f) <
		apart(&round[0], &round[reps->near], false) + (arms ? apart(&round[0], &round[reps->near], true) : 0.0f)) {
		const uint32_t near = reps->near;
		reps->near = reps->far;
		reps->far = near;
	}
	return wide;
}

void reps_start(Reps *reps, MoveId id, int side)
{
	memset(reps, 0, sizeof *reps);
	reps->move = id;
	reps->side = side;
	const Move *const move = move_get(id);
	reps->sides = move->sided && move->reps ? 2 : 1;
	if (reps->sides > 1)
		take_round(reps, 1, side == LEFT ? RIGHT : LEFT);
	take_round(reps, 0, side);
	float wide = find_ends(reps, false);
	reps->heels = wide < HEELS_WIDE && reps->heel[reps->far] - reps->heel[reps->near] > HEELS_LEAST;
	reps->feet = wide < REST_LEAST && !reps->heels &&
		fabsf(feet_apart(&reps->round[0][reps->far]) - feet_apart(&reps->round[0][reps->near])) > FEET_LEAST;
	reps->arms = wide < REST_LEAST && !reps->heels && !reps->feet ? 1.0f : 0.0f;
	if (reps->arms > 0.0f)
		wide = find_ends(reps, true);
	reps->arms_way = apart(&reps->round[0][reps->near], &reps->round[0][reps->far], true);
	reps->rest_way = apart(&reps->round[0][reps->near], &reps->round[0][reps->far], false);
	// How often the coach goes from the one to the other in a round, once they have been at either; and how fast.
	uint32_t ways = 0;
	int end = 0;
	float last = 0.0f;
	float most = 0.0f;
	for (uint32_t i = 0; i < REPS_ROUND * 2; i++) {
		const uint32_t k = i % REPS_ROUND;
		float share;
		const Posture *const posture = &reps->round[0][k];
		const float at = reps->heels ? up_on_toes(reps, reps->heel[k]) : reps->feet ? by_feet(reps, posture)
			: along(reps, 0, posture, NULL, reps->arms, &share);
		const int now = end_of(at);
		if (now && now != end) {
			ways += i >= REPS_ROUND;
			end = now;
		}
		most = i ? fmaxf(most, fabsf(at - last)) : 0.0f;
		last = at;
	}
	reps->fastest = FASTER_MOST * most * REPS_ROUND / fmaxf(move->seconds, 0.1f);
	reps->holds = HOLDS_SHARE * move->seconds / (float)(ways ? ways : 1);
	reps->counts = move->reps > 0 && ways > 0 && wide >= WIDE_LEAST;
	reps->each = reps->counts ? (float)move->reps / (float)ways : 0.0f;
	reps->swaps = reps->each >= 1.0f;
}

// How high the hips are in a posture, metres.
static float hips_of(const Posture *posture)
{
	return posture->part[POSTURE_HIGH].x;
}

// Whether the player's hips are as low, or as high, as the coach's are at one of two sides, about.
static bool low_enough(const Reps *reps, uint32_t which, const Posture *posture, int end)
{
	const float rest = hips_of(&reps->round[which][0]);
	const float down = hips_of(&reps->round[which][end > 0 ? reps->far : reps->near]) - rest;
	return fabsf(down) < LOWER || (hips_of(posture) - rest) / down > LOWER_SHARE;
}

// The end the player has just come to, or 0.
static int come_to(Reps *reps, uint32_t which, const Posture *posture)
{
	const float at = reps->at;
	// But for whoever punches to the left and to the right: the chest needn't turn with it.
	if (reps->arms > 0.0f && !reps->swaps && reps->rest_way > REST_SOME && reps->rest_most - reps->rest_least < REST_SWING)
		return 0;
	if (reps->swaps) {
		const int end = end_of(at);
		const bool again = reps->back_for >= MIDDLE_FOR && fabsf(reps->back - at) > AGAIN;
		return end && (end != reps->end || again) && low_enough(reps, which, posture, end) ? end : 0;
	}
	const float lower = fabsf(hips_of(&reps->round[which][reps->far]) - hips_of(&reps->round[which][reps->near]));
	const bool hips = lower < LOWER || reps->hips_most - reps->hips_least > LOWER_SWING * lower;
	if (reps->end <= 0 && at - reps->least >= SWING_LEAST && hips)
		return 1;
	// Whoever stretched out for a moment, far beyond where the coach is at rest, needn't go back there each time.
	if (reps->end >= 0 && reps->most - at >= fmaxf(SWING_LEAST, BACK_SHARE * (reps->most - fmaxf(reps->least, 0.0f))))
		return -1;
	return 0;
}

// Whether the player walks about the room, or has only just come back to it.
static bool goes_about(Reps *reps, Vec hips, float passed)
{
	if (!reps->placed)
		reps->where = hips;
	reps->where = vec_mix(reps->where, hips, passed / GOES_OVER);
	if (reps->lost || hypotf(hips.x - reps->where.x, hips.z - reps->where.z) > GOES_LEAST + reps->roams)
		reps->goes = GOES_ON;
	else
		reps->goes = fmaxf(reps->goes - passed, 0.0f);
	reps->lost = false;
	return reps->goes > 0.0f;
}

// Whichever side the player does it on, if it is for one; and how far along they are.
static uint32_t find_side(Reps *reps, const Body *body, const Posture *posture, float *share)
{
	uint32_t which = 0;
	*share = 0.0f;
	for (uint32_t i = 0; i < reps->sides; i++) {
		float here;
		const float at = along(reps, i, posture, body->seen, reps->arms, &here);
		if (i > 0 && (here < SEEN_LEAST || (*share >= SEEN_LEAST && at <= reps->at)))
			continue;
		which = i;
		*share = here;
		reps->at = at;
	}
	if (reps->heels) {
		const float up = up_on_toes(reps, lower_ankle(body->joint) / body->size);
		reps->at = 0.5f * (fminf(fmaxf(up, -HEELS_BEYOND), 1.0f + HEELS_BEYOND) +
			fminf(fmaxf(reps->at, -HEELS_BEYOND), 1.0f + HEELS_BEYOND));
	} else if (reps->feet) {
		reps->at = by_feet(reps, posture);
	}
	if (reps->heels || reps->feet)
		*share = fminf(body->seen[JOINT_ANKLE + LEFT], body->seen[JOINT_ANKLE + RIGHT]);
	return which;
}

bool reps_take(Reps *reps, const Body *body, float passed)
{
	passed = fminf(fmaxf(passed, 0.010f), 0.200f);
	if (!body->found) {
		reps->seen = false;
		reps->placed = false;
		reps->lost = true;
		return false;
	}
	Posture posture;
	posture_of(body->joint, body->size, &posture);
	float share;
	const float last = reps->at;
	const uint32_t which = find_side(reps, body, &posture, &share);
	const float step = reps->fastest * passed;
	if (reps->placed)
		reps->at = fminf(fmaxf(reps->at, last - step), last + step);
	reps->unlike = unlike(reps, which, &posture, body->seen);
	reps->seen = share >= SEEN_LEAST;
	const bool goes = goes_about(reps, body->joint[JOINT_HIPS], passed);
	reps->placed = true;
	if (goes && reps->begun) {
		// Whoever went off half-way through one begins it again.
		reps->begun = false;
		reps->ways -= !reps->swaps && reps->end > 0 && reps->ways > 0;
	}
	if (!reps->seen || !reps->counts || reps->unlike > UNLIKE_MOST || goes || body->off > FITS_MOST)
		return false;
	const float at = reps->at;
	const float rest = along(reps, which, &posture, body->seen, 0.0f, &share);
	if (!reps->begun) {
		reps->begun = true;
		reps->least = at;
		reps->most = at;
		reps->rest_least = rest;
		reps->rest_most = rest;
		reps->hips_least = hips_of(&posture);
		reps->hips_most = hips_of(&posture);
		reps->back = at;
		reps->back_for = 0.0f;
		reps->coming = 0;
		// Whoever stands at one side as it begins hasn't gone anywhere yet; whoever stands between them has, once they are at one.
		reps->end = reps->swaps ? end_of(at) : 0;
	}
	reps->least = fminf(reps->least, at);
	reps->most = fmaxf(reps->most, at);
	reps->back = reps->end < 0 ? fmaxf(reps->back, at) : fminf(reps->back, at);
	reps->back_for += (reps->end < 0 ? at > 0.5f - MIDDLE : at < 0.5f + MIDDLE) ? passed : 0.0f;
	reps->rest_least = fminf(reps->rest_least, rest);
	reps->rest_most = fmaxf(reps->rest_most, rest);
	reps->hips_least = fminf(reps->hips_least, hips_of(&posture));
	reps->hips_most = fmaxf(reps->hips_most, hips_of(&posture));
	const int end = come_to(reps, which, &posture);
	reps->coming_for = end && end == reps->coming ? reps->coming_for + passed : 0.0f;
	reps->coming = end;
	if (!end || reps->coming_for + 0.5f * passed < reps->holds)
		return false;
	reps->coming = 0;
	const int before = reps->end;
	reps->end = end;
	reps->back = at;
	reps->back_for = 0.0f;
	// The first time out, how far they go is yet to be seen.
	if (before)
		reps->reach = reps->most - reps->least;
	// How far they go at this end is measured anew.
	if (end > 0)
		reps->most = at;
	else
		reps->least = at;
	reps->rest_least = rest;
	reps->rest_most = rest;
	reps->hips_least = hips_of(&posture);
	reps->hips_most = hips_of(&posture);
	// Going out is the first half of one. Whoever comes from the far end as it begins only gets where it begins.
	if (!reps->swaps && end < 0 && !before)
		return false;
	reps->ways++;
	const uint32_t count = (uint32_t)((float)reps->ways * reps->each + 0.001f);
	const bool one_more = count > reps->count;
	reps->count = one_more ? count : reps->count;
	return one_more;
}
