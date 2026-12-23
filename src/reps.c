#include "reps.h"

#include <math.h>
#include <string.h>

#include "figure.h"

// The player is at an end within so much of the way, and at the other from as much before it.
static const float NEAR_END = 0.35f;
static const float FAR_END = 0.65f;
// The two poses must be at least this far apart, metres, all the parts of a posture together.
static const float WIDE_LEAST = 0.10f;
// Whoever is less like any of the coach's poses than this, metres for each part of the posture that is seen, does
// something else.
static const float UNLIKE_MOST = 0.24f;
// The share of the way that must be seen to tell where on it the player is.
static const float SEEN_LEAST = 0.25f;

static float apart(const Posture *one, const Posture *other)
{
	float sum = 0.0f;
	for (uint32_t i = 0; i < POSTURE_PARTS; i++) {
		const Vec off = vec_sub(one->part[i], other->part[i]);
		sum += vec_dot(off, off);
	}
	return sqrtf(sum);
}

static float weight_of(const float seen[JOINTS], uint32_t part)
{
	const uint32_t joint = posture_joint(part);
	return joint < JOINTS && seen ? seen[joint] : 1.0f;
}

// How far a posture is on the way from the one pose to the other, by what of it is seen, or by all of it; and what share
// of the way that is.
static float along(const Reps *reps, const Posture *posture, const float seen[JOINTS], float *share)
{
	const Vec *const near = reps->round[reps->near].part;
	const Vec *const far = reps->round[reps->far].part;
	float gone = 0.0f;
	float there = 0.0f;
	float all = 0.0f;
	for (uint32_t i = 0; i < POSTURE_PARTS; i++) {
		const float weight = weight_of(seen, i);
		const Vec way = vec_sub(far[i], near[i]);
		const float long_ = vec_dot(way, way);
		gone += weight * vec_dot(vec_sub(posture->part[i], near[i]), way);
		there += weight * long_;
		all += long_;
	}
	*share = there / (all + 1e-9f);
	return gone / (there + 1e-9f);
}

// How unlike a posture is to the one of the coach's poses it is most like, metres for each part, by what of it is seen.
static float unlike(const Reps *reps, const Posture *posture, const float seen[JOINTS])
{
	float least = 1e9f;
	for (uint32_t k = 0; k < REPS_ROUND; k++) {
		float sum = 0.0f;
		float weights = 0.0f;
		for (uint32_t i = 0; i < POSTURE_PARTS; i++) {
			const float weight = weight_of(seen, i);
			const Vec off = vec_sub(posture->part[i], reps->round[k].part[i]);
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

void reps_start(Reps *reps, MoveId id, int side)
{
	memset(reps, 0, sizeof *reps);
	reps->move = id;
	reps->side = side;
	const Move *const move = move_get(id);
	for (uint32_t i = 0; i < REPS_ROUND; i++) {
		Pose pose;
		Skeleton figure;
		Vec joint[JOINTS];
		move_pose(id, (float)i / REPS_ROUND, side, &pose);
		figure_solve(&pose, &figure);
		follow_joints(&figure, joint);
		posture_of(joint, 1.0f, &reps->round[i]);
	}
	float wide = 0.0f;
	for (uint32_t i = 0; i < REPS_ROUND; i++) {
		for (uint32_t k = i + 1; k < REPS_ROUND; k++) {
			const float here = apart(&reps->round[i], &reps->round[k]);
			if (here > wide) {
				wide = here;
				reps->near = i;
				reps->far = k;
			}
		}
	}
	// The near one is that which the round begins closer to.
	if (apart(&reps->round[0], &reps->round[reps->far]) < apart(&reps->round[0], &reps->round[reps->near])) {
		const uint32_t near = reps->near;
		reps->near = reps->far;
		reps->far = near;
	}
	// How often the coach goes from the one to the other in a round, once they have been at either.
	uint32_t ways = 0;
	int end = 0;
	for (uint32_t i = 0; i < REPS_ROUND * 2; i++) {
		float share;
		const int now = end_of(along(reps, &reps->round[i % REPS_ROUND], NULL, &share));
		if (now && now != end) {
			ways += i >= REPS_ROUND;
			end = now;
		}
	}
	reps->counts = move->reps > 0 && ways > 0 && wide >= WIDE_LEAST;
	reps->each = reps->counts ? (float)move->reps / (float)ways : 0.0f;
}

bool reps_take(Reps *reps, const Body *body)
{
	if (!body->found) {
		reps->seen = false;
		return false;
	}
	Posture posture;
	posture_of(body->joint, body->size, &posture);
	float share;
	const float at = along(reps, &posture, body->seen, &share);
	reps->unlike = unlike(reps, &posture, body->seen);
	reps->seen = share >= SEEN_LEAST;
	if (!reps->seen || !reps->counts)
		return false;
	reps->at = at;
	if (reps->unlike > UNLIKE_MOST)
		return false;
	if (!reps->begun) {
		reps->begun = true;
		reps->between = end_of(at) == 0;
		reps->least = at;
		reps->most = at;
	}
	reps->least = fminf(reps->least, at);
	reps->most = fmaxf(reps->most, at);
	const int end = end_of(at);
	if (!end || end == reps->end)
		return false;
	// Whoever stands at one end as it begins hasn't gone anywhere yet; whoever stood between them has.
	const bool begins = reps->end == 0 && !reps->between;
	reps->end = end;
	if (begins)
		return false;
	// The first time out, how far they go is yet to be seen.
	if (reps->ways > 0)
		reps->reach = reps->most - reps->least;
	// How far they go at this end is measured anew.
	if (end > 0)
		reps->most = at;
	else
		reps->least = at;
	reps->ways++;
	const uint32_t count = (uint32_t)((float)reps->ways * reps->each + 0.001f);
	const bool one_more = count > reps->count;
	reps->count = count;
	return one_more;
}
