// Which way somebody faces, held over time, and where their joints are for that (src/glance.h).

#include "glance.h"

#include <math.h>
#include <string.h>

static const float TWO_PI = 6.28318531f;
// From one way to face to the next, radians.
static const float STEP = 6.28318531f / GLANCE_TURNS;

// Whether the net sees which way they face, and what they may be doing.
enum { SEEN_RIGHT, MISTAKEN_FOR };
enum { STILL, TO_ONE_SIDE, TO_THE_OTHER, DOINGS };
enum { STATES = 2 * DOINGS };

// How likely each is of somebody of whom nothing is known yet: nine in ten look at the television, and some stand sideways to it.
static const float USUAL[GLANCE_TURNS] = { 0.56f, 0.16f, 0.015f, 0.02f, 0.005f, 0.005f, 0.03f, 0.005f, 0.005f, 0.02f, 0.015f, 0.16f };
// Of those who face a way, what share does what in a thirtieth of a second: of those who stand still some begin to turn, and some move
// by a step anyway, as whoever turns slowly does. Of those who turn some stop, and so many are a step on: nobody does more than 540
// degrees a second. So a turn that is seen is soon believed, and one who faces another way all at once has most likely been mistaken.
static const float TICK = 1.0f / 30.0f;
static const float BEGIN = 0.009f;
static const float SHUFFLE = 0.03f;
static const float STOP = 0.06f;
static const float GO = 0.45f;
// How much of what is believed is lost in that time to what is usual, so that a turn that nobody saw can be believed, too.
static const float LOST = 0.00005f;
// The net may take somebody who is seen from before for one who is seen from behind, and is as sure of itself then as ever, for as long
// as they stand as they do: one of the first did so with 24 of 100 real people, the one of today in 3 pictures of 1000. So many times it
// may do so when they come, and so many times in a thirtieth of a second it begins to, or is done with it. So whoever is said to look away,
// but was seen neither to turn nor to walk away, is believed to only after ten seconds.
static const float MISTAKEN = 0.05f;
static const float MISTAKES = 0.0002f;
static const float CLEARS = 0.003f;
// What a glance says for or against a way is how likely the way is by it, with those beside it, against the likeliest one: in full for
// one of those that lie within 60 degrees of it. But a way farther off is as good as the likeliest one until that is so many times as
// likely: often the net can't tell before from behind, and as long as they stand as they do every glance says the same. And no glance
// says all that it could, as the next one is likely to be wrong where it is; those that come later say more.
static const float AS_GOOD = 2.5f;
static const float DOUBT = 0.04f;
static const float WEIGHT = 0.70f;
static const float WEIGHT_MOST = 3.0f;
// Whoever walks looks where they go, but for a step back or to the side. That is how it is settled which way those face who come from the
// television with their back to it and turn round then: by the glances alone, they could as well have come backwards and have turned away.
// How they go is held over so many seconds. Slower than the one, metres a second, is no walking, and faster than the other is nobody in a
// room, but something else that is taken for a part of them. And how much a metre says for a way ahead, and against the one behind, the
// more the faster it is gone: whoever steps back goes slowly.
static const float WALK_SECONDS = 0.25f;
static const float WALK_LEAST = 0.35f;
static const float WALK_MOST = 2.5f;
static const float WALK_SAYS = 3.0f;
// Between the ways beside the one that is believed most, a glance is asked once more, each of them being given this much besides.
static const float MIDDLE = 0.3f;
// `turned` goes on for so long to where it should be, seconds, but no faster than this, radians a second. To a way farther aside than
// this it goes only once that is believed. And if all that was believed is something else now, farther away than somebody can have
// turned unseen, it is there at once.
static const float GOES_SECONDS = 0.08f;
static const float GOES_MOST = 14.0f;
static const float ASIDE = 0.8f;
static const float BELIEVED = 0.7f;
static const float ELSEWHERE = 1.75f;

// Whoever looks away can't bend as somebody does who looks this way: while the figure that is turned away doesn't fit, so much of what is
// believed is lost in a second to what is usual.
static const float DOUBTED = 4.0f;

// The way from one direction to another, radians, -pi to pi.
static float between(float from, float to)
{
	return remainderf(to - from, TWO_PI);
}

static uint32_t next_to(uint32_t way, int steps)
{
	return (way + (uint32_t)(GLANCE_TURNS + steps)) % GLANCE_TURNS;
}

// What a way is taken for by whoever takes before for behind: as far to the same side, but from the back.
static uint32_t taken_for(uint32_t way)
{
	return (GLANCE_TURNS + GLANCE_TURNS / 2 - way) % GLANCE_TURNS;
}

// How much is believed of what lies around a direction, give or take 45 degrees: all of what is within 30, and of what is within 60 less
// and less.
static float around(const Facing *facing, float turned)
{
	float sum = 0.0f;
	for (uint32_t i = 0; i < GLANCE_TURNS; i++) {
		const float off = fabsf(between(turned, (float)i * STEP)) / STEP;
		sum += facing->likely[i] * fminf(fmaxf(2.0f - off, 0.0f), 1.0f);
	}
	return sum;
}

// So much of what is usual, for those who stand still.
static void add_usual(Facing *facing, float share)
{
	for (uint32_t i = 0; i < GLANCE_TURNS; i++) {
		facing->state[SEEN_RIGHT][STILL][i] += share * (1.0f - MISTAKEN) * USUAL[i];
		facing->state[MISTAKEN_FOR][STILL][i] += share * MISTAKEN * USUAL[i];
	}
}

// Has all that is believed be 1 together, and `likely` tell of it by the ways alone.
static void sum_up(Facing *facing)
{
	float all = 0.0f;
	for (uint32_t i = 0; i < GLANCE_TURNS; i++) {
		facing->likely[i] = 0.0f;
		for (uint32_t k = 0; k < STATES; k++)
			facing->likely[i] += facing->state[k / DOINGS][k % DOINGS][i];
		all += facing->likely[i];
	}
	for (uint32_t i = 0; i < GLANCE_TURNS; i++) {
		facing->likely[i] /= all;
		for (uint32_t k = 0; k < STATES; k++)
			facing->state[k / DOINGS][k % DOINGS][i] /= all;
	}
}

void facing_start(Facing *facing)
{
	memset(facing, 0, sizeof *facing);
	add_usual(facing, 1.0f);
	sum_up(facing);
}

// Some of them turn on or begin to, or stop, in a part of a tick.
static void turn_on(float doing[DOINGS][GLANCE_TURNS], float part)
{
	float was[DOINGS][GLANCE_TURNS];
	memcpy(was, doing, sizeof was);
	for (uint32_t i = 0; i < GLANCE_TURNS; i++) {
		const uint32_t before = next_to(i, -1);
		const uint32_t after = next_to(i, 1);
		const float shuffled = 0.5f * (was[STILL][before] + was[STILL][after]) - was[STILL][i];
		const float begin = 0.5f * BEGIN * was[STILL][i];
		const float stop = STOP * was[TO_ONE_SIDE][i];
		const float stop_other = STOP * was[TO_THE_OTHER][i];
		doing[STILL][i] += part * (SHUFFLE * shuffled + stop + stop_other - 2.0f * begin);
		doing[TO_ONE_SIDE][i] += part * (GO * (was[TO_ONE_SIDE][before] - was[TO_ONE_SIDE][i]) + begin - stop);
		doing[TO_THE_OTHER][i] += part * (GO * (was[TO_THE_OTHER][after] - was[TO_THE_OTHER][i]) + begin - stop_other);
	}
}

// What may have come about since the last picture.
static void spread(Facing *facing, float passed)
{
	for (float left = fminf(passed, 1.0f); left > 0.0f; left -= TICK) {
		const float part = fminf(left / TICK, 1.0f);
		turn_on(facing->state[SEEN_RIGHT], part);
		turn_on(facing->state[MISTAKEN_FOR], part);
		for (uint32_t k = 0; k < DOINGS * GLANCE_TURNS; k++) {
			float *const right = &facing->state[SEEN_RIGHT][k / GLANCE_TURNS][k % GLANCE_TURNS];
			float *const mistaken = &facing->state[MISTAKEN_FOR][k / GLANCE_TURNS][k % GLANCE_TURNS];
			const float more = part * (MISTAKES * *right - CLEARS * *mistaken);
			*right -= more;
			*mistaken += more;
		}
		add_usual(facing, LOST * part);
	}
}

// What a glance makes of what is believed.
static void weigh(Facing *facing, const float turn[GLANCE_TURNS], float passed)
{
	const float ticks = fminf(passed / TICK, WEIGHT_MOST);
	float near[GLANCE_TURNS];
	float says[GLANCE_TURNS];
	float most = 0.0f;
	for (uint32_t i = 0; i < GLANCE_TURNS; i++) {
		near[i] = turn[i] + 0.5f * (turn[next_to(i, -1)] + turn[next_to(i, 1)]) + DOUBT;
		most = fmaxf(most, near[i]);
	}
	for (uint32_t i = 0; i < GLANCE_TURNS; i++) {
		float beside = 0.0f;
		for (int steps = -2; steps <= 2; steps++)
			beside = fmaxf(beside, near[next_to(i, steps)]);
		says[i] = powf(near[i] / beside * fminf(AS_GOOD * beside / most, 1.0f), WEIGHT * ticks);
	}
	for (uint32_t i = 0; i < GLANCE_TURNS; i++) {
		for (uint32_t k = 0; k < DOINGS; k++) {
			facing->state[SEEN_RIGHT][k][i] *= says[i];
			facing->state[MISTAKEN_FOR][k][i] *= says[taken_for(i)];
		}
	}
	sum_up(facing);
}

void facing_walk(Facing *facing, Vec middle, float passed)
{
	const Vec way = vec(middle.x - facing->at.x, 0.0f, middle.z - facing->at.z);
	const bool walked = facing->walked;
	facing->walked = true;
	facing->at = middle;
	if (!walked || passed <= 0.0f)
		return;
	facing->goes = vec_mix(facing->goes, vec_scale(way, 1.0f / passed), fminf(passed / WALK_SECONDS, 1.0f));
	const float fast = vec_length(facing->goes);
	if (fast < WALK_LEAST || fast > WALK_MOST)
		return;
	const float says = WALK_SAYS * (fast - WALK_LEAST) * passed;
	for (uint32_t i = 0; i < GLANCE_TURNS; i++) {
		const float turned = (float)i * STEP;
		const float ahead = (facing->goes.x * sinf(turned) + facing->goes.z * cosf(turned)) / fast;
		const float times = expf(says * ahead);
		for (uint32_t k = 0; k < STATES; k++)
			facing->state[k / DOINGS][k % DOINGS][i] *= times;
	}
	sum_up(facing);
}

void facing_doubt(Facing *facing, float passed)
{
	if (cosf(facing->turned) >= 0.0f)
		return;
	add_usual(facing, DOUBTED * passed);
	sum_up(facing);
}

// Where they face, of what is believed: the way that has the most around it, and from there to where the glance itself has its middle.
static float middle_of(const Facing *facing, const float turn[GLANCE_TURNS])
{
	uint32_t best = 0;
	float most = -1.0f;
	for (uint32_t i = 0; i < GLANCE_TURNS; i++) {
		const float way = (float)i * STEP;
		const float sum = around(facing, way);
		const bool far = fabsf(between(facing->turned, way)) > ASIDE;
		if (sum > most && (!far || facing->sure == 0.0f || sum > BELIEVED)) {
			most = sum;
			best = i;
		}
	}
	float mistaken = 0.0f;
	for (uint32_t k = 0; k < DOINGS * GLANCE_TURNS; k++)
		mistaken += facing->state[MISTAKEN_FOR][k / GLANCE_TURNS][k % GLANCE_TURNS];
	float sum = 1e-6f;
	float off = 0.0f;
	for (int steps = -2; steps <= 2; steps++) {
		const uint32_t way = next_to(best, steps);
		const float seen = turn[way] + mistaken * (turn[taken_for(way)] - turn[way]);
		const float likely = facing->likely[way] * (seen + MIDDLE);
		sum += likely;
		off += likely * (float)steps;
	}
	return remainderf(((float)best + off / sum) * STEP, TWO_PI);
}

void facing_take(Facing *facing, const Glance *glance, float passed)
{
	spread(facing, passed);
	weigh(facing, glance->turn, passed);
	const float way = between(facing->turned, middle_of(facing, glance->turn));
	const float most = GOES_MOST * passed;
	const float goes = fabsf(way) > ELSEWHERE || facing->sure == 0.0f ? way
		: fminf(fmaxf(way * (1.0f - expf(-passed / GOES_SECONDS)), -most), most);
	facing->turned = remainderf(facing->turned + goes, TWO_PI);
	facing->sure = fmaxf(around(facing, facing->turned), 1e-3f);
}

void glance_joints(const Glance *glance, float turned, Vec joint[JOINTS], float off[JOINTS])
{
	// The two sides that they face between, and how far they are on from the one to the other.
	const float at = (turned < 0.0f ? turned + TWO_PI : turned) / (TWO_PI / GLANCE_SIDES);
	const uint32_t side = (uint32_t)at;
	const float on = at - (float)side;
	const float nearer = on * on * (3.0f - 2.0f * on);
	const uint32_t a = side % GLANCE_SIDES;
	const uint32_t b = (side + 1) % GLANCE_SIDES;
	for (uint32_t i = 0; i < JOINTS; i++) {
		const float off_a = glance->off[a][i];
		const float off_b = glance->off[b][i];
		const float weight_a = (1.0f - nearer) * off_b * off_b;
		const float weight_b = nearer * off_a * off_a;
		const float share = weight_b / (weight_a + weight_b);
		joint[i] = vec_mix(glance->joint[a][i], glance->joint[b][i], share);
		// Where the two don't agree, neither can be trusted as much as it says.
		const float from_a = vec_length(vec_sub(joint[i], glance->joint[a][i]));
		const float from_b = vec_length(vec_sub(joint[i], glance->joint[b][i]));
		off[i] = (1.0f - share) * hypotf(off_a, from_a) + share * hypotf(off_b, from_b);
	}
}
