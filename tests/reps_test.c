// Tests the counting of repetitions, src/reps.c, on GitHub's machine with joints that are known, for what a camera makes of
// them is tests/body_test.c's business: every exercise that has repetitions, done as people do them. Few go as far down as
// the coach, or hold their arms the same way; some take a rest at the bottom, begin there, or use the other leg. And done
// wrong, against each exercise's list of what is looked for (src/form.c): then nothing may be counted, and what is said has
// to be about what was wrong. So with the poses that are held, whose time mustn't go on.

#include <math.h>
#include <stdbool.h>
#include <stdio.h>
#include <string.h>

#include "../src/figure.h"
#include "../src/follow.h"
#include "../src/form.h"
#include "../src/moves.h"
#include "../src/put.h"
#include "../src/reps.h"

static const float PI = 3.14159265f;
static const float PICTURE_SECONDS = 1.0f / 30.0f;

static unsigned passed;
static unsigned failed;
static uint32_t seed = 1;

static void check(bool good, const char *what)
{
	passed += good;
	failed += !good;
	if (!good)
		printf("FAIL: %s\n", what);
}

// -1 to 1, evenly.
static float even(void)
{
	seed = seed * 1664525u + 1013904223u;
	return (float)(seed >> 8) / 8388608.0f - 1.0f;
}

typedef enum { ARMS_AS_COACH, ARMS_HANG, ARMS_OUT, ARMS_ON_HIPS } Arms;

typedef struct {
	const char *what;
	// How far they go against the coach, and how many times as fast; and how long they stay where they are farthest, seconds.
	float depth, tempo, stay;
	Arms arms;
	bool other_side;
} Way;

static void solve_at(MoveId move, float t, int side, Skeleton *skeleton)
{
	Pose pose;
	move_pose(move, t, side, &pose);
	figure_solve(&pose, skeleton);
}

// Whether an exercise goes from one side to the other, and not out and back.
static bool swaps(MoveId move)
{
	return move_get(move)->reps == 2;
}

// Where in its round the coach is farthest from where it began.
static float farthest(MoveId move)
{
	Skeleton from;
	solve_at(move, 0.0f, LEFT, &from);
	Vec first[JOINTS];
	follow_joints(&from, first);
	float most = -1.0f;
	float at = 0.0f;
	for (uint32_t i = 0; i < 48; i++) {
		Skeleton now;
		Vec joint[JOINTS];
		solve_at(move, (float)i / 48.0f, LEFT, &now);
		follow_joints(&now, joint);
		float sum = 0.0f;
		for (uint32_t k = 0; k < JOINTS; k++)
			sum += vec_length(vec_sub(joint[k], first[k]));
		if (sum > most) {
			most = sum;
			at = (float)i / 48.0f;
		}
	}
	return at;
}

static void hold_arms(Arms arms, Vec joint[JOINTS])
{
	for (uint32_t side = LEFT; arms != ARMS_AS_COACH && side <= RIGHT; side++) {
		const float out = side == RIGHT ? 1.0f : -1.0f;
		const Vec shoulder = joint[JOINT_SHOULDER + side];
		const Vec elbow = arms == ARMS_HANG ? vec(0.03f * out, -0.28f, 0.0f) : arms == ARMS_OUT ? vec(0.0f, -0.02f, 0.28f)
			: vec(0.24f * out, -0.15f, -0.05f);
		const Vec hand = arms == ARMS_HANG ? vec(0.05f * out, -0.60f, 0.04f) : arms == ARMS_OUT ? vec(0.0f, -0.04f, 0.60f)
			: vec(0.02f * out, -0.40f, 0.05f);
		joint[JOINT_ELBOW + side] = vec_add(shoulder, elbow);
		joint[JOINT_HAND + side] = vec_add(shoulder, hand);
	}
}

static Body body;
// How far along the player was said to be, at the least and the most, and how unlike the coach.
static float least;
static float most;
static float unlike;
// What they were told last; and how many were counted of which the log would say that something hadn't come far enough.
static const char *said;
static uint32_t told_short;
// How many tries weren't one.
static uint32_t misses;

// The joints as the tracker has them, a centimetre or so off and swimming a little.
static void take(Reps *reps, const Vec joint[JOINTS])
{
	static Vec off[JOINTS];
	body.found = true;
	body.size = 1.0f;
	for (uint32_t i = 0; i < JOINTS; i++) {
		off[i] = vec_scale(vec_add(off[i], vec(0.004f * even(), 0.004f * even(), 0.004f * even())), 0.94f);
		body.joint[i] = vec_add(joint[i], off[i]);
		body.seen[i] = 1.0f;
	}
	const bool one_more = reps_take(reps, &body, PICTURE_SECONDS);
	uint32_t wants;
	const Want *const list = form_wants(reps->move, &wants);
	for (uint32_t i = 0; i < wants; i++)
		told_short += one_more && list[i].kind == WANT_GOES && reps->told[i] < 100.0f * list[i].much - 0.01f;
	said = reps_say(reps) ? reps_say(reps) : said;
	least = fminf(least, reps->at);
	most = fmaxf(most, reps->at);
	unlike = fmaxf(unlike, reps->unlike);
	misses = reps->misses;
}

// Somebody new, whose joints swim in a way of their own that no other test has a part in.
static void begin(Reps *reps, MoveId move, uint32_t number)
{
	reps_start(reps, move, LEFT);
	seed = 1000003u * number + 7919u * (uint32_t)move + 1u;
	least = 9.0f;
	most = -9.0f;
	unlike = 0.0f;
	said = NULL;
	told_short = 0;
	misses = 0;
}

// How many of `rounds` rounds are counted, as repetitions.
static uint32_t play(MoveId move, const Way *way, uint32_t rounds, float *reach)
{
	static Reps reps;
	const Move *const coach = move_get(move);
	const int side = way->other_side ? RIGHT : LEFT;
	begin(&reps, move, (uint32_t)(way->depth * 100.0f + way->tempo * 1000.0f) + (uint32_t)way->arms);
	const float far = farthest(move);
	Skeleton rest;
	solve_at(move, 0.0f, side, &rest);
	float t = 0.0f;
	float stayed = 0.0f;
	// A second to get there, then the rounds, and a second after them.
	for (float left = 1.0f; left > 0.0f; left -= PICTURE_SECONDS) {
		Skeleton now;
		Vec joint[JOINTS];
		solve_at(move, t, side, &now);
		follow_joints(&now, joint);
		hold_arms(way->arms, joint);
		take(&reps, joint);
	}
	while (t < (float)rounds + 0.001f) {
		const float before = t - floorf(t);
		const float step = PICTURE_SECONDS * way->tempo / coach->seconds;
		if (before < far && before + step >= far && stayed < way->stay) {
			stayed += PICTURE_SECONDS;
		} else {
			t += step;
			stayed = before + step >= far ? stayed : 0.0f;
		}
		Skeleton now;
		Skeleton other = rest;
		solve_at(move, t, side, &now);
		if (swaps(move))
			solve_at(move, t + 0.5f, side, &other);
		Vec from[JOINTS];
		Vec joint[JOINTS];
		follow_joints(&other, from);
		follow_joints(&now, joint);
		for (uint32_t i = 0; i < JOINTS; i++)
			joint[i] = vec_mix(from[i], joint[i], swaps(move) ? 0.5f + way->depth / 2.0f : way->depth);
		hold_arms(way->arms, joint);
		take(&reps, joint);
	}
	if (reach)
		*reach = reps.reach;
	return reps.count;
}

// Whether half as far as the coach is no repetition: of strength that goes out and back, whatever its list says; but of calf raises,
// whose whole way is a hand's breadth, it is one.
static bool strict(MoveId move)
{
	return move_get(move)->kind == KIND_STRENGTH && !swaps(move) && move != MOVE_CALF_RAISE;
}

static void test_ways(void)
{
	enum { ROUNDS = 10 };
	static const Way ways[] = {
		{ "as the coach", 1.0f, 1.0f, 0.0f, ARMS_AS_COACH, false },
		{ "7 tenths as far", 0.7f, 1.0f, 0.0f, ARMS_AS_COACH, false },
		{ "half as far", 0.5f, 1.0f, 0.0f, ARMS_AS_COACH, false },
		{ "half as fast", 1.0f, 0.5f, 0.0f, ARMS_AS_COACH, false },
		{ "twice as fast", 1.0f, 2.0f, 0.0f, ARMS_AS_COACH, false },
		{ "staying there 2 s", 0.9f, 1.0f, 2.0f, ARMS_AS_COACH, false },
		{ "arms hanging", 0.9f, 1.0f, 0.0f, ARMS_HANG, false },
		{ "arms out in front", 0.9f, 1.0f, 0.0f, ARMS_OUT, false },
		{ "hands on the hips", 0.8f, 1.0f, 0.0f, ARMS_ON_HIPS, false },
		{ "with the other leg", 0.9f, 1.0f, 0.0f, ARMS_AS_COACH, true },
	};
	enum { WAYS = sizeof ways / sizeof ways[0] };
	printf("counted of what was done:\n");
	for (uint32_t i = 0; i < WAYS; i++)
		printf("%c %s\n", (char)('a' + i), ways[i].what);
	printf("%-14s", "");
	for (uint32_t i = 0; i < WAYS; i++)
		printf("%5c", (char)('a' + i));
	printf("\n");
	for (int id = MOVE_NONE + 1; id < MOVES; id++) {
		const MoveId move = (MoveId)id;
		const Move *const coach = move_get(move);
		if (!coach->reps)
			continue;
		printf("%-14s", move_key(move));
		const uint32_t done = ROUNDS * coach->reps;
		uint32_t counted[WAYS];
		uint32_t shorts = 0;
		uint32_t missed[WAYS];
		char how[WAYS][80];
		for (uint32_t i = 0; i < WAYS; i++) {
			const bool sensible = (ways[i].arms == ARMS_AS_COACH || (!coach->mat && move != MOVE_BOXING)) &&
				(!ways[i].other_side || coach->sided);
			counted[i] = sensible ? play(move, &ways[i], ROUNDS, NULL) : done;
			shorts += sensible ? told_short : 0;
			missed[i] = sensible ? misses : 0;
			(void)put(how[i], sizeof how[i], "%u told as none, %.2f to %.2f of the way, unlike %.2f", (unsigned)missed[i], (double)least,
				(double)most, (double)unlike);
			printf(sensible ? "%5u" : "    -", (unsigned)counted[i]);
		}
		printf("  of %u\n", (unsigned)done);
		char log[160];
		(void)put(log, sizeof log, "%s: the log has %u counted that came less far than is asked for", coach->name, (unsigned)shorts);
		check(shorts == 0, log);
		for (uint32_t i = 0; i < WAYS; i++) {
			char what[160];
			(void)put(what, sizeof what, "%s, %s: %u counted of %u, %s", coach->name, ways[i].what, (unsigned)counted[i], (unsigned)done,
				how[i]);
			// The first or the last of an exercise that swaps sides may be cut short by how it begins and ends.
			const uint32_t slack = swaps(move) ? 1 : 0;
			const bool wrong = (ways[i].depth == 0.5f && strict(move)) ||
				(move == MOVE_JACKS && (ways[i].arms == ARMS_HANG || ways[i].arms == ARMS_ON_HIPS));
			check(wrong ? counted[i] == 0 : counted[i] + slack >= done && counted[i] <= done + slack && missed[i] == 0, what);
		}
	}
}

// Whoever begins at the bottom has done one when they are up again, not when they are down.
static void test_beginning(void)
{
	for (int id = MOVE_NONE + 1; id < MOVES; id++) {
		const MoveId move = (MoveId)id;
		const Move *const coach = move_get(move);
		if (coach->reps != 1)
			continue;
		static Reps reps;
		const float far = farthest(move);
		reps_start(&reps, move, LEFT);
		uint32_t before = 0;
		uint32_t early = 0;
		for (float t = far; t < 4.999f; t += PICTURE_SECONDS / coach->seconds) {
			Skeleton now;
			Vec joint[JOINTS];
			solve_at(move, t, LEFT, &now);
			follow_joints(&now, joint);
			take(&reps, joint);
			early += reps.count > before && t - floorf(t) < far;
			before = reps.count;
		}
		char what[160];
		(void)put(what, sizeof what, "%s, begun at the far end: %u counted of 4, %u of them on the way out", coach->name, (unsigned)reps.count,
			(unsigned)early);
		check(reps.count == 4 && early == 0, what);
	}
}

// Done wrong ---------------------------------------------------------------------------------------------------------

// The coach's pose with something wrong in it, `far` of the way out.
typedef void Spoil(float far, Pose *pose);

static void bows(float far, Pose *pose)
{
	pose->hips = vec(0.0f, 0.945f - 0.02f * far, -0.17f * far);
	pose->pitch = 0.85f * far;
	pose->bend = 0.45f * far;
}

static void bows_with_soft_knees(float far, Pose *pose)
{
	bows(far, pose);
	pose->hips.y -= 0.07f * far;
}

static void leans_far_over(float far, Pose *pose)
{
	pose->pitch += 0.80f * far;
}

static void lies_on_thighs(float far, Pose *pose)
{
	pose->pitch += 1.10f * far;
}

static void stays_up(float far, Pose *pose)
{
	(void)far;
	pose->hips = vec(0.0f, 0.92f, -0.05f * far);
	for (int side = LEFT; side <= RIGHT; side++)
		pose->leg[side].a.z *= 0.65f;
}

static void steps_nowhere(float far, Pose *pose)
{
	(void)far;
	for (int side = LEFT; side <= RIGHT; side++)
		pose->leg[side].a.z *= 0.2f;
}

static void hips_in_the_air(float far, Pose *pose)
{
	(void)far;
	pose->hips.y += 0.27f;
	pose->pitch += 0.55f;
}

static void leans_aside(float far, Pose *pose)
{
	pose->roll += (pose->hips.x > 0.0f ? 1.0f : -1.0f) * 0.55f * far;
}

static void arms_stay_down(float far, Pose *pose)
{
	(void)far;
	for (int side = LEFT; side <= RIGHT; side++)
		pose->arm[side] = (Limb){ .a = vec(side == LEFT ? -0.1f : 0.1f, -1.0f, 0.0f), .b = vec(0.0f, -1.0f, 0.1f) };
}

static void feet_stay_together(float far, Pose *pose)
{
	(void)far;
	for (int side = LEFT; side <= RIGHT; side++)
		pose->leg[side].a.x = side == LEFT ? -0.08f : 0.08f;
}

static void hands_stay(float far, Pose *pose)
{
	Pose rest;
	(void)far;
	move_pose(MOVE_BIRD_DOG, 0.0f, LEFT, &rest);
	memcpy(pose->arm, rest.arm, sizeof pose->arm);
}

static void arms_stay_up(float far, Pose *pose)
{
	Pose rest;
	(void)far;
	move_pose(MOVE_DEAD_BUG, 0.0f, LEFT, &rest);
	memcpy(pose->arm, rest.arm, sizeof pose->arm);
}

static void legs_stay(float far, Pose *pose)
{
	Pose rest;
	(void)far;
	move_pose(MOVE_BIRD_DOG, 0.0f, LEFT, &rest);
	memcpy(pose->leg, rest.leg, sizeof pose->leg);
}

typedef struct {
	MoveId move;
	const char *what;
	Spoil *spoil;
	const char *say;
} Wrong;

static const Wrong wrongs[] = {
	{ MOVE_SQUAT, "bows", bows, "Bend your knees, not your back" },
	{ MOVE_SQUAT, "bows with soft knees", bows_with_soft_knees, "Bend your knees, not your back" },
	{ MOVE_SQUAT, "lies down on the thighs", lies_on_thighs, "Keep your chest up" },
	{ MOVE_LUNGE, "leans far over", leans_far_over, "Keep your back upright" },
	{ MOVE_LUNGE, "only steps back", stays_up, "Lower your back knee more" },
	{ MOVE_LUNGE, "only bends the knees", steps_nowhere, "Step farther back" },
	{ MOVE_PUSH_UP, "has the hips in the air", hips_in_the_air, "Keep your body in one line" },
	{ MOVE_SIDE_LEG, "leans to the other side", leans_aside, "Stand tall, don't lean" },
	{ MOVE_JACKS, "leaves the arms down", arms_stay_down, "Arms up, too" },
	{ MOVE_JACKS, "leaves the feet together", feet_stay_together, "Feet wider apart" },
	{ MOVE_BIRD_DOG, "leaves the hands on the floor", hands_stay, "Reach your arm out more" },
	{ MOVE_BIRD_DOG, "leaves the knees on the floor", legs_stay, "Stretch your leg out more" },
	{ MOVE_DEAD_BUG, "leaves the arms up", arms_stay_up, "Reach your arm back more" },
};

// How far out the coach is at that time of the round, 0 to 1, by how far their joints have gone.
static float out_at(MoveId move, float t)
{
	Skeleton rest;
	Skeleton far;
	Skeleton now;
	Vec from[JOINTS];
	Vec to[JOINTS];
	Vec joint[JOINTS];
	solve_at(move, 0.0f, LEFT, &rest);
	solve_at(move, farthest(move), LEFT, &far);
	solve_at(move, t, LEFT, &now);
	follow_joints(&rest, from);
	follow_joints(&far, to);
	follow_joints(&now, joint);
	float all = 0.0f;
	float gone = 0.0f;
	for (uint32_t i = 0; i < JOINTS; i++) {
		all += vec_length(vec_sub(to[i], from[i]));
		gone += vec_length(vec_sub(joint[i], from[i]));
	}
	return fminf(gone / all, 1.0f);
}

static void test_wrong(void)
{
	enum { ROUNDS = 5 };
	printf("\ndone wrong five times: counted, and what is said\n");
	for (uint32_t i = 0; i < sizeof wrongs / sizeof wrongs[0]; i++) {
		const Wrong *const wrong = &wrongs[i];
		const Move *const coach = move_get(wrong->move);
		static Reps reps;
		begin(&reps, wrong->move, i);
		for (float t = -0.3f; t < (float)ROUNDS + 0.3f; t += PICTURE_SECONDS / coach->seconds) {
			const float now = t < 0.0f || t > (float)ROUNDS ? 0.0f : t - floorf(t);
			Pose pose;
			Skeleton made;
			Vec joint[JOINTS];
			move_pose(wrong->move, now, LEFT, &pose);
			wrong->spoil(out_at(wrong->move, now), &pose);
			figure_solve(&pose, &made);
			follow_joints(&made, joint);
			take(&reps, joint);
		}
		char what[240];
		(void)put(what, sizeof what, "%s, who %s: %u counted, %u tries that weren't one, \"%s\"; %.2f to %.2f of the way, unlike %.2f",
			coach->name, wrong->what, (unsigned)reps.count, (unsigned)reps.misses, said ? said : "", (double)least, (double)most,
			(double)unlike);
		printf("%s\n", what);
		check(reps.count == 0 && said && strcmp(said, wrong->say) == 0 && reps.misses + 1 >= ROUNDS && reps.misses <= ROUNDS * coach->reps,
			what);
	}
}

// Whether the words are those for something that hasn't gone far enough, in an exercise's list.
static bool is_short(MoveId move, const char *words)
{
	uint32_t count;
	const Want *const wants = form_wants(move, &count);
	for (uint32_t i = 0; i < count; i++) {
		if (words && wants[i].kind == WANT_GOES && strcmp(words, wants[i].say) == 0)
			return true;
	}
	return false;
}

// Whoever goes only a little of the way.
static void test_short(void)
{
	enum { ROUNDS = 6 };
	printf("\ndone six times, but only a little of the way: counted, and what is said\n");
	for (int id = MOVE_NONE + 1; id < MOVES; id++) {
		const MoveId move = (MoveId)id;
		const Move *const coach = move_get(move);
		uint32_t count;
		const Want *const wants = form_wants(move, &count);
		if (!coach->reps || !count)
			continue;
		// Less than the least that is asked of anything in it.
		float depth = 1.0f;
		for (uint32_t i = 0; i < count; i++)
			depth = wants[i].kind == WANT_GOES ? fminf(depth, wants[i].much * (strict(move) || move == MOVE_LUNGE ? 0.80f : 0.65f)) : depth;
		static Reps reps;
		Skeleton rest;
		begin(&reps, move, 0);
		solve_at(move, move == MOVE_SKATERS ? 0.25f : 0.0f, LEFT, &rest);
		for (float t = -0.3f; t < (float)ROUNDS + 0.3f; t += PICTURE_SECONDS / coach->seconds) {
			Skeleton now;
			Vec from[JOINTS];
			Vec joint[JOINTS];
			solve_at(move, t < 0.0f || t > (float)ROUNDS ? 0.0f : t, LEFT, &now);
			follow_joints(&rest, from);
			follow_joints(&now, joint);
			for (uint32_t i = 0; i < JOINTS; i++)
				joint[i] = vec_mix(from[i], joint[i], depth);
			take(&reps, joint);
		}
		char what[240];
		(void)put(what, sizeof what, "%s, %.2f as far: %u counted, %u tries that weren't one, \"%s\"; %.2f to %.2f of the way", coach->name,
			(double)depth, (unsigned)reps.count, (unsigned)reps.misses, said ? said : "", (double)least, (double)most);
		printf("%s\n", what);
		// So little of a calf raise is no more than the joints swim; and of a climber's, whose one knee is out where the other comes in,
		// only half of it shows.
		check(reps.count == 0 && (is_short(move, said) || move == MOVE_CALF_RAISE || move == MOVE_CLIMBERS), what);
	}
}

// The least share of the coach's way that a list asks for, or 0 if it has only limits.
static float asked_least(const Form *form)
{
	float least = 0.0f;
	for (uint32_t i = 0; i < form->count; i++) {
		if (form->wants[i].kind == WANT_GOES && (least == 0.0f || form->wants[i].much < least))
			least = form->wants[i].much;
	}
	return least;
}

// Held as the coach holds it, or only kept up as they do, all of the time counts but for the first moments; and none for whoever only
// stands or lies there, or goes half as far from there as is asked for.
static void test_holds(void)
{
	const float seconds = 30.0f;
	printf("\nheld of 30 s as the coach does, and by whoever only stands or lies there, or goes half as far as is asked for\n");
	for (int id = MOVE_NONE + 1; id < MOVES; id++) {
		const MoveId move = (MoveId)id;
		const Move *const coach = move_get(move);
		static Reps reps;
		begin(&reps, move, 0);
		if (!reps.holds)
			continue;
		for (float now = 0.0f; now < seconds; now += PICTURE_SECONDS) {
			Skeleton made;
			Vec joint[JOINTS];
			solve_at(move, now / coach->seconds, LEFT, &made);
			follow_joints(&made, joint);
			take(&reps, joint);
		}
		const float held = reps.held;
		const char *const said_then = said;
		const float asked = asked_least(&reps.form);
		float idly[2];
		const char *said_idly[2];
		for (uint32_t k = 0; k < 2; k++) {
			begin(&reps, move, 1);
			for (float now = 0.0f; now < seconds; now += PICTURE_SECONDS) {
				Pose pose;
				Skeleton rest;
				Skeleton there;
				Vec from[JOINTS];
				Vec joint[JOINTS];
				pose_stand(&pose);
				if (move == MOVE_COBRA)
					move_pose(MOVE_COBRA, 0.0f, LEFT, &pose);
				else if (coach->mat)
					move_pose(MOVE_SUPERMAN, 0.0f, LEFT, &pose);
				figure_solve(&pose, &rest);
				solve_at(move, now / coach->seconds, LEFT, &there);
				follow_joints(&rest, from);
				follow_joints(&there, joint);
				for (uint32_t i = 0; i < JOINTS; i++)
					joint[i] = vec_mix(from[i], joint[i], k ? 0.5f * asked : 0.0f);
				take(&reps, joint);
			}
			idly[k] = reps.held;
			said_idly[k] = said;
		}
		char what[240];
		(void)put(what, sizeof what, "%s: %.1f s, \"%s\"; %.1f s, \"%s\"; and %.1f s, \"%s\"", coach->name, (double)held,
			said_then ? said_then : "", (double)idly[0], said_idly[0] ? said_idly[0] : "", (double)idly[1], said_idly[1] ? said_idly[1] : "");
		printf("%s\n", what);
		check(held > seconds - 1.0f - 0.45f * coach->seconds && idly[0] == 0.0f && said_idly[0], what);
		check(idly[1] == 0.0f && said_idly[1], what);
		if (!coach->mat)
			continue;
		// Nor for whoever hasn't gone down to the mat at all.
		begin(&reps, move, 2);
		for (float now = 0.0f; now < seconds; now += PICTURE_SECONDS) {
			Pose pose;
			Skeleton made;
			Vec joint[JOINTS];
			pose_stand(&pose);
			figure_solve(&pose, &made);
			follow_joints(&made, joint);
			take(&reps, joint);
		}
		(void)put(what, sizeof what, "%s, by whoever stands there: %.1f s, \"%s\"", coach->name, (double)reps.held, said ? said : "");
		printf("%s\n", what);
		check(reps.held == 0.0f && said, what);
	}
}

// Whom the tracker has folded up is told from all that the coach does; and while they are, nothing is counted, held or said.
static void test_broken(void)
{
	float most_bent = 0.0f;
	uint32_t broken = 0;
	for (int id = MOVE_NONE + 1; id < MOVES; id++) {
		for (float t = 0.0f; t < 1.0f; t += 0.02f) {
			Skeleton now;
			Vec joint[JOINTS];
			solve_at((MoveId)id, t, LEFT, &now);
			follow_joints(&now, joint);
			broken += form_broken(joint);
			const Vec trunk = vec_unit(vec_sub(joint[JOINT_CHEST], joint[JOINT_HIPS]), vec(0.0f, 1.0f, 0.0f));
			const Vec neck = vec_unit(vec_sub(joint[JOINT_HEAD], joint[JOINT_CHEST]), vec(0.0f, 1.0f, 0.0f));
			most_bent = fmaxf(most_bent, acosf(fminf(fmaxf(vec_dot(trunk, neck), -1.0f), 1.0f)) * 57.29578f);
		}
	}
	printf("the coach's neck bends by %.0f degrees at most\n", (double)most_bent);
	check(broken == 0, "nothing that the coach does is taken for somebody folded up");
	static Reps reps;
	begin(&reps, MOVE_SQUAT, 9);
	const Move *const coach = move_get(MOVE_SQUAT);
	for (float t = 0.0f; t < 10.0f; t += PICTURE_SECONDS / coach->seconds) {
		Skeleton now;
		Vec joint[JOINTS];
		solve_at(MOVE_SQUAT, t - floorf(t), LEFT, &now);
		follow_joints(&now, joint);
		// The hips up beside the chest, and before it.
		joint[JOINT_HIPS] = vec_add(joint[JOINT_CHEST], vec(0.0f, 0.05f, 0.25f));
		take(&reps, joint);
	}
	check(reps.count == 0 && reps.misses == 0 && !said, "nothing is counted or said of somebody folded up");
}

// Each list, and how the coach comes by it: the sign at rest, and at the end that it is told for.
static void print_lists(void)
{
	printf("what is looked for: the coach at rest, at the near end and at the far one\n");
	for (int id = MOVE_NONE + 1; id < MOVES; id++) {
		static Reps reps;
		reps_start(&reps, (MoveId)id, LEFT);
		if (!reps.form.count)
			printf("%-14s nothing\n", move_key((MoveId)id));
		for (uint32_t i = 0; i < reps.form.count; i++) {
			const Want *const want = &reps.form.wants[i];
			printf("%-14s %-11s %7.2f %7.2f %7.2f, %s %.2f, \"%s\"\n", i ? "" : move_key((MoveId)id), form_sign_name(want->sign),
				(double)reps.form.rest[i], (double)reps.form.there[0][i], (double)reps.form.there[1][i],
				want->kind == WANT_GOES ? "goes" : want->kind == WANT_NOT_ABOVE ? "not above by" : want->kind == WANT_NOT_BELOW ? "not below by"
				: "within", (double)want->much, want->say);
		}
	}
}

typedef enum { STANDS, WALKS, SCRATCHES, STRETCHES, BENDS, IDLES } Idle;

// Somebody who does none of it.
static void idle_at(Idle idle, float seconds, Vec joint[JOINTS])
{
	Pose pose;
	Skeleton skeleton;
	pose_stand(&pose);
	if (idle == WALKS) {
		// A step of 0.6 m each half second, the arms swinging against the legs.
		const float turn = seconds * 2.0f * PI;
		pose.hips.y -= 0.025f + 0.02f * cosf(2.0f * turn);
		for (int i = LEFT; i <= RIGHT; i++) {
			const float s = i == LEFT ? sinf(turn) : -sinf(turn);
			const float up = i == LEFT ? fmaxf(cosf(turn), 0.0f) : fmaxf(-cosf(turn), 0.0f);
			const Vec hip = figure_hip(&pose, i);
			pose.leg[i] = (Limb){ .planted = true, .a = vec(hip.x, 0.085f + 0.10f * up, hip.z + 0.30f * s), .b = vec(0.0f, 0.1f, 1.0f) };
			pose.arm[i] = (Limb){ .a = vec(0.0f, -1.0f, -0.35f * s), .b = vec(0.0f, -1.0f, 0.25f - 0.35f * s) };
		}
		// To one side of the room and back, a metre a second.
		const float path = fmodf(seconds, 5.0f);
		pose.hips.x += path < 2.5f ? path - 1.25f : 3.75f - path;
		for (int i = LEFT; i <= RIGHT; i++)
			pose.leg[i].a.x += path < 2.5f ? path - 1.25f : 3.75f - path;
	}
	if (idle == SCRATCHES || idle == STRETCHES || idle == BENDS) {
		// Up and down again every four seconds.
		const float share = 0.5f - 0.5f * cosf(seconds * 0.5f * PI);
		Pose up = pose;
		up.arm[RIGHT] = (Limb){ .planted = true, .a = vec(0.15f, 1.66f, 0.06f), .b = vec(1.0f, -0.2f, 0.3f) };
		if (idle == STRETCHES) {
			up.arm[LEFT] = (Limb){ .a = vec(-0.15f, 1.0f, 0.0f), .b = vec(0.0f, 1.0f, 0.0f) };
			up.arm[RIGHT] = (Limb){ .a = vec(0.15f, 1.0f, 0.0f), .b = vec(0.0f, 1.0f, 0.0f) };
		}
		if (idle == BENDS) {
			// For a glass on the floor.
			up = pose;
			up.hips = vec(0.0f, 0.90f, -0.20f);
			up.pitch = 0.7f;
			up.bend = 0.7f;
			up.arm[RIGHT] = (Limb){ .a = vec(0.0f, -1.0f, 0.2f), .b = vec(0.0f, -1.0f, 0.2f) };
		}
		Skeleton down;
		Skeleton raised;
		figure_solve(&pose, &down);
		figure_solve(&up, &raised);
		figure_between(&down, &raised, share, &skeleton);
	} else {
		figure_solve(&pose, &skeleton);
	}
	follow_joints(&skeleton, joint);
}

// The coach goes on all through the pause before, and whoever keeps up with her is somewhere on the way as the counting begins. What
// they do is right: each one that they begin from then on counts, and nothing is said.
static void test_under_way(void)
{
	enum { STARTS = 24, ROUNDS = 5 };
	for (int id = MOVE_NONE + 1; id < MOVES; id++) {
		const MoveId move = (MoveId)id;
		const Move *const coach = move_get(move);
		if (!coach->reps || coach->mat)
			continue;
		static Reps reps;
		uint32_t fewest = 1000;
		uint32_t told = 0;
		for (uint32_t from = 0; from < STARTS; from++) {
			begin(&reps, move, from);
			for (float t = (float)from / STARTS; t < ROUNDS + 0.2f; t += PICTURE_SECONDS / coach->seconds) {
				Skeleton now;
				Vec joint[JOINTS];
				solve_at(move, t - floorf(t), LEFT, &now);
				follow_joints(&now, joint);
				const uint32_t before = reps.misses;
				take(&reps, joint);
				if (reps.misses > before)
					printf("%s, begun at %.2f: at %.2f, try %u, \"%s\": %.0f %.0f %.0f %.0f\n", coach->name,
						(double)from / STARTS, (double)t, (unsigned)reps.tries, reps_say(&reps), (double)reps.told[0],
						(double)reps.told[1], (double)reps.told[2], (double)reps.told[3]);
			}
			fewest = reps.count < fewest ? reps.count : fewest;
			told += reps.misses;
		}
		char what[160];
		(void)put(what, sizeof what, "%s, under way as it begins: at least %u counted of %u, %u tries said not to be one", coach->name,
			(unsigned)fewest, (unsigned)((ROUNDS - 1) * coach->reps), (unsigned)told);
		check(fewest + (coach->reps > 1) >= (ROUNDS - 1) * coach->reps && told == 0, what);
	}
}

static void test_idling(void)
{
	static const char *const names[IDLES] = { "stands", "walks about", "scratches their head", "stretches their arms up",
		"bends down" };
	printf("\ncounted in 20 s, and told that it wasn't one, of somebody who\n");
	printf("%-14s%8s%8s%10s%10s%10s\n", "", "stands", "walks", "scratches", "stretches", "bends");
	for (int id = MOVE_NONE + 1; id < MOVES; id++) {
		const MoveId move = (MoveId)id;
		const Move *const coach = move_get(move);
		if (!coach->reps || coach->mat)
			continue;
		uint32_t counted[IDLES];
		uint32_t told[IDLES];
		char how[IDLES][100];
		printf("%-14s", move_key(move));
		for (int idle = 0; idle < IDLES; idle++) {
			static Reps reps;
			begin(&reps, move, (uint32_t)idle);
			for (float seconds = 0.0f; seconds < 20.0f; seconds += PICTURE_SECONDS) {
				Vec joint[JOINTS];
				idle_at((Idle)idle, seconds, joint);
				take(&reps, joint);
			}
			counted[idle] = reps.count;
			told[idle] = reps.misses;
			printf(idle < SCRATCHES ? "%4u %3u" : "%6u %3u", (unsigned)reps.count, (unsigned)reps.misses);
			(void)put(how[idle], sizeof how[idle], "%.2f to %.2f of the way, unlike %.2f, \"%s\"", (double)least, (double)most, (double)unlike,
				said ? said : "");
		}
		static Reps of_move;
		reps_start(&of_move, move, LEFT);
		printf("   %.2f m by the arms, %.2f m by the rest, %.2f m to either side%s\n", (double)of_move.arms_way, (double)of_move.rest_way,
			(double)of_move.roams, of_move.heels ? ", by the heels" : "");
		for (int idle = 0; idle < IDLES; idle++) {
			char what[240];
			(void)put(what, sizeof what, "%s: %u counted and %u missed of somebody who %s, %s", coach->name, (unsigned)counted[idle],
				(unsigned)told[idle], names[idle], how[idle]);
			// The arms are all there is to boxing, and a skater goes from side to side; and whoever sets off for the kitchen takes a
			// step or two before it shows.
			const bool alike = (idle >= SCRATCHES && move == MOVE_BOXING) || (idle == WALKS && move == MOVE_SKATERS);
			check(alike || counted[idle] <= (idle == WALKS ? 3 : 1), what);
			// Whoever only stands there hears nothing; but for a skater, who never does.
			check(idle != STANDS || told[idle] == 0 || move == MOVE_SKATERS, what);
		}
	}
}

// Those who do one side of an exercise and then the same again, not the other.
static void test_one_side_only(void)
{
	static const MoveId moves[] = { MOVE_LUNGE, MOVE_MARCH, MOVE_HIGH_KNEES, MOVE_BIRD_DOG, MOVE_DEAD_BUG };
	for (uint32_t i = 0; i < sizeof moves / sizeof moves[0]; i++) {
		const Move *const coach = move_get(moves[i]);
		static Reps reps;
		begin(&reps, moves[i], 0);
		Skeleton rest;
		solve_at(moves[i], 0.0f, LEFT, &rest);
		const float far = farthest(moves[i]);
		for (float seconds = 0.0f; seconds < 5.0f * coach->seconds; seconds += PICTURE_SECONDS) {
			Skeleton now;
			Skeleton made;
			Vec joint[JOINTS];
			solve_at(moves[i], far, LEFT, &now);
			figure_between(&rest, &now, 0.5f - 0.5f * cosf(seconds / coach->seconds * 2.0f * PI), &made);
			follow_joints(&made, joint);
			take(&reps, joint);
		}
		char what[160];
		(void)put(what, sizeof what, "%s, the same side five times: %u counted", coach->name, (unsigned)reps.count);
		printf("%s\n", what);
		check(reps.count >= 4 && reps.count <= 6, what);
	}
}

// What the tracker gets wrong for a moment is no repetition: the left leg taken for the right one, or a player who seems to be
// somewhere else altogether.
static void test_glitches(void)
{
	printf("\ncounted of what was done while the tracker goes wrong now and then\n");
	for (int id = MOVE_NONE + 1; id < MOVES; id++) {
		const MoveId move = (MoveId)id;
		const Move *const coach = move_get(move);
		if (!coach->reps)
			continue;
		enum { ROUNDS = 10, PEOPLE = 16 };
		// Whoever punches twice a second is at one end for no longer than a tenth of one.
		const uint32_t wrong_for = !swaps(move) ? 3 : coach->seconds > 2.0f ? 5 : 2;
		const uint32_t done = ROUNDS * coach->reps;
		uint32_t fewest = UINT32_MAX;
		uint32_t greatest = 0;
		uint32_t good = 0;
		printf("%-14s", move_key(move));
		for (uint32_t person = 0; person < PEOPLE; person++) {
			static Reps reps;
			begin(&reps, move, person);
			uint32_t number = person * 3;
			for (float t = 0.0f; t < (float)ROUNDS + 0.001f; t += PICTURE_SECONDS / coach->seconds) {
				const bool wrong = number++ % 47 < wrong_for;
				Skeleton now;
				Vec joint[JOINTS];
				solve_at(move, wrong ? t + 0.5f : t, LEFT, &now);
				follow_joints(&now, joint);
				take(&reps, joint);
			}
			fewest = reps.count < fewest ? reps.count : fewest;
			greatest = reps.count > greatest ? reps.count : greatest;
			good += reps.count + 1 >= done && reps.count <= done + 1;
			printf(" %u", (unsigned)reps.count);
		}
		printf(" of %u\n", (unsigned)done);
		char what[160];
		(void)put(what, sizeof what, "%s, the tracker going wrong now and then: %u to %u counted of %u, %u of %u about right", coach->name,
			(unsigned)fewest, (unsigned)greatest, (unsigned)done, (unsigned)good, (unsigned)PEOPLE);
		check(fewest + 3 >= done && greatest <= done + 3 && good * 4 >= PEOPLE * 3, what);
	}
}

// Whoever lies flat with the legs stretched out for a second and then curls up half as far as the coach.
static void test_stretched_out(void)
{
	static Reps reps;
	const Move *const coach = move_get(MOVE_CRUNCH);
	reps_start(&reps, MOVE_CRUNCH, LEFT);
	least = 9.0f;
	most = -9.0f;
	unlike = 0.0f;
	const float far = farthest(MOVE_CRUNCH);
	Skeleton rest;
	Skeleton up;
	Vec from[JOINTS];
	Vec to[JOINTS];
	solve_at(MOVE_CRUNCH, 0.0f, LEFT, &rest);
	solve_at(MOVE_CRUNCH, far, LEFT, &up);
	follow_joints(&rest, from);
	follow_joints(&up, to);
	for (float seconds = 0.0f; seconds < 3.0f + 10.0f * coach->seconds; seconds += PICTURE_SECONDS) {
		Vec joint[JOINTS];
		// The knees are drawn up from the second second to the third.
		const float drawn = fminf(fmaxf(seconds - 1.0f, 0.0f), 1.0f);
		const float curled = seconds < 3.0f ? 0.0f : 0.25f - 0.25f * cosf((seconds - 3.0f) / coach->seconds * 2.0f * PI);
		for (uint32_t i = 0; i < JOINTS; i++)
			joint[i] = vec_mix(from[i], to[i], curled);
		for (uint32_t side = LEFT; side <= RIGHT; side++) {
			const Vec hip = joint[JOINT_HIP + side];
			const Vec head = joint[JOINT_HEAD];
			// Away from the head along the floor.
			const Vec away = vec_unit(vec(hip.x - head.x, 0.0f, hip.z - head.z), vec(0.0f, 0.0f, 1.0f));
			const Vec knee = vec(hip.x + 0.40f * away.x, 0.12f, hip.z + 0.40f * away.z);
			const Vec ankle = vec(hip.x + 0.80f * away.x, 0.08f, hip.z + 0.80f * away.z);
			joint[JOINT_KNEE + side] = vec_mix(knee, joint[JOINT_KNEE + side], drawn);
			joint[JOINT_ANKLE + side] = vec_mix(ankle, joint[JOINT_ANKLE + side], drawn);
		}
		take(&reps, joint);
	}
	char what[160];
	(void)put(what, sizeof what, "%s half as far after lying stretched out: %u counted of 10, %.2f to %.2f of the way, unlike %.2f",
		coach->name, (unsigned)reps.count, (double)least, (double)most, (double)unlike);
	printf("%s\n", what);
	check(reps.count >= 9 && reps.count <= 11, what);
}

// Whoever punches with the arms alone, the chest turning with them a little or not at all.
static void test_square_chest(void)
{
	for (uint32_t i = 0; i < 3; i++) {
		static Reps reps;
		const Move *const coach = move_get(MOVE_BOXING);
		const float share = 0.25f * (float)i;
		reps_start(&reps, MOVE_BOXING, LEFT);
		least = 9.0f;
		most = -9.0f;
		unlike = 0.0f;
		for (float t = 0.0f; t < 10.001f; t += PICTURE_SECONDS / coach->seconds) {
			Pose pose;
			Skeleton now;
			Vec joint[JOINTS];
			move_pose(MOVE_BOXING, t, LEFT, &pose);
			pose.twist *= share;
			figure_solve(&pose, &now);
			follow_joints(&now, joint);
			take(&reps, joint);
		}
		char what[160];
		(void)put(what, sizeof what, "%s, the chest turning %.2f as far: %u counted of 20, %.2f to %.2f of the way, unlike %.2f",
			coach->name, (double)share, (unsigned)reps.count, (double)least, (double)most, (double)unlike);
		printf("%s\n", what);
		check(reps.count >= 19 && reps.count <= 21, what);
	}
}

// How far somebody went is told, so that the coach can say so.
static void test_reach(void)
{
	static const MoveId moves[] = { MOVE_SQUAT, MOVE_PUSH_UP, MOVE_SIDE_LEG, MOVE_JACKS };
	for (uint32_t i = 0; i < sizeof moves / sizeof moves[0]; i++) {
		for (uint32_t k = 0; k < 2; k++) {
			const Way way = { "", k ? 1.0f : 0.70f, 1.0f, 0.0f, ARMS_AS_COACH, false };
			float reach = 0.0f;
			(void)play(moves[i], &way, 4, &reach);
			char what[160];
			(void)put(what, sizeof what, "%s, %.2f as far: said to be %.2f", move_get(moves[i])->name, (double)way.depth, (double)reach);
			printf("%s\n", what);
			check(k ? reach > 0.85f && reach < 1.2f : reach > 0.50f && reach < 0.90f, what);
		}
	}
}

int main(void)
{
	print_lists();
	test_ways();
	test_wrong();
	test_short();
	test_holds();
	test_beginning();
	test_under_way();
	test_broken();
	test_idling();
	test_one_side_only();
	test_stretched_out();
	test_square_chest();
	test_glitches();
	test_reach();
	printf("%u passed, %u failed\n", passed, failed);
	return failed != 0;
}
