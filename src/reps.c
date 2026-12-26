#include "reps.h"

#include <math.h>
#include <string.h>

#include "figure.h"

// Whoever swaps sides is at one within so much of the way, and at the other from as much before it. To be at the same one again
// they must have been in the middle, or this near to it, for so many seconds, and have gone so far out from there. Or, for whoever
// keeps their feet where they are, their hips have been up for as long: by this share of the coach's way higher than is asked of them, and
// no more than so much as far down as they had been, or whoever only bobs down there would do one each time.
static const float NEAR_END = 0.32f;
static const float FAR_END = 0.68f;
static const float MIDDLE = 0.06f;
static const float MIDDLE_FOR = 0.20f;
static const float AGAIN = 0.22f;
static const float HIPS_UP = 0.10f;
static const float HIPS_BACK = 0.50f;
// Nobody goes more than so many times as fast as the coach at their fastest, nor turns round at once: only what the tracker gets
// wrong for a moment does. They are where they have come to for this share of the time that the coach takes from end to end, or
// for this one where the coach takes as long as this for a round; and whoever goes out and back for so many seconds at the least,
// as they are far enough out for longer than those who swap sides are at one.
static const float FASTER_MOST = 2.5f;
static const float DWELL_SHARE = 0.08f;
static const float DWELL_SLOW = 0.12f;
static const float SLOW = 2.0f;
static const float DWELL_OUT = 0.08f;
// Whoever goes out and back has gone somewhere once it is so much of the coach's way, or less where a list says what is enough, and is
// back again once they have come back by that and by this share of how far they went.
static const float SWING_LEAST = 0.40f;
static const float SWING_LISTED = 0.30f;
static const float BACK_SHARE = 0.60f;
// The two poses must be at least this far apart, metres, all the parts of a posture together.
static const float WIDE_LEAST = 0.10f;
// Where the trunk and the legs go so far by themselves, the arms don't count: everyone holds them in their own way. Where they
// go less, but this far, they must do their part of it, for whoever only stretches their arms.
static const float REST_LEAST = 0.45f;
static const float REST_SOME = 0.15f;
static const float REST_SWING = 0.35f;
// Where all but the arms go no farther than this, metres, and the heels rise by so much, it is told by how far the heels and the hips
// have both risen from where the player has them at rest, as the floor is only known to a few centimetres. That is as low as they have
// been of late, and is forgotten little by little, in about so many seconds.
static const float HEELS_WIDE = 0.25f;
static const float HEELS_LEAST = 0.05f;
static const float LOW_FORGET = 8.0f;
// Where all but the arms go little, and the feet so much farther apart or closer together, metres, the feet alone tell: whoever
// steps to the side and back has done it, whether they clap or not.
static const float FEET_LEAST = 0.20f;
// Joints that fit as badly as this say nothing: that isn't somebody, or not where they are.
static const float FITS_MOST = 0.35f;
// Whoever sits at a wall that was never seen without them is found as part of it, and fits badly: nothing is said of them.
static const float FITS_WALL = 0.11f;
// Whoever is less like any of the coach's poses than this, metres for each part of the posture that is seen, does
// something else.
static const float UNLIKE_MOST = 0.24f;
// The share of the way that must be seen to tell where on it the player is; and where how far the hips have come down tells it all.
static const float SEEN_LEAST = 0.25f;
static const float SEEN_HIPS = 0.08f;
// Whoever comes back after so much of the coach's way has tried, and they are back once they have come so much of that again; it is
// over once they are as near as this to where it began. Going only some of the way with one of the things that are looked for is a
// try as well, but counts for less, as each by itself is less sure than all of them together. Where a try began is forgotten
// little by little, in about so many seconds; and where each thing is at rest, while they rest, in fewer.
static const float TRY_LEAST = 0.22f;
static const float TRY_BACK = 0.50f;
static const float TRY_OVER = 0.12f;
static const float TRY_SIGN = 0.50f;
static const float TRY_FORGET = 4.0f;
static const float REST_FORGET = 1.0f;
// Whoever is as unlike the coach's poses as this at the farthest isn't told to go farther: quite sideways to the sensor one leg hides the
// other, and then a good one looks like that now and then.
static const float TRY_UNLIKE = 0.30f;
// Nobody is told anything for less than so many seconds of it, nor where no more than the posture tells of it, which goes astray as soon
// as a knee is out of sight: they must have done something that mustn't be, or come this share of what is asked for in one thing.
static const float TRY_LASTS = 0.18f;
static const float TRY_SHOWS = 0.40f;
// Whoever has all that is looked for, and never comes to where the coach's posture is counted, is told so from this try on: the
// first one to either side may only have been under way as the counting began.
enum { TRIES_SURE = 3 };
// But nobody is who has more than that by so much, where their hips tell it: then it is the tracker that has lost them. And where a leg
// couldn't be seen, the hips have to come down by so many times what is asked for.
static const float TRY_PLENTY = 0.25f;
static const float HIPS_SURE = 1.15f;
static const float HIPS_UNSEEN = 1e9f;
// Nobody who squats has their hips come down so far: they sit on the floor. And whoever had them no higher than this before they went
// down has only got half-way up from a seat.
static const float HIPS_FLOOR = 1.70f;
static const float HIPS_FROM = 0.40f;
// Whoever has the lower knee less high than this, metres on a person of 1.75 m, less by how much the other one is higher, and their hips so far
// above it, has come down on it: of whoever squats it is about 0.4 high, and of whoever kneels next to nothing. But of whoever is deep down with
// their feet side by side one knee may be found as low: so either both are, or one foot is so far behind the other, or can't be seen.
static const float KNEE_DOWN = 0.22f;
static const float KNEE_UNDER = 0.22f;
static const float KNEE_BEHIND = 0.20f;
// That is told only with the hips down by a share of the coach's way between these, as they are of whoever kneels, and once it has been so for so
// many seconds.
static const float KNEELS_FROM = 0.45f;
static const float KNEELS_TO = 1.15f;
static const float KNEELS_FOR = 0.08f;
// Whoever goes out and back on their feet begins wherever they are: the coach goes on all through the pause before, and so may they. On the
// mat they begin where the coach does, give or take so much of the way; or anywhere else once they have kept still for so many seconds,
// give or take less, or have turned back by so much: whoever is still on their way down to the mat comes past there. Whoever has kept
// still where the coach begins no longer ago than so has begun there, too. And whoever has done something else for as long as this begins
// anew.
static const float BEGINS_NEAR = 0.20f;
static const float STILL_FOR = 0.35f;
static const float STILL_WITHIN = 0.10f;
static const float TURNS_BACK = 0.15f;
static const float RESTED_LATELY = 1.2f;
static const float ELSE_FOR = 1.0f;
// A thing that is looked for in a pose may be gone for so many seconds, and for so many times as long as the coach leaves it; and
// nothing is said of it before it has been for so long.
static const float PAUSE_LEAST = 0.6f;
static const float PAUSE_TIMES = 1.6f;
static const float WRONG_LEAST = 1.5f;
// What must go somewhere, and stays there with the coach for longer than the first, has to be there for as long as the second before it counts,
// seconds: a head that is tipped for a moment is no stretch of the neck. Those seconds are counted then, too.
static const float STAYS_LONG = 2.0f;
static const float STAYS_LEAST = 1.0f;
// A sign goes by its average over about the last so many seconds there: with pauses as long as that, one that swims would do else.
static const float HOLD_SMOOTH = 0.35f;
// Whoever's hips are this far, metres, from where they were on average over about the last so many seconds is walking about, and
// for a second more: more than the coach's go to either side.
static const float GOES_LEAST = 0.33f;
// Whoever rises onto their toes stays where they are: so much is a step.
static const float GOES_ON_TOES = 0.12f;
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

// The joints as they were if the trunk leaned no farther than the coach's ever does. Where the list has a limit for how far it may, that is
// all there is to say of it: whoever leans forward in a lunge isn't any less in one, though all that the trunk carries is elsewhere, and
// the legs are, too, as it sees them.
static void lean_less(const Reps *reps, const Vec joint[JOINTS], Vec made[JOINTS])
{
	memcpy(made, joint, JOINTS * sizeof *made);
	const float by = (form_sign(SIGN_LEAN, joint, 1.0f) - reps->leans) / 57.29578f;
	if (by <= 0.0f)
		return;
	const Vec hips = joint[JOINT_HIPS];
	const Vec trunk = vec_sub(joint[JOINT_CHEST], hips);
	const Vec ahead = vec_unit(vec(trunk.x, 0.0f, trunk.z), vec(0.0f, 0.0f, 1.0f));
	for (uint32_t i = 0; i < JOINT_HIP; i++) {
		if (i == JOINT_HIPS)
			continue;
		const Vec from = vec_sub(joint[i], hips);
		const float out = vec_dot(from, ahead);
		const float less = out * cosf(by) - from.y * sinf(by);
		made[i] = vec_add(joint[i], vec_scale(ahead, less - out));
		made[i].y = hips.y + out * sinf(by) + from.y * cosf(by);
	}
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

// The same by how high the heels and the hips are above where they are at rest.
static float up_on_toes(const Reps *reps, float heel, float hips)
{
	const float coach = reps->round[0][reps->far].part[POSTURE_HIGH].x - reps->round[0][reps->near].part[POSTURE_HIGH].x;
	return fminf((heel - reps->low_heel) / (reps->heel[reps->far] - reps->heel[reps->near]), (hips - reps->low_hips) / fmaxf(coach, 0.01f));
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

// The coach's joints in one of the round's poses.
static void coach_at(MoveId move, uint32_t pose_number, int side, Vec joint[JOINTS])
{
	Pose pose;
	Skeleton figure;
	move_pose(move, (float)pose_number / REPS_ROUND, side, &pose);
	figure_solve(&pose, &figure);
	follow_joints(&figure, joint);
}

static void take_round(Reps *reps, uint32_t which, int side)
{
	Vec least = vec(1e9f, 0.0f, 1e9f);
	Vec most = vec(-1e9f, 0.0f, -1e9f);
	for (uint32_t i = 0; i < REPS_ROUND; i++) {
		Vec joint[JOINTS];
		coach_at(reps->move, i, side, joint);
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

// What is looked for, by the coach at rest and at both ends.
static void start_form(Reps *reps, uint32_t at_rest)
{
	Vec rest[JOINTS];
	Vec near[JOINTS];
	Vec far[JOINTS];
	coach_at(reps->move, at_rest, reps->side, rest);
	coach_at(reps->move, reps->near, reps->side, near);
	coach_at(reps->move, reps->far, reps->side, far);
	form_start(&reps->form, reps->move, rest, near, far);
}

// The same for what is held or only kept up. Its rest is somebody who just stands there, or on the mat what the coach begins with;
// and how long the coach is without each thing at the most says how long the player may be.
static void start_hold(Reps *reps)
{
	const float each = move_get(reps->move)->seconds / REPS_ROUND;
	Vec joint[JOINTS];
	if (move_get(reps->move)->mat) {
		coach_at(reps->move, 0, reps->side, joint);
	} else {
		Pose pose;
		Skeleton figure;
		pose_stand(&pose);
		figure_solve(&pose, &figure);
		follow_joints(&figure, joint);
	}
	form_start(&reps->form, reps->move, joint, joint, joint);
	reps->holds = reps->form.count > 0;
	for (uint32_t i = 0; i < REPS_ROUND; i++) {
		coach_at(reps->move, i, reps->side, joint);
		form_widen(&reps->form, joint);
	}
	Body coach = { .found = true, .size = 1.0f };
	for (uint32_t i = 0; i < JOINTS; i++)
		coach.seen[i] = 1.0f;
	uint32_t without[WANTS_MAX] = { 0 };
	uint32_t with[WANTS_MAX] = { 0 };
	for (uint32_t k = 0; k < reps->form.count; k++)
		reps->stays[k] = reps->form.wants[k].kind == WANT_GOES ? STAYS_LEAST : 0.0f;
	for (uint32_t i = 0; i < REPS_ROUND * 2; i++) {
		FormSeen now = { .rest = { 0.0f } };
		coach_at(reps->move, i % REPS_ROUND, reps->side, coach.joint);
		form_see(&reps->form, &coach, &now);
		form_rest(&reps->form, true, 0.0f, &now);
		for (uint32_t k = 0; k < reps->form.count; k++) {
			const bool has = form_has(&reps->form, &now, k, true);
			if (!has && with[k] && i >= REPS_ROUND && (float)with[k] * each < STAYS_LONG)
				reps->stays[k] = 0.0f;
			with[k] = has ? with[k] + 1 : 0;
			without[k] = has ? 0 : without[k] + 1;
			reps->pause[k] = fmaxf(reps->pause[k], (float)without[k] * each * PAUSE_TIMES + PAUSE_LEAST);
		}
	}
	for (uint32_t k = 0; k < WANTS_MAX; k++) {
		reps->since[k] = 1e6f;
		reps->had[k] = false;
	}
}

// Which entry of the list has the hips go down, of somebody who stands: in a squat and in a lunge. WANTS_MAX if none does.
static uint32_t hips_want(const Reps *reps)
{
	for (uint32_t i = 0; reps->counts && !reps->form.mat && i < reps->form.count; i++) {
		if (reps->form.wants[i].kind == WANT_GOES && reps->form.wants[i].sign == SIGN_HIPS_HIGH)
			return i;
	}
	return WANTS_MAX;
}

// How far the coach's trunk leans at the most, degrees, if the list says how much farther the player's may; else farther than anybody's can.
// But for a squat, which goes by the hips, too.
static float leans_most(const Reps *reps)
{
	for (uint32_t i = 0; reps->counts && !reps->hips && i < reps->form.count; i++) {
		const Want *const want = &reps->form.wants[i];
		if (want->kind == WANT_NOT_ABOVE && want->sign == SIGN_LEAN)
			return fmaxf(reps->form.rest[i], fmaxf(reps->form.there[0][i], reps->form.there[1][i]));
	}
	return 360.0f;
}

// Whether how far the hips have come down tells an exercise by itself, for whoever's legs can't be seen: they stand, and all that must go
// somewhere goes down with them.
static bool told_by_hips(const Reps *reps)
{
	bool hips = false;
	for (uint32_t i = 0; i < reps->form.count; i++) {
		const Want *const want = &reps->form.wants[i];
		if (want->kind == WANT_GOES && want->sign != SIGN_THIGHS && want->sign != SIGN_HIPS_HIGH)
			return false;
		hips = hips || (want->kind == WANT_GOES && want->sign == SIGN_HIPS_HIGH);
	}
	return hips && reps->counts && !reps->swaps && !move_get(reps->move)->mat;
}

// The next one goes from nothing.
static void went_nowhere(Reps *reps)
{
	reps->went_out = -1e9f;
	reps->went_unlike = 0.0f;
	for (uint32_t i = 0; i < WANTS_MAX; i++)
		reps->went[i] = TOLD_UNSEEN;
}

void reps_start(Reps *reps, MoveId id, int side)
{
	memset(reps, 0, sizeof *reps);
	reps->move = id;
	reps->side = side;
	reps->lacks = WANTS_MAX;
	reps->missed = WANTS_MAX;
	reps->rested = 1e6f;
	went_nowhere(reps);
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
	reps->low_heel = reps->heel[reps->near];
	reps->low_hips = reps->round[0][reps->near].part[POSTURE_HIGH].x;
	reps->arms_way = apart(&reps->round[0][reps->near], &reps->round[0][reps->far], true);
	reps->rest_way = apart(&reps->round[0][reps->near], &reps->round[0][reps->far], false);
	// How often the coach goes from the one to the other in a round, once they have been at either; and how fast.
	uint32_t ways = 0;
	int end = 0;
	float last = 0.0f;
	float most = 0.0f;
	uint32_t middle = 0;
	float middle_off = 1e9f;
	for (uint32_t i = 0; i < REPS_ROUND * 2; i++) {
		const uint32_t k = i % REPS_ROUND;
		float share;
		const Posture *const posture = &reps->round[0][k];
		const float at = reps->heels ? up_on_toes(reps, reps->heel[k], posture->part[POSTURE_HIGH].x) : reps->feet ? by_feet(reps, posture)
			: along(reps, 0, posture, NULL, reps->arms, &share);
		const int now = end_of(at);
		if (now && now != end) {
			ways += i >= REPS_ROUND;
			end = now;
		}
		most = i ? fmaxf(most, fabsf(at - last)) : 0.0f;
		last = at;
		if (fabsf(at - 0.5f) < middle_off) {
			middle_off = fabsf(at - 0.5f);
			middle = k;
		}
	}
	reps->fastest = FASTER_MOST * most * REPS_ROUND / fmaxf(move->seconds, 0.1f);
	reps->dwell = (move->seconds > SLOW ? DWELL_SLOW : DWELL_SHARE) * move->seconds / (float)(ways ? ways : 1);
	reps->counts = move->reps > 0 && ways > 0 && wide >= WIDE_LEAST;
	reps->each = reps->counts ? (float)move->reps / (float)ways : 0.0f;
	reps->swaps = reps->each >= 1.0f;
	reps->dwell = reps->swaps ? reps->dwell : fmaxf(reps->dwell, DWELL_OUT);
	if (reps->counts)
		start_form(reps, reps->swaps ? middle : reps->near);
	else if (id != MOVE_NONE && move->reps == 0)
		start_hold(reps);
	reps->hips = told_by_hips(reps);
	reps->leans = leans_most(reps);
}

// Takes down for the log how the one under way goes: how far each thing has come, hundredths of the coach's way, or what a thing with
// a limit was at the farthest.
static void follow_went(Reps *reps, float out, bool far)
{
	const bool farther = out > reps->went_out;
	reps->went_out = fmaxf(reps->went_out, out);
	reps->went_unlike = farther ? reps->unlike : reps->went_unlike;
	for (uint32_t i = 0; i < reps->form.count; i++) {
		if (!reps->seen_form.seen[i])
			continue;
		if (reps->form.wants[i].kind == WANT_GOES)
			reps->went[i] = fmaxf(reps->went[i], 100.0f * fmaxf(form_gone(&reps->form, &reps->seen_form, i, far), 0.0f));
		else if (farther)
			reps->went[i] = fmaxf(reps->seen_form.sign[i], 0.0f);
	}
}

// That one is over.
static void tell(Reps *reps, const float how[WANTS_MAX], float off)
{
	memcpy(reps->told, how, sizeof reps->told);
	reps->told_unlike = off;
	went_nowhere(reps);
}

// For how long they have kept where they are, and since when they last did where the coach begins.
static void keep_still(Reps *reps, float passed)
{
	reps->still_for += passed;
	if (fabsf(reps->at - reps->still) > STILL_WITHIN) {
		reps->still = reps->at;
		reps->still_for = 0.0f;
	}
	const bool rests = reps->still_for >= STILL_FOR && fabsf(reps->at) <= BEGINS_NEAR && reps->seen && reps->unlike <= UNLIKE_MOST;
	reps->rested = rests ? 0.0f : reps->rested + passed;
}

// How far down the hips are now, share of the coach's way, where they tell the exercise by themselves; or more than anybody goes.
static float hips_now(const Reps *reps)
{
	for (uint32_t i = 0; reps->hips && i < reps->form.count; i++) {
		if (reps->form.wants[i].sign == SIGN_HIPS_HIGH && reps->seen_form.seen[i])
			return fmaxf(form_gone(&reps->form, &reps->seen_form, i, true), 0.0f);
	}
	return HIPS_UNSEEN;
}

// Whether they sit on the floor.
static bool on_floor(const Reps *reps)
{
	const float down = hips_now(reps);
	return down > HIPS_FLOOR && down < HIPS_UNSEEN;
}

// Whether they are down on a knee, or on both; the player stands so much lower than the coach does. A knee is as high as the higher of the two that
// tell of it, the figure and the net, says.
static bool on_knee(const Body *body, float shift)
{
	const float left = fmaxf(body->joint[JOINT_KNEE + LEFT].y, body->knee[LEFT]) / body->size + shift;
	const float right = fmaxf(body->joint[JOINT_KNEE + RIGHT].y, body->knee[RIGHT]) / body->size + shift;
	const float lower = fminf(left, right);
	const float higher = fmaxf(left, right);
	if (body->joint[JOINT_HIPS].y / body->size + shift - lower < KNEE_UNDER || 2.0f * lower - higher >= KNEE_DOWN)
		return false;
	if (higher < KNEE_DOWN)
		return true;
	// The one knee is lower than the other. Where the feet are tells whether it lies on the floor, as far as that can be told of feet that aren't seen;
	// and where they aren't, that it is far lower does, too.
	const bool feet = fminf(body->seen[JOINT_ANKLE + LEFT], body->seen[JOINT_ANKLE + RIGHT]) >= SEEN_LEAST;
	return form_sign(SIGN_FEET_LONG, body->joint, body->size) > KNEE_BEHIND || (!feet && 2.0f * lower - higher < 0.0f);
}

// Sees whether the player's weight comes to rest on a knee: whoever ties a shoe or goes down to the mat comes past where a squat is counted, but does
// none. Whoever sits down on a chair and gets up again does one.
static void watch_knees(Reps *reps, const Body *body, float passed)
{
	const float hips = hips_now(reps);
	bool down = hips > KNEELS_FROM && hips < KNEELS_TO;
	float shift = 0.0f;
	for (uint32_t i = 0; down && i < reps->form.count; i++) {
		if (reps->form.wants[i].sign == SIGN_HIPS_HIGH)
			shift = reps->form.rest[i] - reps->seen_form.rest[i];
		// A leg that can't be seen tells nothing.
		down = reps->form.wants[i].sign != SIGN_THIGHS || reps->seen_form.seen[i];
	}
	reps->kneels_for = down && on_knee(body, shift) ? reps->kneels_for + passed : 0.0f;
	reps->kneels = reps->kneels || reps->kneels_for >= KNEELS_FOR;
}

// Whether the hips have come down since the player was last where it begins, as far as they must have for anything to be said of it.
static bool hips_went(const Reps *reps)
{
	for (uint32_t i = 0; reps->hips && i < reps->form.count; i++) {
		const Want *const want = &reps->form.wants[i];
		if (want->sign == SIGN_HIPS_HIGH && reps->seen_form.seen[i])
			return hips_now(reps) - reps->hips_least >= TRY_SHOWS * want->much;
	}
	return true;
}

// Whoever has got somewhere begins there; until then it begins wherever they are.
static void settle(Reps *reps, float rest)
{
	const float at = reps->at;
	reps->settled = reps->still_for >= STILL_FOR || reps->most - at >= TURNS_BACK;
	reps->least = at;
	reps->rest_least = rest;
	reps->rest_most = rest;
}

// For how long the hips have been up again since the last one, where they have to go down. A moment for which they seem to be is none.
static void watch_hips(Reps *reps, float passed)
{
	const uint32_t i = hips_want(reps);
	if (i == WANTS_MAX || !reps->seen_form.seen[i])
		return;
	const float down = form_gone(&reps->form, &reps->seen_form, i, reps->at > 0.5f);
	reps->deepest = fmaxf(reps->deepest, down);
	const bool up = down < fminf(reps->form.wants[i].much - HIPS_UP, HIPS_BACK * reps->deepest);
	reps->up_for = up || reps->up_for >= MIDDLE_FOR ? reps->up_for + passed : 0.0f;
}

// The end the player has just come to with all that belongs to it, or 0.
static int come_to(Reps *reps)
{
	const float at = reps->at;
	const bool right = reps->lacks == WANTS_MAX;
	// But for whoever punches to the left and to the right: the chest needn't turn with it.
	if (reps->arms > 0.0f && !reps->swaps && reps->rest_way > REST_SOME && reps->rest_most - reps->rest_least < REST_SWING)
		return 0;
	if (reps->swaps) {
		const int end = end_of(at);
		const bool again = (reps->back_for >= MIDDLE_FOR && fabsf(reps->back - at) > AGAIN) || reps->up_for >= MIDDLE_FOR;
		return end && (end != reps->end || again) && right ? end : 0;
	}
	const float swing = reps->form.count ? SWING_LISTED : SWING_LEAST;
	if (reps->end <= 0 && at - reps->least >= swing && right && hips_went(reps))
		return 1;
	// Whoever stretched out for a moment, far beyond where the coach is at rest, needn't go back there each time.
	if (reps->end >= 0 && reps->most - at >= fmaxf(swing, BACK_SHARE * (reps->most - fmaxf(reps->least, 0.0f))))
		return -1;
	return 0;
}

// Whether the player walks about the room, or has only just come back to it.
static bool goes_about(Reps *reps, Vec hips, float passed)
{
	if (!reps->placed)
		reps->where = hips;
	reps->where = vec_mix(reps->where, hips, passed / GOES_OVER);
	const float least = (reps->heels ? GOES_ON_TOES : GOES_LEAST) + reps->roams;
	if (reps->lost || hypotf(hips.x - reps->where.x, hips.z - reps->where.z) > least)
		reps->goes = GOES_ON;
	else
		reps->goes = fmaxf(reps->goes - passed, 0.0f);
	reps->lost = false;
	return reps->goes > 0.0f;
}

// Where something is at rest that has been at `low`, and is at `now`.
static float lowest(const Reps *reps, float low, float now, float passed)
{
	return !reps->placed || now < low ? now : low + (now - low) * passed / LOW_FORGET;
}

// Whichever side the player does it on, if it is for one; and how far along they are.
static uint32_t find_side(Reps *reps, const Body *body, const Posture *posture, float passed, float *share)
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
		const float heel = lower_ankle(body->joint) / body->size;
		const float hips = posture->part[POSTURE_HIGH].x;
		reps->low_heel = lowest(reps, reps->low_heel, heel, passed);
		reps->low_hips = lowest(reps, reps->low_hips, hips, passed);
		reps->at = up_on_toes(reps, heel, hips);
	} else if (reps->feet) {
		reps->at = by_feet(reps, posture);
	}
	if (reps->heels || reps->feet)
		*share = fminf(body->seen[JOINT_ANKLE + LEFT], body->seen[JOINT_ANKLE + RIGHT]);
	return which;
}

// How far out they are by their posture; and to which side, 0 if it doesn't tell.
static float gone_out(const Reps *reps, int *side)
{
	const float gone = reps->swaps ? 2.0f * fabsf(reps->at - 0.5f) : reps->at - reps->try_from;
	*side = gone < TRY_OVER ? 0 : reps->swaps && reps->at < 0.5f ? -1 : 1;
	return gone;
}

// Takes down how far each thing that must go somewhere has come, from the nearest that it has been of late. Whoever swaps sides is
// nowhere near again as they go over to the other one: an arm that is still out then tells nothing of what comes next. Returns how
// far the one that has come farthest is now.
static float follow_signs(Reps *reps, bool anew, bool far, float passed)
{
	Try *const try_ = &reps->try_;
	float most = 0.0f;
	for (uint32_t i = 0; i < reps->form.count; i++) {
		// How near a leg was before it went out of sight says nothing of how far it has come once it is seen again.
		if (anew || (reps->hips && !reps->seen_form.seen[i]))
			try_->low[i] = 1e9f;
		if (reps->form.wants[i].kind != WANT_GOES || !reps->seen_form.seen[i])
			continue;
		const float gone = fmaxf(form_gone(&reps->form, &reps->seen_form, i, far), 0.0f);
		const float forget = try_->lasts > 0.0f ? TRY_FORGET : REST_FORGET;
		try_->low[i] = fminf(gone, try_->low[i] + (gone - try_->low[i]) * passed / forget);
		try_->most[i] = fmaxf(try_->most[i], gone);
		try_->rise[i] = fmaxf(try_->rise[i], gone - try_->low[i]);
		most = fmaxf(most, gone - try_->low[i]);
	}
	return fminf(most, 1.0f);
}

static void begin_try(Reps *reps)
{
	Try *const try_ = &reps->try_;
	try_->on = true;
	try_->over = false;
	try_->side = 0;
	try_->signs = 0.0f;
	try_->out = 0.0f;
	try_->lasts = 0.0f;
	try_->wrong = WANTS_MAX;
	try_->unlike = 0.0f;
	try_->ways = reps->ways;
	reps->kneels = false;
	// What they did after the last one had counted, at the other end, is none of this one's.
	if (reps->swaps)
		went_nowhere(reps);
	for (uint32_t i = 0; i < WANTS_MAX; i++) {
		try_->most[i] = -1e9f;
		try_->rise[i] = 0.0f;
	}
}

// Whether they haven't been back yet since the last one that was counted.
static bool still_out(const Reps *reps)
{
	return reps->swaps ? reps->end && reps->end == reps->try_.side && reps->back_for < MIDDLE_FOR : reps->end > 0;
}

// What a try lacked that is over, or WANTS_MAX if there is nothing to say.
static uint32_t lacked(const Reps *reps)
{
	const Try *const try_ = &reps->try_;
	// So little as is asked of a raise is no more than what the ankles that are found swim by.
	if (reps->heels || reps->kneels)
		return WANTS_MAX;
	if (try_->out < TRY_LEAST || try_->lasts < TRY_LASTS || reps->ways != try_->ways || still_out(reps))
		return WANTS_MAX;
	if (try_->wrong < WANTS_MAX)
		return try_->wrong;
	if (try_->unlike > TRY_UNLIKE)
		return WANTS_MAX;
	bool shows = false;
	uint32_t worst = WANTS_MAX;
	// Whoever has all of it and still never came to where the coach's posture is counted is told of what they have least of; but not to go down
	// farther if they are far down already: then it is the tracker that has lost a leg.
	float short_ = -1e9f;
	for (uint32_t i = 0; i < reps->form.count; i++) {
		const Want *const want = &reps->form.wants[i];
		if (want->kind != WANT_GOES)
			continue;
		shows = shows || try_->rise[i] >= TRY_SHOWS * want->much;
		if (try_->saw[i] && 1.0f - try_->most[i] / want->much > short_) {
			short_ = 1.0f - try_->most[i] / want->much;
			worst = i;
		}
	}
	const bool lost = hips_want(reps) < WANTS_MAX && short_ <= -TRY_PLENTY;
	return shows && (short_ > 0.0f || (!lost && reps->tries >= TRIES_SURE)) ? worst : WANTS_MAX;
}

// Whether the player was as much like the coach at the farthest of this try as is asked of whoever has a leg out of sight there, where the
// hips tell it. Then they are still at it, however long they stay there: the leg that is seen may be found far out to the side.
static bool leg_hid(const Reps *reps)
{
	if (!reps->hips || reps->try_.unlike > TRY_UNLIKE)
		return false;
	for (uint32_t i = 0; i < reps->form.count; i++) {
		if (reps->form.wants[i].kind == WANT_GOES && !reps->try_.saw[i])
			return true;
	}
	return false;
}

// Whether a try that is over was one, where the hips tell it, though the player never seemed as far along the coach's way as is counted:
// nothing was wrong, all that must go somewhere went as far as is asked but for a leg that was out of sight then, and the hips came down
// so far in this very try. Whoever is down already, and only leans or bounces there, hasn't done another.
static bool had_all(const Reps *reps)
{
	const Try *const try_ = &reps->try_;
	if (!reps->hips || reps->kneels || try_->wrong < WANTS_MAX || try_->lasts < TRY_LASTS || reps->ways != try_->ways || still_out(reps))
		return false;
	bool hidden = false;
	for (uint32_t i = 0; i < reps->form.count; i++)
		hidden = hidden || (reps->form.wants[i].kind == WANT_GOES && !try_->saw[i]);
	if (try_->unlike > (hidden ? TRY_UNLIKE : UNLIKE_MOST))
		return false;
	for (uint32_t i = 0; i < reps->form.count; i++) {
		const Want *const want = &reps->form.wants[i];
		if (want->kind != WANT_GOES)
			continue;
		if (try_->saw[i] && try_->most[i] < want->much * (hidden ? HIPS_SURE : 1.0f))
			return false;
		if (want->sign == SIGN_HIPS_HIGH && (!try_->saw[i] || try_->rise[i] < want->much || try_->most[i] > HIPS_FLOOR
			|| try_->most[i] - try_->rise[i] > HIPS_FROM))
			return false;
	}
	return true;
}

// The player has come to an end so many times more. Returns whether that finished a repetition.
static bool gone_ways(Reps *reps, uint32_t ways)
{
	reps->ways += ways;
	const uint32_t count = (uint32_t)((float)reps->ways * reps->each + 0.001f);
	const bool one_more = count > reps->count;
	if (one_more) {
		reps->count = count;
		reps->missed = WANTS_MAX;
		reps->missed_on_end = 0;
		tell(reps, reps->went, reps->went_unlike);
	}
	return one_more;
}

// Returns whether it was a repetition after all.
static bool end_try(Reps *reps)
{
	reps->tries += reps->try_.out >= TRY_LEAST;
	reps->try_.over = true;
	if (had_all(reps)) {
		// Out and back; the next one goes out from here.
		reps->end = -1;
		reps->coming = 0;
		reps->least = reps->at;
		reps->hips_least = hips_now(reps);
		reps->most = reps->at;
		return gone_ways(reps, 2);
	}
	const uint32_t what = lacked(reps);
	if (what == WANTS_MAX)
		return false;
	reps->missed = what;
	reps->misses++;
	reps->missed_on_end++;
	float how[WANTS_MAX];
	for (uint32_t i = 0; i < WANTS_MAX; i++) {
		const bool goes = reps->form.wants[i].kind == WANT_GOES;
		how[i] = goes ? fmaxf(100.0f * reps->try_.most[i], TOLD_UNSEEN) : reps->try_.saw[i] ? fmaxf(reps->try_.sign[i], 0.0f) : TOLD_UNSEEN;
	}
	tell(reps, how, reps->try_.unlike);
	return false;
}

// Whoever goes some of the way and comes back without having done one has lacked something: what, at the farthest of it. Returns whether
// it was one after all.
static bool watch_try(Reps *reps, float passed)
{
	bool one_more = false;
	Try *const try_ = &reps->try_;
	const bool far = !reps->swaps || reps->at > 0.5f;
	reps->try_from = try_->on ? fminf(reps->at, reps->try_from + (reps->at - reps->try_from) * passed / TRY_FORGET) : reps->at;
	int side;
	const float gone = gone_out(reps, &side);
	const bool turned = try_->on && try_->side && side == -try_->side;
	if (turned && !try_->over)
		one_more = end_try(reps);
	const float signs = follow_signs(reps, !try_->on || turned, far, passed);
	const float out = fmaxf(gone, TRY_SIGN * signs);
	follow_went(reps, out, far);
	const bool back = out < TRY_OVER || (out < TRY_BACK * try_->out && signs < fmaxf(TRY_BACK * try_->signs, TRY_OVER));
	if (try_->on && !try_->over && !turned && back) {
		one_more = end_try(reps);
		try_->near = out;
	}
	if (!try_->on || turned || out < TRY_OVER || (try_->over && out > try_->near + TRY_LEAST)) {
		begin_try(reps);
		(void)follow_signs(reps, false, far, 0.0f);
	}
	try_->near = fminf(try_->near, out);
	if (try_->over)
		return one_more;
	try_->side = side ? side : try_->side;
	try_->signs = fmaxf(try_->signs, signs);
	try_->lasts += out >= TRY_OVER ? passed : 0.0f;
	if (out <= try_->out)
		return one_more;
	try_->out = out;
	try_->wrong = form_wrong(&reps->form, &reps->seen_form, far);
	try_->unlike = reps->unlike;
	for (uint32_t i = 0; i < reps->form.count; i++) {
		try_->saw[i] = reps->seen_form.seen[i];
		try_->sign[i] = reps->seen_form.sign[i];
	}
	return one_more;
}

// One more picture of somebody who holds a pose, or keeps something up. Nothing is said, and no time goes by, where it can't be told.
static void take_hold(Reps *reps, bool tells, float passed)
{
	bool any = false;
	bool right = tells;
	uint32_t longest = WANTS_MAX;
	FormSeen *const now = &reps->seen_form;
	for (uint32_t i = 0; i < reps->form.count; i++) {
		const float moved = (now->sign[i] - reps->smooth[i]) * fminf(passed / HOLD_SMOOTH, 1.0f);
		reps->smooth[i] = reps->had[i] ? reps->smooth[i] + moved : now->sign[i];
		reps->had[i] = now->seen[i];
		now->sign[i] = reps->smooth[i];
	}
	for (uint32_t i = 0; i < reps->form.count; i++) {
		if (!now->seen[i])
			continue;
		any = true;
		const bool has = form_has(&reps->form, now, i, true);
		const bool goes_on = reps->since[i] <= reps->pause[i];
		// No more than it takes to count, or whoever has held it for long could leave it for as long and only touch it.
		reps->there_for[i] = fminf(fmaxf(reps->there_for[i] + (has ? passed : -passed), 0.0f), reps->stays[i]);
		reps->since[i] = has && (goes_on || reps->there_for[i] >= reps->stays[i]) ? 0.0f : reps->since[i] + passed;
		if (reps->since[i] <= reps->pause[i])
			continue;
		right = false;
		// It is about to count.
		if (has)
			continue;
		if (longest == WANTS_MAX || reps->since[i] > reps->since[longest])
			longest = i;
	}
	right = right && any;
	const bool begins = tells && any && !right && longest == WANTS_MAX;
	reps->held += right ? reps->owed + passed : 0.0f;
	reps->owed = begins ? fminf(reps->owed + passed, STAYS_LEAST) : 0.0f;
	if (begins)
		return;
	reps->wrong_for = right || !tells ? 0.0f : reps->wrong_for + passed;
	reps->missed = reps->wrong_for >= WRONG_LEAST ? longest : WANTS_MAX;
}

const char *reps_say(const Reps *reps)
{
	return reps->missed < reps->form.count ? reps->form.wants[reps->missed].say : NULL;
}

bool reps_take(Reps *reps, const Body *body, float passed)
{
	passed = fminf(fmaxf(passed, 0.010f), 0.200f);
	if (!body->found) {
		reps->seen = false;
		reps->placed = false;
		reps->lost = true;
		reps->try_.on = false;
		reps->still_for = 0.0f;
		reps->rested += passed;
		// Nothing is said of a pose that nobody is seen to hold.
		reps->missed = reps->holds ? WANTS_MAX : reps->missed;
		reps->wrong_for = 0.0f;
		return false;
	}
	Posture posture;
	Vec joint[JOINTS];
	lean_less(reps, body->joint, joint);
	posture_of(joint, body->size, &posture);
	float share;
	const float last = reps->at;
	const uint32_t which = find_side(reps, body, &posture, passed, &share);
	const float step = reps->fastest * passed;
	if (reps->placed)
		reps->at = fminf(fmaxf(reps->at, last - step), last + step);
	reps->unlike = unlike(reps, which, &posture, body->seen);
	reps->seen = share >= (reps->hips ? SEEN_HIPS : SEEN_LEAST);
	keep_still(reps, passed);
	const bool goes = goes_about(reps, body->joint[JOINT_HIPS], passed);
	reps->placed = true;
	reps->else_for = reps->unlike > UNLIKE_MOST ? reps->else_for + passed : 0.0f;
	watch_knees(reps, body, passed);
	if (reps->begun && (goes || on_floor(reps) || reps->kneels || (reps->else_for > ELSE_FOR && !leg_hid(reps)))) {
		// Whoever went off half-way through one, or did something else, begins it again.
		reps->begun = false;
		reps->ways -= !reps->swaps && reps->end > 0 && reps->ways > 0;
	}
	form_see(&reps->form, body, &reps->seen_form);
	const bool fits = body->off <= (reps->move == MOVE_WALL_SIT ? FITS_WALL : FITS_MOST) && !form_broken(body->joint);
	// Whoever is found folded up says nothing of how high they are at rest either; nor does whoever has their feet apart for a lunge, and may for
	// several.
	if (fits)
		form_rest(&reps->form, !reps->begun || !reps->settled, reps->swaps && end_of(reps->at) ? 0.0f : passed, &reps->seen_form);
	if (reps->holds) {
		take_hold(reps, !goes && fits, passed);
		return false;
	}
	reps->lacks = form_lacks(&reps->form, &reps->seen_form, !reps->swaps || reps->at > 0.5f);
	if (reps->counts && reps->seen && !goes && fits) {
		if (watch_try(reps, passed))
			return true;
	} else {
		reps->try_.on = false;
	}
	if (!reps->seen || !reps->counts || reps->unlike > UNLIKE_MOST || goes || !fits || reps->kneels)
		return false;
	const float at = reps->at;
	const float rest = along(reps, which, &posture, body->seen, 0.0f, &share);
	if (!reps->begun) {
		went_nowhere(reps);
		reps->begun = true;
		reps->least = at;
		reps->hips_least = hips_now(reps);
		reps->most = at;
		reps->rest_least = rest;
		reps->rest_most = rest;
		reps->back = at;
		reps->back_for = 0.0f;
		reps->up_for = 0.0f;
		reps->deepest = 1.0f;
		reps->coming = 0;
		// Whoever stands at one side as it begins hasn't gone anywhere yet; whoever stands between them has, once they are at one.
		reps->end = reps->swaps ? end_of(at) : 0;
		reps->settled = reps->swaps || !move_get(reps->move)->mat || fabsf(at) <= BEGINS_NEAR || reps->rested <= RESTED_LATELY;
	}
	reps->least = fminf(reps->least, at);
	reps->hips_least = fminf(reps->hips_least, hips_now(reps));
	reps->most = fmaxf(reps->most, at);
	if (!reps->settled)
		settle(reps, rest);
	reps->back = reps->end < 0 ? fmaxf(reps->back, at) : fminf(reps->back, at);
	reps->back_for += (reps->end < 0 ? at > 0.5f - MIDDLE : at < 0.5f + MIDDLE) ? passed : 0.0f;
	watch_hips(reps, passed);
	reps->rest_least = fminf(reps->rest_least, rest);
	reps->rest_most = fmaxf(reps->rest_most, rest);
	const int end = come_to(reps);
	if (end && end == reps->coming) {
		reps->coming_for += passed;
	} else if (!end && reps->swaps && reps->coming_for > passed) {
		// A picture in which a foot is found elsewhere takes no more than its own time off.
		reps->coming_for -= passed;
	} else {
		reps->coming_for = 0.0f;
		reps->coming = end;
	}
	if (!end || reps->coming_for + 0.5f * passed < reps->dwell)
		return false;
	reps->coming = 0;
	const int before = reps->end;
	reps->end = end;
	reps->back = at;
	reps->back_for = 0.0f;
	reps->up_for = 0.0f;
	reps->deepest = 0.0f;
	// The first time out, how far they go is yet to be seen.
	if (before)
		reps->reach = reps->most - reps->least;
	// How far they go at this end is measured anew.
	if (end > 0) {
		reps->most = at;
	} else {
		reps->least = at;
		reps->hips_least = hips_now(reps);
	}
	reps->rest_least = rest;
	reps->rest_most = rest;
	// Going out is the first half of one. Whoever comes from the far end as it begins only gets where it begins.
	if (!reps->swaps && end < 0 && !before)
		return false;
	return gone_ways(reps, 1);
}
